/**
 * @file epaper_mode.h
 * @brief 刷新模式钩子：每个模式一对显示前 / 显示后函数（私有）。
 */

#ifndef _EPAPER_MODE_H_
#define _EPAPER_MODE_H_

#include <stdbool.h>
#include <stdint.h>

#include "epaper_panel.h"

struct epd_device;

/**
 * 每个刷新模式一对钩子：
 * - `pre_display` 显示前调用：算出要送 0x24 / 0x26 的两个 RAM 平面；
 *   返回 false 表示本帧无事可做。
 * - `post_display` 显示后调用：把本帧的推进结果回写状态。
 */
typedef struct {
    bool (*pre_display)(struct epd_device *dev, const uint8_t **bw, const uint8_t **red);
    void (*post_display)(struct epd_device *dev);
} epd_mode_ops_t;

/** 按模式索引的钩子表；下标即 `epd_refresh_mode_t` */
extern const epd_mode_ops_t epd_mode_ops[EPD_REFRESH_MODE_COUNT];

#endif /* _EPAPER_MODE_H_ */
