/**
 * @file epaper.c
 * @brief 公开 API 的实现与编排。
 *
 * 只经 `ops` 抽象调用控制器，不认具体控制器。
 */

#include "epaper.h"

#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"

#include "epd_device.h"
#include "epaper_probe.h"
#include "epaper_registry.h"

static const char *TAG = "epaper";

esp_err_t epd_init(epd_device_t **out, const epd_config_t *cfg, const epd_panel_desc_t *panel)
{
    if (out == NULL || cfg == NULL || panel == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    *out = NULL;

    esp_err_t ret = ESP_FAIL;
    epd_device_t *dev = calloc(1, sizeof(*dev));
    if (dev == NULL) {
        return ESP_ERR_NO_MEM;
    }

    dev->panel = panel;
    dev->cfg = *cfg;
    dev->ops = epd_registry_ctrl_for(panel);
    if (dev->ops == NULL) {
        ESP_LOGE(TAG, "no controller for panel %s", panel->name ? panel->name : "(null)");
        ret = ESP_ERR_NOT_FOUND;
        goto free_dev;
    }

    dev->stride = epd_stride_of(panel->width);
    dev->fb_size = (size_t)dev->stride * (size_t)panel->height;
    dev->drive_words = dev->fb_size / sizeof(uint32_t);
    if (dev->drive_words * sizeof(uint32_t) != dev->fb_size) {
        ESP_LOGE(TAG, "fb_size %u is not a multiple of %u", (unsigned)dev->fb_size,
                 (unsigned)sizeof(uint32_t));
        ret = ESP_ERR_INVALID_SIZE;
        goto free_dev;
    }

    dev->framebuffer = heap_caps_malloc(dev->fb_size, MALLOC_CAP_8BIT);
    dev->prev = heap_caps_malloc(dev->fb_size, MALLOC_CAP_8BIT);
    dev->mask_black = heap_caps_malloc(dev->fb_size, MALLOC_CAP_8BIT);
    dev->mask_white = heap_caps_malloc(dev->fb_size, MALLOC_CAP_8BIT);
    dev->drive_counters = heap_caps_calloc((size_t)EPD_DRIVE_PLANES * dev->drive_words,
                                           sizeof(uint32_t), MALLOC_CAP_32BIT);
    if (dev->framebuffer == NULL || dev->prev == NULL || dev->mask_black == NULL ||
        dev->mask_white == NULL || dev->drive_counters == NULL) {
        ESP_LOGE(TAG, "buffer alloc failed (%u bytes x %d)", (unsigned)dev->fb_size,
                 4 + EPD_DRIVE_PLANES);
        ret = ESP_ERR_NO_MEM;
        goto free_buf;
    }
    memset(dev->framebuffer, 0xFF, dev->fb_size);
    memcpy(dev->prev, dev->framebuffer, dev->fb_size);
    memset(dev->mask_black, 0, dev->fb_size);
    memset(dev->mask_white, 0, dev->fb_size);
    memset(dev->drive_counters, 0,
           (size_t)EPD_DRIVE_PLANES * dev->drive_words * sizeof(uint32_t));

    dev->current_mode = EPD_REFRESH_NONE;
    dev->drive_state = EPD_DRIVE_IDLE;

    ret = epd_spi_init(&dev->spi, cfg);
    if (ret != ESP_OK) {
        goto free_buf;
    }

    dev->initialized = true;

    ret = epd_refresh(dev, EPD_REFRESH_FULL, NULL);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "initial refresh failed: %s", esp_err_to_name(ret));
        goto free_spi;
    }
    *out = dev;

    ESP_LOGI(TAG, "%s %ux%u stride=%u fb=%u bytes", panel->name, panel->width, panel->height,
             dev->stride, (unsigned)dev->fb_size);
    return ESP_OK;

free_spi:
    epd_spi_deinit(&dev->spi);
free_buf:
    free(dev->drive_counters);
    free(dev->mask_white);
    free(dev->mask_black);
    free(dev->prev);
    free(dev->framebuffer);
free_dev:
    free(dev);
    return ret;
}

esp_err_t epd_deinit(epd_device_t *dev)
{
    if (dev == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (dev->initialized) {
        dev->ops->sleep(dev);
        dev->initialized = false;
    }
    epd_spi_deinit(&dev->spi);
    free(dev->drive_counters);
    free(dev->mask_white);
    free(dev->mask_black);
    free(dev->prev);
    free(dev->framebuffer);
    free(dev);
    return ESP_OK;
}

esp_err_t epd_fill(epd_device_t *dev, uint8_t color)
{
    if (dev == NULL || dev->framebuffer == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    memset(dev->framebuffer, color ? 0xFF : 0x00, dev->fb_size);
    return ESP_OK;
}

esp_err_t epd_draw_bitmap(epd_device_t *dev, const uint8_t *buf, size_t len)
{
    if (dev == NULL || buf == NULL || dev->framebuffer == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (len != dev->fb_size) {
        return ESP_ERR_INVALID_SIZE;
    }
    memcpy(dev->framebuffer, buf, len);
    return ESP_OK;
}

/**
 * 由 `prev` 与目标帧算出 partial 掩码。
 *
 * @return 本帧是否有像素需要驱动；上一帧遗留的配额仍留在掩码里，
 *         所以状态为 `EPD_DRIVE_ACTIVE` 时同样返回真。
 */
static bool epd_build_masks(epd_device_t *dev)
{
    const size_t words = dev->drive_words;
    const uint32_t *fb = (const uint32_t *)dev->framebuffer;
    const uint32_t *pv = (const uint32_t *)dev->prev;
    uint32_t *mb = (uint32_t *)dev->mask_black;
    uint32_t *mw = (uint32_t *)dev->mask_white;
    bool any = false;

    for (size_t i = 0; i < words; i++) {
        const uint32_t next = fb[i];
        const uint32_t changed = next ^ pv[i];
        if (changed == 0) {
            continue;
        }

        const uint32_t to_black = changed & ~next;
        const uint32_t to_white = changed & next;
        uint32_t active = 0;

        for (size_t plane = 0; plane < EPD_DRIVE_PLANES; plane++) {
            uint32_t *cell = &dev->drive_counters[plane * words + i];
            const uint32_t set =
                (((EPD_DRIVE_PULSES_BLACK >> plane) & 1u) ? to_black : 0u) |
                (((EPD_DRIVE_PULSES_WHITE >> plane) & 1u) ? to_white : 0u);
            *cell = (*cell & ~changed) | set; /* 只重置变化的像素 */
            active |= *cell;
        }

        mb[i] = active & ~next;
        mw[i] = active & next;
        any = any || (active != 0);
    }

    return any || (dev->drive_state == EPD_DRIVE_ACTIVE);
}

/**
 * 每完成一次刷新，把本次实际驱动的像素计数器各减 1。
 *
 * 掩码必须跟着计数器一起缩小：已经推完的像素若留在掩码里，
 * 下一帧会再次参与减法，把 0 借位回绕成大值。
 */
static void epd_budget_deliver(epd_device_t *dev)
{
    const size_t words = dev->drive_words;
    const uint32_t *fb = (const uint32_t *)dev->framebuffer;
    uint32_t *mb = (uint32_t *)dev->mask_black;
    uint32_t *mw = (uint32_t *)dev->mask_white;
    bool any = false;

    for (size_t i = 0; i < words; i++) {
        const uint32_t black = mb[i];
        const uint32_t white = mw[i];

        uint32_t borrow = black | white;
        if (borrow == 0) {
            continue;
        }

        uint32_t active = 0;
        for (size_t plane = 0; plane < EPD_DRIVE_PLANES; plane++) {
            uint32_t *cell = &dev->drive_counters[plane * words + i];
            const uint32_t old = *cell;
            const uint32_t now = old ^ borrow; /* 二进制减一：这一位取反 */
            *cell = now;
            borrow &= ~old; /* 原本为 0 才向高位借位 */
            active |= now;  /* 顺手汇总，省掉第二次遍历 */
        }

        const uint32_t next = fb[i];
        mb[i] = active & ~next;
        mw[i] = active & next;
        any = any || (active != 0);
    }

    /* 驱动帧结束：配额未耗尽 → 继续 ACTIVE；耗尽 → 下一帧送 HOLD 封口 */
    if (dev->drive_state == EPD_DRIVE_ACTIVE) {
        dev->drive_state = any ? EPD_DRIVE_ACTIVE : EPD_DRIVE_HOLD_PENDING;
    }
}

esp_err_t epd_refresh(epd_device_t *dev, epd_refresh_mode_t mode, bool *more)
{
    if (more != NULL) {
        *more = false;
    }
    if (dev == NULL || !dev->initialized) {
        EPD_PROBE_INC(invalid_arg);
        return ESP_ERR_INVALID_ARG;
    }
    if (mode >= EPD_REFRESH_MODE_COUNT) {
        EPD_PROBE_INC(invalid_arg);
        return ESP_ERR_INVALID_ARG;
    }

    const epd_wave_t *wave = &dev->panel->wave[mode];
    esp_err_t ret;

    if (mode == EPD_REFRESH_FULL || dev->current_mode != mode) {
        ret = dev->ops->enter_mode(dev, wave);
        if (ret != ESP_OK) {
            EPD_PROBE_INC(spi_err);
            return ret;
        }
        dev->current_mode = mode;
    }

    const uint8_t *bw_plane;
    const uint8_t *red_plane;

    epd_probe_meta(wave);
    epd_probe_lap_begin();

    if (mode == EPD_REFRESH_PARTIAL) {
        if (epd_build_masks(dev)) {
            dev->drive_state = EPD_DRIVE_ACTIVE;
        } else if (dev->drive_state == EPD_DRIVE_IDLE) {
            return ESP_OK;
        } else {
            dev->drive_state = EPD_DRIVE_IDLE;
        }
        bw_plane = dev->mask_white;
        red_plane = dev->mask_black;
    } else {
        bw_plane = dev->framebuffer;
        red_plane = dev->prev;
    }
    epd_probe_lap(EPD_PROBE_STAGE_MASK);

    ret = dev->ops->write_plane(dev, EPD_PLANE_BW, 0, 0, dev->panel->width, dev->panel->height,
                                bw_plane);
    if (ret == ESP_OK) {
        ret = dev->ops->write_plane(dev, EPD_PLANE_RED, 0, 0, dev->panel->width,
                                    dev->panel->height, red_plane);
    }
    if (ret != ESP_OK) {
        EPD_PROBE_INC(spi_err);
        return ret;
    }
    epd_probe_lap(EPD_PROBE_STAGE_PLANE);

    epd_probe_combo(red_plane, bw_plane, dev->fb_size);
    epd_probe_lap(EPD_PROBE_STAGE_PREPARE);

    epd_probe_begin();
    ret = dev->ops->refresh(dev, wave);
    epd_probe_end();
    epd_probe_lap(EPD_PROBE_STAGE_ACTIVATE);
    if (ret != ESP_OK) {
        return ret;
    }

    if (mode == EPD_REFRESH_PARTIAL) {
        epd_budget_deliver(dev);
    } else {
        memset(dev->drive_counters, 0,
               (size_t)EPD_DRIVE_PLANES * dev->drive_words * sizeof(uint32_t));
        memset(dev->mask_black, 0, dev->fb_size);
        memset(dev->mask_white, 0, dev->fb_size);
        dev->drive_state = EPD_DRIVE_IDLE;
    }
    epd_probe_lap(EPD_PROBE_STAGE_BUDGET);

    EPD_PROBE_INC(refresh);
    memcpy(dev->prev, dev->framebuffer, dev->fb_size);
    epd_probe_lap(EPD_PROBE_STAGE_PREV);

    if (more != NULL) {
        *more = (dev->drive_state != EPD_DRIVE_IDLE);
    }
    return ESP_OK;
}

esp_err_t epd_sleep(epd_device_t *dev)
{
    if (dev == NULL || !dev->initialized) {
        return ESP_ERR_INVALID_ARG;
    }
    dev->initialized = false;
    return dev->ops->sleep(dev);
}

const epd_panel_desc_t *epd_panel_find(const char *name)
{
    return epd_registry_panel_find(name);
}
