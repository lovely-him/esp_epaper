/**
 * @file ssd16xx_panels.c
 * @brief 内置面板数据表。
 *
 * 只放 `const` 数据，不含任何函数定义。
 */

#include "ssd16xx_panels.h"

/*=============================================================================
 * 1.54" 200x200 · GDEY0154D67（SSD1681）
 *===========================================================================*/
const epd_panel_desc_t epd_panel_gdey0154d67 = {
    .name = "GDEY0154D67",
    .width = 200,
    .height = 200,
    .mux = 200,
    /* TB = 0 [POR], scan from G0 to G199 */
    .scan_dir = 0x00,
    /* ID[1:0] = 11 –Y increment, X increment [POR]
       AM= 0, the address counter is updated in the X direction. [POR] */
    .entry_mode = 0x03,
    /* A[7:0] = 80h Internal temperature sensor */
    .temp_sensor = 0x80,
    .booster = {0x00, 0x00, 0x00, 0x00}, /* 全 0 = 沿用控制器默认，不下发 0x0C */

    /* B1：走 OTP 内建波形，wave = NULL；B2 填入厂商表 */
    .full = {.wave = NULL, .update_ctrl = 0xF7, .border = 0x01},
    .partial = {.wave = NULL, .update_ctrl = 0xF7, .border = 0x80},
    .fast_weak = {.wave = NULL, .update_ctrl = 0xF7, .border = 0x80},
    .fast_silent = {.wave = NULL, .update_ctrl = 0xF7, .border = 0x80},
};
