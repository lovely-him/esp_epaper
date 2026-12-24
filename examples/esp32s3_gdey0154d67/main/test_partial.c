/**
 * @file test_partial.c
 * @brief PARTIAL 测试：P1–P8 方块增删、FP（全黑后局刷白）、bench、video。
 */

#include "test_partial.h"

#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "epaper.h"
#include "epaper_probe.h"

#include "test_common.h"

#if CONFIG_EPAPER_ENABLE_PARTIAL
static const char *TAG = TEST_TAG;

/** 局刷前的自包含清场：按传入模式做 FULL 白屏 */
static void clean_white(epd_device_t *dev, const char *name, epd_refresh_mode_t full_mode)
{
    ESP_LOGI(TAG, "== %s full white", name);
    epd_fill(dev, 1);
    epd_refresh(dev, full_mode, NULL);
    //vTaskDelay(pdMS_TO_TICKS(1500));
}

void test_partial_run(epd_device_t *dev, epd_refresh_mode_t mode)
{
    const epd_refresh_mode_t full_mode =
        epd_refresh_is_otp(mode) ? EPD_REFRESH_FULL_OTP : EPD_REFRESH_FULL;

    clean_white(dev, "partial", full_mode);

    make_orient(test_bitmap, TEST_WIDTH, TEST_HEIGHT);
    epd_draw_bitmap(dev, test_bitmap, sizeof(test_bitmap));
    //epd_refresh(dev, mode, NULL);
    epd_refresh(dev, full_mode, NULL);
    vTaskDelay(pdMS_TO_TICKS(1500));

    for (int i = 0; i < 4; i++) {
        ESP_LOGI(TAG, "== P%d partial add", 2 * i + 1);
        fill_rect(test_bitmap, TEST_WIDTH, 160, 160, 30, 30, false);
        epd_draw_bitmap(dev, test_bitmap, sizeof(test_bitmap));
        epd_refresh(dev, mode, NULL);
        vTaskDelay(pdMS_TO_TICKS(1500));

        ESP_LOGI(TAG, "== P%d partial remove", 2 * i + 2);
        fill_rect(test_bitmap, TEST_WIDTH, 160, 160, 30, 30, true);
        epd_draw_bitmap(dev, test_bitmap, sizeof(test_bitmap));
        epd_refresh(dev, mode, NULL);
        vTaskDelay(pdMS_TO_TICKS(1500));
    }
    epd_probe_dump();
}

void test_fp_run(epd_device_t *dev)
{
    ESP_LOGI(TAG, "== FP1 full black");
    epd_fill(dev, 0);
    epd_refresh(dev, EPD_REFRESH_FULL, NULL);
    vTaskDelay(pdMS_TO_TICKS(1500));

    ESP_LOGI(TAG, "== FP2 full white");
    epd_fill(dev, 1);
    epd_refresh(dev, EPD_REFRESH_PARTIAL, NULL);
    vTaskDelay(pdMS_TO_TICKS(1500));

    bool more;
    do {
        epd_refresh(dev, EPD_REFRESH_PARTIAL, &more);
    } while (more);
    epd_probe_dump();
}

void test_bench_run(epd_device_t *dev, int frames)
{
    const int w = TEST_WIDTH;
    const int h = TEST_HEIGHT;
    const int side = 16;

    clean_white(dev, "bench", EPD_REFRESH_FULL);

    memset(test_bitmap, 0xFF, sizeof(test_bitmap));
    for (int x = 0; x < w; x += 20) {
        fill_rect(test_bitmap, w, x, 0, 1, h, false);
    }
    for (int y = 0; y < h; y += 20) {
        fill_rect(test_bitmap, w, 0, y, w, 1, false);
    }
    epd_draw_bitmap(dev, test_bitmap, sizeof(test_bitmap));
    epd_refresh(dev, EPD_REFRESH_PARTIAL, NULL);
    vTaskDelay(pdMS_TO_TICKS(1000));

    int x = 20, y = 20, dx = 4, dy = 3;
    int64_t t_draw = 0;
    int64_t t_refresh = 0;
    ESP_LOGI(TAG, "bench start: %d frames", frames);
    const int64_t t0 = esp_timer_get_time();

    for (int n = 0; n < frames; n++) {
        fill_rect(test_bitmap, w, x, y, side, side, true);

        x += dx;
        y += dy;
        if (x < 0 || x + side > w) {
            dx = -dx;
            x += 2 * dx;
        }
        if (y < 0 || y + side > h) {
            dy = -dy;
            y += 2 * dy;
        }
        fill_rect(test_bitmap, w, x, y, side, side, false);

        const int64_t a = esp_timer_get_time();
        epd_draw_bitmap(dev, test_bitmap, sizeof(test_bitmap));
        const int64_t b = esp_timer_get_time();
        epd_refresh(dev, EPD_REFRESH_PARTIAL, NULL);
        const int64_t c = esp_timer_get_time();

        t_draw += b - a;
        t_refresh += c - b;
    }

    const int64_t dt = esp_timer_get_time() - t0;
    ESP_LOGI(TAG, "bench done: %d frames in %lld ms -> %.2f FPS", frames,
             (long long)(dt / 1000), (double)frames * 1000000.0 / (double)dt);
    ESP_LOGI(TAG, "bench per-frame: draw=%.0f us refresh=%.0f us other=%.0f us",
             (double)t_draw / frames, (double)t_refresh / frames,
             (double)(dt - t_draw - t_refresh) / frames);
    epd_probe_dump();

    /* 收尾：静止后驱动会在转折点自己补一帧 HOLD，循环到确认落定 */
    bool more = false;
    for (int guard = 0; guard < 16; guard++) {
        epd_refresh(dev, EPD_REFRESH_PARTIAL, &more);
        if (!more) {
            break;
        }
    }
    ESP_LOGI(TAG, "bench settled, idle=%d", (int)!more);
}

#if defined(HAVE_VIDEO_DATA)
void test_video_run(epd_device_t *dev)
{
    clean_white(dev, "video", EPD_REFRESH_FULL);

    const esp_partition_t *part = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, "video");
    if (part == NULL) {
        ESP_LOGE(TAG, "video: partition not found (label=video)");
        return;
    }
    if (VIDEO_FRAME_BYTES != TEST_FB_BYTES) {
        ESP_LOGE(TAG, "video: frame %d bytes != panel %d bytes", VIDEO_FRAME_BYTES,
                 TEST_FB_BYTES);
        return;
    }

    const size_t need = (size_t)VIDEO_FRAME_COUNT * VIDEO_FRAME_BYTES;
    if (part->size < need) {
        ESP_LOGE(TAG, "video: partition %u bytes < needed %u bytes", (unsigned)part->size,
                 (unsigned)need);
        return;
    }

    uint8_t *buf = heap_caps_malloc(VIDEO_FRAME_BYTES, MALLOC_CAP_8BIT);
    if (buf == NULL) {
        ESP_LOGE(TAG, "video: no memory for one frame");
        return;
    }

    ESP_LOGI(TAG, "video start: %d frames, timeline %.1f s @ %d fps", VIDEO_FRAME_COUNT,
             (double)VIDEO_FRAME_COUNT / (double)VIDEO_FPS, VIDEO_FPS);
    int done = 0;
    const int64_t t0 = esp_timer_get_time();

    for (int n = 0; n < VIDEO_FRAME_COUNT; n++) {
        esp_err_t err = esp_partition_read(part, (size_t)n * VIDEO_FRAME_BYTES, buf,
                                           VIDEO_FRAME_BYTES);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "video: read frame %d failed: %s", n, esp_err_to_name(err));
            break;
        }
        epd_draw_bitmap(dev, buf, VIDEO_FRAME_BYTES);
        epd_refresh(dev, EPD_REFRESH_PARTIAL, NULL);
        done++;
        if (done % 500 == 0) {
            ESP_LOGI(TAG, "video frame %d/%d", done, VIDEO_FRAME_COUNT);
        }
    }

    const int64_t dt = esp_timer_get_time() - t0;
    ESP_LOGI(TAG, "video done: %d frames in %lld ms -> %.2f FPS", done,
             (long long)(dt / 1000), (double)done * 1000000.0 / (double)dt);

    /* 收尾：静止后驱动会在转折点自己补一帧 HOLD，循环到确认落定 */
    bool more = false;
    for (int guard = 0; guard < 16; guard++) {
        epd_refresh(dev, EPD_REFRESH_PARTIAL, &more);
        if (!more) {
            break;
        }
    }
    ESP_LOGI(TAG, "video settled, idle=%d", (int)!more);
    heap_caps_free(buf);
}
#endif /* HAVE_VIDEO_DATA */
#endif /* CONFIG_EPAPER_ENABLE_PARTIAL */
