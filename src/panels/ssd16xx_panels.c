/**
 * @file ssd16xx_panels.c
 * @brief 内置面板数据表。
 *
 * 只放 `const` 数据，不含任何函数定义。
 */

#include "ssd16xx_panels.h"

#include "sdkconfig.h"

#include "ssd16xx_regs.h"

/*=============================================================================
 * 1.54" 200x200 · GDEY0154D67（SSD1681）
 *===========================================================================*/

/* 4 行成对：LUT0 ≡ LUT2、LUT1 ≡ LUT3。序列是“推白→推黑→推白→推黑”的振荡 */
static const epd_vs_set_t vs_pair_osc = {
    .lut = {
        {.phases = {
            [0] = EPD_VS_ABCD(EPD_VS_VSL,  EPD_VS_VSS,  EPD_VS_VSS, EPD_VS_VSS),
            [1] = EPD_VS_ABCD(EPD_VS_VSH1, EPD_VS_VSS,  EPD_VS_VSL, EPD_VS_VSS),
            [2] = EPD_VS_ABCD(EPD_VS_VSH1, EPD_VS_VSS,  EPD_VS_VSS, EPD_VS_VSS),
        }},
        {.phases = {
            [0] = EPD_VS_ABCD(EPD_VS_VSH1, EPD_VS_VSS,  EPD_VS_VSS, EPD_VS_VSS),
            [1] = EPD_VS_ABCD(EPD_VS_VSH1, EPD_VS_VSS,  EPD_VS_VSL, EPD_VS_VSS),
            [2] = EPD_VS_ABCD(EPD_VS_VSL,  EPD_VS_VSS,  EPD_VS_VSS, EPD_VS_VSS),
        }},
        {.phases = {
            [0] = EPD_VS_ABCD(EPD_VS_VSL,  EPD_VS_VSS,  EPD_VS_VSS, EPD_VS_VSS),
            [1] = EPD_VS_ABCD(EPD_VS_VSH1, EPD_VS_VSS,  EPD_VS_VSL, EPD_VS_VSS),
            [2] = EPD_VS_ABCD(EPD_VS_VSH1, EPD_VS_VSS,  EPD_VS_VSS, EPD_VS_VSS),
        }},
        {.phases = {
            [0] = EPD_VS_ABCD(EPD_VS_VSH1, EPD_VS_VSS,  EPD_VS_VSS, EPD_VS_VSS),
            [1] = EPD_VS_ABCD(EPD_VS_VSH1, EPD_VS_VSS,  EPD_VS_VSL, EPD_VS_VSS),
            [2] = EPD_VS_ABCD(EPD_VS_VSL,  EPD_VS_VSS,  EPD_VS_VSS, EPD_VS_VSS),
        }},
    },
};

#if CONFIG_EPAPER_ENABLE_PARTIAL || CONFIG_EPAPER_ENABLE_GRAY
/* 4 行差分， LUT0 / LUT3 的组 1 清零 */
static const epd_vs_set_t vs_quad_hold = {
    .lut = {
        /* (0,0)：静止 */
        {.phases = {
            [0] = EPD_VS_ABCD(EPD_VS_VSS, EPD_VS_VSS, EPD_VS_VSS, EPD_VS_VSS),
            [1] = EPD_VS_ABCD(EPD_VS_VSS, EPD_VS_VSS, EPD_VS_VSS, EPD_VS_VSS),
        }},
        /* (0,1)：推白 */
        {.phases = {
            [0] = EPD_VS_ABCD(EPD_VS_VSL, EPD_VS_VSS, EPD_VS_VSS, EPD_VS_VSS),
            [1] = EPD_VS_ABCD(EPD_VS_VSL, EPD_VS_VSS, EPD_VS_VSS, EPD_VS_VSS),
        }},
        /* (1,0)：推黑 */
        {.phases = {
            [0] = EPD_VS_ABCD(EPD_VS_VSH1, EPD_VS_VSS, EPD_VS_VSS, EPD_VS_VSS),
            [1] = EPD_VS_ABCD(EPD_VS_VSH1, EPD_VS_VSS, EPD_VS_VSS, EPD_VS_VSS),
        }},
        /* (1,1)：静止 */
        {.phases = {
            [0] = EPD_VS_ABCD(EPD_VS_VSS, EPD_VS_VSS, EPD_VS_VSS, EPD_VS_VSS),
            [1] = EPD_VS_ABCD(EPD_VS_VSS, EPD_VS_VSS, EPD_VS_VSS, EPD_VS_VSS),
        }},
    },
};
#endif /* CONFIG_EPAPER_ENABLE_PARTIAL || CONFIG_EPAPER_ENABLE_GRAY */

/* 组 1 的 rp=2 使中间振荡重复，TP 合计 56 帧 */
static const epd_grp_set_t grp_56 = {
    .g = {
        {.tp_a = 0x0A},
        {.tp_a = 0x08, .tp_b = 0x01, .tp_c = 0x08, .tp_d = 0x01, .rp = 0x02},
        {.tp_a = 0x0A},
    },
};

#if CONFIG_EPAPER_ENABLE_PARTIAL || CONFIG_EPAPER_ENABLE_GRAY
/* partial 的 TP 由 menuconfig 的档位决定：g1.tp_a 恒为 1，其余随档位变 */
#if defined(CONFIG_EPAPER_PARTIAL_FRAMES_2)
static const epd_grp_set_t grp_partial = {
    .g = {
        {.tp_a = 0x00},
        {.tp_a = 0x01, .tp_b = 0x01},
    },
};
#elif defined(CONFIG_EPAPER_PARTIAL_FRAMES_4)
static const epd_grp_set_t grp_partial = {
    .g = {
        {.tp_a = 0x02},
        {.tp_a = 0x01, .tp_b = 0x01},
    },
};
#elif defined(CONFIG_EPAPER_PARTIAL_FRAMES_17)
static const epd_grp_set_t grp_partial = {
    .g = {
        {.tp_a = 0x0F},
        {.tp_a = 0x01, .tp_b = 0x01},
    },
};
#else /* CONFIG_EPAPER_PARTIAL_FRAMES_1 */
static const epd_grp_set_t grp_partial = {
    .g = {
        {.tp_a = 0x00},
        {.tp_a = 0x01},
    },
};
#endif
#endif /* CONFIG_EPAPER_ENABLE_PARTIAL || CONFIG_EPAPER_ENABLE_GRAY */

/* VCOM = -0.8V */
static const epd_volt_t volt_vcom_08 = {
    .fr = {EPD_FR_PAIR(2, 2), EPD_FR_PAIR(2, 2), EPD_FR_PAIR(2, 2), EPD_FR_PAIR(2, 2),
           EPD_FR_PAIR(2, 2), EPD_FR_PAIR(2, 2)},
    .xon = {EPD_XON_QUAD(0, 0, 0, 0, 0, 0, 0, 0), EPD_XON_QUAD(0, 0, 0, 0, 0, 0, 0, 0),
            EPD_XON_QUAD(0, 0, 0, 0, 0, 0, 0, 0)},
    .eopt = 0x22,
    .vgh = 0x17,
    .vsh1 = 0x41,
    .vsh2 = 0x00,
    .vsl = 0x32,
    .vcom = 0x20,
};

#if CONFIG_EPAPER_ENABLE_PARTIAL || CONFIG_EPAPER_ENABLE_GRAY
/* VCOM = -1.0V；PARTIAL 与 GRAY 共用（同波形、同电压，FR 统一为 2） */
static const epd_volt_t volt_vcom_10 = {
    .fr = {EPD_FR_PAIR(2, 2), EPD_FR_PAIR(2, 2), EPD_FR_PAIR(2, 2), EPD_FR_PAIR(2, 2),
           EPD_FR_PAIR(2, 2), EPD_FR_PAIR(2, 2)},
    .xon = {EPD_XON_QUAD(0, 0, 0, 0, 0, 0, 0, 0), EPD_XON_QUAD(0, 0, 0, 0, 0, 0, 0, 0),
            EPD_XON_QUAD(0, 0, 0, 0, 0, 0, 0, 0)},
    .eopt = SSD16XX_EOPT_POR,
    .vgh = 0x17,
    .vsh1 = 0x41,
    .vsh2 = 0xB0,
    .vsl = 0x32,
    .vcom = 0x28,
};
#endif /* CONFIG_EPAPER_ENABLE_PARTIAL || CONFIG_EPAPER_ENABLE_GRAY */

const epd_panel_desc_t epd_panel_gdey0154d67 = {
    .name = "GDEY0154D67",
    .width = 200,
    .height = 200,
    .mux = 200,
    /* TB = 1：gate 从 G199 扫到 G0，与下面 Y 递减的入口模式配套 */
    .scan_dir = SSD16XX_SCAN_TB,
    /* ID = 01 → Y 递减、X 递增；AM = 0 → 地址沿 X 逐字节推进 */
    .entry_mode = SSD16XX_ENTRY_ID_X,
    .temp_sensor = SSD16XX_TEMP_INTERNAL,
    /* 全 0 = 不下发 0x0C，控制器留在 POR（8Bh / 9Ch / 96h / 0Fh） */
    .booster = {0x00, 0x00, 0x00, 0x00},

    .wave[EPD_REFRESH_FULL] = {
        .name = "pair_osc",
        .vs = &vs_pair_osc,
        .grp = &grp_56,
        .volt = &volt_vcom_08,
        /* 升压 + Mode 1 显示 + 断电收尾 */
        .update_ctrl = SSD16XX_CTRL2_EN_CLK | SSD16XX_CTRL2_EN_ANALOG |
                       SSD16XX_CTRL2_DISPLAY | SSD16XX_CTRL2_DIS_ANALOG | SSD16XX_CTRL2_DIS_CLK,
        .border = SSD16XX_BORDER_LUT(1),
        .mode = EPD_REFRESH_FULL,
    },
    .wave[EPD_REFRESH_FULL_OTP] = {
        .name = "otp_full",
        .vs = NULL,
        .grp = NULL,
        .volt = NULL,
        .update_ctrl = SSD16XX_CTRL2_OTP_FULL,
        .border = SSD16XX_BORDER_LUT(1),
        .mode = EPD_REFRESH_FULL_OTP,
    },
#if CONFIG_EPAPER_ENABLE_PARTIAL
    .wave[EPD_REFRESH_PARTIAL] = {
        .name = "quad_hold",
        .vs = &vs_quad_hold,
        .grp = &grp_partial,
        .volt = &volt_vcom_10,
        /* 只显示：升压由 enter_mode 提前接上，这里选 Mode 2 且不断电 */
        .update_ctrl = SSD16XX_CTRL2_SELECT_M2 | SSD16XX_CTRL2_DISPLAY,
        .border = SSD16XX_BORDER_VCOM,
        .mode = EPD_REFRESH_PARTIAL,
    },
    .wave[EPD_REFRESH_PARTIAL_OTP] = {
        .name = "otp_partial",
        .vs = NULL,
        .grp = NULL,
        .volt = NULL,
        .update_ctrl = SSD16XX_CTRL2_OTP_PARTIAL,
        .border = SSD16XX_BORDER_VCOM,
        .mode = EPD_REFRESH_PARTIAL_OTP,
    },
#endif /* CONFIG_EPAPER_ENABLE_PARTIAL */
#if CONFIG_EPAPER_ENABLE_GRAY
    .wave[EPD_REFRESH_GRAY] = {
        .name = "quad_gray",
        .vs = &vs_quad_hold,
        .grp = &grp_partial,
        .volt = &volt_vcom_10,
        .update_ctrl = SSD16XX_CTRL2_SELECT_M2 | SSD16XX_CTRL2_DISPLAY,
        .border = SSD16XX_BORDER_VCOM,
        .mode = EPD_REFRESH_GRAY,
    },

    .gray_dose = EPD_GRAY_DOSE_DEFAULT,
#endif /* CONFIG_EPAPER_ENABLE_GRAY */
};
