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

/* ── 内部辅助：参数校验 / 模式切换 / 平面写入 / 异步收尾 ──────── */

/** 槽位是否实现了对应模式：OTP 看 update_ctrl，自建波形看三张表 */
static bool wave_supported(const epd_wave_t *w, epd_refresh_mode_t mode)
{
    if (w == NULL || w->mode != mode) {
        return false;
    }
    if (epd_refresh_is_otp(mode)) {
        return w->update_ctrl != 0u;
    }
    return w->vs != NULL && w->grp != NULL && w->volt != NULL;
}

static esp_err_t validate_panel(const epd_panel_desc_t *panel)
{
    for (unsigned m = 0; m < EPD_REFRESH_MODE_COUNT; m++) {
        const epd_refresh_mode_t mode = (epd_refresh_mode_t)m;
        const epd_wave_t *w = &panel->wave[m];
        const bool otp = epd_refresh_is_otp(mode);
        const bool unset_custom = !otp && w->vs == NULL && w->grp == NULL &&
                                  w->volt == NULL && w->update_ctrl == 0u;
        const bool ok = (w->mode == mode) &&
                        (otp ? wave_supported(w, mode) : (unset_custom || wave_supported(w, mode)));
        if (!ok) {
            ESP_LOGE(TAG, "panel %s: invalid wave slot %u",
                     panel->name ? panel->name : "(null)", m);
            return ESP_ERR_NOT_SUPPORTED;
        }
    }
    for (unsigned i = 0; i < EPD_LEVEL_COUNT; i++) {
        for (unsigned j = 0; j < EPD_LEVEL_COUNT; j++) {
            if (i != j && (panel->dose[i][j] == 0u || panel->dose[i][j] > 31u)) {
                ESP_LOGE(TAG, "panel %s: invalid dose[%u][%u]=%u",
                         panel->name ? panel->name : "(null)", i, j, panel->dose[i][j]);
                return ESP_ERR_NOT_SUPPORTED;
            }
        }
    }
    return ESP_OK;
}

static esp_err_t ensure_mode(epd_device_t *dev, epd_refresh_mode_t mode)
{
    if (mode != EPD_REFRESH_FULL && mode != EPD_REFRESH_FULL_OTP &&
        dev->current_mode == mode) {
        return ESP_OK;
    }
    esp_err_t ret = dev->ops->enter_mode(dev, &dev->panel->wave[mode]);
    if (ret != ESP_OK) {
        return ret;
    }
    dev->current_mode = mode;
    return ESP_OK;
}

static esp_err_t write_planes(epd_device_t *dev, const uint8_t *bw, const uint8_t *red)
{
    esp_err_t ret = dev->ops->write_plane(dev, EPD_PLANE_BW, 0, 0, dev->panel->width,
                                          dev->panel->height, bw);
    if (ret == ESP_OK) {
        ret = dev->ops->write_plane(dev, EPD_PLANE_RED, 0, 0, dev->panel->width,
                                    dev->panel->height, red);
    }
    return ret;
}

/** 只写屏幕的故障状态：DEAD 跳过所有命令；NEED_RESET 尝试复位一次 */
static esp_err_t panel_ready(epd_device_t *dev)
{
    if (dev->health == EPD_PANEL_DEAD) {
        return ESP_ERR_INVALID_STATE;
    }
    if (dev->health != EPD_PANEL_NEED_RESET) {
        return ESP_OK;
    }
    esp_err_t ret = dev->ops->init(dev);
    if (ret != ESP_OK) {
        dev->health = EPD_PANEL_DEAD;
        return ret;
    }
    dev->health = EPD_PANEL_OK;
    dev->current_mode = EPD_REFRESH_NONE;
    dev->refresh_pending = false;
    return ESP_OK;
}

/** 等待上一帧已激活的 BUSY；超时只记故障，不在底层猜测屏上状态 */
static esp_err_t wait_pending(epd_device_t *dev)
{
    if (!dev->refresh_pending) {
        return ESP_OK;
    }
    esp_err_t ret = epd_spi_busy_wait(&dev->spi, EPD_SPI_BUSY_TIMEOUT_MS);
    dev->refresh_pending = false;
    if (ret != ESP_OK) {
        dev->health = EPD_PANEL_NEED_RESET;
    }
    return ret;
}

/** 硬件操作失败统一置故障并返回原错误码 */
static esp_err_t panel_fail(epd_device_t *dev, esp_err_t ret)
{
    dev->health = EPD_PANEL_NEED_RESET;
    return ret;
}

/** 是否还有后续帧/状态待收尾 */
static bool refresh_more(const epd_device_t *dev)
{
    return dev->refresh_pending || dev->drive_state != EPD_DRIVE_IDLE;
}

/* ── 设备生命周期：初始化 / 休眠 / 销毁 ───────────────────────── */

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
    dev->ops = epd_registry_ctrl_for(panel);
    if (dev->ops == NULL) {
        ESP_LOGE(TAG, "no controller for panel %s", panel->name ? panel->name : "(null)");
        ret = ESP_ERR_NOT_FOUND;
        goto free_dev;
    }

    dev->stride = epd_stride_of(panel->width);
    dev->fb_size = (size_t)dev->stride * (size_t)panel->height;
    dev->stride_level = epd_stride_level_of(panel->width);
    dev->level_size = (size_t)dev->stride_level * (size_t)panel->height;

    const size_t byte_bytes = dev->level_size * 2u + dev->fb_size * 3u;
    uint8_t *pool = heap_caps_malloc(byte_bytes, MALLOC_CAP_8BIT);
    if (pool == NULL) {
        ESP_LOGE(TAG, "buffer alloc failed (bytes %u)", (unsigned)byte_bytes);
        ret = ESP_ERR_NO_MEM;
        goto free_buf;
    }
    dev->framebuffer = pool;
    dev->target_cache = pool + dev->level_size;
    dev->mask_white = pool + dev->level_size * 2u;
    dev->mask_black = dev->mask_white + dev->fb_size;
    dev->settled_white = dev->mask_black + dev->fb_size;

    const size_t pixels = (size_t)panel->width * (size_t)panel->height;
    dev->pixel = heap_caps_calloc(pixels, sizeof(*dev->pixel),
                                  MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (dev->pixel == NULL) {
        dev->pixel = heap_caps_calloc(pixels, sizeof(*dev->pixel),
                                      MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    if (dev->pixel == NULL) {
        ESP_LOGE(TAG, "pixel alloc failed (%u)", (unsigned)pixels);
        ret = ESP_ERR_NO_MEM;
        goto free_buf;
    }
    memset(dev->framebuffer, 0xFF, dev->level_size);
    memset(dev->mask_white, 0, dev->fb_size);
    memset(dev->mask_black, 0, dev->fb_size);
    memset(dev->settled_white, 0, dev->fb_size);
    dev->drive_state = EPD_DRIVE_IDLE;
    dev->canvas_dirty = true;

    dev->health = EPD_PANEL_OK;
    dev->current_mode = EPD_REFRESH_NONE;

    ret = epd_spi_init(&dev->spi, cfg);
    if (ret != ESP_OK) {
        goto free_buf;
    }

    dev->initialized = true;

    ret = epd_refresh(dev, EPD_REFRESH_FULL_OTP, true, NULL);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "initial refresh failed: %s", esp_err_to_name(ret));
        goto free_spi;
    }
    *out = dev;

    ESP_LOGD(TAG, "%s %ux%u stride=%u fb=%u level=%u bytes", panel->name, panel->width,
             panel->height, dev->stride, (unsigned)dev->fb_size, (unsigned)dev->level_size);
    return ESP_OK;

free_spi:
    epd_spi_deinit(&dev->spi);
free_buf:
    free(dev->pixel);
    free(dev->framebuffer);
free_dev:
    free(dev);
    return ret;
}

esp_err_t epd_sleep(epd_device_t *dev)
{
    if (dev == NULL || !dev->initialized) {
        return ESP_ERR_INVALID_ARG;
    }
    esp_err_t ret = panel_ready(dev);
    if (ret != ESP_OK) {
        return ret;
    }
    ret = wait_pending(dev);
    if (ret != ESP_OK) {
        return ret;
    }
    ret = dev->ops->sleep(dev);
    if (ret != ESP_OK) {
        return panel_fail(dev, ret);
    }
    dev->initialized = false;
    return ESP_OK;
}

esp_err_t epd_deinit(epd_device_t *dev)
{
    if (dev == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    esp_err_t ret = ESP_OK;
    if (dev->initialized) {
        ret = epd_sleep(dev);
    }
    epd_spi_deinit(&dev->spi);
    free(dev->pixel);
    free(dev->framebuffer);
    free(dev);
    return ret;
}

/* ── 画布输入 ─────────────────────────────────────────────────── */

esp_err_t epd_fill_level(epd_device_t *dev, uint8_t level)
{
    if (dev == NULL || dev->framebuffer == NULL || level > EPD_LEVEL_W) {
        return ESP_ERR_INVALID_ARG;
    }
    memset(dev->framebuffer, (uint8_t)(level * 0x55u), dev->level_size);
    dev->canvas_dirty = true;
    return ESP_OK;
}

esp_err_t epd_draw_level_bitmap(epd_device_t *dev, const uint8_t *buf, size_t len)
{
    if (dev == NULL || buf == NULL || dev->framebuffer == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (len != dev->level_size) {
        return ESP_ERR_INVALID_SIZE;
    }
    memcpy(dev->framebuffer, buf, len);
    dev->canvas_dirty = true;
    return ESP_OK;
}

/* ── 刷新编排 ─────────────────────────────────────────────────── */

esp_err_t epd_refresh(epd_device_t *dev, epd_refresh_mode_t mode, bool wait, bool *more)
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
    if (!wave_supported(&dev->panel->wave[mode], mode)) {
        return ESP_ERR_NOT_SUPPORTED;
    }

    esp_err_t ret = panel_ready(dev);
    if (ret != ESP_OK) {
        return ret;
    }

    const epd_wave_t *wave = &dev->panel->wave[mode];
    const epd_mode_ops_t *mops = &epd_mode_ops[mode];

    const uint8_t *bw_plane;
    const uint8_t *red_plane;

    epd_probe_meta(wave);
    epd_probe_lap_begin();

    if (!mops->pre_display(dev, &bw_plane, &red_plane)) {
        if (wait) {
            ret = wait_pending(dev);
            if (ret != ESP_OK) {
                return ret;
            }
        }
        if (more != NULL) {
            *more = refresh_more(dev);
        }
        return ESP_OK;
    }
    epd_probe_lap(EPD_PROBE_STAGE_MASK);

    ret = wait_pending(dev);
    if (ret != ESP_OK) {
        return ret;
    }
    epd_probe_lap(EPD_PROBE_STAGE_ACTIVATE);

    ret = ensure_mode(dev, mode);
    if (ret != ESP_OK) {
        return panel_fail(dev, ret);
    }

    ret = write_planes(dev, bw_plane, red_plane);
    if (ret != ESP_OK) {
        return panel_fail(dev, ret);
    }
    epd_probe_lap(EPD_PROBE_STAGE_PLANE);

    epd_probe_combo(red_plane, bw_plane, dev->fb_size);
    epd_probe_lap_prepare();

    epd_probe_begin();
    ret = dev->ops->refresh(dev, wave);
    if (ret != ESP_OK) {
        epd_probe_end();
        return panel_fail(dev, ret);
    }
    dev->refresh_pending = true;
    epd_probe_lap(EPD_PROBE_STAGE_ACTIVATE);
    mops->post_display(dev);
    epd_probe_lap(EPD_PROBE_STAGE_BUDGET);

    if (wait) {
        ret = wait_pending(dev);
        if (ret != ESP_OK) {
            epd_probe_end();
            return ret;
        }
        epd_probe_lap(EPD_PROBE_STAGE_ACTIVATE);
    }
    epd_probe_end();
    EPD_PROBE_INC(refresh);

    if (more != NULL) {
        *more = refresh_more(dev);
    }
    return ESP_OK;
}

/* ── 校准与查询 ───────────────────────────────────────────────── */

esp_err_t epd_calib_push(epd_device_t *dev, const uint8_t *black_mask,
                         const uint8_t *white_mask)
{
    if (dev == NULL || !dev->initialized || black_mask == NULL || white_mask == NULL) {
        EPD_PROBE_INC(invalid_arg);
        return ESP_ERR_INVALID_ARG;
    }

    if (!wave_supported(&dev->panel->wave[EPD_REFRESH_PARTIAL], EPD_REFRESH_PARTIAL)) {
        return ESP_ERR_NOT_SUPPORTED;
    }

    for (size_t i = 0; i < dev->fb_size; i++) {
        if ((black_mask[i] & white_mask[i]) != 0u) {
            EPD_PROBE_INC(invalid_arg);
            return ESP_ERR_INVALID_ARG;
        }
    }

    esp_err_t ret = panel_ready(dev);
    if (ret != ESP_OK) {
        return ret;
    }
    ret = wait_pending(dev);
    if (ret != ESP_OK) {
        return ret;
    }

    const epd_wave_t *wave = &dev->panel->wave[EPD_REFRESH_PARTIAL];
    ret = ensure_mode(dev, EPD_REFRESH_PARTIAL);
    if (ret != ESP_OK) {
        return panel_fail(dev, ret);
    }

    ret = write_planes(dev, white_mask, black_mask);
    if (ret != ESP_OK) {
        return panel_fail(dev, ret);
    }

    ret = dev->ops->refresh(dev, wave);
    if (ret != ESP_OK) {
        return panel_fail(dev, ret);
    }
    dev->refresh_pending = true;
    return wait_pending(dev);
}

uint32_t epd_partial_changes(const epd_device_t *dev)
{
    return dev != NULL ? dev->partial_changes : 0u;
}

/* ── 面板查询 ─────────────────────────────────────────────────── */

const epd_panel_desc_t *epd_panel_find(const char *name)
{
    return epd_registry_panel_find(name);
}
