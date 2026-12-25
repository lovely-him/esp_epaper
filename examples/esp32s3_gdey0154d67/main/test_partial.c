/**
 * @file test_partial.c
 * @brief PARTIAL 测试：自定义连续快刷演示、200 帧 bench、二值画布视频播放。
 */

#include "test_partial.h"

#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "epaper.h"
#include "epaper_probe.h"

#include "test_common.h"

static const char *TAG = TEST_TAG;

/* 动态格区域：4×8 网格，最多 32 个格；静态方向标和边带不参与变化 */
#define FAST_GRID_COLS 4
#define FAST_GRID_ROWS 8
#define FAST_MAX_CELLS (FAST_GRID_COLS * FAST_GRID_ROWS)
#define FAST_CELL_W    38
#define FAST_CELL_H    14
#define FAST_CELL_GAP_X 4
#define FAST_CELL_GAP_Y 3
#define FAST_GRID_X    14
#define FAST_GRID_Y    34
#define FAST_MAX_REFRESH 64

#ifndef CONFIG_EXAMPLE_FAST_WHITE_STEPS
#define CONFIG_EXAMPLE_FAST_WHITE_STEPS 16
#endif
#ifndef CONFIG_EXAMPLE_FAST_BLACK_STEPS
#define CONFIG_EXAMPLE_FAST_BLACK_STEPS 16
#endif
#ifndef CONFIG_EXAMPLE_FAST_MIX_FRAMES
#define CONFIG_EXAMPLE_FAST_MIX_FRAMES 40
#endif
#ifndef CONFIG_EXAMPLE_FAST_SWEEP_STEPS
#define CONFIG_EXAMPLE_FAST_SWEEP_STEPS 12
#endif
#ifndef CONFIG_EXAMPLE_FAST_STEP_DELAY_MS
#define CONFIG_EXAMPLE_FAST_STEP_DELAY_MS 80
#endif

/** 局刷前的自包含清场：按传入模式做 FULL 白屏 */
static void clean_white(epd_device_t *dev, const char *name, epd_refresh_mode_t full_mode)
{
    ESP_LOGI(TAG, "== %s full white", name);
    epd_fill_level(dev, EPD_LEVEL_W);
    epd_refresh(dev, full_mode, true, NULL);
}

static void wait_ms(int ms)
{
    if (ms > 0) {
        vTaskDelay(pdMS_TO_TICKS(ms));
    }
}

static void draw_static_markers(uint8_t *buf, uint8_t level)
{
    /* 四周边框 + 非对称方向标（静态区域，快刷过程中不变） */
    canvas_rect(buf, TEST_WIDTH, 0, 0, TEST_WIDTH, 2, level);
    canvas_rect(buf, TEST_WIDTH, 0, TEST_HEIGHT - 2, TEST_WIDTH, 2, level);
    canvas_rect(buf, TEST_WIDTH, 0, 0, 2, TEST_HEIGHT, level);
    canvas_rect(buf, TEST_WIDTH, TEST_WIDTH - 2, 0, 2, TEST_HEIGHT, level);
    canvas_rect(buf, TEST_WIDTH, 8, 8, 26, 16, level);
    canvas_rect(buf, TEST_WIDTH, TEST_WIDTH - 34, 8, 20, 8, level);
    canvas_rect(buf, TEST_WIDTH, 16, TEST_HEIGHT - 22, 44, 8, level);
}

static void fast_cell_at(int index, int *x, int *y)
{
    *x = FAST_GRID_X + (index % FAST_GRID_COLS) * (FAST_CELL_W + FAST_CELL_GAP_X);
    *y = FAST_GRID_Y + (index / FAST_GRID_COLS) * (FAST_CELL_H + FAST_CELL_GAP_Y);
}

static bool prepare_scene(epd_device_t *dev, epd_refresh_mode_t full_mode,
                          uint8_t background, uint8_t markers)
{
    canvas_fill(test_canvas, TEST_WIDTH, TEST_HEIGHT, background);
    draw_static_markers(test_canvas, markers);

    esp_err_t err = epd_draw_level_bitmap(dev, test_canvas, sizeof(test_canvas));
    if (err == ESP_OK) {
        err = epd_refresh(dev, full_mode, true, NULL);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "scene init failed: %s", esp_err_to_name(err));
        return false;
    }
    return true;
}

/** 一帧帧调用 epd_refresh，直到驱动状态机确认落定 */
static int drain_partial(epd_device_t *dev, epd_refresh_mode_t mode)
{
    int frames = 0;
    bool more = false;

    do {
        esp_err_t err = epd_refresh(dev, mode, true, &more);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "partial refresh failed: %s", esp_err_to_name(err));
            return -1;
        }
        frames++;
    } while (more && frames < FAST_MAX_REFRESH);

    if (more) {
        ESP_LOGW(TAG, "partial refresh guard reached (%d frames)", frames);
    }
    return frames;
}

/**
 * 连续写白/写黑：每个动态格只改一次目标档，其余静态背景、方向标、
 * 已写好的格保持目标不变，用来展示“变的部分 + 不变的部分”。
 */
static bool run_write_phase(epd_device_t *dev, epd_refresh_mode_t mode, bool white, int steps)
{
    const epd_refresh_mode_t full_mode =
        epd_refresh_is_otp(mode) ? EPD_REFRESH_FULL_OTP : EPD_REFRESH_FULL;
    const uint8_t background = white ? EPD_LEVEL_K : EPD_LEVEL_W;
    const uint8_t marker = white ? EPD_LEVEL_W : EPD_LEVEL_K;
    const char *name = white ? "WHITE" : "BLACK";
    const uint32_t expected = (uint32_t)FAST_CELL_W * (uint32_t)FAST_CELL_H;

    if (steps < 1) {
        steps = 1;
    }
    if (steps > FAST_MAX_CELLS) {
        steps = FAST_MAX_CELLS;
    }

    ESP_LOGI(TAG, "== %s run: %d steps (static markers unchanged)", name, steps);
    if (!prepare_scene(dev, full_mode, background, marker)) {
        return false;
    }
    wait_ms(CONFIG_EXAMPLE_FAST_STEP_DELAY_MS > 0 ? 500 : 0);

    uint32_t last_changes = epd_partial_changes(dev);
    for (int i = 0; i < steps; i++) {
        int x, y;
        fast_cell_at(i, &x, &y);
        canvas_rect(test_canvas, TEST_WIDTH, x, y, FAST_CELL_W, FAST_CELL_H, marker);

        const int64_t t0 = esp_timer_get_time();
        esp_err_t err = epd_draw_level_bitmap(dev, test_canvas, sizeof(test_canvas));
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "%s draw failed: %s", name, esp_err_to_name(err));
            return false;
        }
        const int frames = drain_partial(dev, mode);
        if (frames < 0) {
            return false;
        }
        const int64_t dt = esp_timer_get_time() - t0;
        const uint32_t total = epd_partial_changes(dev);
        const uint32_t changed = total - last_changes;
        last_changes = total;

        ESP_LOGI(TAG, "%s %d/%d cell=(%d,%d) changed=%u/%u frames=%d time=%lld ms",
                 name, i + 1, steps, x, y, (unsigned)changed, (unsigned)expected,
                 frames, (long long)(dt / 1000));
        if (changed != expected) {
            ESP_LOGW(TAG, "%s %d changed=%u != expected %u", name, i + 1,
                     (unsigned)changed, (unsigned)expected);
        }
        wait_ms(CONFIG_EXAMPLE_FAST_STEP_DELAY_MS);
    }
    return true;
}

/**
 * 大面积双向擦除动画：中央区域自上而下逐条从 K 刷成 W，再逐条从 W 刷回 K，
 * 边框和方向标保持不动，用来直观展示整片区域的白→黑 / 黑→白快刷。
 */
static void run_sweep_phase(epd_device_t *dev, epd_refresh_mode_t mode, int steps)
{
    const epd_refresh_mode_t full_mode =
        epd_refresh_is_otp(mode) ? EPD_REFRESH_FULL_OTP : EPD_REFRESH_FULL;
    const int x0 = 12;
    const int x1 = TEST_WIDTH - 12;
    const int y0 = 36;
    const int y1 = TEST_HEIGHT - 36;

    if (steps < 1) {
        steps = 1;
    }
    if (steps > 32) {
        steps = 32;
    }

    ESP_LOGI(TAG, "== SWEEP run: %d strips, K->W then W->K (static markers unchanged)",
             steps);
    if (!prepare_scene(dev, full_mode, EPD_LEVEL_K, EPD_LEVEL_W)) {
        return;
    }
    wait_ms(CONFIG_EXAMPLE_FAST_STEP_DELAY_MS > 0 ? 500 : 0);

    for (int dir = 0; dir < 2; dir++) {
        const uint8_t level = (dir == 0) ? EPD_LEVEL_W : EPD_LEVEL_K;
        const char *name = (dir == 0) ? "SWEEP_W" : "SWEEP_K";
        uint32_t last_changes = epd_partial_changes(dev);

        for (int i = 0; i < steps; i++) {
            const int ya = y0 + (y1 - y0) * i / steps;
            const int yb = y0 + (y1 - y0) * (i + 1) / steps;
            const uint32_t expected =
                (uint32_t)(x1 - x0) * (uint32_t)(yb - ya);

            canvas_rect(test_canvas, TEST_WIDTH, x0, ya, x1 - x0, yb - ya, level);
            const int64_t t0 = esp_timer_get_time();
            esp_err_t err = epd_draw_level_bitmap(dev, test_canvas, sizeof(test_canvas));
            if (err != ESP_OK) {
                ESP_LOGE(TAG, "%s draw failed: %s", name, esp_err_to_name(err));
                return;
            }
            const int frames = drain_partial(dev, mode);
            if (frames < 0) {
                return;
            }
            const int64_t dt = esp_timer_get_time() - t0;
            const uint32_t total = epd_partial_changes(dev);
            const uint32_t changed = total - last_changes;
            last_changes = total;

            ESP_LOGI(TAG, "%s %d/%d y=%d..%d changed=%u/%u frames=%d time=%lld ms",
                     name, i + 1, steps, ya, yb, (unsigned)changed, (unsigned)expected,
                     frames, (long long)(dt / 1000));
            if (changed != expected) {
                ESP_LOGW(TAG, "%s %d changed=%u != expected %u", name, i + 1,
                         (unsigned)changed, (unsigned)expected);
            }
            wait_ms(CONFIG_EXAMPLE_FAST_STEP_DELAY_MS);
        }
    }
}

/**
 * 双向实时动画：白底静态黑方向标不变，移动黑块每帧同时把旧位置擦白、
 * 新位置写黑；逐帧只调用一次 PARTIAL，展示快刷的实际刷新节奏。
 */
static void run_mixed_motion(epd_device_t *dev, epd_refresh_mode_t mode, int frames)
{
    const epd_refresh_mode_t full_mode =
        epd_refresh_is_otp(mode) ? EPD_REFRESH_FULL_OTP : EPD_REFRESH_FULL;
    const int side = 18;
    const int xmin = FAST_GRID_X;
    const int xmax = TEST_WIDTH - FAST_GRID_X - side;
    const int ymin = FAST_GRID_Y;
    const int ymax = TEST_HEIGHT - 34 - side;

    if (frames <= 0) {
        return;
    }
    ESP_LOGI(TAG, "== MIX run: %d frames (moving block + static markers)", frames);
    if (!prepare_scene(dev, full_mode, EPD_LEVEL_W, EPD_LEVEL_K)) {
        return;
    }
    wait_ms(CONFIG_EXAMPLE_FAST_STEP_DELAY_MS > 0 ? 500 : 0);

    int x = xmin + 8;
    int y = ymin + 8;
    int dx = 6;
    int dy = 4;
    canvas_rect(test_canvas, TEST_WIDTH, x, y, side, side, EPD_LEVEL_K);
    if (epd_draw_level_bitmap(dev, test_canvas, sizeof(test_canvas)) != ESP_OK ||
        drain_partial(dev, mode) < 0) {
        return;
    }
    wait_ms(CONFIG_EXAMPLE_FAST_STEP_DELAY_MS);

    int done = 0;
    int64_t t_refresh = 0;
    const int64_t t0 = esp_timer_get_time();
    for (int n = 0; n < frames; n++) {
        canvas_rect(test_canvas, TEST_WIDTH, x, y, side, side, EPD_LEVEL_W);
        x += dx;
        y += dy;
        if (x < xmin || x > xmax) {
            dx = -dx;
            x += 2 * dx;
        }
        if (y < ymin || y > ymax) {
            dy = -dy;
            y += 2 * dy;
        }
        canvas_rect(test_canvas, TEST_WIDTH, x, y, side, side, EPD_LEVEL_K);

        esp_err_t err = epd_draw_level_bitmap(dev, test_canvas, sizeof(test_canvas));
        const int64_t b = esp_timer_get_time();
        if (err == ESP_OK) {
            err = epd_refresh(dev, mode, false, NULL);
        }
        const int64_t c = esp_timer_get_time();
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "MIX frame %d failed: %s", n, esp_err_to_name(err));
            break;
        }
        t_refresh += c - b;
        done++;
        wait_ms(CONFIG_EXAMPLE_FAST_STEP_DELAY_MS);
    }

    const int64_t dt = esp_timer_get_time() - t0;
    ESP_LOGI(TAG, "MIX done: %d frames in %lld ms -> %.2f FPS, refresh avg=%.0f us",
             done, (long long)(dt / 1000),
             dt > 0 ? (double)done * 1000000.0 / (double)dt : 0.0,
             done > 0 ? (double)t_refresh / (double)done : 0.0);

    /* 收尾：静止后驱动会在转折点自己补一帧 HOLD，循环到确认落定 */
    bool more = false;
    for (int guard = 0; guard < FAST_MAX_REFRESH; guard++) {
        if (epd_refresh(dev, mode, true, &more) != ESP_OK || !more) {
            break;
        }
    }
}

void test_partial_run(epd_device_t *dev, epd_refresh_mode_t mode)
{
    const int white = CONFIG_EXAMPLE_FAST_WHITE_STEPS;
    const int black = CONFIG_EXAMPLE_FAST_BLACK_STEPS;
    const int mix = CONFIG_EXAMPLE_FAST_MIX_FRAMES;

    ESP_LOGI(TAG, "== custom fast test mode=%s",
             epd_refresh_is_otp(mode) ? "OTP" : "custom");

    if (run_write_phase(dev, mode, true, white)) {
        wait_ms(1000);
        if (run_write_phase(dev, mode, false, black)) {
            wait_ms(1000);
            run_sweep_phase(dev, mode, CONFIG_EXAMPLE_FAST_SWEEP_STEPS);
            wait_ms(1000);
            run_mixed_motion(dev, mode, mix);
        }
    }
    epd_probe_dump();
}

void test_bench_run(epd_device_t *dev, int frames)
{
    const int w = TEST_WIDTH;
    const int h = TEST_HEIGHT;
    const int side = 16;

    clean_white(dev, "bench", EPD_REFRESH_FULL);

    canvas_fill(test_canvas, w, h, EPD_LEVEL_W);
    for (int x = 0; x < w; x += 20) {
        canvas_rect(test_canvas, w, x, 0, 1, h, EPD_LEVEL_K);
    }
    for (int y = 0; y < h; y += 20) {
        canvas_rect(test_canvas, w, 0, y, w, 1, EPD_LEVEL_K);
    }
    epd_draw_level_bitmap(dev, test_canvas, sizeof(test_canvas));
    epd_refresh(dev, EPD_REFRESH_PARTIAL, true, NULL);
    vTaskDelay(pdMS_TO_TICKS(1000));

    int x = 20, y = 20, dx = 4, dy = 3;
    int64_t t_draw = 0;
    int64_t t_refresh = 0;
    ESP_LOGI(TAG, "bench start: %d frames", frames);
    const int64_t t0 = esp_timer_get_time();

    for (int n = 0; n < frames; n++) {
        canvas_rect(test_canvas, w, x, y, side, side, EPD_LEVEL_W);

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
        canvas_rect(test_canvas, w, x, y, side, side, EPD_LEVEL_K);

        const int64_t a = esp_timer_get_time();
        epd_draw_level_bitmap(dev, test_canvas, sizeof(test_canvas));
        const int64_t b = esp_timer_get_time();
        epd_refresh(dev, EPD_REFRESH_PARTIAL, false, NULL);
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
        epd_refresh(dev, EPD_REFRESH_PARTIAL, true, &more);
        if (!more) {
            break;
        }
    }
    ESP_LOGI(TAG, "bench settled, idle=%d", (int)!more);
}

void test_video_run(epd_device_t *dev)
{
#if defined(HAVE_VIDEO_BW)
    ESP_LOGI(TAG, "== VIDEO_BW: Bad Apple 二值画布");
    clean_white(dev, "video_bw", EPD_REFRESH_FULL);
    test_video_play(dev, "video_bw", "video_bw", VIDEO_BW_FPS, VIDEO_BW_FRAME_COUNT);
#else
    (void)dev;
    ESP_LOGW(TAG, "video_bw skipped: video_bw_info.h missing");
#endif
}
