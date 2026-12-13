/**
 * @file ssd16xx.c
 * @brief SSD1680 / SSD1681 控制器实现。
 *
 * 本文件不认识任何面板型号，也不出现引脚号。
 */

#include "ssd16xx.h"

#include "esp_log.h"

#include "epaper_probe.h"

static const char *TAG = "ssd16xx";

/** 全刷 / 局刷的 BUSY 超时上限；快刷（B4）会按 tp_sum 单独计算 */
#define SS16XX_BUSY_TIMEOUT_MS 4000u

/* ── 内部小工具 ─────────────────────────────────────────────────── */

static inline esp_err_t cmd(epd_device_t *dev, uint8_t c, const uint8_t *d, size_t n)
{
    return epd_spi_cmd(&dev->spi, c, d, n);
}

/** 设置 RAM 窗口与写指针 */
static esp_err_t window_set(epd_device_t *dev, int x, int y, int w, int h)
{
    const epd_panel_desc_t *pd = dev->panel;
    esp_err_t ret;

    if ((x & 7) != 0) {
        return ESP_ERR_INVALID_ARG;
    }
    if (x < 0 || y < 0 || w <= 0 || h <= 0) {
        return ESP_ERR_INVALID_ARG;
    }
    if (x + w > (int)pd->width || y + h > (int)pd->height) {
        return ESP_ERR_INVALID_ARG;
    }

    const int xs = x / 8;
    const int xe = (x + w - 1) / 8;
    const int ys = y;
    const int ye = y + h - 1;

    const bool y_up = (pd->entry_mode & SSD16XX_ENTRY_ID_Y) != 0;
    const int y_start = y_up ? ys : ye;
    const int y_end = y_up ? ye : ys;

    const uint8_t xa[2] = {(uint8_t)xs, (uint8_t)xe};
    const uint8_t xc[2] = {(uint8_t)(xs & 0xFF), (uint8_t)((xs >> 8) & 0x01)};
    const uint8_t ya[4] = {(uint8_t)(y_start & 0xFF), (uint8_t)((y_start >> 8) & 0x01),
                           (uint8_t)(y_end & 0xFF), (uint8_t)((y_end >> 8) & 0x01)};
    const uint8_t yc[2] = {(uint8_t)(y_start & 0xFF), (uint8_t)((y_start >> 8) & 0x01)};

    ret = cmd(dev, SSD16XX_CMD_SET_RAM_X, xa, sizeof(xa));
    if (ret != ESP_OK) {
        return ret;
    }
    ret = cmd(dev, SSD16XX_CMD_SET_RAM_Y, ya, sizeof(ya));
    if (ret != ESP_OK) {
        return ret;
    }
    ret = cmd(dev, SSD16XX_CMD_SET_X_COUNTER, xc, sizeof(xc));
    if (ret != ESP_OK) {
        return ret;
    }
    return cmd(dev, SSD16XX_CMD_SET_Y_COUNTER, yc, sizeof(yc));
}

/** 配置 `0x22` 并发 `0x20` 执行，等到 BUSY 脉冲结束 */
static esp_err_t ssd16xx_activate(epd_device_t *dev, uint8_t control)
{
    esp_err_t ret = cmd(dev, SSD16XX_CMD_UPDATE_CTRL_2, &control, 1);
    if (ret != ESP_OK) {
        return ret;
    }
    ret = cmd(dev, SSD16XX_CMD_MASTER_ACTIVATE, NULL, 0);
    if (ret != ESP_OK) {
        return ret;
    }
    ret = epd_spi_wait_busy(&dev->spi, SS16XX_BUSY_TIMEOUT_MS);
    if (ret == ESP_ERR_TIMEOUT) {
        EPD_PROBE_INC(busy_timeout);
    }
    return ret;
}

/* ── ops 实现 ───────────────────────────────────────────────────── */

static esp_err_t ssd16xx_init(epd_device_t *dev)
{
    const epd_panel_desc_t *pd;
    esp_err_t ret;

    if (dev == NULL || dev->panel == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    pd = dev->panel;

    epd_spi_reset(&dev->spi);

    ret = cmd(dev, SSD16XX_CMD_SW_RESET, NULL, 0);
    if (ret != ESP_OK) {
        return ret;
    }
    ret = epd_spi_wait_busy(&dev->spi, SS16XX_BUSY_TIMEOUT_MS);
    if (ret != ESP_OK) {
        EPD_PROBE_INC(busy_timeout);
        return ret;
    }

    const uint8_t doc[3] = {(uint8_t)((pd->mux - 1u) & 0xFF), (uint8_t)((pd->mux - 1u) >> 8),
                            pd->scan_dir};
    ret = cmd(dev, SSD16XX_CMD_DRIVER_OUTPUT, doc, sizeof(doc));
    if (ret != ESP_OK) {
        return ret;
    }
    ret = cmd(dev, SSD16XX_CMD_DATA_ENTRY, &pd->entry_mode, 1);
    if (ret != ESP_OK) {
        return ret;
    }
    ret = cmd(dev, SSD16XX_CMD_TEMP_SENSOR, &pd->temp_sensor, 1);
    if (ret != ESP_OK) {
        return ret;
    }

    /* booster 全 0 表示沿用控制器默认，不下发 */
    if (pd->booster[0] | pd->booster[1] | pd->booster[2] | pd->booster[3]) {
        ret = cmd(dev, SSD16XX_CMD_BOOSTER, pd->booster, 4);
        if (ret != ESP_OK) {
            return ret;
        }
    }

    ESP_LOGI(TAG, "init %s %ux%u mux=%u scan=0x%02X entry=0x%02X", pd->name, pd->width,
             pd->height, pd->mux, pd->scan_dir, pd->entry_mode);
    return ESP_OK;
}

static esp_err_t ssd16xx_enter_mode(epd_device_t *dev, const epd_wave_t *wave)
{
    uint8_t bin[EPD_WAVE_BYTES];
    esp_err_t ret;

    if (dev == NULL || wave == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    if (wave->border != 0) {
        ret = cmd(dev, SSD16XX_CMD_BORDER, &wave->border, 1);
        if (ret != ESP_OK) {
            return ret;
        }
    }

    /* OTP 内建波形：温度与波形的装载由 refresh 时的 0x22 完成，这里既不写表也不预载 */
    if (wave->vs == NULL) {
        return ESP_OK;
    }

    /* 0xB1 = EN_CLK | LOAD_TEMP | LOAD_LUT | DIS_CLK，DISPLAY 位为 0，不触发显示。
     * 先让控制器按 OTP 完成温度与波形装载，自建表随后由 0x32 覆盖。 */
    const uint8_t prep = SSD16XX_CTRL2_EN_CLK | SSD16XX_CTRL2_LOAD_TEMP |
                         SSD16XX_CTRL2_LOAD_LUT | SSD16XX_CTRL2_DIS_CLK;
    ret = ssd16xx_activate(dev, prep);
    if (ret != ESP_OK) {
        return ret;
    }

    epd_wave_pack(wave, bin);

    /* 0x32 写入本身会拉高 BUSY，等它释放，不要发 0x20 */
    ret = cmd(dev, SSD16XX_CMD_WRITE_LUT, bin, EPD_LUT_BYTES);
    if (ret != ESP_OK) {
        return ret;
    }
    ret = epd_spi_wait_busy(&dev->spi, SS16XX_BUSY_TIMEOUT_MS);
    if (ret != ESP_OK) {
        EPD_PROBE_INC(busy_timeout);
        return ret;
    }
    ret = cmd(dev, SSD16XX_CMD_LUT_END, &bin[153], 1);
    if (ret != ESP_OK) {
        return ret;
    }
    ret = cmd(dev, SSD16XX_CMD_GATE_VOLTAGE, &bin[154], 1);
    if (ret != ESP_OK) {
        return ret;
    }
    ret = cmd(dev, SSD16XX_CMD_SOURCE_VOLTAGE, &bin[155], 3);
    if (ret != ESP_OK) {
        return ret;
    }
    ret = cmd(dev, SSD16XX_CMD_WRITE_VCOM, &bin[158], 1);
    if (ret != ESP_OK) {
        return ret;
    }

    if (wave->mode == EPD_REFRESH_PARTIAL) {
        /* 显式关掉 RAM 自动乒乓 */
        const uint8_t opts[10] = {0};
        ret = cmd(dev, SSD16XX_CMD_DISPLAY_OPTION, opts, sizeof(opts));
        if (ret != ESP_OK) {
            return ret;
        }

        /* 升压一次并保持，后续刷新只发显示命令 */
        if (!dev->analog_on) {
            ret = ssd16xx_activate(dev, SSD16XX_CTRL2_EN_CLK | SSD16XX_CTRL2_EN_ANALOG);
            if (ret != ESP_OK) {
                return ret;
            }
            dev->analog_on = true;
        }
    }
    else {
        dev->analog_on = false;
    }

    return ESP_OK;
}

static esp_err_t ssd16xx_refresh(epd_device_t *dev, const epd_wave_t *wave)
{
    if (dev == NULL || wave == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    return ssd16xx_activate(dev, wave->update_ctrl);
}

static esp_err_t ssd16xx_write_plane(epd_device_t *dev, epd_plane_t plane, int x, int y, int w,
                                     int h, const uint8_t *buf)
{
    esp_err_t ret;

    if (dev == NULL || buf == NULL || w <= 0 || h <= 0) {
        return ESP_ERR_INVALID_ARG;
    }
    ret = window_set(dev, x, y, w, h);
    if (ret != ESP_OK) {
        EPD_PROBE_INC(invalid_arg);
        return ret;
    }

    const uint8_t c = (plane == EPD_PLANE_RED) ? SSD16XX_CMD_WRITE_RAM_RED
                                               : SSD16XX_CMD_WRITE_RAM_BW;
    const size_t bytes = (size_t)((w + 7) / 8) * (size_t)h;
    ret = cmd(dev, c, buf, bytes);
    if (ret == ESP_OK) {
        EPD_PROBE_ADD(bytes, bytes);
    } else {
        EPD_PROBE_INC(spi_err);
    }
    return ret;
}

static esp_err_t ssd16xx_sleep(epd_device_t *dev)
{
    const uint8_t mode = SSD16XX_SLEEP_MODE_1;
    if (dev == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    return cmd(dev, SSD16XX_CMD_DEEP_SLEEP, &mode, 1);
}

const epd_ctrl_ops_t ssd16xx_ops = {
    .init = ssd16xx_init,
    .enter_mode = ssd16xx_enter_mode,
    .refresh = ssd16xx_refresh,
    .write_plane = ssd16xx_write_plane,
    .sleep = ssd16xx_sleep,
};
