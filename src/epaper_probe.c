/**
 * @file epaper_probe.c
 * @brief 探针实现：只在 `CONFIG_EPAPER_PROBE` 打开时参与编译。
 */

#include "epaper_probe.h"

#if CONFIG_EPAPER_PROBE

#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"

#if CONFIG_EPAPER_PROBE_DUMP
static const char *TAG = "epd_probe";
#endif

epd_probe_stats_t g_epd_probe;

#if CONFIG_EPAPER_PROBE_TIMING
static int64_t s_t0;
static int64_t s_lap;
#endif /* CONFIG_EPAPER_PROBE_TIMING */

void epd_probe_reset(void)
{
    memset(&g_epd_probe, 0, sizeof(g_epd_probe));
}

#if CONFIG_EPAPER_PROBE_TIMING

void epd_probe_meta(const epd_wave_t *wave)
{
    epd_probe_refresh_t *r = &g_epd_probe.last;

    r->wave = (wave != NULL) ? wave->name : NULL;
    r->tp_sum = epd_wave_tp_sum(wave);
    r->update_ctrl = (wave != NULL) ? wave->update_ctrl : 0;
    r->border = (wave != NULL) ? wave->border : 0;
}

#endif /* CONFIG_EPAPER_PROBE_TIMING */

#if CONFIG_EPAPER_PROBE_COMBO

void epd_probe_combo(const uint8_t *prev, const uint8_t *fb, size_t bytes)
{
    epd_probe_refresh_t *r = &g_epd_probe.last;

    r->bits = (uint32_t)bytes * 8u;
    r->combo[0] = 0;
    r->combo[1] = 0;
    r->combo[2] = 0;
    r->combo[3] = 0;

    if (prev == NULL || fb == NULL) {
        return;
    }

    for (size_t i = 0; i < bytes; i++) {
        const unsigned p = prev[i];
        const unsigned f = fb[i];
        r->combo[0] += (uint32_t)__builtin_popcount(~(p | f) & 0xFFu);
        r->combo[1] += (uint32_t)__builtin_popcount(~p & f & 0xFFu);
        r->combo[2] += (uint32_t)__builtin_popcount(p & ~f & 0xFFu);
        r->combo[3] += (uint32_t)__builtin_popcount(p & f);
    }
}

#endif /* CONFIG_EPAPER_PROBE_COMBO */

#if CONFIG_EPAPER_PROBE_TIMING

void epd_probe_timing_begin(void)
{
    s_t0 = esp_timer_get_time();
}

void epd_probe_timing_end(void)
{
    g_epd_probe.last.duration_us = (uint32_t)(esp_timer_get_time() - s_t0);
}

void epd_probe_timing_lap_begin(void)
{
    epd_probe_refresh_t *r = &g_epd_probe.last;

    for (int i = 0; i < EPD_PROBE_STAGE_COUNT; i++) {
        r->stage_us[i] = 0;
    }
    s_lap = esp_timer_get_time();
}

void epd_probe_timing_lap(epd_probe_stage_t stage)
{
    const int64_t now = esp_timer_get_time();

    if (stage < EPD_PROBE_STAGE_COUNT) {
        g_epd_probe.last.stage_us[stage] += (uint32_t)(now - s_lap);
    }
    s_lap = now;
}

#endif /* CONFIG_EPAPER_PROBE_TIMING */

#if CONFIG_EPAPER_PROBE_DUMP

#if CONFIG_EPAPER_PROBE_COMBO
/** 千分比，避免浮点 */
static unsigned permille(uint32_t part, uint32_t total)
{
    if (total == 0u) {
        return 0u;
    }
    return (unsigned)(((uint64_t)part * 1000u) / (uint64_t)total);
}
#endif /* CONFIG_EPAPER_PROBE_COMBO */

void epd_probe_dump(void)
{
    const epd_probe_refresh_t *r = &g_epd_probe.last;
#if !CONFIG_EPAPER_PROBE_TIMING && !CONFIG_EPAPER_PROBE_COMBO
    (void)r;
#endif

#if CONFIG_EPAPER_PROBE_COUNTERS
    ESP_LOGI(TAG, "total refresh=%lu bytes=%lu busy_to=%lu spi_err=%lu inv_arg=%lu",
             (unsigned long)g_epd_probe.refresh, (unsigned long)g_epd_probe.bytes,
             (unsigned long)g_epd_probe.busy_timeout, (unsigned long)g_epd_probe.spi_err,
             (unsigned long)g_epd_probe.invalid_arg);
#endif
#if CONFIG_EPAPER_PROBE_TIMING
    ESP_LOGI(TAG, "last  wave=%s tp=%d 0x22=0x%02X 0x3C=0x%02X dur=%lu.%03lums",
             (r->wave != NULL) ? r->wave : "(none)", r->tp_sum, r->update_ctrl, r->border,
             (unsigned long)(r->duration_us / 1000u),
             (unsigned long)(r->duration_us % 1000u));
    ESP_LOGI(TAG, "stage mask=%lu plane=%lu prepare=%lu act=%lu budget=%lu prev=%lu us",
             (unsigned long)r->stage_us[EPD_PROBE_STAGE_MASK],
             (unsigned long)r->stage_us[EPD_PROBE_STAGE_PLANE],
             (unsigned long)r->stage_us[EPD_PROBE_STAGE_PREPARE],
             (unsigned long)r->stage_us[EPD_PROBE_STAGE_ACTIVATE],
             (unsigned long)r->stage_us[EPD_PROBE_STAGE_BUDGET],
             (unsigned long)r->stage_us[EPD_PROBE_STAGE_PREV]);
#endif
#if CONFIG_EPAPER_PROBE_COMBO
    {
        const unsigned p0 = permille(r->combo[0], r->bits);
        const unsigned p1 = permille(r->combo[1], r->bits);
        const unsigned p2 = permille(r->combo[2], r->bits);
        const unsigned p3 = permille(r->combo[3], r->bits);

        ESP_LOGI(TAG, "combo (0,0)=%u.%u%% (0,1)=%u.%u%% (1,0)=%u.%u%% (1,1)=%u.%u%%", p0 / 10u,
                 p0 % 10u, p1 / 10u, p1 % 10u, p2 / 10u, p2 % 10u, p3 / 10u, p3 % 10u);
    }
#endif
}

#endif /* CONFIG_EPAPER_PROBE_DUMP */

#endif /* CONFIG_EPAPER_PROBE */
