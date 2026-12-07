/**
 * @file ssd16xx.h
 * @brief SSD1680 / SSD1681 控制器：命令序列、波形装载、平面提交。
 *
 * 本文件不认识任何具体面板型号：面板差异一律通过 `dev->panel` 注入。
 */

#ifndef _SSD16XX_H_
#define _SSD16XX_H_

#include "epd_device.h"
#include "ssd16xx_regs.h"

/** 控制器操作表，由 `epaper_registry.c` 引用 */
extern const epd_ctrl_ops_t ssd16xx_ops;

#endif /* _SSD16XX_H_ */
