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
#include "epaper_mode.h"
#include "epaper_probe.h"
#include "epaper_registry.h"

static const char *TAG = "epaper";

static esp_err_t validate_wave(const epd_panel_desc_t *panel, epd_refresh_mode_t mode, bool otp)
{
    const epd_wave_t *w = &panel->wave[mode];
    const bool ok = (w->mode == mode) &&
                    (otp ? (w->update_ctrl != 0u)
                         : (w->vs != NULL && w->grp != NULL && w->volt != NULL));
    if (!ok) {
        ESP_LOGE(TAG, "panel %s: invalid wave slot %d", panel->name ? panel->name : "(null)",
                 (int)mode);
        return ESP_ERR_NOT_SUPPORTED;
    }
    return ESP_OK;
}

static esp_err_t validate_panel(const epd_panel_desc_t *panel)
{
    esp_err_t ret = validate_wave(panel, EPD_REFRESH_FULL, false);
    if (ret != ESP_OK) {
        return ret;
    }
    ret = validate_wave(panel, EPD_REFRESH_FULL_OTP, true);
    if (ret != ESP_OK) {
        return ret;
    }
#if CONFIG_EPAPER_ENABLE_PARTIAL
    ret = validate_wave(panel, EPD_REFRESH_PARTIAL, false);
    if (ret != ESP_OK) {
        return ret;
    }
    ret = validate_wave(panel, EPD_REFRESH_PARTIAL_OTP, true);
    if (ret != ESP_OK) {
        return ret;
    }
#endif
#if CONFIG_EPAPER_ENABLE_GRAY
    ret = validate_wave(panel, EPD_REFRESH_GRAY, false);
    if (ret != ESP_OK) {
        return ret;
    }
#endif
    return ESP_OK;
}

esp_err_t epd_init(epd_device_t **out, const epd_config_t *cfg, const epd_panel_desc_t *panel)
{
    if (out == NULL || cfg == NULL || panel == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    *out = NULL;

    esp_err_t ret = validate_panel(panel);
    if (ret != ESP_OK) {
        return ret;
    }

    epd_device_t *dev = calloc(1, sizeof(*dev));
    if (dev == NULL) {
        return ESP_ERR_NO_MEM;
    }

    ret = ESP_FAIL;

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
#if CONFIG_EPAPER_ENABLE_GRAY
    dev->stride_gray = epd_stride_gray_of(panel->width);
    dev->gray_size = (size_t)dev->stride_gray * (size_t)panel->height;
#endif
#if CONFIG_EPAPER_ENABLE_PARTIAL
    dev->drive_words = dev->fb_size / sizeof(uint32_t);
    if (dev->drive_words * sizeof(uint32_t) != dev->fb_size) {
        ESP_LOGE(TAG, "fb_size %u is not a multiple of %u", (unsigned)dev->fb_size,
                 (unsigned)sizeof(uint32_t));
        ret = ESP_ERR_INVALID_SIZE;
        goto free_dev;
    }
#endif

    bool buf_ok = true;
    dev->fb_bin = heap_caps_malloc(dev->fb_size, MALLOC_CAP_8BIT);
    buf_ok = buf_ok && dev->fb_bin != NULL;
#if CONFIG_EPAPER_ENABLE_PARTIAL || CONFIG_EPAPER_ENABLE_GRAY
    dev->prev = heap_caps_malloc(dev->fb_size, MALLOC_CAP_8BIT);
    dev->mask_black = heap_caps_malloc(dev->fb_size, MALLOC_CAP_8BIT);
    dev->mask_white = heap_caps_malloc(dev->fb_size, MALLOC_CAP_8BIT);
    buf_ok = buf_ok && dev->prev != NULL && dev->mask_black != NULL && dev->mask_white != NULL;
#endif
#if CONFIG_EPAPER_ENABLE_PARTIAL
    dev->drive_counters = heap_caps_calloc((size_t)EPD_DRIVE_PLANES * dev->drive_words,
                                           sizeof(uint32_t), MALLOC_CAP_32BIT);
    buf_ok = buf_ok && dev->drive_counters != NULL;
#endif
#if CONFIG_EPAPER_ENABLE_GRAY
    const size_t pixels = (size_t)panel->width * (size_t)panel->height;
    dev->framebuffer = heap_caps_malloc(dev->gray_size, MALLOC_CAP_8BIT);
    dev->gray.pixel = heap_caps_calloc(pixels, sizeof(*dev->gray.pixel),
                                       MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (dev->gray.pixel == NULL) {
        dev->gray.pixel = heap_caps_calloc(pixels, sizeof(*dev->gray.pixel),
                                           MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    dev->gray.active = heap_caps_calloc(1, dev->fb_size, MALLOC_CAP_8BIT);
    dev->gray.prev_target = heap_caps_calloc(1, dev->gray_size, MALLOC_CAP_8BIT);
    buf_ok = buf_ok && dev->framebuffer != NULL && dev->gray.pixel != NULL &&
             dev->gray.active != NULL && dev->gray.prev_target != NULL;
#endif
    if (!buf_ok) {
        ESP_LOGE(TAG, "buffer alloc failed (fb %u)", (unsigned)dev->fb_size);
        ret = ESP_ERR_NO_MEM;
        goto free_buf;
    }
    memset(dev->fb_bin, 0xFF, dev->fb_size);
#if CONFIG_EPAPER_ENABLE_PARTIAL || CONFIG_EPAPER_ENABLE_GRAY
    memcpy(dev->prev, dev->fb_bin, dev->fb_size);
    memset(dev->mask_black, 0, dev->fb_size);
    memset(dev->mask_white, 0, dev->fb_size);
    dev->drive_state = EPD_DRIVE_IDLE;
#endif
#if CONFIG_EPAPER_ENABLE_PARTIAL
    memset(dev->drive_counters, 0,
           (size_t)EPD_DRIVE_PLANES * dev->drive_words * sizeof(uint32_t));
#endif
#if CONFIG_EPAPER_ENABLE_GRAY
    memset(dev->framebuffer, 0xFF, dev->gray_size);
    dev->canvas = EPD_CANVAS_BOTH;
#endif

    dev->current_mode = EPD_REFRESH_NONE;

    ret = epd_spi_init(&dev->spi, cfg);
    if (ret != ESP_OK) {
        goto free_buf;
    }

    dev->initialized = true;

    ret = epd_refresh(dev, EPD_REFRESH_FULL_OTP, NULL);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "initial refresh failed: %s", esp_err_to_name(ret));
        goto free_spi;
    }
    *out = dev;

#if CONFIG_EPAPER_ENABLE_GRAY
    ESP_LOGD(TAG, "%s %ux%u stride=%u fb=%u gray=%u bytes", panel->name, panel->width,
             panel->height, dev->stride, (unsigned)dev->fb_size, (unsigned)dev->gray_size);
#else
    ESP_LOGD(TAG, "%s %ux%u stride=%u fb=%u bytes", panel->name, panel->width, panel->height,
             dev->stride, (unsigned)dev->fb_size);
#endif
    return ESP_OK;

free_spi:
    epd_spi_deinit(&dev->spi);
free_buf:
#if CONFIG_EPAPER_ENABLE_GRAY
    free(dev->gray.prev_target);
    free(dev->gray.active);
    free(dev->gray.pixel);
    free(dev->framebuffer);
#endif
#if CONFIG_EPAPER_ENABLE_PARTIAL
    free(dev->drive_counters);
#endif
#if CONFIG_EPAPER_ENABLE_PARTIAL || CONFIG_EPAPER_ENABLE_GRAY
    free(dev->mask_white);
    free(dev->mask_black);
    free(dev->prev);
#endif
    free(dev->fb_bin);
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
#if CONFIG_EPAPER_ENABLE_GRAY
    free(dev->gray.prev_target);
    free(dev->gray.active);
    free(dev->gray.pixel);
    free(dev->framebuffer);
#endif
#if CONFIG_EPAPER_ENABLE_PARTIAL
    free(dev->drive_counters);
#endif
#if CONFIG_EPAPER_ENABLE_PARTIAL || CONFIG_EPAPER_ENABLE_GRAY
    free(dev->mask_white);
    free(dev->mask_black);
    free(dev->prev);
#endif
    free(dev->fb_bin);
    free(dev);
    return ESP_OK;
}

esp_err_t epd_fill(epd_device_t *dev, uint8_t color)
{
    if (dev == NULL || dev->fb_bin == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    const uint8_t v = color ? 0xFF : 0x00;
    memset(dev->fb_bin, v, dev->fb_size);
#if CONFIG_EPAPER_ENABLE_GRAY
    memset(dev->framebuffer, v, dev->gray_size);
    dev->canvas = EPD_CANVAS_BOTH;
#endif
    return ESP_OK;
}

esp_err_t epd_draw_bitmap(epd_device_t *dev, const uint8_t *buf, size_t len)
{
    if (dev == NULL || buf == NULL || dev->fb_bin == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (len != dev->fb_size) {
        return ESP_ERR_INVALID_SIZE;
    }
    memcpy(dev->fb_bin, buf, len);
#if CONFIG_EPAPER_ENABLE_GRAY
    dev->canvas = EPD_CANVAS_BIN;
#endif
    return ESP_OK;
}

#if CONFIG_EPAPER_ENABLE_GRAY
esp_err_t epd_fill_gray(epd_device_t *dev, uint8_t level)
{
    if (dev == NULL || dev->framebuffer == NULL || level > EPD_GRAY_W) {
        return ESP_ERR_INVALID_ARG;
    }
    memset(dev->framebuffer, (uint8_t)(level * 0x55u), dev->gray_size);
    memset(dev->fb_bin, level >= EPD_GRAY_L ? 0xFF : 0x00, dev->fb_size);
    dev->canvas = EPD_CANVAS_BOTH;
    return ESP_OK;
}

esp_err_t epd_draw_gray_bitmap(epd_device_t *dev, const uint8_t *buf, size_t len)
{
    if (dev == NULL || buf == NULL || dev->framebuffer == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (len != dev->gray_size) {
        return ESP_ERR_INVALID_SIZE;
    }
    memcpy(dev->framebuffer, buf, len);
    dev->canvas = EPD_CANVAS_GRAY;
    return ESP_OK;
}
#endif /* CONFIG_EPAPER_ENABLE_GRAY */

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
    const epd_mode_ops_t *mops = &epd_mode_ops[mode];
    esp_err_t ret;

    if (mode == EPD_REFRESH_FULL || mode == EPD_REFRESH_FULL_OTP ||
        dev->current_mode != mode) {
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

    if (!mops->pre_display(dev, &bw_plane, &red_plane)) {
        return ESP_OK;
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

    mops->post_display(dev);
    epd_probe_lap(EPD_PROBE_STAGE_BUDGET);

    EPD_PROBE_INC(refresh);
#if CONFIG_EPAPER_ENABLE_PARTIAL || CONFIG_EPAPER_ENABLE_GRAY
    if (more != NULL) {
        *more = (dev->drive_state != EPD_DRIVE_IDLE);
    }
#endif
    return ESP_OK;
}

#if CONFIG_EPAPER_ENABLE_PARTIAL || CONFIG_EPAPER_ENABLE_GRAY
esp_err_t epd_calib_push(epd_device_t *dev, epd_refresh_mode_t mode,
                         const uint8_t *black_mask, const uint8_t *white_mask)
{
    if (dev == NULL || !dev->initialized || black_mask == NULL || white_mask == NULL) {
        EPD_PROBE_INC(invalid_arg);
        return ESP_ERR_INVALID_ARG;
    }

    const epd_wave_t *wave = NULL;
#if CONFIG_EPAPER_ENABLE_PARTIAL
    if (mode == EPD_REFRESH_PARTIAL) {
        wave = &dev->panel->wave[EPD_REFRESH_PARTIAL];
    }
#endif
#if CONFIG_EPAPER_ENABLE_GRAY
    if (mode == EPD_REFRESH_GRAY) {
        wave = &dev->panel->wave[EPD_REFRESH_GRAY];
    }
#endif
    if (wave == NULL) {
        EPD_PROBE_INC(invalid_arg);
        return ESP_ERR_NOT_SUPPORTED;
    }

    for (size_t i = 0; i < dev->fb_size; i++) {
        if ((black_mask[i] & white_mask[i]) != 0u) {
            EPD_PROBE_INC(invalid_arg);
            return ESP_ERR_INVALID_ARG;
        }
    }

    esp_err_t ret;
    if (dev->current_mode != mode) {
        ret = dev->ops->enter_mode(dev, wave);
        if (ret != ESP_OK) {
            EPD_PROBE_INC(spi_err);
            return ret;
        }
        dev->current_mode = mode;
    }

    ret = dev->ops->write_plane(dev, EPD_PLANE_BW, 0, 0, dev->panel->width, dev->panel->height,
                                white_mask);
    if (ret == ESP_OK) {
        ret = dev->ops->write_plane(dev, EPD_PLANE_RED, 0, 0, dev->panel->width,
                                    dev->panel->height, black_mask);
    }
    if (ret != ESP_OK) {
        EPD_PROBE_INC(spi_err);
        return ret;
    }

    ret = dev->ops->refresh(dev, wave);
    return ret;
}

uint32_t epd_partial_changes(const epd_device_t *dev)
{
    return dev != NULL ? dev->partial_changes : 0u;
}
#endif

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
