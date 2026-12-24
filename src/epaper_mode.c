/**
 * @file epaper_mode.c
 * @brief 三种刷新模式的钩子：显示前算出两个 RAM 平面，显示后回写状态。
 */

#include "epaper_mode.h"

#include <string.h>

#include "epd_device.h"

#if CONFIG_EPAPER_ENABLE_PARTIAL || CONFIG_EPAPER_ENABLE_GRAY
/** 把本帧变化像素数饱和累加到设备计数器 */
static void partial_changes_add(epd_device_t *dev, uint32_t frame_changed)
{
    if (frame_changed == 0u) {
        return;
    }
    if (UINT32_MAX - dev->partial_changes < frame_changed) {
        dev->partial_changes = UINT32_MAX;
    } else {
        dev->partial_changes += frame_changed;
    }
}

/**
 * @param active 本帧是否有像素要推
 * @return false = 本帧无事可做（无像素且上一帧已封口）
 */
static bool step_state(epd_device_t *dev, bool active)
{
    if (active) {
        dev->drive_state = EPD_DRIVE_ACTIVE;
        return true;
    } else {
        if (dev->drive_state == EPD_DRIVE_IDLE) {
            return false;
        } else {
            dev->drive_state = EPD_DRIVE_IDLE;
            return true;
        }
    }
}
#endif

#if CONFIG_EPAPER_ENABLE_GRAY
/* 4 个 1bpp 像素（高位=左）→ 4 个 2bpp 像素（只有 00 / 11） */
static const uint8_t k_expand4[16] = {
    0x00, 0x03, 0x0C, 0x0F, 0x30, 0x33, 0x3C, 0x3F,
    0xC0, 0xC3, 0xCC, 0xCF, 0xF0, 0xF3, 0xFC, 0xFF,
};

/** 1bpp 行 → 2bpp（0=K / 3=W） */
static void bin_to_gray(const epd_device_t *dev, const uint8_t *bin, uint8_t *gray)
{
    const epd_panel_desc_t *pd = dev->panel;
    const bool aligned = (pd->width & 7u) == 0u;

    for (uint16_t y = 0; y < pd->height; y++) {
        const uint8_t *src = bin + (size_t)y * dev->stride;
        uint8_t *dst = gray + (size_t)y * dev->stride_gray;

        if (aligned) {
            for (uint16_t i = 0; i < dev->stride; i++) {
                dst[2u * i] = k_expand4[(src[i] >> 4) & 0x0Fu];
                dst[2u * i + 1u] = k_expand4[src[i] & 0x0Fu];
            }
        } else {
            memset(dst, 0, dev->stride_gray);
            for (uint16_t x = 0; x < pd->width; x++) {
                if ((src[x >> 3] & (0x80u >> (x & 7u))) != 0) {
                    dst[x >> 2] |= (uint8_t)(3u << (6u - 2u * (x & 3u)));
                }
            }
        }
    }
}

/** 一个 2bpp 字节（4 像素）→ 4 位 1bpp 半字节（level >= L 为 1） */
static inline unsigned gray_nibble(uint8_t b)
{
    return ((unsigned)(b & 0x80u) >> 4) | ((unsigned)(b & 0x20u) >> 3) |
           ((unsigned)(b & 0x08u) >> 2) | ((unsigned)(b & 0x02u) >> 1);
}

/** 2bpp 行 → 1bpp 二值投影（level >= L 为白） */
static void gray_to_bin(const epd_device_t *dev, const uint8_t *gray, uint8_t *bin)
{
    const epd_panel_desc_t *pd = dev->panel;
    const bool aligned = (pd->width & 7u) == 0u;

    for (uint16_t y = 0; y < pd->height; y++) {
        const uint8_t *src = gray + (size_t)y * dev->stride_gray;
        uint8_t *dst = bin + (size_t)y * dev->stride;

        if (aligned) {
            for (uint16_t i = 0; i < dev->stride; i++) {
                dst[i] = (uint8_t)((gray_nibble(src[2u * i]) << 4) |
                                   gray_nibble(src[2u * i + 1u]));
            }
        } else {
            memset(dst, 0, dev->stride);
            for (uint16_t x = 0; x < pd->width; x++) {
                const unsigned level = (src[x >> 2] >> (6u - 2u * (x & 3u))) & 0x03u;
                if (level >= EPD_GRAY_L) {
                    dst[x >> 3] |= (uint8_t)(0x80u >> (x & 7u));
                }
            }
        }
    }
}

static void canvas_to_gray(epd_device_t *dev)
{
    if (dev->canvas == EPD_CANVAS_BIN) {
        bin_to_gray(dev, dev->fb_bin, dev->framebuffer);
        dev->canvas = EPD_CANVAS_BOTH;
    }
}

static void canvas_to_bin(epd_device_t *dev)
{
    if (dev->canvas == EPD_CANVAS_GRAY) {
        gray_to_bin(dev, dev->framebuffer, dev->fb_bin);
        dev->canvas = EPD_CANVAS_BOTH;
    }
}
#endif /* CONFIG_EPAPER_ENABLE_GRAY */

/* ── FULL：双向推到饱和，一次到位 ─────────────────────────────── */

static bool full_pre_display(epd_device_t *dev, const uint8_t **bw, const uint8_t **red)
{
#if CONFIG_EPAPER_ENABLE_GRAY
    canvas_to_bin(dev);
#endif
    *bw = dev->fb_bin;
    *red = dev->fb_bin;
    return true;
}

static void full_post_display(epd_device_t *dev)
{
#if CONFIG_EPAPER_ENABLE_PARTIAL || CONFIG_EPAPER_ENABLE_GRAY
    memset(dev->mask_black, 0, dev->fb_size);
    memset(dev->mask_white, 0, dev->fb_size);
    memcpy(dev->prev, dev->fb_bin, dev->fb_size);
    dev->drive_state = EPD_DRIVE_IDLE;
    dev->partial_changes = 0u;
#endif
#if CONFIG_EPAPER_ENABLE_PARTIAL
    memset(dev->drive_counters, 0,
           (size_t)EPD_DRIVE_PLANES * dev->drive_words * sizeof(uint32_t));
#endif
#if CONFIG_EPAPER_ENABLE_GRAY
    dev->gray.seeded = false;
#endif
#if !CONFIG_EPAPER_ENABLE_PARTIAL && !CONFIG_EPAPER_ENABLE_GRAY
    (void)dev;
#endif
}

#if CONFIG_EPAPER_ENABLE_PARTIAL
/* ── PARTIAL：单向逐帧推向目标（K/W 两档） ───────────────────── */

/**
 * 由 `prev` 与目标帧算出 partial 掩码。
 *
 * @return 本帧是否有像素需要驱动；上一帧遗留的配额仍留在掩码里，
 *         所以状态为 `EPD_DRIVE_ACTIVE` 时同样返回真。
 */
static bool partial_build_masks(epd_device_t *dev)
{
    const size_t words = dev->drive_words;
    const uint32_t *fb = (const uint32_t *)dev->fb_bin;
    const uint32_t *pv = (const uint32_t *)dev->prev;
    uint32_t *mb = (uint32_t *)dev->mask_black;
    uint32_t *mw = (uint32_t *)dev->mask_white;
    bool any = false;
    uint32_t frame_changed = 0;

    for (size_t i = 0; i < words; i++) {
        const uint32_t next = fb[i];
        const uint32_t changed = next ^ pv[i];
        if (changed == 0) {
            continue;
        }
        frame_changed += (uint32_t)__builtin_popcount(changed);

        const uint32_t to_black = changed & ~next;
        const uint32_t to_white = changed & next;
        uint32_t active = 0;

        for (size_t plane = 0; plane < EPD_DRIVE_PLANES; plane++) {
            uint32_t *cell = &dev->drive_counters[plane * words + i];
            const uint32_t set =
                (((EPD_DRIVE_PULSES_BLACK >> plane) & 1u) ? to_black : 0u) |
                (((EPD_DRIVE_PULSES_WHITE >> plane) & 1u) ? to_white : 0u);
            *cell = (*cell & ~changed) | set;
            active |= *cell;
        }

        mb[i] = active & ~next;
        mw[i] = active & next;
        any = any || (active != 0);
    }

    partial_changes_add(dev, frame_changed);
    return any || (dev->drive_state == EPD_DRIVE_ACTIVE);
}

/**
 * 每完成一次刷新，把本次实际驱动的像素计数器各减 1。
 *
 * 掩码必须跟着计数器一起缩小：已经推完的像素若留在掩码里，
 * 下一帧会再次参与减法，把 0 借位回绕成大值。
 */
static void partial_budget_deliver(epd_device_t *dev)
{
    const size_t words = dev->drive_words;
    const uint32_t *fb = (const uint32_t *)dev->fb_bin;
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
            const uint32_t now = old ^ borrow;
            *cell = now;
            borrow &= ~old;
            active |= now;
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

static bool partial_pre_display(epd_device_t *dev, const uint8_t **bw, const uint8_t **red)
{
#if CONFIG_EPAPER_ENABLE_GRAY
    canvas_to_bin(dev);
#endif
    if (!step_state(dev, partial_build_masks(dev))) {
        return false;
    }
    *bw = dev->mask_white;
    *red = dev->mask_black;
    return true;
}

static void partial_post_display(epd_device_t *dev)
{
    partial_budget_deliver(dev);
#if CONFIG_EPAPER_ENABLE_GRAY
    dev->gray.seeded = false;
#endif
    memcpy(dev->prev, dev->fb_bin, dev->fb_size);
}

/* ── PARTIAL_OTP：控制器 OTP Mode 2，0x24=当前帧、0x26=上一帧 ── */

static bool partial_otp_pre_display(epd_device_t *dev, const uint8_t **bw, const uint8_t **red)
{
#if CONFIG_EPAPER_ENABLE_GRAY
    canvas_to_bin(dev);
#endif
    const uint32_t *fb = (const uint32_t *)dev->fb_bin;
    const uint32_t *pv = (const uint32_t *)dev->prev;
    uint32_t frame_changed = 0;

    for (size_t i = 0; i < dev->drive_words; i++) {
        const uint32_t diff = fb[i] ^ pv[i];
        if (diff != 0u) {
            frame_changed += (uint32_t)__builtin_popcount(diff);
        }
    }
    partial_changes_add(dev, frame_changed);
    if (frame_changed == 0u) {
        return false;
    }
    *bw = dev->fb_bin;
    *red = dev->prev;
    return true;
}

static void partial_otp_post_display(epd_device_t *dev)
{
    dev->drive_state = EPD_DRIVE_IDLE;
#if CONFIG_EPAPER_ENABLE_GRAY
    dev->gray.seeded = false;
#endif
    memcpy(dev->prev, dev->fb_bin, dev->fb_size);
}
#endif /* CONFIG_EPAPER_ENABLE_PARTIAL */

#if CONFIG_EPAPER_ENABLE_GRAY
/* ── GRAY：单向逐帧推向目标（K/D/L/W 四档） ──────────────────── */

/** 档位之间的 level 跨度：K=0 D=64 L=128 W=192 */
#define GRAY_LEVEL_STEP 64u

static inline unsigned gray_target(const epd_gray_pixel_t *p)
{
    return (p->flags >> 4) & 0x03u;
}

static inline unsigned gray_remaining(const epd_gray_pixel_t *p)
{
    return p->flags & 0x0Fu;
}

/**
 * 从 `level` 到 `tgt` 档还要几个脉冲。
 *
 * `level` 落在两档之间时按小数位在 `dose[low][tgt]` 与 `dose[high][tgt]` 间插值，
 * 这样转移被打断（像素停在半路）后重定目标也能算对剂量。
 */
static unsigned gray_budget(const epd_device_t *dev, unsigned level, unsigned tgt)
{
    const unsigned low = level / GRAY_LEVEL_STEP;
    const unsigned frac = level % GRAY_LEVEL_STEP;
    const unsigned high = low < EPD_GRAY_SHADE_COUNT - 1u ? low + 1u : low;
    const unsigned scaled = dev->panel->gray_dose[low][tgt] * (GRAY_LEVEL_STEP - frac) +
                            dev->panel->gray_dose[high][tgt] * frac;
    return (scaled + GRAY_LEVEL_STEP - 1u) / GRAY_LEVEL_STEP;
}

static void gray_seed(epd_device_t *dev)
{
    const epd_panel_desc_t *pd = dev->panel;
    epd_gray_t *g = &dev->gray;

    for (uint16_t y = 0; y < pd->height; y++) {
        const uint8_t *row = dev->prev + (size_t)y * dev->stride;
        uint8_t *target_row = g->prev_target + (size_t)y * dev->stride_gray;
        epd_gray_pixel_t *p = g->pixel + (size_t)y * pd->width;

        memset(target_row, 0, dev->stride_gray);
        for (uint16_t x = 0; x < pd->width; x++) {
            const bool white = (row[x >> 3] & (0x80u >> (x & 7u))) != 0;
            const unsigned shade = white ? 3u : 0u;
            p[x].level = (uint8_t)(shade * GRAY_LEVEL_STEP);
            p[x].flags = (uint8_t)(shade << 4);
            if (shade != 0u) {
                target_row[x >> 2] |= (uint8_t)(3u << (6u - 2u * (x & 3u)));
            }
        }
    }
    memset(g->active, 0, dev->fb_size);
    dev->drive_state = EPD_DRIVE_IDLE;
    g->pending = 0;
    g->seeded = true;
}

static uint32_t gray_prepare(epd_device_t *dev)
{
    const epd_panel_desc_t *pd = dev->panel;
    epd_gray_t *g = &dev->gray;
    uint32_t frame_changed = 0;

    /* 重定向：只扫目标图像变过的行 */
    for (uint16_t y = 0; y < pd->height; y++) {
        const uint8_t *row = dev->framebuffer + (size_t)y * dev->stride_gray;
        uint8_t *prev_row = g->prev_target + (size_t)y * dev->stride_gray;
        if (memcmp(prev_row, row, dev->stride_gray) == 0) {
            continue;
        }

        uint8_t *active_row = g->active + (size_t)y * dev->stride;
        epd_gray_pixel_t *p = g->pixel + (size_t)y * pd->width;
        for (uint16_t x = 0; x < pd->width; x++) {
            const unsigned tgt = (row[x >> 2] >> (6u - 2u * (x & 3u))) & 0x03u;
            if (tgt == gray_target(&p[x])) {
                continue;
            }
            frame_changed++;
            p[x].flags = (uint8_t)((tgt << 4) | gray_budget(dev, p[x].level, tgt));
            const uint8_t bit = (uint8_t)(0x80u >> (x & 7u));
            if (gray_remaining(&p[x]) != 0) {
                active_row[x >> 3] |= bit;
            } else {
                active_row[x >> 3] &= (uint8_t)~bit;
            }
        }
        memcpy(prev_row, row, dev->stride_gray);
    }

    /* 掩码：只走 active 位图里置位的像素 */
    memset(dev->mask_black, 0, dev->fb_size);
    memset(dev->mask_white, 0, dev->fb_size);
    uint32_t active = 0;
    for (uint16_t y = 0; y < pd->height; y++) {
        const uint8_t *active_row = g->active + (size_t)y * dev->stride;
        uint8_t *mb = dev->mask_black + (size_t)y * dev->stride;
        uint8_t *mw = dev->mask_white + (size_t)y * dev->stride;
        const epd_gray_pixel_t *p = g->pixel + (size_t)y * pd->width;

        for (uint16_t i = 0; i < dev->stride; i++) {
            unsigned bits = active_row[i];
            if (bits == 0u) {
                continue;
            }
            const unsigned x0 = (unsigned)i * 8u;
            while (bits != 0u) {
                const unsigned k = (unsigned)__builtin_ctz(bits);
                bits &= bits - 1u;
                const unsigned x = x0 + (7u - k);
                if (x >= pd->width) {
                    continue;
                }
                const uint8_t bit = (uint8_t)(0x80u >> (x & 7u));
                if (gray_target(&p[x]) * GRAY_LEVEL_STEP > p[x].level) {
                    mw[i] |= bit;
                } else {
                    mb[i] |= bit;
                }
                active++;
            }
        }
    }

    g->pending = active;
    partial_changes_add(dev, frame_changed);
    return active;
}

static void gray_complete(epd_device_t *dev)
{
    const epd_panel_desc_t *pd = dev->panel;
    epd_gray_t *g = &dev->gray;

    for (uint16_t y = 0; y < pd->height; y++) {
        uint8_t *active_row = g->active + (size_t)y * dev->stride;
        epd_gray_pixel_t *p = g->pixel + (size_t)y * pd->width;

        for (uint16_t i = 0; i < dev->stride; i++) {
            unsigned bits = active_row[i];
            if (bits == 0u) {
                continue;
            }
            const unsigned x0 = (unsigned)i * 8u;
            while (bits != 0u) {
                const unsigned k = (unsigned)__builtin_ctz(bits);
                bits &= bits - 1u;
                const unsigned x = x0 + (7u - k);
                if (x >= pd->width) {
                    continue;
                }
                const unsigned tgt = gray_target(&p[x]);
                unsigned remaining = gray_remaining(&p[x]);
                const int goal = (int)(tgt * GRAY_LEVEL_STEP);
                const int cur = (int)p[x].level;

                p[x].level =
                    (uint8_t)(remaining <= 1u ? goal : cur + (goal - cur) / (int)remaining);
                remaining--;
                p[x].flags = (uint8_t)((tgt << 4) | remaining);
                if (remaining == 0u) {
                    active_row[i] &= (uint8_t)~(0x80u >> (x & 7u));
                    g->pending--;
                }
            }
        }
    }

    if (dev->drive_state == EPD_DRIVE_ACTIVE) {
        dev->drive_state = g->pending != 0u ? EPD_DRIVE_ACTIVE : EPD_DRIVE_HOLD_PENDING;
    }
}

static bool gray_pre_display(epd_device_t *dev, const uint8_t **bw, const uint8_t **red)
{
    canvas_to_gray(dev);
    if (!dev->gray.seeded) {
        gray_seed(dev);
    }
    if (!step_state(dev, gray_prepare(dev) != 0u)) {
        return false;
    }
    *bw = dev->mask_white;
    *red = dev->mask_black;
    return true;
}

static void gray_post_display(epd_device_t *dev)
{
    gray_complete(dev);
    /* 只物化了 2bpp 时 fb_bin 是旧内容，不能进快照 */
    if (dev->canvas != EPD_CANVAS_GRAY) {
        memcpy(dev->prev, dev->fb_bin, dev->fb_size);
    }
}
#endif /* CONFIG_EPAPER_ENABLE_GRAY */

/* ── 分发表 ─────────────────────────────────────────────────── */

const epd_mode_ops_t epd_mode_ops[EPD_REFRESH_MODE_COUNT] = {
    [EPD_REFRESH_FULL] = {.pre_display = full_pre_display, .post_display = full_post_display},
    [EPD_REFRESH_FULL_OTP] = {.pre_display = full_pre_display, .post_display = full_post_display},
#if CONFIG_EPAPER_ENABLE_PARTIAL
    [EPD_REFRESH_PARTIAL] = {.pre_display = partial_pre_display,
                             .post_display = partial_post_display},
    [EPD_REFRESH_PARTIAL_OTP] = {.pre_display = partial_otp_pre_display,
                                 .post_display = partial_otp_post_display},
#endif
#if CONFIG_EPAPER_ENABLE_GRAY
    [EPD_REFRESH_GRAY] = {.pre_display = gray_pre_display, .post_display = gray_post_display},
#endif
};
