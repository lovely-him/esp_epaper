/**
 * @file epaper_spi.c
 * @brief SPI 原语实现。
 */

#include "epaper_spi.h"

#include <assert.h>
#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "sdkconfig.h"

#include "epaper_probe.h"

static const char *TAG = "epd_spi";

/* ── SPI 下发记录：只给对照实验用，关闭时完全编译掉 ──────────────
 * 开关见 menuconfig 的 `EPAPER_SPI_TRACE`。
 * 格式必须与 InkBoy 工程保持一字不差，才能直接 diff：
 *   [SPI] C 32                       命令字节
 *   [SPI] D n=153 00 40 ...          短数据（<=32）全打
 *   [SPI] D n=5000 crc=1A2B3C4D      RAM 大块只记长度与 CRC32
 */
#if CONFIG_EPAPER_SPI_TRACE
#include <stdio.h>

static uint32_t epd_trace_crc32(const uint8_t *p, size_t n)
{
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) {
        crc ^= p[i];
        for (int k = 0; k < 8; k++) {
            crc = (crc >> 1) ^ (0xEDB88320u & (uint32_t)(-(int32_t)(crc & 1u)));
        }
    }
    return ~crc;
}

static void epd_trace_emit(bool is_cmd, uint8_t cmd, const uint8_t *p, size_t n)
{
    if (is_cmd) {
        printf("[SPI] C %02X\n", cmd);
        return;
    }
    if (n > 32) {
        printf("[SPI] D n=%u crc=%08X\n", (unsigned)n, (unsigned)epd_trace_crc32(p, n));
        return;
    }
    printf("[SPI] D n=%u", (unsigned)n);
    for (size_t i = 0; i < n; i++) {
        printf(" %02X", p[i]);
    }
    printf("\n");
}

#define EPD_TRACE_CMD(c)     epd_trace_emit(true, (c), NULL, 0)
#define EPD_TRACE_DATA(p, n) epd_trace_emit(false, 0, (p), (n))
#else
#define EPD_TRACE_CMD(c)     ((void)0)
#define EPD_TRACE_DATA(p, n) ((void)0)
#endif /* CONFIG_EPAPER_SPI_TRACE */

/*
 * 从进入 `epd_spi_busy_wait` 到 BUSY 真正拉高的上限。
 *
 * 控制器收到 `0x20` 之后要过几百微秒才把 BUSY 拉高；等不到就说明这次操作本来就不产生脉冲
 * （如硬复位后的空窗），直接按空闲返回。
 */
#define EPD_BUSY_RISE_TIMEOUT_MS  10u

/* ── 内部小工具 ─────────────────────────────────────────────────── */

/** 单次传输，自动按 EPD_SPI_CHUNK 切分 */
static esp_err_t tx(epd_spi_t *s, const void *buf, size_t len)
{
    const uint8_t *p = (const uint8_t *)buf;

    while (len > 0) {
        size_t n = (len > EPD_SPI_CHUNK) ? EPD_SPI_CHUNK : len;
        spi_transaction_t t = {
            .length = n * 8,
            .tx_buffer = p,
        };
        esp_err_t ret = spi_device_polling_transmit(s->dev, &t);
        if (ret != ESP_OK) {
            return ret;
        }
        p += n;
        len -= n;
    }
    return ESP_OK;
}

/* BUSY 双边沿中断：配对一次完整的「忙电平 → 回落」脉冲 */
static void epd_busy_isr(void *arg)
{
    epd_spi_t *spi = (epd_spi_t *)arg;
    const int busy_level = spi->busy_active_high ? 1 : 0;
    const int level = gpio_get_level((gpio_num_t)spi->pin_busy);
    bool rise = false;
    bool done = false;

    portENTER_CRITICAL_ISR(&spi->busy_lock);
    if (spi->busy_armed) {
        if (level == busy_level) {
            if (!spi->busy_rise) {
                spi->busy_rise = true;
                rise = true;
            }
        } else if (spi->busy_rise && !spi->busy_done) {
            spi->busy_done = true;
            done = true;
        }
    }
    portEXIT_CRITICAL_ISR(&spi->busy_lock);

    BaseType_t woken = pdFALSE;
    if (rise) {
        xSemaphoreGiveFromISR(spi->busy_rise_sem, &woken);
    }
    if (done) {
        xSemaphoreGiveFromISR(spi->busy_done_sem, &woken);
    }
    if (woken) {
        portYIELD_FROM_ISR();
    }
}

/* ── 对外接口 ───────────────────────────────────────────────────── */

esp_err_t epd_spi_init(epd_spi_t *spi, const epd_config_t *cfg)
{
    if (spi == NULL || cfg == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    /* 所有引脚必填；配置写错了立即暴露，不要静默跳过 */
    assert(cfg->pin_busy >= 0 && cfg->pin_rst >= 0 && cfg->pin_dc >= 0 && cfg->pin_cs >= 0);
    assert(cfg->pin_sclk >= 0 && cfg->pin_mosi >= 0);
    assert(cfg->spi_hz > 0);

    memset(spi, 0, sizeof(*spi));
    spi->dev = NULL;
    spi->pin_dc = cfg->pin_dc;
    spi->pin_cs = cfg->pin_cs;
    spi->pin_busy = cfg->pin_busy;
    spi->pin_rst = cfg->pin_rst;
    spi->busy_active_high = cfg->busy_active_high;
    spi->host = cfg->spi_host;

    /* 输出引脚：DC / RST */
    gpio_config_t out = {
        .mode = GPIO_MODE_OUTPUT,
        .pin_bit_mask = (1ULL << cfg->pin_dc) | (1ULL << cfg->pin_rst),
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t ret = gpio_config(&out);
    if (ret != ESP_OK) {
        return ret;
    }
    gpio_set_level((gpio_num_t)cfg->pin_dc, 1);

    /* 输入引脚：BUSY（双边沿中断） */
    gpio_config_t in = {
        .mode = GPIO_MODE_INPUT,
        .pin_bit_mask = (1ULL << cfg->pin_busy),
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_ANYEDGE,
    };
    ret = gpio_config(&in);
    if (ret != ESP_OK) {
        return ret;
    }

    /* 总线：自建，不复用调用方的总线 */
    spi_bus_config_t bus = {
        .mosi_io_num = cfg->pin_mosi,
        .miso_io_num = -1,
        .sclk_io_num = cfg->pin_sclk,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = EPD_SPI_CHUNK,
    };
    ret = spi_bus_initialize((spi_host_device_t)cfg->spi_host, &bus, SPI_DMA_CH_AUTO);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "spi_bus_initialize failed: %s", esp_err_to_name(ret));
        return ret;
    }

    spi_device_interface_config_t dev = {
        .clock_speed_hz = (int)cfg->spi_hz,
        .mode = 0,                   /* CPOL=0 CPHA=0 */
        .spics_io_num = cfg->pin_cs, /* 硬件片选 */
        .queue_size = 1,
    };
    ret = spi_bus_add_device((spi_host_device_t)cfg->spi_host, &dev, &spi->dev);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "spi_bus_add_device failed: %s", esp_err_to_name(ret));
        spi_bus_free((spi_host_device_t)cfg->spi_host);
        spi->dev = NULL;
        return ret;
    }

    spi->busy_lock = (portMUX_TYPE)portMUX_INITIALIZER_UNLOCKED;
    spi->busy_rise_sem = xSemaphoreCreateBinary();
    spi->busy_done_sem = xSemaphoreCreateBinary();
    if (spi->busy_rise_sem == NULL || spi->busy_done_sem == NULL) {
        ESP_LOGE(TAG, "busy semaphore alloc failed");
        epd_spi_deinit(spi);
        return ESP_ERR_NO_MEM;
    }

    esp_err_t isr_ret = gpio_install_isr_service(0);
    if (isr_ret != ESP_OK && isr_ret != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "gpio_install_isr_service failed: %s", esp_err_to_name(isr_ret));
        epd_spi_deinit(spi);
        return isr_ret;
    }
    ret = gpio_isr_handler_add((gpio_num_t)cfg->pin_busy, epd_busy_isr, spi);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "gpio_isr_handler_add failed: %s", esp_err_to_name(ret));
        epd_spi_deinit(spi);
        return ret;
    }

    ESP_LOGI(TAG, "spi ready host=%d hz=%lu dc=%d cs=%d busy=%d rst=%d", cfg->spi_host,
             (unsigned long)cfg->spi_hz, cfg->pin_dc, cfg->pin_cs, cfg->pin_busy, cfg->pin_rst);
    return ESP_OK;
}

void epd_spi_deinit(epd_spi_t *spi)
{
    if (spi == NULL) {
        return;
    }
    spi->busy_armed = false;
    gpio_isr_handler_remove((gpio_num_t)spi->pin_busy);
    if (spi->busy_rise_sem != NULL) {
        vSemaphoreDelete(spi->busy_rise_sem);
        spi->busy_rise_sem = NULL;
    }
    if (spi->busy_done_sem != NULL) {
        vSemaphoreDelete(spi->busy_done_sem);
        spi->busy_done_sem = NULL;
    }
    if (spi->dev != NULL) {
        spi_bus_remove_device(spi->dev);
        spi->dev = NULL;
    }
    spi_bus_free((spi_host_device_t)spi->host);
}

esp_err_t epd_spi_cmd(epd_spi_t *spi, uint8_t cmd, const uint8_t *data, size_t len)
{
    if (spi == NULL || spi->dev == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (data == NULL && len != 0) {
        return ESP_ERR_INVALID_ARG;
    }

    esp_err_t ret;
    gpio_set_level((gpio_num_t)spi->pin_dc, 0); /* DC 低 = 命令 */
    EPD_TRACE_CMD(cmd);
    ret = tx(spi, &cmd, 1);
    if (ret == ESP_OK && len > 0) {
        gpio_set_level((gpio_num_t)spi->pin_dc, 1); /* DC 高 = 数据 */
        EPD_TRACE_DATA(data, len);
        ret = tx(spi, data, len);
    }
    if (ret != ESP_OK) {
        EPD_PROBE_INC(spi_err);
    }
    return ret;
}

static void busy_disarm(epd_spi_t *spi)
{
    portENTER_CRITICAL(&spi->busy_lock);
    spi->busy_armed = false;
    portEXIT_CRITICAL(&spi->busy_lock);
}

void epd_spi_reset(epd_spi_t *spi)
{
    if (spi == NULL) {
        return;
    }
    gpio_set_level((gpio_num_t)spi->pin_rst, 1);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level((gpio_num_t)spi->pin_rst, 0);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level((gpio_num_t)spi->pin_rst, 1);
    vTaskDelay(pdMS_TO_TICKS(20));

    /* 硬复位后清掉旧的 BUSY 布防与残留信号，避免恢复时读到上一帧状态 */
    portENTER_CRITICAL(&spi->busy_lock);
    spi->busy_armed = false;
    spi->busy_rise = false;
    spi->busy_done = false;
    portEXIT_CRITICAL(&spi->busy_lock);
    if (spi->busy_rise_sem != NULL) {
        xSemaphoreTake(spi->busy_rise_sem, 0);
    }
    if (spi->busy_done_sem != NULL) {
        xSemaphoreTake(spi->busy_done_sem, 0);
    }
}

static esp_err_t busy_wait_done(epd_spi_t *spi, uint32_t timeout_ms)
{
    /* 尚未见到忙电平：等上升沿。等不到说明这次操作不产生 BUSY 脉冲。 */
    if (!spi->busy_rise &&
        xSemaphoreTake(spi->busy_rise_sem, pdMS_TO_TICKS(EPD_BUSY_RISE_TIMEOUT_MS)) != pdTRUE) {
        busy_disarm(spi);
        return ESP_OK;
    }

    /* 已见到忙电平：阻塞等待回落，期间 CPU 让给其他任务 */
    if (xSemaphoreTake(spi->busy_done_sem, pdMS_TO_TICKS(timeout_ms)) != pdTRUE) {
        busy_disarm(spi);
        EPD_PROBE_INC(busy_timeout);
        ESP_LOGE(TAG, "busy timeout after %lu ms", (unsigned long)timeout_ms);
        return ESP_ERR_TIMEOUT;
    }

    busy_disarm(spi);
    return ESP_OK;
}

void epd_spi_busy_arm(epd_spi_t *spi)
{
    if (spi == NULL || spi->busy_armed) {
        return;
    }

    const int busy_level = spi->busy_active_high ? 1 : 0;

    /* 清掉上一次残留的完成信号并布防 */
    xSemaphoreTake(spi->busy_rise_sem, 0);
    xSemaphoreTake(spi->busy_done_sem, 0);

    portENTER_CRITICAL(&spi->busy_lock);
    spi->busy_rise = (gpio_get_level((gpio_num_t)spi->pin_busy) == busy_level);
    spi->busy_done = false;
    spi->busy_armed = true;
    portEXIT_CRITICAL(&spi->busy_lock);
}

esp_err_t epd_spi_busy_wait(epd_spi_t *spi, uint32_t timeout_ms)
{
    if (spi == NULL || !spi->busy_armed) {
        return ESP_OK;
    }
    return busy_wait_done(spi, timeout_ms);
}
