/**
 * @file epaper_probe.c
 * @brief 探针实现：只在 `CONFIG_EPAPER_PROBE` 打开时参与编译。
 */

#include "epaper_probe.h"

#if CONFIG_EPAPER_PROBE

#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"

static const char *TAG = "epd_probe";

epd_probe_stats_t g_epd_probe;

static int64_t s_t0;

void epd_probe_reset(void)
{
    memset(&g_epd_probe, 0, sizeof(g_epd_probe));
}

void epd_probe_prepare(const epd_wave_t *wave, const uint8_t *prev, const uint8_t *fb,
                       size_t bytes)
{
    epd_probe_refresh_t *r = &g_epd_probe.last;

    r->wave = (wave != NULL) ? wave->name : NULL;
    r->tp_sum = epd_wave_tp_sum(wave);
    r->update_ctrl = (wave != NULL) ? wave->update_ctrl : 0;
    r->border = (wave != NULL) ? wave->border : 0;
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

void epd_probe_begin(void)
{
    s_t0 = esp_timer_get_time();
}

void epd_probe_end(void)
{
    g_epd_probe.last.duration_us = (uint32_t)(esp_timer_get_time() - s_t0);
}

#if CONFIG_EPAPER_PROBE_DUMP

/** 千分比，避免浮点 */
static unsigned permille(uint32_t part, uint32_t total)
{
    if (total == 0u) {
        return 0u;
    }
    return (unsigned)(((uint64_t)part * 1000u) / (uint64_t)total);
}

void epd_probe_dump(void)
{
    const epd_probe_refresh_t *r = &g_epd_probe.last;
    const unsigned p0 = permille(r->combo[0], r->bits);
    const unsigned p1 = permille(r->combo[1], r->bits);
    const unsigned p2 = permille(r->combo[2], r->bits);
    const unsigned p3 = permille(r->combo[3], r->bits);

    ESP_LOGI(TAG, "total refresh=%lu bytes=%lu busy_to=%lu spi_err=%lu inv_arg=%lu",
             (unsigned long)g_epd_probe.refresh, (unsigned long)g_epd_probe.bytes,
             (unsigned long)g_epd_probe.busy_timeout, (unsigned long)g_epd_probe.spi_err,
             (unsigned long)g_epd_probe.invalid_arg);

    ESP_LOGI(TAG, "last  wave=%s tp=%d 0x22=0x%02X 0x3C=0x%02X dur=%lu.%03lums",
             (r->wave != NULL) ? r->wave : "(none)", r->tp_sum, r->update_ctrl, r->border,
             (unsigned long)(r->duration_us / 1000u),
             (unsigned long)(r->duration_us % 1000u));

    ESP_LOGI(TAG, "combo (0,0)=%u.%u%% (0,1)=%u.%u%% (1,0)=%u.%u%% (1,1)=%u.%u%%", p0 / 10u,
             p0 % 10u, p1 / 10u, p1 % 10u, p2 / 10u, p2 % 10u, p3 / 10u, p3 % 10u);
}

#endif /* CONFIG_EPAPER_PROBE_DUMP */

#endif /* CONFIG_EPAPER_PROBE */
