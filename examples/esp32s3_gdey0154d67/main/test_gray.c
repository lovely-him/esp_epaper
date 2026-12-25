/**
 * @file test_gray.c
 * @brief 4 级灰度图片测试：任意图片转换结果展示 + 黑白双向推入对比。
 *
 * 图片格式与 `epd_draw_level_bitmap()` 一致：200x200，2bpp（K/D/L/W）。
 * 使用 tools/img2epd 生成的 `image/gray_image.h`；缺失时告警并跳过测试。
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

#if defined(__has_include)
#  if __has_include("gray_image.h")
#    include "gray_image.h"
#    define HAVE_GRAY_IMAGE 1
#  endif
#endif

static const char *TAG = TEST_TAG;

#define GRAY_HOLD_MS 1500
#define GRAY_MAX_REFRESH 40

static uint8_t s_gray_target[TEST_CANVAS_BYTES];

static inline unsigned gray_get_px(const uint8_t *buf, int w, int x, int y)
{
    const int stride = (w + 3) / 4;
    return (unsigned)((buf[(size_t)y * (size_t)stride + (size_t)(x >> 2)] >>
                       (6 - 2 * (x & 3))) & 3u);
}

static inline void gray_put_px(uint8_t *buf, int w, int x, int y, unsigned level)
{
    const int stride = (w + 3) / 4;
    uint8_t *p = &buf[(size_t)y * (size_t)stride + (size_t)(x >> 2)];
    const unsigned shift = (unsigned)(6 - 2 * (x & 3));
    *p = (uint8_t)((*p & ~(3u << shift)) | ((level & 3u) << shift));
}

static bool load_gray_target(void)
{
#if defined(HAVE_GRAY_IMAGE)
    if (GRAY_IMAGE_WIDTH == TEST_WIDTH && GRAY_IMAGE_HEIGHT == TEST_HEIGHT &&
        GRAY_IMAGE_BYTES == TEST_CANVAS_BYTES) {
        memcpy(s_gray_target, gray_image, TEST_CANVAS_BYTES);
        ESP_LOGI(TAG, "gray image: image/gray_image.h");
        return true;
    }
    ESP_LOGW(TAG, "gray_image.h size mismatch (%dx%d)", GRAY_IMAGE_WIDTH, GRAY_IMAGE_HEIGHT);
#else
    ESP_LOGW(TAG, "gray_image.h missing; run tools/img2epd/img2epd.py");
#endif
    return false;
}

static int gray_drain(epd_device_t *dev, const char *tag, int64_t *elapsed_ms)
{
    int frames = 0;
    bool more = false;
    const int64_t t0 = esp_timer_get_time();

    do {
        esp_err_t err = epd_refresh(dev, EPD_REFRESH_PARTIAL, true, &more);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "%s refresh failed: %s", tag, esp_err_to_name(err));
            return -1;
        }
        frames++;
    } while (more && frames < GRAY_MAX_REFRESH);

    if (more) {
        ESP_LOGW(TAG, "%s refresh guard reached (%d frames)", tag, frames);
    }
    if (elapsed_ms != NULL) {
        *elapsed_ms = (esp_timer_get_time() - t0) / 1000;
    }
    return frames;
}

/** 从单一纯色基线推入完整灰度图 */
static void show_gray_from(epd_device_t *dev, uint8_t baseline, const char *tag)
{
    ESP_LOGI(TAG, "== %s: baseline=%u -> 4-level image", tag, (unsigned)baseline);
    epd_fill_level(dev, baseline);
    if (epd_refresh(dev, EPD_REFRESH_FULL, true, NULL) != ESP_OK) {
        return;
    }
    vTaskDelay(pdMS_TO_TICKS(GRAY_HOLD_MS));

    esp_err_t err = epd_draw_level_bitmap(dev, s_gray_target, TEST_CANVAS_BYTES);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "%s draw failed: %s", tag, esp_err_to_name(err));
        return;
    }
    int64_t ms = 0;
    const int frames = gray_drain(dev, tag, &ms);
    ESP_LOGI(TAG, "%s done: %d frames, %lld ms", tag, frames, (long long)ms);
    vTaskDelay(pdMS_TO_TICKS(GRAY_HOLD_MS));
}

/** 把左半边镜像到右半边，生成左右对称目标，便于对比两个推入方向 */
static void make_split_target(uint8_t *dst, const uint8_t *src)
{
    const int mid = TEST_WIDTH / 2;

    memset(dst, 0, TEST_CANVAS_BYTES);
    for (int y = 0; y < TEST_HEIGHT; y++) {
        for (int x = 0; x < mid; x++) {
            const unsigned level = gray_get_px(src, TEST_WIDTH, x, y);
            gray_put_px(dst, TEST_WIDTH, x, y, level);
            gray_put_px(dst, TEST_WIDTH, TEST_WIDTH - 1 - x, y, level);
        }
    }
}

/** 左右分屏：左半从黑基线推白，右半从白基线推黑 */
static void show_gray_split(epd_device_t *dev)
{
    const int mid = TEST_WIDTH / 2;

    ESP_LOGI(TAG, "== GRAY3 split: left K->gray, right W->gray");

    /* 基线：左半 K，右半 W；FULL 后逐像素状态分别停在 K / W */
    canvas_fill(test_canvas, TEST_WIDTH, TEST_HEIGHT, EPD_LEVEL_K);
    canvas_rect(test_canvas, TEST_WIDTH, mid, 0, TEST_WIDTH - mid, TEST_HEIGHT, EPD_LEVEL_W);
    if (epd_draw_level_bitmap(dev, test_canvas, TEST_CANVAS_BYTES) != ESP_OK ||
        epd_refresh(dev, EPD_REFRESH_FULL, true, NULL) != ESP_OK) {
        return;
    }
    vTaskDelay(pdMS_TO_TICKS(GRAY_HOLD_MS));

    make_split_target(test_canvas, s_gray_target);
    esp_err_t err = epd_draw_level_bitmap(dev, test_canvas, TEST_CANVAS_BYTES);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "GRAY3 draw failed: %s", esp_err_to_name(err));
        return;
    }
    int64_t ms = 0;
    const int frames = gray_drain(dev, "GRAY3", &ms);
    ESP_LOGI(TAG, "GRAY3 done: %d frames, %lld ms", frames, (long long)ms);
    vTaskDelay(pdMS_TO_TICKS(GRAY_HOLD_MS));
}

static void gray_video_run(epd_device_t *dev)
{
#if defined(HAVE_VIDEO_GRAY)
    ESP_LOGI(TAG, "== GRAY_VIDEO: Railgun 4-level canvas");
    epd_fill_level(dev, EPD_LEVEL_W);
    if (epd_refresh(dev, EPD_REFRESH_FULL, true, NULL) != ESP_OK) {
        return;
    }
    test_video_play(dev, "gray_video", "video_gray", VIDEO_GRAY_FPS, VIDEO_GRAY_FRAME_COUNT);
#else
    (void)dev;
    ESP_LOGW(TAG, "gray_video skipped: video_gray_info.h missing");
#endif
}

void test_gray_run(epd_device_t *dev)
{
    if (load_gray_target()) {
        show_gray_from(dev, EPD_LEVEL_K, "GRAY1");
        show_gray_from(dev, EPD_LEVEL_W, "GRAY2");
        show_gray_split(dev);
    }
    gray_video_run(dev);
    epd_probe_dump();
}
