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
#include "epaper_registry.h"

static const char *TAG = "epaper";

esp_err_t epd_init(epd_device_t **out, const epd_config_t *cfg, const epd_panel_desc_t *panel)
{
    if (out == NULL || cfg == NULL || panel == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    *out = NULL;

    epd_device_t *dev = calloc(1, sizeof(*dev));
    if (dev == NULL) {
        return ESP_ERR_NO_MEM;
    }

    dev->panel = panel;
    dev->cfg = *cfg;
    dev->ops = epd_registry_ctrl_for(panel);
    if (dev->ops == NULL) {
        ESP_LOGE(TAG, "no controller for panel %s", panel->name ? panel->name : "(null)");
        free(dev);
        return ESP_ERR_NOT_FOUND;
    }

    dev->stride = epd_stride_of(panel->width);
    dev->fb_size = (size_t)dev->stride * (size_t)panel->height;
    dev->framebuffer = heap_caps_malloc(dev->fb_size, MALLOC_CAP_8BIT);
    if (dev->framebuffer == NULL) {
        ESP_LOGE(TAG, "framebuffer alloc failed (%u bytes)", (unsigned)dev->fb_size);
        free(dev);
        return ESP_ERR_NO_MEM;
    }
    memset(dev->framebuffer, 0xFF, dev->fb_size);

    esp_err_t ret = epd_spi_init(&dev->spi, cfg);
    if (ret != ESP_OK) {
        free(dev->framebuffer);
        free(dev);
        return ret;
    }

    ret = dev->ops->init(dev);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "controller init failed: %s", esp_err_to_name(ret));
        epd_spi_deinit(&dev->spi);
        free(dev->framebuffer);
        free(dev);
        return ret;
    }

    dev->initialized = true;
    *out = dev;

    ESP_LOGI(TAG, "%s %ux%u stride=%u fb=%u bytes", panel->name, panel->width, panel->height,
             dev->stride, (unsigned)dev->fb_size);
    return ESP_OK;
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

esp_err_t epd_full(epd_device_t *dev)
{
    if (dev == NULL || !dev->initialized) {
        return ESP_ERR_INVALID_ARG;
    }

    uint8_t *neg = heap_caps_malloc(dev->fb_size, MALLOC_CAP_8BIT);
    if (neg == NULL) {
        ESP_LOGE(TAG, "no mem for %u bytes negative plane", (unsigned)dev->fb_size);
        return ESP_ERR_NO_MEM;
    }

    for (size_t i = 0; i < dev->fb_size; i++) {
        neg[i] = (uint8_t)~dev->framebuffer[i];
    }

    esp_err_t ret = dev->ops->write_plane(dev, EPD_PLANE_RED, 0, 0, dev->panel->width,
                                          dev->panel->height, neg);
    if (ret == ESP_OK) {
        ret = dev->ops->write_plane(dev, EPD_PLANE_BW, 0, 0, dev->panel->width,
                                    dev->panel->height, dev->framebuffer);
    }
    free(neg);

    if (ret != ESP_OK) {
        return ret;
    }
    return dev->ops->refresh(dev, &dev->panel->full);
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
