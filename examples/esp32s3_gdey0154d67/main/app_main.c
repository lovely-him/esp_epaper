/**
 * @file app_main.c
 * @brief 波形与显示分离的示例：白 / 黑 / 方向标 + 两次差分刷新。
 *
 * 每帧调用 `epd_refresh()` 显示，模式决定“怎么推”：FULL 把整帧推到饱和，
 * PARTIAL 只把与上一帧不同的像素（按配额过滤）写进掩码平面。
 *
 * 方向标图案上下、左右都不对称，用来判定 `0x01` 的 TB 位是否取反：
 *   大方块在左上 + 长条在左下  → 方向正确
 *   大方块在左下 + 长条在左上  → 上下颠倒，需 `scan_dir ^= SSD16XX_SCAN_TB`
 */

#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "epaper.h"
#include "epaper_probe.h"

static const char *TAG = "b1";

#define FB_BYTES (25 * 200) /* 200x200 1bpp */

static uint8_t s_bitmap[FB_BYTES];

/**
 * 方向标：左上 40x40 黑块 + 底部靠左 40x10 黑条。上下、左右都不对称，
 * 所以四个方向在屏幕上互不相同，一眼可判。白 = 1，黑 = 0。
 */
static void make_orient(uint8_t *buf, int w, int h)
{
    const int stride = (w + 7) / 8;
    memset(buf, 0xFF, (size_t)stride * (size_t)h); /* 白底 */

    for (int y = 0; y < 40; y++) { /* 左上大方块 */
        for (int x = 0; x < 40; x++) {
            const uint8_t mask = (uint8_t)(0x80u >> (x & 7));
            buf[(size_t)y * (size_t)stride + (size_t)(x >> 3)] &= (uint8_t)~mask;
        }
    }
    for (int y = h - 10; y < h; y++) { /* 底部靠左长条，故意与上方方块错位 */
        for (int x = 40; x < 80; x++) {
            const uint8_t mask = (uint8_t)(0x80u >> (x & 7));
            buf[(size_t)y * (size_t)stride + (size_t)(x >> 3)] &= (uint8_t)~mask;
        }
    }
}

/** 在 buf 上填一个矩形：white=true 填白(1)，false 填黑(0) */
static void fill_rect(uint8_t *buf, int w, int x0, int y0, int rw, int rh, bool white)
{
    const int stride = (w + 7) / 8;
    for (int y = y0; y < y0 + rh; y++) {
        for (int x = x0; x < x0 + rw; x++) {
            const uint8_t mask = (uint8_t)(0x80u >> (x & 7));
            uint8_t *p = &buf[(size_t)y * (size_t)stride + (size_t)(x >> 3)];
            *p = white ? (uint8_t)(*p | mask) : (uint8_t)(*p & ~mask);
        }
    }
}

void app_main(void)
{
    const epd_panel_desc_t *panel = epd_panel_find("GDEY0154D67");
    if (panel == NULL) {
        ESP_LOGE(TAG, "panel not registered");
        return;
    }

    epd_config_t cfg = EPD_CONFIG_ESP32S3_GDEY0154;
    epd_device_t *dev = NULL;
    esp_err_t ret = epd_init(&dev, &cfg, panel);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "epd_init failed: %s", esp_err_to_name(ret));
        return;
    }

    /*
     * 对照采集序列：4 次全刷 + 8 次局刷，跑完停住。
     * 标记行 "== Fn" / "== Pn" 与 esp32s3_inkboy 工程完全同名，
     * 便于把两边的 [SPI] 记录按段切分后逐段 diff。
     *
     * 全刷由应用层显式编排：重放初始化 → 画图 → 刷新（波形在 refresh 内部装载）。
     */
    ESP_LOGI(TAG, "== F1 full white");
    epd_panel_reset(dev);
    epd_fill(dev, 1);
    epd_refresh(dev, EPD_REFRESH_FULL);
    vTaskDelay(pdMS_TO_TICKS(1500));

    ESP_LOGI(TAG, "== F2 full black");
    epd_panel_reset(dev);
    epd_fill(dev, 0);
    epd_refresh(dev, EPD_REFRESH_FULL);
    vTaskDelay(pdMS_TO_TICKS(1500));

    ESP_LOGI(TAG, "== F3 full orient");
    epd_panel_reset(dev);
    make_orient(s_bitmap, panel->width, panel->height);
    epd_draw_bitmap(dev, s_bitmap, sizeof(s_bitmap));
    epd_refresh(dev, EPD_REFRESH_FULL);
    vTaskDelay(pdMS_TO_TICKS(1500));

    ESP_LOGI(TAG, "== F4 full orient");
    epd_panel_reset(dev);
    make_orient(s_bitmap, panel->width, panel->height);
    epd_draw_bitmap(dev, s_bitmap, sizeof(s_bitmap));
    epd_refresh(dev, EPD_REFRESH_FULL);
    vTaskDelay(pdMS_TO_TICKS(1500));
    epd_probe_dump();

    for (int i = 0; i < 4; i++) {
        ESP_LOGI(TAG, "== P%d partial add", 2 * i + 1);
        fill_rect(s_bitmap, panel->width, 160, 160, 30, 30, false);
        epd_draw_bitmap(dev, s_bitmap, sizeof(s_bitmap));
        epd_refresh(dev, EPD_REFRESH_PARTIAL);
        vTaskDelay(pdMS_TO_TICKS(1500));

        ESP_LOGI(TAG, "== P%d partial remove", 2 * i + 2);
        fill_rect(s_bitmap, panel->width, 160, 160, 30, 30, true);
        epd_draw_bitmap(dev, s_bitmap, sizeof(s_bitmap));
        epd_refresh(dev, EPD_REFRESH_PARTIAL);
        vTaskDelay(pdMS_TO_TICKS(1500));
    }
    epd_probe_dump();

    ESP_LOGI(TAG, "== CAPTURE DONE ==");
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(10000));
    }
}
