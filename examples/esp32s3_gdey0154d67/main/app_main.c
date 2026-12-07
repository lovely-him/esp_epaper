/**
 * @file app_main.c
 * @brief B1 上机验证：白 / 黑 / 方向标三种图案轮播（OTP 内建波形全刷）。
 *
 * 本阶段**不装载任何 LUT**，刷新走 `0x22 = 0xF7`，用来证明命令序列 / 窗口 / 数据正确。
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

    while (1) {
        ESP_LOGI(TAG, "-> white");
        epd_fill(dev, 1);
        ESP_LOGI(TAG, "   full ret=%s", esp_err_to_name(epd_full(dev)));
        vTaskDelay(pdMS_TO_TICKS(3000));

        ESP_LOGI(TAG, "-> black");
        epd_fill(dev, 0);
        ESP_LOGI(TAG, "   full ret=%s", esp_err_to_name(epd_full(dev)));
        vTaskDelay(pdMS_TO_TICKS(3000));

        ESP_LOGI(TAG, "-> orient (block TL, bar bottom-left)");
        make_orient(s_bitmap, panel->width, panel->height);
        epd_draw_bitmap(dev, s_bitmap, sizeof(s_bitmap));
        ESP_LOGI(TAG, "   full ret=%s", esp_err_to_name(epd_full(dev)));
        vTaskDelay(pdMS_TO_TICKS(3000));
    }
}
