/**
 * @file epaper.h
 * @brief esp_epaper 的公开接口。
 *
 * 只放声明与不完整类型，实现细节一律在 `src/`。
 *
 * 用法：
 * @code
 *   epd_config_t cfg = EPD_CONFIG_ESP32S3_GDEY0154;
 *   epd_device_t *dev;
 *   ESP_ERROR_CHECK(epd_init(&dev, &cfg, &my_panel));
 *   epd_fill(dev, 1);                                       // 1 = 白
 *   ESP_ERROR_CHECK(epd_refresh(dev, EPD_REFRESH_FULL));    // 整帧推到饱和
 *   epd_fill(dev, 0);                                       // 0 = 黑
 *   ESP_ERROR_CHECK(epd_refresh(dev, EPD_REFRESH_PARTIAL)); // 只推变化像素
 * @endcode
 */

#ifndef _EPAPER_H_
#define _EPAPER_H_

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#include "epaper_config.h"
#include "epaper_panel.h"

/** 设备句柄：不完整类型，内部结构见 `src/epd_device.h` */
typedef struct epd_device epd_device_t;

/**
 * @brief 创建并初始化一块面板。
 *
 * @param out   输出句柄
 * @param cfg   引脚 / SPI 配置
 * @param panel 面板描述。可直接传 `examples/` 里自定义的面板结构体
 * @return `ESP_OK` / `ESP_ERR_INVALID_ARG` / `ESP_ERR_NO_MEM` / `ESP_ERR_NOT_FOUND`
 */
esp_err_t epd_init(epd_device_t **out, const epd_config_t *cfg, const epd_panel_desc_t *panel);

/** 释放设备。会先尝试让面板进入深度睡眠。 */
esp_err_t epd_deinit(epd_device_t *dev);

/** 填充内部帧缓冲（0 = 黑，非 0 = 白），不触发刷新。 */
esp_err_t epd_fill(epd_device_t *dev, uint8_t color);

/**
 * @brief 用一块 1bpp 数据整体替换帧缓冲，不触发刷新。
 * @param buf 按行连续存放，行宽 = `(width + 7) / 8`，bit1 = 白
 * @param len 必须等于 `stride * height`，否则返回 `ESP_ERR_INVALID_SIZE`
 */
esp_err_t epd_draw_bitmap(epd_device_t *dev, const uint8_t *buf, size_t len);

/**
 * @brief 把面板恢复到初始状态。
 */
esp_err_t epd_panel_reset(epd_device_t *dev);

/**
 * @brief 按刷新模式写入平面并触发一次显示。
 */
esp_err_t epd_refresh(epd_device_t *dev, epd_refresh_mode_t mode);

/** 让面板进入深度睡眠（之后需重新 `epd_init`）。 */
esp_err_t epd_sleep(epd_device_t *dev);

/**
 * @brief 按名字取内置面板描述。
 *
 * @param name 如 `"GDEY0154D67"`
 * @return 未注册时返回 `NULL`
 */
const epd_panel_desc_t *epd_panel_find(const char *name);

#endif /* _EPAPER_H_ */
