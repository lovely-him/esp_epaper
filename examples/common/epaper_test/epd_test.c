/**
 * @file epd_test.c
 * @brief 共用测试套件：FULL / PARTIAL / GRAY / CALIB / BENCH / VIDEO。
 */
#include "epd_test.h"
#include <stdlib.h>
#include <string.h>
#include "esp_log.h"
#include "esp_partition.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "epaper_probe.h"
static const char *TAG = "test";
#define HOLD_MS     1200
#define DRAIN_MAX   40
#define GRID_COLS   4
#define GRID_ROWS   8
#define WHITE_STEPS 16
#define BLACK_STEPS 16
#define MIX_FRAMES  40
#define SWEEP_STEPS 12
#define STEP_DELAY  80
static void wait_ms(int ms)
{
    if (ms > 0) vTaskDelay(pdMS_TO_TICKS(ms));
}
static inline void put_px(uint8_t *row, int x, uint8_t level)
{
    const unsigned sh = 6u - 2u * (unsigned)(x & 3);
    row[x >> 2] = (uint8_t)((row[x >> 2] & ~(3u << sh)) | ((level & 3u) << sh));
}
static inline unsigned get_px(const uint8_t *row, int x)
{
    return (unsigned)((row[x >> 2] >> (6u - 2u * (unsigned)(x & 3))) & 3u);
}
static void fill(epd_test_t *t, uint8_t level)
{
    memset(t->canvas, (uint8_t)((level & 3u) * 0x55u), t->canvas_bytes);
}
static void rect(epd_test_t *t, int x, int y, int rw, int rh, uint8_t level)
{
    if (x < 0) { rw += x; x = 0; }
    if (y < 0) { rh += y; y = 0; }
    if (x + rw > t->width) rw = t->width - x;
    if (y + rh > t->height) rh = t->height - y;
    if (rw <= 0 || rh <= 0) return;
    const uint8_t v = (uint8_t)((level & 3u) * 0x55u);
    const int x1 = x + rw;
    for (int yy = y; yy < y + rh; yy++) {
        uint8_t *row = t->canvas + (size_t)yy * t->stride_level;
        int xx = x;
        while (xx < x1 && (xx & 3)) put_px(row, xx++, level);
        for (; xx + 4 <= x1; xx += 4) row[xx >> 2] = v;
        while (xx < x1) put_px(row, xx++, level);
    }
}
#if CONFIG_EXAMPLE_TEST_FULL || CONFIG_EXAMPLE_TEST_OTP || CONFIG_EXAMPLE_TEST_PARTIAL || CONFIG_EXAMPLE_TEST_BENCH
static void orient(epd_test_t *t, uint8_t bg, uint8_t fg)
{
    fill(t, bg);
    const int a = t->width / 8 > 8 ? t->width / 8 : 8;
    const int b = t->height / 20 > 6 ? t->height / 20 : 6;
    rect(t, 0, 0, a, a, fg);
    rect(t, 0, t->height - b, a * 2, b, fg);
}
#endif
static esp_err_t draw(epd_test_t *t)
{
    return epd_draw_level_bitmap(t->dev, t->canvas, t->canvas_bytes);
}
static bool full(epd_test_t *t, epd_refresh_mode_t mode)
{
    return epd_refresh(t->dev, mode, true, NULL) == ESP_OK;
}
static int drain(epd_test_t *t, epd_refresh_mode_t mode)
{
    int n = 0;
    bool more = false;
    do {
        if (epd_refresh(t->dev, mode, true, &more) != ESP_OK) return -1;
        n++;
    } while (more && n < DRAIN_MAX);
    return n;
}
#if CONFIG_EXAMPLE_TEST_GRAY
static void drain_log(epd_test_t *t, epd_refresh_mode_t mode, const char *name)
{
    const int64_t t0 = esp_timer_get_time();
    const int n = drain(t, mode);
    ESP_LOGI(TAG, "%s: %d frames, %lld ms", name, n,
             (long long)((esp_timer_get_time() - t0) / 1000));
}
#endif
#if CONFIG_EXAMPLE_TEST_FULL || CONFIG_EXAMPLE_TEST_OTP
static void full_phase(epd_test_t *t, epd_refresh_mode_t mode)
{
    ESP_LOGI(TAG, "== FULL %s", epd_refresh_is_otp(mode) ? "OTP" : "custom");
    fill(t, EPD_LEVEL_W);
    if (draw(t) != ESP_OK || !full(t, mode)) return;
    wait_ms(HOLD_MS);
    fill(t, EPD_LEVEL_K);
    if (draw(t) != ESP_OK || !full(t, mode)) return;
    wait_ms(HOLD_MS);
    orient(t, EPD_LEVEL_W, EPD_LEVEL_K);
    if (draw(t) != ESP_OK || !full(t, mode)) return;
    wait_ms(HOLD_MS);
}
#endif
#if CONFIG_EXAMPLE_TEST_PARTIAL || CONFIG_EXAMPLE_TEST_OTP || CONFIG_EXAMPLE_TEST_BENCH
typedef struct { int x, y, dx, dy, side; } mover_t;
static void mover_init(const epd_test_t *t, mover_t *m, int side)
{
    m->side = side;
    m->x = t->width / 8 + side;
    m->y = t->height / 8 + side;
    m->dx = side / 4 ? side / 4 : 1;
    m->dy = side / 5 ? side / 5 : 1;
}
static void mover_step(epd_test_t *t, mover_t *m)
{
    const int mx = t->width / 8, my = t->height / 8;
    rect(t, m->x, m->y, m->side, m->side, EPD_LEVEL_W);
    m->x += m->dx;
    m->y += m->dy;
    if (m->x < mx || m->x > t->width - mx - m->side) { m->dx = -m->dx; m->x += 2 * m->dx; }
    if (m->y < my || m->y > t->height - my - m->side) { m->dy = -m->dy; m->y += 2 * m->dy; }
    rect(t, m->x, m->y, m->side, m->side, EPD_LEVEL_K);
}
#endif
#if CONFIG_EXAMPLE_TEST_PARTIAL || CONFIG_EXAMPLE_TEST_OTP
static void grid_cell(const epd_test_t *t, int i, int *x, int *y, int *cw, int *ch)
{
    const int gap = t->width / 50 > 2 ? t->width / 50 : 2;
    const int gx = t->width / 14;
    int gy = t->height / 10;
    const int top = t->width / 8 + gap, bottom = t->height / 20 + gap;
    if (gy < top) gy = top;
    *cw = (t->width - 2 * gx - (GRID_COLS - 1) * gap) / GRID_COLS;
    *ch = (t->height - gy - bottom - (GRID_ROWS - 1) * gap) / GRID_ROWS;
    *x = gx + (i % GRID_COLS) * (*cw + gap);
    *y = gy + (i / GRID_COLS) * (*ch + gap);
}
static void write_phase(epd_test_t *t, epd_refresh_mode_t mode, bool white)
{
    const epd_refresh_mode_t fm = epd_refresh_is_otp(mode) ? EPD_REFRESH_FULL_OTP : EPD_REFRESH_FULL;
    const int steps = white ? WHITE_STEPS : BLACK_STEPS;
    const uint8_t bg = white ? EPD_LEVEL_K : EPD_LEVEL_W;
    const uint8_t fg = white ? EPD_LEVEL_W : EPD_LEVEL_K;
    ESP_LOGI(TAG, "== %s write %d cells", white ? "WHITE" : "BLACK", steps);
    orient(t, bg, fg);
    if (draw(t) != ESP_OK || !full(t, fm)) return;
    wait_ms(500);
    uint32_t last = epd_partial_changes(t->dev);
    for (int i = 0; i < steps && i < GRID_COLS * GRID_ROWS; i++) {
        int x, y, cw, ch;
        grid_cell(t, i, &x, &y, &cw, &ch);
        rect(t, x, y, cw, ch, fg);
        if (draw(t) != ESP_OK) return;
        const int n = drain(t, mode);
        const uint32_t now = epd_partial_changes(t->dev);
        ESP_LOGI(TAG, "  %d/%d changed=%u/%d f=%d", i + 1, steps, (unsigned)(now - last),
                 cw * ch, n);
        last = now;
        wait_ms(STEP_DELAY);
    }
}
#endif
#if CONFIG_EXAMPLE_TEST_PARTIAL || CONFIG_EXAMPLE_TEST_OTP
static void sweep_phase(epd_test_t *t, epd_refresh_mode_t mode)
{
    const epd_refresh_mode_t fm = epd_refresh_is_otp(mode) ? EPD_REFRESH_FULL_OTP : EPD_REFRESH_FULL;
    const int x0 = t->width / 16, x1 = t->width - t->width / 16;
    const int y0 = t->height / 6, y1 = t->height - t->height / 6;
    ESP_LOGI(TAG, "== SWEEP %d strips", SWEEP_STEPS);
    orient(t, EPD_LEVEL_K, EPD_LEVEL_W);
    if (draw(t) != ESP_OK || !full(t, fm)) return;
    wait_ms(500);
    for (int dir = 0; dir < 2; dir++) {
        const uint8_t level = dir ? EPD_LEVEL_K : EPD_LEVEL_W;
        for (int i = 0; i < SWEEP_STEPS; i++) {
            const int ya = y0 + (y1 - y0) * i / SWEEP_STEPS;
            const int yb = y0 + (y1 - y0) * (i + 1) / SWEEP_STEPS;
            rect(t, x0, ya, x1 - x0, yb - ya, level);
            if (draw(t) != ESP_OK || drain(t, mode) < 0) return;
            wait_ms(STEP_DELAY);
        }
    }
}
#endif
#if CONFIG_EXAMPLE_TEST_PARTIAL || CONFIG_EXAMPLE_TEST_OTP || CONFIG_EXAMPLE_TEST_BENCH
static void run_motion(epd_test_t *t, epd_refresh_mode_t mode, int frames, bool bench)
{
    if (frames <= 0) return;
    const char *tag = bench ? "BENCH" : "MIX";
    const epd_refresh_mode_t fm = epd_refresh_is_otp(mode) ? EPD_REFRESH_FULL_OTP : EPD_REFRESH_FULL;
    ESP_LOGI(TAG, "== %s %d frames", tag, frames);
    if (bench) {
        fill(t, EPD_LEVEL_W);
        const int step = t->width / 10 > 16 ? t->width / 10 : 16;
        for (int x = 0; x < t->width; x += step) rect(t, x, 0, 1, t->height, EPD_LEVEL_K);
        for (int y = 0; y < t->height; y += step) rect(t, 0, y, t->width, 1, EPD_LEVEL_K);
    } else {
        orient(t, EPD_LEVEL_W, EPD_LEVEL_K);
    }
    if (draw(t) != ESP_OK || !full(t, fm)) return;
    wait_ms(500);
    mover_t m;
    const int side = t->width / 12 > 8 ? t->width / 12 : 8;
    mover_init(t, &m, side);
    rect(t, m.x, m.y, side, side, EPD_LEVEL_K);
    if (draw(t) != ESP_OK || drain(t, mode) < 0) return;
    if (!bench) wait_ms(STEP_DELAY);
    int done = 0;
    int64_t draw_us = 0, refresh_us = 0;
    const int64_t t0 = esp_timer_get_time();
    for (int n = 0; n < frames; n++) {
        mover_step(t, &m);
        const int64_t a = esp_timer_get_time();
        esp_err_t err = draw(t);
        const int64_t b = esp_timer_get_time();
        if (err == ESP_OK) err = epd_refresh(t->dev, mode, false, NULL);
        const int64_t c = esp_timer_get_time();
        if (err != ESP_OK) { ESP_LOGE(TAG, "%s %d: %s", tag, n, esp_err_to_name(err)); break; }
        draw_us += b - a;
        refresh_us += c - b;
        done++;
        if (!bench) wait_ms(STEP_DELAY);
    }
    const int64_t dt = esp_timer_get_time() - t0;
    ESP_LOGI(TAG, "%s %d/%d: %lld ms, %.2f FPS, draw=%lld us, refresh=%lld us", tag, done,
             frames, (long long)(dt / 1000), dt > 0 ? (double)done * 1e6 / (double)dt : 0.0,
             done > 0 ? (long long)(draw_us / done) : 0LL,
             done > 0 ? (long long)(refresh_us / done) : 0LL);
    if (bench) epd_probe_dump();
    drain(t, mode);
}
#endif
#if CONFIG_EXAMPLE_TEST_PARTIAL || CONFIG_EXAMPLE_TEST_OTP
static void static_partial(epd_test_t *t, epd_refresh_mode_t mode)
{
    ESP_LOGI(TAG, "== PARTIAL %s static", epd_refresh_is_otp(mode) ? "OTP" : "custom");
    write_phase(t, mode, true);
    wait_ms(1000);
    write_phase(t, mode, false);
}
#endif
#if CONFIG_EXAMPLE_TEST_BENCH
static void dynamic_phase(epd_test_t *t)
{
    ESP_LOGI(TAG, "== DYNAMIC");
    run_motion(t, EPD_REFRESH_PARTIAL, MIX_FRAMES, false);
    wait_ms(1000);
    run_motion(t, EPD_REFRESH_PARTIAL, 200, true);
}
#endif
#if CONFIG_EXAMPLE_TEST_VIDEO
static void video_phase(epd_test_t *t, const epd_test_video_t *v)
{
    if (v == NULL || v->partition == NULL || v->frames == 0) return;
    const char *name = v->name ? v->name : v->partition;
    const esp_partition_t *part = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, v->partition);
    if (part == NULL || part->size < (size_t)v->frames * t->canvas_bytes) {
        ESP_LOGW(TAG, "%s skipped: %s", name, v->partition);
        return;
    }
    ESP_LOGI(TAG, "== %s (%u levels): %u frames @ %u fps", name, v->levels, v->frames, v->fps);
    const int64_t t0 = esp_timer_get_time();
    unsigned done = 0;
    for (; done < v->frames; done++) {
        esp_err_t err = esp_partition_read(part, (size_t)done * t->canvas_bytes, t->canvas,
                                           t->canvas_bytes);
        if (err == ESP_OK) err = draw(t);
        if (err == ESP_OK) err = epd_refresh(t->dev, EPD_REFRESH_PARTIAL, false, NULL);
        if (err != ESP_OK) { ESP_LOGE(TAG, "%s %u: %s", name, done, esp_err_to_name(err)); break; }
        if ((done + 1u) % 200u == 0u) ESP_LOGI(TAG, "%s %u/%u", name, done + 1u, v->frames);
    }
    const int64_t dt = esp_timer_get_time() - t0;
    ESP_LOGI(TAG, "%s %u/%u: %lld ms, %.2f FPS", name, done, v->frames, (long long)(dt / 1000),
             dt > 0 ? (double)done * 1e6 / (double)dt : 0.0);
    drain(t, EPD_REFRESH_PARTIAL);
}
#endif

#if CONFIG_EXAMPLE_TEST_GRAY
static void draw_bars(epd_test_t *t, bool horizontal)
{
    fill(t, EPD_LEVEL_K);
    for (int i = 1; i < EPD_LEVEL_COUNT; i++) {
        if (horizontal) {
            const int a = i * t->height / EPD_LEVEL_COUNT, b = (i + 1) * t->height / EPD_LEVEL_COUNT;
            rect(t, 0, a, t->width, b - a, (uint8_t)i);
        } else {
            const int a = i * t->width / EPD_LEVEL_COUNT, b = (i + 1) * t->width / EPD_LEVEL_COUNT;
            rect(t, a, 0, b - a, t->height, (uint8_t)i);
        }
    }
}

static void mirror(epd_test_t *t, const uint8_t *src)
{
    memset(t->canvas, 0, t->canvas_bytes);
    for (int y = 0; y < t->height; y++) {
        const uint8_t *s = src + (size_t)y * t->stride_level;
        uint8_t *d = t->canvas + (size_t)y * t->stride_level;
        for (int x = 0; x < t->width / 2; x++) {
            const unsigned lv = get_px(s, x);
            put_px(d, x, (uint8_t)lv);
            put_px(d, t->width - 1 - x, (uint8_t)lv);
        }
    }
}

static void gray_show(epd_test_t *t, uint8_t base, bool split, bool horizontal, bool image,
                      const uint8_t *img, const char *name)
{
    ESP_LOGI(TAG, "== %s", name);
    if (split) {
        fill(t, EPD_LEVEL_K);
        rect(t, t->width / 2, 0, t->width - t->width / 2, t->height, EPD_LEVEL_W);
    } else {
        fill(t, base);
    }
    if (draw(t) != ESP_OK || !full(t, EPD_REFRESH_FULL)) return;
    wait_ms(HOLD_MS);
    if (image) {
        if (split) mirror(t, img);
        else memcpy(t->canvas, img, t->canvas_bytes);
    } else {
        draw_bars(t, horizontal);
    }
    if (draw(t) != ESP_OK) return;
    drain_log(t, EPD_REFRESH_PARTIAL, name);
    wait_ms(HOLD_MS);
}

static void gray_phase(epd_test_t *t, const epd_test_assets_t *a)
{
    gray_show(t, EPD_LEVEL_W, false, false, false, NULL, "GRAY W->levels");
    gray_show(t, EPD_LEVEL_K, false, false, false, NULL, "GRAY K->levels");
    gray_show(t, 0, true, true, false, NULL, "GRAY split bars");
    if (a != NULL && a->gray_image != NULL) {
        if (a->gray_w == t->width && a->gray_h == t->height && a->gray_bytes == t->canvas_bytes) {
            gray_show(t, EPD_LEVEL_K, false, false, true, a->gray_image, "GRAY K->image");
            gray_show(t, EPD_LEVEL_W, false, false, true, a->gray_image, "GRAY W->image");
            gray_show(t, 0, true, true, true, a->gray_image, "GRAY split image");
        } else {
            ESP_LOGW(TAG, "gray image size mismatch");
        }
    }
}
#endif

#if CONFIG_EXAMPLE_TEST_CALIB
static void mask_rect(uint8_t *mask, int stride, int x0, int x1, int y0, int y1)
{
    for (int y = y0; y < y1; y++) {
        uint8_t *row = mask + (size_t)y * stride;
        for (int x = x0; x < x1; x++) row[x >> 3] |= (uint8_t)(0x80u >> (x & 7u));
    }
}

static void calib_phase(epd_test_t *t)
{
    const int stride = t->stride;
    const size_t bytes = (size_t)stride * t->height;
    uint8_t *black = malloc(bytes), *white = malloc(bytes);
    if (black == NULL || white == NULL) goto out;
    ESP_LOGI(TAG, "== CAL1");
    fill(t, EPD_LEVEL_W);
    if (draw(t) != ESP_OK || !full(t, EPD_REFRESH_FULL)) goto out;
    wait_ms(HOLD_MS);
    const int aw = t->width / 2, ah = t->height / 2;
    const int ax = (t->width - aw) / 2, ay = (t->height - ah) / 2;
    for (int pass = 1; pass <= 4; pass++) {
        const bool push_black = (pass == 1 || pass == 3);
        for (int j = 1; j <= 4; j++) {
            memset(black, 0, bytes);
            memset(white, 0, bytes);
            uint8_t *mask = push_black ? black : white;
            for (int k = j; k <= 4; k++)
                mask_rect(mask, stride, ax + (k - 1) * aw / 4, ax + k * aw / 4, ay, ay + ah);
            ESP_LOGI(TAG, "CAL1 p%d %s %d", pass, push_black ? "B" : "W", j);
            if (epd_calib_push(t->dev, black, white) != ESP_OK) goto out;
            wait_ms(HOLD_MS);
        }
    }
    memset(black, 0, bytes);
    memset(white, 0, bytes);
    mask_rect(white, stride, 0, t->width, 0, ay);
    mask_rect(white, stride, 0, t->width, ay + ah, t->height);
    mask_rect(white, stride, 0, ax, ay, ay + ah);
    mask_rect(white, stride, ax + aw, t->width, ay, ay + ah);
    ESP_LOGI(TAG, "CAL1b outside W");
    if (epd_calib_push(t->dev, black, white) == ESP_OK) wait_ms(HOLD_MS);
out:
    free(black);
    free(white);
}
#endif

esp_err_t epd_test_init(epd_test_t *t, epd_device_t *dev, const epd_panel_desc_t *panel)
{
    if (t == NULL || dev == NULL || panel == NULL) return ESP_ERR_INVALID_ARG;
    memset(t, 0, sizeof(*t));
    t->dev = dev;
    t->panel = panel;
    t->width = panel->width;
    t->height = panel->height;
    t->stride = (panel->width + 7u) / 8u;
    t->stride_level = (panel->width + 3u) / 4u;
    t->canvas_bytes = (size_t)t->stride_level * (size_t)t->height;
    t->canvas = malloc(t->canvas_bytes);
    return t->canvas != NULL ? ESP_OK : ESP_ERR_NO_MEM;
}

void epd_test_free(epd_test_t *t)
{
    if (t == NULL) return;
    free(t->canvas);
    memset(t, 0, sizeof(*t));
}

void epd_test_run_all(epd_test_t *t, const epd_test_assets_t *assets)
{
    if (t == NULL || t->dev == NULL || t->canvas == NULL) return;
    (void)assets;
#if CONFIG_EXAMPLE_TEST_OTP
   full_phase(t, EPD_REFRESH_FULL_OTP);
   static_partial(t, EPD_REFRESH_PARTIAL_OTP);
   sweep_phase(t, EPD_REFRESH_PARTIAL_OTP);
   ESP_LOGI(TAG, "== partial_changes : %u ==", (unsigned)epd_partial_changes(t->dev));
#endif
#if CONFIG_EXAMPLE_TEST_FULL
   full_phase(t, EPD_REFRESH_FULL);
#endif
#if CONFIG_EXAMPLE_TEST_PARTIAL
   static_partial(t, EPD_REFRESH_PARTIAL);
   sweep_phase(t, EPD_REFRESH_PARTIAL);
#endif
#if CONFIG_EXAMPLE_TEST_BENCH
   dynamic_phase(t);
#endif
#if CONFIG_EXAMPLE_TEST_GRAY
   gray_phase(t, assets);
#endif
#if CONFIG_EXAMPLE_TEST_VIDEO
    if (assets != NULL && assets->video_count > 0) {
        for (int i = 0; i < assets->video_count; i++) {
            fill(t, EPD_LEVEL_W);
            if (draw(t) == ESP_OK && full(t, EPD_REFRESH_FULL)) {
                wait_ms(HOLD_MS);
                video_phase(t, &assets->videos[i]);
            }
        }
    } else {
        ESP_LOGW(TAG, "VIDEO skipped: no asset");
    }
#endif
#if CONFIG_EXAMPLE_TEST_CALIB
    calib_phase(t);
#endif
    epd_probe_dump();
}
