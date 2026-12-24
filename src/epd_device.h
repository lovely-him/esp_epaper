/**
 * @file epd_device.h
 * @brief 设备内部结构与控制器操作表。
 *
 * 唯一被多层共用的私有头：控制器填写 `ops`，快刷层与编排层通过 `ops` 调用，
 * 三方必须看到同一份定义。
 *
 * 对外只暴露不完整类型 `epd_device_t`（见 `include/epaper.h`），
 * 因此 SPI 句柄与引脚不会泄漏到公开 API。
 */

#ifndef _EPD_DEVICE_H_
#define _EPD_DEVICE_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#include "sdkconfig.h"

#include "epaper_config.h"
#include "epaper_panel.h"

#include "epaper_spi.h"

typedef struct epd_device epd_device_t;

#if CONFIG_EPAPER_ENABLE_PARTIAL
/** 快刷驱动计数器存储方式：每像素 n bit，拆成 n 个位平面，32 像素并行处理 */
#define EPD_DRIVE_PLANES 4

/** 白改黑时的计数器初值 */
#define EPD_DRIVE_PULSES_BLACK CONFIG_EPAPER_DRIVE_PULSES_BLACK

/** 黑改白时的计数器初值 */
#define EPD_DRIVE_PULSES_WHITE CONFIG_EPAPER_DRIVE_PULSES_WHITE
#endif /* CONFIG_EPAPER_ENABLE_PARTIAL */

/** 两个 RAM 平面。 */
typedef enum {
    EPD_PLANE_BW = 0,  /**< → 0x24 */
    EPD_PLANE_RED = 1, /**< → 0x26 */
} epd_plane_t;

#if CONFIG_EPAPER_ENABLE_PARTIAL || CONFIG_EPAPER_ENABLE_GRAY
/** 逐帧推进模式（PARTIAL / GRAY）的帧间状态。 */
typedef enum {
    EPD_DRIVE_IDLE = 0,     /**< 静止：无待驱动像素，且 HOLD 封口帧已送出 */
    EPD_DRIVE_ACTIVE,       /**< 仍有像素未推完 */
    EPD_DRIVE_HOLD_PENDING, /**< 已全部推完，下一帧要送 HOLD 封口帧 */
} epd_drive_state_t;
#endif

#if CONFIG_EPAPER_ENABLE_GRAY
/** 画布两个视图（2bpp `framebuffer` / 1bpp `fb_bin`）的同步状态。 */
typedef enum {
    EPD_CANVAS_BIN = 0, /**< 只有 `fb_bin` 有效（刚画过 1bpp） */
    EPD_CANVAS_GRAY,    /**< 只有 `framebuffer` 有效（刚画过 2bpp） */
    EPD_CANVAS_BOTH,    /**< 两者都有效且一致 */
} epd_canvas_state_t;

/** 每像素灰度状态，2 字节 */
typedef struct {
    uint8_t level; /**< 0..192：当前电平，K=0 / D=64 / L=128 / W=192 */
    uint8_t flags; /**< bit3..0 = remaining；bit5..4 = target 档 */
} epd_gray_pixel_t;

/** 灰度模式状态（像素数据见 `epd_gray_pixel_t`）。 */
typedef struct {
    epd_gray_pixel_t *pixel; /**< width * height 个，epd_init 分配 */
    uint8_t *active;         /**< 1bpp 位图：remaining > 0 的像素，长度 fb_size */
    uint8_t *prev_target;    /**< 上一次处理的目标图像（2bpp）副本，脏行比较用，长度 gray_size */
    uint32_t pending;        /**< 尚未落定的像素数 */
    bool seeded;             /**< pixel[] 与屏上状态一致；二值刷新后为 false */
} epd_gray_t;
#endif /* CONFIG_EPAPER_ENABLE_GRAY */

/** 控制器操作表。 */
typedef struct {
    /** 控制器初始化：硬复位 + 0x12 + 0x01 + 0x11 + 窗口 + 0x18 + booster */
    esp_err_t (*init)(epd_device_t *dev);

    /** 进入某个刷新模式：写 LUT 与尾部电压，并按模式切换 ping-pong 与升压保持 */
    esp_err_t (*enter_mode)(epd_device_t *dev, const epd_wave_t *wave);

    /** 按 wave 的更新序列触发一次激活并等待 BUSY 释放；不装载波形 */
    esp_err_t (*refresh)(epd_device_t *dev, const epd_wave_t *wave);

    /** 把一块 1bpp 数据写入指定平面；`buf` 按行连续存放，行宽 = w/8 */
    esp_err_t (*write_plane)(epd_device_t *dev, epd_plane_t plane, int x, int y, int w, int h,
                             const uint8_t *buf);

    /** 进入深度睡眠 */
    esp_err_t (*sleep)(epd_device_t *dev);
} epd_ctrl_ops_t;

struct epd_device {
    const epd_panel_desc_t *panel;   /**< 静态面板参数 */
    const epd_ctrl_ops_t *ops;       /**< 控制器实现 */
    epd_config_t cfg;                /**< 配置副本 */
    epd_spi_t spi;                   /**< SPI 原语上下文 */
    uint8_t *fb_bin;                 /**< 1bpp 帧缓冲；GRAY 打开时是 framebuffer 的二值投影 */
    size_t fb_size;                  /**< stride * height（1bpp 平面 / 掩码尺寸） */
    uint16_t stride;                 /**< (width + 7) / 8 */
    epd_refresh_mode_t current_mode; /**< 已装载的刷新模式 */
    bool initialized;                /**< 是否初始化/处于非休眠 */
#if CONFIG_EPAPER_ENABLE_PARTIAL || CONFIG_EPAPER_ENABLE_GRAY
    uint8_t *prev;                   /**< 1bpp 屏上当前二值投影，用于差分掩码与灰度播种 */
    uint8_t *mask_black;             /**< partial / gray：推黑掩码 */
    uint8_t *mask_white;             /**< partial / gray：推白掩码 */
    epd_drive_state_t drive_state;   /**< 逐帧推进模式的状态机 */
    uint32_t partial_changes;        /**< 自上次全刷以来累计变化像素数（饱和） */
#endif
#if CONFIG_EPAPER_ENABLE_PARTIAL
    uint32_t *drive_counters;        /**< EPD_DRIVE_PLANES 个位平面，每像素一个 n 位计数器 */
    size_t drive_words;              /**< fb_size / 4，计数器的字数 */
#endif
#if CONFIG_EPAPER_ENABLE_GRAY
    uint8_t *framebuffer;            /**< 2bpp 目标图像（4 级），长度 gray_size */
    epd_canvas_state_t canvas;       /**< 上面两个视图哪个有效：绘制只写一种，刷新前按需转换 */
    epd_gray_t gray;                 /**< 灰度像素状态 */
    size_t gray_size;                /**< stride_gray * height（2bpp 帧缓冲尺寸） */
    uint16_t stride_gray;            /**< (width + 3) / 4 */
#endif
};

/** 行跨距：逻辑宽 → 字节数。全仓库只有这一处定义。 */
static inline uint16_t epd_stride_of(uint16_t width)
{
    return (uint16_t)((width + 7u) / 8u);
}

#if CONFIG_EPAPER_ENABLE_GRAY
/** 2bpp 行跨距：逻辑宽 → 字节数（4 像素/字节）。 */
static inline uint16_t epd_stride_gray_of(uint16_t width)
{
    return (uint16_t)((width + 3u) / 4u);
}
#endif /* CONFIG_EPAPER_ENABLE_GRAY */

#endif /* _EPD_DEVICE_H_ */
