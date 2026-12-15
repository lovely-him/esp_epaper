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

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "epaper.h"
#include "epaper_probe.h"

/* 帧参数由 tools/video2epd 生成；缺失时跳过视频段，其余示例照常编译 */
#if defined(__has_include)
#  if __has_include("video_info.h")
#    include "video_info.h"
#    define HAVE_VIDEO_DATA 1
#  endif
#endif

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

#if defined(HAVE_VIDEO_DATA)
/**
 * 连续无延时局刷：网格用于观察长时间快刷是否漂移，方块提供局部变化。
 * 停止的是“刷”而不是“画”，所以每帧都走完整的 refresh 流程。
 */
static void run_bench(epd_device_t *dev, int frames)
{
    const int w = 200;
    const int h = 200;
    const int side = 16;

    memset(s_bitmap, 0xFF, sizeof(s_bitmap));
    for (int x = 0; x < w; x += 20) {
        fill_rect(s_bitmap, w, x, 0, 1, h, false);
    }
    for (int y = 0; y < h; y += 20) {
        fill_rect(s_bitmap, w, 0, y, w, 1, false);
    }
    epd_draw_bitmap(dev, s_bitmap, sizeof(s_bitmap));
    epd_refresh(dev, EPD_REFRESH_PARTIAL, NULL);
    vTaskDelay(pdMS_TO_TICKS(1000));

    int x = 20, y = 20, dx = 4, dy = 3;
    int64_t t_draw = 0;
    int64_t t_refresh = 0;
    ESP_LOGI(TAG, "bench start: %d frames", frames);
    const int64_t t0 = esp_timer_get_time();

    for (int n = 0; n < frames; n++) {
        fill_rect(s_bitmap, w, x, y, side, side, true);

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
        fill_rect(s_bitmap, w, x, y, side, side, false);

        const int64_t a = esp_timer_get_time();
        epd_draw_bitmap(dev, s_bitmap, sizeof(s_bitmap));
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

/** 以屏幕能达到的最快速度播放，不按视频时间轴限速 */
static void run_video(epd_device_t *dev)
{
    const esp_partition_t *part = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, "video");
    if (part == NULL) {
        ESP_LOGE(TAG, "video: partition not found (label=video)");
        return;
    }
    if (VIDEO_FRAME_BYTES != FB_BYTES) {
        ESP_LOGE(TAG, "video: frame %d bytes != panel %d bytes", VIDEO_FRAME_BYTES, FB_BYTES);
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
     * 全刷由应用层显式编排：画图 → 刷新（在 refresh 内部 重放初始化 和 装载波形）。
     */
    ESP_LOGI(TAG, "== F1 full white");
    epd_fill(dev, 1);
    epd_refresh(dev, EPD_REFRESH_FULL, NULL);
    vTaskDelay(pdMS_TO_TICKS(1500));

    ESP_LOGI(TAG, "== F2 full black");
    epd_fill(dev, 0);
    epd_refresh(dev, EPD_REFRESH_FULL, NULL);
    vTaskDelay(pdMS_TO_TICKS(1500));

    ESP_LOGI(TAG, "== F3 full orient");
    make_orient(s_bitmap, panel->width, panel->height);
    epd_draw_bitmap(dev, s_bitmap, sizeof(s_bitmap));
    epd_refresh(dev, EPD_REFRESH_FULL, NULL);
    vTaskDelay(pdMS_TO_TICKS(1500));

    ESP_LOGI(TAG, "== F4 full orient");
    make_orient(s_bitmap, panel->width, panel->height);
    epd_draw_bitmap(dev, s_bitmap, sizeof(s_bitmap));
    epd_refresh(dev, EPD_REFRESH_FULL, NULL);
    vTaskDelay(pdMS_TO_TICKS(1500));
    epd_probe_dump();

    for (int i = 0; i < 4; i++) {
        ESP_LOGI(TAG, "== P%d partial add", 2 * i + 1);
        fill_rect(s_bitmap, panel->width, 160, 160, 30, 30, false);
        epd_draw_bitmap(dev, s_bitmap, sizeof(s_bitmap));
        epd_refresh(dev, EPD_REFRESH_PARTIAL, NULL);
        vTaskDelay(pdMS_TO_TICKS(1500));

        ESP_LOGI(TAG, "== P%d partial remove", 2 * i + 2);
        fill_rect(s_bitmap, panel->width, 160, 160, 30, 30, true);
        epd_draw_bitmap(dev, s_bitmap, sizeof(s_bitmap));
        epd_refresh(dev, EPD_REFRESH_PARTIAL, NULL);
        vTaskDelay(pdMS_TO_TICKS(1500));
    }
    epd_probe_dump();

    /*
     * 测试全刷黑屏后局刷白屏
     */
    ESP_LOGI(TAG, "== FP1 full black");
    epd_fill(dev, 0);
    epd_refresh(dev, EPD_REFRESH_FULL, NULL);
    vTaskDelay(pdMS_TO_TICKS(1500));
    ESP_LOGI(TAG, "== FP2 full white");
    epd_fill(dev, 1);
    epd_refresh(dev, EPD_REFRESH_PARTIAL, NULL);
    vTaskDelay(pdMS_TO_TICKS(1500));

    /*
     * 连续局刷前先全刷白屏
     */
    ESP_LOGI(TAG, "== VIDEO full white");
    epd_fill(dev, 1);
    epd_refresh(dev, EPD_REFRESH_FULL, NULL);
    vTaskDelay(pdMS_TO_TICKS(1500));

#if defined(HAVE_VIDEO_DATA)
    run_bench(dev, 200);

    run_video(dev);
#endif

    epd_probe_dump();

    ESP_LOGI(TAG, "== CAPTURE DONE ==");
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(10000));
    }
}
