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

#include "epaper_config.h"
#include "epaper_panel.h"

#include "epaper_spi.h"

typedef struct epd_device epd_device_t;

/**
 * @brief 两个 RAM 平面。
 */
typedef enum {
    EPD_PLANE_BW = 0,  /**< → 0x24 */
    EPD_PLANE_RED = 1, /**< → 0x26 */
} epd_plane_t;

/**
 * @brief 控制器操作表。
 */
typedef struct {
    /** 上电初始化：硬复位 + 控制器寄存器序列 */
    esp_err_t (*init)(epd_device_t *dev);

    /** 装载一张波形（153 字节 LUT + 6 字节电压）；`mode->wave == NULL` 表示走 OTP 波形 */
    esp_err_t (*load_mode)(epd_device_t *dev, const epd_mode_t *mode);

    /** 按 mode 触发一次刷新并等待 BUSY 释放 */
    esp_err_t (*refresh)(epd_device_t *dev, const epd_mode_t *mode);

    /** 把一块 1bpp 数据写入指定平面；`buf` 按行连续存放，行宽 = w/8 */
    esp_err_t (*write_plane)(epd_device_t *dev, epd_plane_t plane, int x, int y, int w, int h,
                             const uint8_t *buf);

    /** 进入深度睡眠 */
    esp_err_t (*sleep)(epd_device_t *dev);
} epd_ctrl_ops_t;

struct epd_device {
    const epd_panel_desc_t *panel; /**< 静态面板参数 */
    const epd_ctrl_ops_t *ops;     /**< 控制器实现 */
    epd_config_t cfg;              /**< 配置副本 */
    epd_spi_t spi;                 /**< SPI 原语上下文 */
    uint8_t *framebuffer;          /**< 1bpp 当前图像，长度 fb_size */
    size_t fb_size;                /**< stride * height */
    uint16_t stride;               /**< (width + 7) / 8 */
    bool initialized;
};

/** 行跨距：逻辑宽 → 字节数。全仓库只有这一处定义。 */
static inline uint16_t epd_stride_of(uint16_t width)
{
    return (uint16_t)((width + 7u) / 8u);
}

#endif /* _EPD_DEVICE_H_ */
