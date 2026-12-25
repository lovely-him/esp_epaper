/**
 * @file epaper_mode.c
 * @brief 刷新模式钩子：显示前算出两个 RAM 平面，显示后回写状态。
 *
 * 文件按刷新流程分区：
 *   1. 公共工具与状态同步（FULL / PARTIAL / OTP 共用）
 *   2. FULL / FULL_OTP 钩子
 *   3. PARTIAL 逐帧状态机与白维护
 *   4. PARTIAL_OTP 钩子
 *   5. 模式分发表
 */

#include "epaper_mode.h"

#include <string.h>

#include "epd_device.h"

/* ── 公共工具与状态同步 ───────────────────────────────────────── */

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

/** 一个 2bpp 字节（4 像素）→ 4 位 1bpp 半字节（level >= L 为 1） */
static inline unsigned level_nibble(uint8_t b)
{
    return ((unsigned)(b & 0x80u) >> 4) | ((unsigned)(b & 0x20u) >> 3) |
           ((unsigned)(b & 0x08u) >> 2) | ((unsigned)(b & 0x02u) >> 1);
}

/** 2bpp 行 → 1bpp 二值投影（level >= L 为白） */
static void level_to_bin(const epd_device_t *dev, uint8_t *bin)
{
    const unsigned width = dev->panel->width;
    const unsigned height = dev->panel->height;
    const unsigned stride_level = dev->stride_level;
    const unsigned stride = dev->stride;

    for (unsigned y = 0; y < height; y++) {
        const uint8_t *src = dev->framebuffer + (size_t)y * stride_level;
        uint8_t *dst = bin + (size_t)y * stride;

        for (unsigned i = 0; i < stride_level; i += 2u) {
            const unsigned hi = level_nibble(src[i]);
            const unsigned lo = (i + 1u < stride_level) ? level_nibble(src[i + 1u]) : 0u;
            dst[i >> 1] = (uint8_t)((hi << 4) | lo);
        }
    }
    if ((width & 7u) != 0u) {
        const uint8_t tail = (uint8_t)(0xFFu << (8u - (width & 7u)));
        for (size_t i = stride - 1u; i < dev->fb_size; i += stride) {
            bin[i] &= tail;
        }
    }
}

/**
 * 用已写入控制器的 1bpp 平面重建二值像素状态、目标快照与稳定白缓存，并复位 PARTIAL 状态。
 * 只读 mask_white 快照，不读 framebuffer：异步刷新延迟到下一次调用结算时，画布可能已被改写。
 */
static void sync_binary_state(epd_device_t *dev)
{
    const unsigned width = dev->panel->width;
    const unsigned height = dev->panel->height;
    const unsigned stride_level = dev->stride_level;
    const unsigned stride = dev->stride;

    for (unsigned y = 0; y < height; y++) {
        const uint8_t *plane = dev->mask_white + (size_t)y * stride;
        epd_pixel_state_t *p = dev->pixel + (size_t)y * width;
        uint8_t *seen = dev->target_cache + (size_t)y * stride_level;
        uint8_t *sw = dev->settled_white + (size_t)y * stride;

        memset(seen, 0, stride_level);
        memset(sw, 0, stride);
        for (unsigned x = 0; x < width; x++) {
            const uint8_t bit = (uint8_t)(0x80u >> (x & 7u));
            const bool white = (plane[x >> 3] & bit) != 0u;
            const unsigned tgt = white ? EPD_LEVEL_W : EPD_LEVEL_K;
            p[x].level = (uint8_t)(tgt * EPD_LEVEL_STEP);
            p[x].flags = epd_state_flags(tgt, 0);
            if (white) {
                seen[x >> 2] |= (uint8_t)(3u << (6u - 2u * (x & 3u)));
                sw[x >> 3] |= bit;
            }
        }
    }
    memset(dev->mask_black, 0, dev->fb_size);
    memset(dev->mask_white, 0, dev->fb_size);
    dev->drive_state = EPD_DRIVE_IDLE;
    dev->maint_ticks = 0u;
}

/* ── FULL / FULL_OTP：双向推到饱和，一次到位 ─────────────────── */

static bool full_pre_display(epd_device_t *dev, const uint8_t **bw, const uint8_t **red)
{
    level_to_bin(dev, dev->mask_white);
    dev->canvas_dirty = false;
    *bw = dev->mask_white;
    *red = dev->mask_white;
    return true;
}

static void full_post_display(epd_device_t *dev)
{
    sync_binary_state(dev);
    dev->partial_changes = 0u;
}

/* ── PARTIAL：统一 4 档单向逐帧推进 ───────────────────────────── */

/* 剂量折算与白维护辅助 */

static unsigned dose_budget(const epd_device_t *dev, unsigned level, unsigned tgt)
{
    const unsigned low = level / EPD_LEVEL_STEP;
    const unsigned frac = level % EPD_LEVEL_STEP;
    const unsigned high = low < EPD_LEVEL_COUNT - 1u ? low + 1u : low;
    const unsigned scaled = dev->panel->dose[low][tgt] * (EPD_LEVEL_STEP - frac) +
                            dev->panel->dose[high][tgt] * frac;
    return (scaled + EPD_LEVEL_STEP - 1u) / EPD_LEVEL_STEP;
}

/** 将稳定白缓存 OR 进白维护掩码（不修改像素状态） */
static bool partial_mark_white(epd_device_t *dev)
{
    bool any = false;

    for (size_t i = 0; i < dev->fb_size; i++) {
        const uint8_t w = dev->settled_white[i];
        if (w != 0u) {
            dev->mask_white[i] |= w;
            any = true;
        }
    }
    return any;
}

/** 处理一个 2bpp 字节内的目标变化，更新像素状态与两个掩码 */
static void partial_diff_2bpp_byte(epd_device_t *dev, unsigned bx, uint8_t diff, uint8_t val,
                                   epd_pixel_state_t *p, uint8_t *mb, uint8_t *mw,
                                   uint8_t *sw, bool *active, uint32_t *frame_changed)
{
    const unsigned width = dev->panel->width;

    for (unsigned k = 0; k < 4u; k++) {
        const unsigned shift = 6u - 2u * k;
        if (((diff >> shift) & 3u) == 0u) {
            continue;
        }
        const unsigned x = bx * 4u + k;
        if (x >= width) {
            continue;
        }
        epd_pixel_state_t *s = &p[x];
        const unsigned tgt = (unsigned)((val >> shift) & 3u);
        const int goal = (int)tgt * (int)EPD_LEVEL_STEP;
        const unsigned rem = goal != (int)s->level ? dose_budget(dev, s->level, tgt) : 0u;
        s->flags = epd_state_flags(tgt, rem);

        const uint8_t bit = (uint8_t)(0x80u >> (x & 7u));
        mb[x >> 3] &= (uint8_t)~bit;
        mw[x >> 3] &= (uint8_t)~bit;
        sw[x >> 3] &= (uint8_t)~bit;
        if ((int)s->level != goal) {
            if (goal > (int)s->level) {
                mw[x >> 3] |= bit;
            } else {
                mb[x >> 3] |= bit;
            }
            *active = true;
        } else if (tgt == EPD_LEVEL_W) {
            sw[x >> 3] |= bit;
        }
        (*frame_changed)++;
    }
}

/* PARTIAL 显示前：差异扫描 → 白维护合并 → 状态机选帧 */
static bool partial_pre_display(epd_device_t *dev, const uint8_t **bw, const uint8_t **red)
{
    const unsigned width = dev->panel->width;
    const unsigned height = dev->panel->height;
    const unsigned stride = dev->stride;
    const unsigned stride_level = dev->stride_level;
    bool active = (dev->drive_state == EPD_DRIVE_ACTIVE ||
                   dev->drive_state == EPD_DRIVE_ACTIVE_MAINT);

    if (dev->canvas_dirty) {
        dev->canvas_dirty = false;
        uint32_t frame_changed = 0;

        for (unsigned y = 0; y < height; y++) {
            const uint8_t *row = dev->framebuffer + (size_t)y * stride_level;
            uint8_t *seen = dev->target_cache + (size_t)y * stride_level;
            epd_pixel_state_t *p = dev->pixel + (size_t)y * width;
            uint8_t *mb = dev->mask_black + (size_t)y * stride;
            uint8_t *mw = dev->mask_white + (size_t)y * stride;
            uint8_t *sw = dev->settled_white + (size_t)y * stride;

            unsigned bx = 0;
            while (bx + 4u <= stride_level) {
                const uint8_t d0 = (uint8_t)(row[bx] ^ seen[bx]);
                const uint8_t d1 = (uint8_t)(row[bx + 1u] ^ seen[bx + 1u]);
                const uint8_t d2 = (uint8_t)(row[bx + 2u] ^ seen[bx + 2u]);
                const uint8_t d3 = (uint8_t)(row[bx + 3u] ^ seen[bx + 3u]);
                if ((d0 | d1 | d2 | d3) != 0u) {
                    if (d0 != 0u) {
                        seen[bx] = row[bx];
                        partial_diff_2bpp_byte(dev, bx, d0, row[bx], p, mb, mw, sw, &active,
                                               &frame_changed);
                    }
                    if (d1 != 0u) {
                        seen[bx + 1u] = row[bx + 1u];
                        partial_diff_2bpp_byte(dev, bx + 1u, d1, row[bx + 1u], p, mb, mw, sw,
                                               &active, &frame_changed);
                    }
                    if (d2 != 0u) {
                        seen[bx + 2u] = row[bx + 2u];
                        partial_diff_2bpp_byte(dev, bx + 2u, d2, row[bx + 2u], p, mb, mw, sw,
                                               &active, &frame_changed);
                    }
                    if (d3 != 0u) {
                        seen[bx + 3u] = row[bx + 3u];
                        partial_diff_2bpp_byte(dev, bx + 3u, d3, row[bx + 3u], p, mb, mw, sw,
                                               &active, &frame_changed);
                    }
                }
                bx += 4u;
            }
            for (; bx < stride_level; bx++) {
                const uint8_t diff = (uint8_t)(row[bx] ^ seen[bx]);
                if (diff != 0u) {
                    seen[bx] = row[bx];
                    partial_diff_2bpp_byte(dev, bx, diff, row[bx], p, mb, mw, sw, &active,
                                           &frame_changed);
                }
            }
        }
        partial_changes_add(dev, frame_changed);
    }

    bool has_frame = false;

    if (active) {
        if (dev->maint_ticks >= (uint8_t)EPD_WHITE_MAINT_THRESHOLD) {
            (void)partial_mark_white(dev);
            dev->maint_ticks = 0u;
            dev->drive_state = EPD_DRIVE_ACTIVE_MAINT;
        } else {
            dev->drive_state = EPD_DRIVE_ACTIVE;
        }
        has_frame = true;
    } else if (dev->drive_state == EPD_DRIVE_MAINT_PENDING) {
        if (partial_mark_white(dev)) {
            dev->maint_ticks = 0u;
        } else {
            dev->drive_state = EPD_DRIVE_IDLE;
        }
        has_frame = true;
    } else if (dev->drive_state == EPD_DRIVE_HOLD_PENDING) {
        dev->drive_state = EPD_DRIVE_IDLE;
        has_frame = true;
    }

    if (has_frame) {
        *bw = dev->mask_white;
        *red = dev->mask_black;
    }
    return has_frame;
}

/* PARTIAL 显示后：按掩码结算像素电平并推进状态机 */
/** 结算一个掩码字节内的所有置位像素 */
static void partial_post_mask_byte(unsigned i, epd_pixel_state_t *p, uint8_t *mb,
                                   uint8_t *mw, uint8_t *sw, bool *any_remaining)
{
    unsigned bits = mb[i] | mw[i];

    while (bits != 0u) {
        const unsigned k = (unsigned)__builtin_ctz(bits);
        bits &= bits - 1u;
        const unsigned x = i * 8u + 7u - k;
        epd_pixel_state_t *s = &p[x];
        const unsigned tgt = epd_state_target(s->flags);
        const int goal = (int)tgt * (int)EPD_LEVEL_STEP;
        const uint8_t clear = (uint8_t)~(1u << k);

        if ((int)s->level == goal) {
            mw[i] &= clear;
            continue;
        }

        const unsigned rem = epd_state_rem(s->flags);
        if (rem <= 1) {
            s->level = (uint8_t)goal;
            s->flags = epd_state_flags(tgt, 0);
            mb[i] &= clear;
            mw[i] &= clear;
            if (tgt == EPD_LEVEL_W) {
                sw[i] |= (uint8_t)(1u << k);
            } else {
                sw[i] &= clear;
            }
        } else {
            s->level =
                (uint8_t)((int)s->level + (goal - (int)s->level) / (int)rem);
            s->flags = epd_state_flags(tgt, rem - 1u);
            sw[i] &= clear;
            *any_remaining = true;
        }
    }
}

static void partial_post_display(epd_device_t *dev)
{
    const epd_drive_state_t state = dev->drive_state;
    const bool active_frame =
        (state == EPD_DRIVE_ACTIVE || state == EPD_DRIVE_ACTIVE_MAINT);
    const bool maint_merged = (state == EPD_DRIVE_ACTIVE_MAINT);
    bool any_remaining = false;

    if (state == EPD_DRIVE_MAINT_PENDING) {
        memset(dev->mask_white, 0, dev->fb_size);
        dev->drive_state = EPD_DRIVE_HOLD_PENDING;
        return;
    }

    const unsigned width = dev->panel->width;
    const unsigned height = dev->panel->height;
    const unsigned stride = dev->stride;

    for (unsigned y = 0; y < height; y++) {
        epd_pixel_state_t *p = dev->pixel + (size_t)y * width;
        uint8_t *mb = dev->mask_black + (size_t)y * stride;
        uint8_t *mw = dev->mask_white + (size_t)y * stride;
        uint8_t *sw = dev->settled_white + (size_t)y * stride;

        if (maint_merged) {
            for (unsigned i = 0; i < stride; i++) {
                mw[i] &= (uint8_t)~sw[i];
            }
        }
        unsigned i = 0;
        while (i + 4u <= stride) {
            const unsigned v = (unsigned)mb[i] | mw[i] | mb[i + 1u] | mw[i + 1u] |
                               mb[i + 2u] | mw[i + 2u] | mb[i + 3u] | mw[i + 3u];
            if (v != 0u) {
                for (unsigned j = 0; j < 4u; j++) {
                    if ((mb[i + j] | mw[i + j]) != 0u) {
                        partial_post_mask_byte(i + j, p, mb, mw, sw, &any_remaining);
                    }
                }
            }
            i += 4u;
        }
        for (; i < stride; i++) {
            if ((mb[i] | mw[i]) != 0u) {
                partial_post_mask_byte(i, p, mb, mw, sw, &any_remaining);
            }
        }
    }

    if (active_frame) {
        if (dev->maint_ticks < (uint8_t)EPD_WHITE_MAINT_THRESHOLD) {
            dev->maint_ticks++;
        }
        if (any_remaining) {
            dev->drive_state = EPD_DRIVE_ACTIVE;
        } else if (maint_merged) {
            dev->drive_state = EPD_DRIVE_HOLD_PENDING;
        } else {
            dev->drive_state = EPD_DRIVE_MAINT_PENDING;
        }
    }
}

/* ── PARTIAL_OTP：控制器 OTP Mode 2，0x24=当前帧、0x26=上一帧 ── */

static bool partial_otp_pre_display(epd_device_t *dev, const uint8_t **bw, const uint8_t **red)
{
    const unsigned width = dev->panel->width;
    const unsigned height = dev->panel->height;
    const unsigned stride = dev->stride;

    level_to_bin(dev, dev->mask_white);
    dev->canvas_dirty = false;
    memset(dev->mask_black, 0, dev->fb_size);
    dev->drive_state = EPD_DRIVE_IDLE;

    for (unsigned y = 0; y < height; y++) {
        const epd_pixel_state_t *p = dev->pixel + (size_t)y * width;
        uint8_t *old_row = dev->mask_black + (size_t)y * stride;

        for (unsigned x = 0; x < width; x++) {
            if (p[x].level >= (uint8_t)(EPD_LEVEL_L * EPD_LEVEL_STEP)) {
                old_row[x >> 3] |= (uint8_t)(0x80u >> (x & 7u));
            }
        }
    }

    uint32_t frame_changed = 0;
    for (size_t i = 0; i < dev->fb_size; i++) {
        frame_changed += (uint32_t)__builtin_popcount(
            (unsigned)(dev->mask_black[i] ^ dev->mask_white[i]));
    }

    partial_changes_add(dev, frame_changed);
    *bw = dev->mask_white;
    *red = dev->mask_black;
    return true;
}

static void partial_otp_post_display(epd_device_t *dev)
{
    sync_binary_state(dev);
}

/* ── 分发表 ─────────────────────────────────────────────────── */

const epd_mode_ops_t epd_mode_ops[EPD_REFRESH_MODE_COUNT] = {
    [EPD_REFRESH_FULL] = {.pre_display = full_pre_display, .post_display = full_post_display},
    [EPD_REFRESH_FULL_OTP] = {.pre_display = full_pre_display, .post_display = full_post_display},
    [EPD_REFRESH_PARTIAL] = {.pre_display = partial_pre_display,
                             .post_display = partial_post_display},
    [EPD_REFRESH_PARTIAL_OTP] = {.pre_display = partial_otp_pre_display,
                                 .post_display = partial_otp_post_display},
};
