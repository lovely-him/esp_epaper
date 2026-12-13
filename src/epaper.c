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
    dev->framebuffer = heap_caps_malloc(dev->fb_size, MALLOC_CAP_8BIT);
    dev->prev = heap_caps_malloc(dev->fb_size, MALLOC_CAP_8BIT);
    dev->mask_black = heap_caps_malloc(dev->fb_size, MALLOC_CAP_8BIT);
    dev->mask_white = heap_caps_malloc(dev->fb_size, MALLOC_CAP_8BIT);
    dev->drive_budget = heap_caps_calloc(EPD_DRIVE_SLOTS, dev->fb_size, MALLOC_CAP_8BIT);
    if (dev->framebuffer == NULL || dev->prev == NULL || dev->mask_black == NULL ||
        dev->mask_white == NULL || dev->drive_budget == NULL) {
        ESP_LOGE(TAG, "buffer alloc failed (%u bytes x %d)", (unsigned)dev->fb_size,
                 4 + EPD_DRIVE_SLOTS);
        ret = ESP_ERR_NO_MEM;
        goto free_buf;
    }
    memset(dev->framebuffer, 0xFF, dev->fb_size);
    memcpy(dev->prev, dev->framebuffer, dev->fb_size);
    memset(dev->mask_black, 0, dev->fb_size);
    memset(dev->mask_white, 0, dev->fb_size);
    memset(dev->drive_budget, 0, (size_t)EPD_DRIVE_SLOTS * dev->fb_size);

    ret = epd_spi_init(&dev->spi, cfg);
    if (ret != ESP_OK) {
        goto free_buf;
    }

    ret = dev->ops->init(dev);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "controller init failed: %s", esp_err_to_name(ret));
        goto free_spi;
    }

    dev->initialized = true;

    ret = epd_refresh(dev, EPD_REFRESH_FULL);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "initial clear failed: %s", esp_err_to_name(ret));
        goto free_spi;
    }
    *out = dev;

    ESP_LOGI(TAG, "%s %ux%u stride=%u fb=%u bytes", panel->name, panel->width, panel->height,
             dev->stride, (unsigned)dev->fb_size);
    return ESP_OK;

free_spi:
    epd_spi_deinit(&dev->spi);
free_buf:
    free(dev->drive_budget);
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
    free(dev->drive_budget);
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

esp_err_t epd_panel_reset(epd_device_t *dev)
{
    if (dev == NULL || !dev->initialized) {
        EPD_PROBE_INC(invalid_arg);
        return ESP_ERR_INVALID_ARG;
    }
    /* 控制器里所有易失配置被清掉，下次刷新必须重新装载波形 */
    dev->mode_valid = false;
    dev->analog_on = false;
    return dev->ops->init(dev);
}

/** 由 `prev` 与目标帧算出 partial 掩码，并按配额过滤 */
static void epd_build_masks(epd_device_t *dev)
{
    const size_t n = dev->fb_size;

    for (size_t i = 0; i < n; i++) {
        const uint8_t changed = (uint8_t)(dev->prev[i] ^ dev->framebuffer[i]);

        uint8_t active = 0;
        for (int slot = 0; slot < EPD_DRIVE_SLOTS; slot++) {
            uint8_t *budget = &dev->drive_budget[(size_t)slot * n + i];
            *budget |= changed;      // 先发配额
            active |= *budget;       // 再汇总
        }

        dev->mask_black[i] = (uint8_t)(active & (uint8_t)~dev->framebuffer[i]);
        dev->mask_white[i] = (uint8_t)(active & dev->framebuffer[i]);
    }
}

/** 每完成一次刷新，把本次实际驱动的像素各清掉一档配额 */
static void epd_budget_deliver(epd_device_t *dev)
{
    const size_t n = dev->fb_size;

    for (size_t i = 0; i < n; i++) {
        const uint8_t delivered = (uint8_t)(dev->mask_black[i] | dev->mask_white[i]);
        if (delivered == 0) {
            continue;
        }
        for (int slot = 0; slot < EPD_DRIVE_SLOTS; slot++) {
            uint8_t *budget = &dev->drive_budget[(size_t)slot * n + i];
            if ((*budget & delivered) != 0) {
                *budget &= (uint8_t)~delivered;
                break;
            }
        }
    }
}

esp_err_t epd_refresh(epd_device_t *dev, epd_refresh_mode_t mode)
{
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

    /* 模式切换只在首次调用或换模式时执行一次 */
    if (!dev->mode_valid || dev->current_mode != mode) {
        ret = dev->ops->enter_mode(dev, wave);
        if (ret != ESP_OK) {
            EPD_PROBE_INC(spi_err);
            return ret;
        }
        dev->current_mode = mode;
        dev->mode_valid = true;
    }

    const uint8_t *bw_plane;
    const uint8_t *red_plane;

    if (mode == EPD_REFRESH_PARTIAL) {
        epd_build_masks(dev);
        bw_plane = dev->mask_white;
        red_plane = dev->mask_black;
    } else {
        bw_plane = dev->framebuffer;
        red_plane = dev->prev;
    }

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

    /* 组合分布放在计时之前，避免统计开销被算进显示耗时 */
    epd_probe_prepare(wave, red_plane, bw_plane, dev->fb_size);
    epd_probe_begin();
    ret = dev->ops->refresh(dev, wave);
    epd_probe_end();
    if (ret != ESP_OK) {
        return ret;
    }

    if (mode == EPD_REFRESH_PARTIAL) {
        epd_budget_deliver(dev);
    } else {
        memset(dev->drive_budget, 0, (size_t)EPD_DRIVE_SLOTS * dev->fb_size);
    }

    EPD_PROBE_INC(refresh);
    memcpy(dev->prev, dev->framebuffer, dev->fb_size);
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
