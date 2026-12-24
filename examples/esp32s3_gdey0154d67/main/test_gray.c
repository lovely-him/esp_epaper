/**
 * @file test_gray.c
 * @brief 灰度对照测试：G0 全白 → G1 4 级竖条 → G2 全 K 三帧 → G3 视口 L。
 *
 * 与 examples/esp32s3_inkboy 的 test_gray.c 用同一套逻辑图案与同名段标记：
 *   G0 full white  全白（FULL）
 *   G1 bars        视口内 4 条 K/D/L/W 竖条，视口外 W
 *   G2 K x3        全屏 K，固定发 3 帧不看 more
 *   G3 L           视口内全 L、视口外 K，循环到 !more（含封口帧）
 *
 * 视口用 GAME_VIEW_FILL 的范围（y=10..189），使全屏 4 级图案在 InkBoy 的
 * binary + game 目标格式里可表达（视口外只能是 K/W）。
 */

#include "test_gray.h"

#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "epaper.h"
#include "epaper_probe.h"

#include "test_common.h"

#if CONFIG_EPAPER_ENABLE_GRAY
static const char *TAG = TEST_TAG;

#define GRAY_BYTES    (50 * 200) /* 200x200 2bpp（4 级） */
#define GRAY_VIEW_Y0  10         /* GAME_VIEW_FILL 视口：y = 10..189 */
#define GRAY_VIEW_Y1  190

static uint8_t s_gray[GRAY_BYTES];

/** G1：视口内 4 条竖条（左→右 K/D/L/W），视口外 W；2bpp 最左像素在高 2 位 */
static void make_gray_bars(uint8_t *buf, int w, int h)
{
    const int stride = (w + 3) / 4;
    memset(buf, 0xFF, (size_t)stride * (size_t)h); /* 全 W（视口外 W） */
    for (int y = GRAY_VIEW_Y0; y < GRAY_VIEW_Y1; y++) {
        uint8_t *row = buf + (size_t)y * (size_t)stride;
        for (int bx = 0; bx < stride; bx++) {
            uint8_t v = 0;
            for (int k = 0; k < 4; k++) {
                const int x = bx * 4 + k;
                const unsigned level = (unsigned)(x / (w / 4));
                v |= (uint8_t)((level & 3u) << (6 - 2 * k));
            }
            row[bx] = v;
        }
    }
}

/** G3：视口内全 level 档，视口外 K */
static void make_gray_view(uint8_t *buf, int w, int h, unsigned level)
{
    const int stride = (w + 3) / 4;
    memset(buf, 0x00, (size_t)stride * (size_t)h); /* 视口外 K */
    const uint8_t fill = (uint8_t)((level & 3u) * 0x55u); /* 每 2 bit 都是 level */
    memset(buf + (size_t)GRAY_VIEW_Y0 * (size_t)stride, fill,
           (size_t)(GRAY_VIEW_Y1 - GRAY_VIEW_Y0) * (size_t)stride);
}

static void gray_refresh_loop(epd_device_t *dev, const char *name)
{
    const int64_t t0 = esp_timer_get_time();
    bool more = true;
    int scans = 0;
    while (more && scans < 32) {
        epd_refresh(dev, EPD_REFRESH_GRAY, &more);
        scans++;
        ESP_LOGI(TAG, "%s scan %d more=%d", name, scans, (int)more);
        vTaskDelay(pdMS_TO_TICKS(1500));
    }
    ESP_LOGI(TAG, "%s done: %d scans in %lld ms", name, scans,
             (long long)((esp_timer_get_time() - t0) / 1000));
}

void test_gray_run(epd_device_t *dev)
{
    ESP_LOGI(TAG, "== G0 full white");
    epd_fill(dev, 1);
    epd_refresh(dev, EPD_REFRESH_FULL, NULL);
    vTaskDelay(pdMS_TO_TICKS(1000));

    ESP_LOGI(TAG, "== G1 bars");
    make_gray_bars(s_gray, 200, 200);
    epd_draw_gray_bitmap(dev, s_gray, sizeof(s_gray));
    gray_refresh_loop(dev, "G1");
    epd_probe_dump();
    vTaskDelay(pdMS_TO_TICKS(1500));

    ESP_LOGI(TAG, "== G2 K x3");
    epd_fill_gray(dev, EPD_GRAY_K);
    for (int i = 0; i < 3; i++) {
        epd_refresh(dev, EPD_REFRESH_GRAY, NULL);
        ESP_LOGI(TAG, "G2 scan %d", i + 1);
        vTaskDelay(pdMS_TO_TICKS(1500));
    }

    ESP_LOGI(TAG, "== G3 L");
    make_gray_view(s_gray, 200, 200, EPD_GRAY_L);
    epd_draw_gray_bitmap(dev, s_gray, sizeof(s_gray));
    gray_refresh_loop(dev, "G3");
    epd_probe_dump();
}
#endif /* CONFIG_EPAPER_ENABLE_GRAY */
