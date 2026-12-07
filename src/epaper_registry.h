/**
 * @file epaper_registry.h
 * @brief 面板 → 控制器 + 数据的唯一绑定点。
 *
 * 这里同时是「面板 → 控制器」与「名字 → 面板」两件事的唯一实现处。
 */

#ifndef _EPAPER_REGISTRY_H_
#define _EPAPER_REGISTRY_H_

#include "epd_device.h"
#include "esp_err.h"

/**
 * @brief 取该面板应使用的控制器操作表。
 * @return 找不到时返回 NULL
 */
const epd_ctrl_ops_t *epd_registry_ctrl_for(const epd_panel_desc_t *panel);

/**
 * @brief 按名字查内置面板。
 * @return 未注册时返回 NULL
 */
const epd_panel_desc_t *epd_registry_panel_find(const char *name);

#endif /* _EPAPER_REGISTRY_H_ */
