/**
 * @file test_common.c
 * @brief 示例测试公共件：2bpp 4 级画布、方向标、矩形填充、统一画布视频播放。
 */

#include "test_common.h"

#include <string.h>

#include "esp_log.h"
#include "esp_partition.h"
#include "esp_timer.h"

static const char *TAG = TEST_TAG;

uint8_t test_canvas[TEST_CANVAS_BYTES];

void canvas_fill(uint8_t *buf, int w, int h, uint8_t level)
{
    const int stride = (w + 3) / 4;
    memset(buf, (uint8_t)((level & 3u) * 0x55u), (size_t)stride * (size_t)h);
}

void canvas_rect(uint8_t *buf, int w, int x0, int y0, int rw, int rh, uint8_t level)
{
    const int stride = (w + 3) / 4;
    const uint8_t value = (uint8_t)(level & 3u);

    for (int y = y0; y < y0 + rh; y++) {
        uint8_t *row = buf + (size_t)y * (size_t)stride;
        for (int x = x0; x < x0 + rw; x++) {
            const unsigned shift = 6u - 2u * (unsigned)(x & 3);
            uint8_t *p = &row[x >> 2];
            *p = (uint8_t)((*p & ~(3u << shift)) | (value << shift));
        }
    }
}

/**
 * 方向标：左上 40x40 色块 + 底部靠左 40x10 色条。上下、左右都不对称，
 * 所以四个方向在屏幕上互不相同，一眼可判。
 */
void make_orient(uint8_t *buf, int w, int h, uint8_t background, uint8_t foreground)
{
    canvas_fill(buf, w, h, background);
    canvas_rect(buf, w, 0, 0, 40, 40, foreground);
    canvas_rect(buf, w, 40, h - 10, 40, 10, foreground);
}

bool test_video_play(epd_device_t *dev, const char *name, const char *partition,
                     unsigned fps, unsigned frames)
{
    const esp_partition_t *part = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, partition);
    if (part == NULL) {
        ESP_LOGE(TAG, "%s: partition %s not found", name, partition);
        return false;
    }
    if (part->size < (size_t)frames * TEST_CANVAS_BYTES) {
        ESP_LOGE(TAG, "%s: partition too small for %u frames", name, frames);
        return false;
    }

    ESP_LOGI(TAG, "%s start: %u frames, %.1f s @ %u fps", name, frames,
             fps ? (double)frames / (double)fps : 0.0, fps);
    unsigned done = 0;
    const int64_t t0 = esp_timer_get_time();
    for (; done < frames; done++) {
        esp_err_t err = esp_partition_read(part, (size_t)done * TEST_CANVAS_BYTES,
                                           test_canvas, TEST_CANVAS_BYTES);
        if (err != ESP_OK ||
            epd_draw_level_bitmap(dev, test_canvas, TEST_CANVAS_BYTES) != ESP_OK ||
            epd_refresh(dev, EPD_REFRESH_PARTIAL, false, NULL) != ESP_OK) {
            ESP_LOGE(TAG, "%s: frame %u failed", name, done);
            break;
        }
        if ((done + 1u) % 200u == 0u) {
            ESP_LOGI(TAG, "%s frame %u/%u", name, done + 1u, frames);
        }
    }

    const int64_t dt = esp_timer_get_time() - t0;
    ESP_LOGI(TAG, "%s done: %u/%u frames in %lld ms -> %.2f FPS", name, done, frames,
             (long long)(dt / 1000), dt > 0 ? (double)done * 1000000.0 / (double)dt : 0.0);

    bool more = false;
    for (int guard = 0; guard < 16; guard++) {
        if (epd_refresh(dev, EPD_REFRESH_PARTIAL, true, &more) != ESP_OK || !more) {
            break;
        }
    }
    ESP_LOGI(TAG, "%s settled, idle=%d", name, (int)!more);
    return done == frames;
}
