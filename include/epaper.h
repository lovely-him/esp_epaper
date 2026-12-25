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
 *
 *   epd_fill_level(dev, EPD_LEVEL_W);
 *   ESP_ERROR_CHECK(epd_refresh(dev, EPD_REFRESH_FULL, true, NULL)); // 整帧推到饱和
 *
 *   epd_draw_level_bitmap(dev, img2bpp, len);
 *   bool more;
 *   do { epd_refresh(dev, EPD_REFRESH_PARTIAL, true, &more); } while (more);
 * @endcode
 *
 * PARTIAL 为常驻功能，无需 Kconfig 开关。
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

/** @brief 用一档灰阶（0=K 黑 .. 3=W 白）填满帧缓冲，不触发刷新。 */
esp_err_t epd_fill_level(epd_device_t *dev, uint8_t level);

/**
 * @brief 用一块 2bpp 4 级数据整体替换帧缓冲，不触发刷新。
 *
 * 布局：每像素 2 bit（0=K 黑 / 1=D 暗灰 / 2=L 亮灰 / 3=W 白），
 * 每字节 4 像素，最左像素占 bit7:6；行宽 = `(width + 3) / 4`。
 *
 * @param buf 按行连续存放，长度 = 行宽 * height
 * @param len 必须等于 `((width + 3) / 4) * height`，否则返回 `ESP_ERR_INVALID_SIZE`
 */
esp_err_t epd_draw_level_bitmap(epd_device_t *dev, const uint8_t *buf, size_t len);

/**
 * @brief 按刷新模式写入平面并触发一次显示。
 *
 * @param wait true=同步等待 BUSY 完成并收尾；false=激活后立即返回，下一帧调用再收尾
 * @param more 可为 NULL；非 NULL 时返回 true 表示还有后续帧，需要继续调用
 */
esp_err_t epd_refresh(epd_device_t *dev, epd_refresh_mode_t mode, bool wait, bool *more);

/**
 * @brief 校准/测试辅助：按两张 1bpp 方向掩码直接推一剂。
 *
 * 与 `epd_refresh` 不同：不做状态机 / dose 表运算，也不更新逐像素状态，
 * 不改变累计变化像素计数。只把掩码写入两平面并激活一帧；当前不是
 * PARTIAL 时会先切换到 PARTIAL 波形。
 *
 * @param black_mask 推黑掩码（→ 0x26），1 = 推黑，长度 = `stride * height`
 * @param white_mask 推白掩码（→ 0x24），1 = 推白，长度 = `stride * height`
 *
 * 两张掩码必须互斥（同一位不能同时为 1）。
 */
esp_err_t epd_calib_push(epd_device_t *dev, const uint8_t *black_mask,
                         const uint8_t *white_mask);

/**
 * @brief 自上次 FULL/FULL_OTP 以来累计变化的像素数。
 *
 * PARTIAL / PARTIAL_OTP 刷新时，与上一帧目标档不同的像素每次目标变化
 * 计 1 像素；结果饱和到 UINT32_MAX。FULL/FULL_OTP 完成后清零。
 *
 * @param dev 设备句柄；NULL 时返回 0
 */
uint32_t epd_partial_changes(const epd_device_t *dev);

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
