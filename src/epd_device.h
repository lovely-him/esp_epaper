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

/** 快刷驱动计数器存储方式：每像素 n bit，拆成 n 个位平面，32 像素并行处理 */
#define EPD_DRIVE_PLANES 4

/** 白改黑时的计数器初值 */
#define EPD_DRIVE_PULSES_BLACK CONFIG_EPAPER_DRIVE_PULSES_BLACK

/** 黑改白时的计数器初值 */
#define EPD_DRIVE_PULSES_WHITE CONFIG_EPAPER_DRIVE_PULSES_WHITE

/** 两个 RAM 平面。 */
typedef enum {
    EPD_PLANE_BW = 0,  /**< → 0x24 */
    EPD_PLANE_RED = 1, /**< → 0x26 */
} epd_plane_t;

/** 快刷状态机（PARTIAL 的帧间状态）。 */
typedef enum {
    EPD_DRIVE_IDLE = 0,     /**< 静止：无待驱动像素，且 HOLD 封口帧已送出 */
    EPD_DRIVE_ACTIVE,       /**< 仍有像素配额未耗尽 */
    EPD_DRIVE_HOLD_PENDING, /**< 配额已耗尽，下一帧要送 HOLD 封口帧 */
} epd_drive_state_t;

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
    uint8_t *framebuffer;            /**< 1bpp 目标图像，长度 fb_size */
    uint8_t *prev;                   /**< 1bpp 屏上当前内容，用于算差分掩码 */
    uint8_t *mask_black;             /**< partial：推黑掩码 */
    uint8_t *mask_white;             /**< partial：推白掩码 */
    uint32_t *drive_counters;        /**< EPD_DRIVE_PLANES 个位平面，每像素一个 n 位计数器 */
    size_t drive_words;              /**< fb_size / 4，计数器的字数 */
    epd_drive_state_t drive_state;   /**< 快刷状态机 */
    size_t fb_size;                  /**< stride * height */
    uint16_t stride;                 /**< (width + 7) / 8 */
    epd_refresh_mode_t current_mode; /**< 已装载的刷新模式 */
    bool initialized;                /**< 是否初始化/处于非休眠 */
};

/** 行跨距：逻辑宽 → 字节数。全仓库只有这一处定义。 */
static inline uint16_t epd_stride_of(uint16_t width)
{
    return (uint16_t)((width + 7u) / 8u);
}

#endif /* _EPD_DEVICE_H_ */
