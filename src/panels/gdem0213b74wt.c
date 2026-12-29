/**
 * @file gdem0213b74wt.c
 * @brief GDEM0213B74WT（SSD1680，122x250）面板数据与刷新配置。
 *
 * 该型号的刷新参数独立配置，不复用其他 SSD1680/SSD1681 面板的配置。
 */

#include "gdem0213b74wt.h"

#include "sdkconfig.h"

#include "ssd16xx_regs.h"

/*=============================================================================
 * 2.13" 122x250 · GDEM0213B74WT（SSD1680）
 *===========================================================================*/

/* 来源：ESPHome waveshare 2.13 V3 FULL_LUT（122x250 SSD1680 面板） */
static const epd_vs_set_t vs_full_v3 = {
    .lut = {
        {.phases = {
            [0] = EPD_VS_ABCD(EPD_VS_VSL,  EPD_VS_VSS,  EPD_VS_VSS, EPD_VS_VSS),
            [1] = EPD_VS_ABCD(EPD_VS_VSH1, EPD_VS_VSS,  EPD_VS_VSL, EPD_VS_VSL),
            [2] = EPD_VS_ABCD(EPD_VS_VSH1, EPD_VS_VSS,  EPD_VS_VSS, EPD_VS_VSS),
        }},
        {.phases = {
            [0] = EPD_VS_ABCD(EPD_VS_VSH1, EPD_VS_VSS,  EPD_VS_VSS, EPD_VS_VSS),
            [1] = EPD_VS_ABCD(EPD_VS_VSH1, EPD_VS_VSS,  EPD_VS_VSL, EPD_VS_VSL),
            [2] = EPD_VS_ABCD(EPD_VS_VSL,  EPD_VS_VSS,  EPD_VS_VSS, EPD_VS_VSS),
        }},
        {.phases = {
            [0] = EPD_VS_ABCD(EPD_VS_VSL,  EPD_VS_VSS,  EPD_VS_VSS, EPD_VS_VSS),
            [1] = EPD_VS_ABCD(EPD_VS_VSH1, EPD_VS_VSS,  EPD_VS_VSL, EPD_VS_VSL),
            [2] = EPD_VS_ABCD(EPD_VS_VSH1, EPD_VS_VSS,  EPD_VS_VSS, EPD_VS_VSS),
        }},
        {.phases = {
            [0] = EPD_VS_ABCD(EPD_VS_VSH1, EPD_VS_VSS,  EPD_VS_VSS, EPD_VS_VSS),
            [1] = EPD_VS_ABCD(EPD_VS_VSH1, EPD_VS_VSS,  EPD_VS_VSL, EPD_VS_VSL),
            [2] = EPD_VS_ABCD(EPD_VS_VSL,  EPD_VS_VSS,  EPD_VS_VSS, EPD_VS_VSS),
        }},
    },
};

static const epd_grp_set_t grp_full_v3 = {
    .g = {
        {.tp_a = 0x0F},
        {.tp_a = 0x0F, .tp_c = 0x0F, .rp = 0x02},
        {.tp_a = 0x0F},
        {.tp_a = 0x01},
    },
};

static const epd_volt_t volt_full_v3 = {
    .fr = {EPD_FR_PAIR(2, 2), EPD_FR_PAIR(2, 2), EPD_FR_PAIR(2, 2), EPD_FR_PAIR(2, 2),
           EPD_FR_PAIR(2, 2), EPD_FR_PAIR(2, 2)},
    .xon = {EPD_XON_QUAD(0, 0, 0, 0, 0, 0, 0, 0), EPD_XON_QUAD(0, 0, 0, 0, 0, 0, 0, 0),
            EPD_XON_QUAD(0, 0, 0, 0, 0, 0, 0, 0)},
    .eopt = 0x22,
    .vgh = 0x17,
    .vsh1 = 0x41,
    .vsh2 = 0x0C,
    .vsl = 0x32,
    .vcom = 0x36,
};

/* 4 行差分，LUT0 / LUT3 的组 1 清零 */
static const epd_vs_set_t vs_partial_hold = {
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

/* VCOM = -1.0V */
static const epd_volt_t volt_partial = {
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

const epd_panel_desc_t epd_panel_gdem0213b74wt = {
    .name = "GDEM0213B74WT",
    .width = 122,
    .height = 250,
    .mux = 250,
    /* GxEPD2_213_B74：0x01 第三字节 0x00（TB=0）+ 入口 0x03（X/Y 递增） */
    .scan_dir = 0,
    .entry_mode = SSD16XX_ENTRY_ID_X | SSD16XX_ENTRY_ID_Y,
    .temp_sensor = SSD16XX_TEMP_INTERNAL,
    .booster = {0x00, 0x00, 0x00, 0x00},
    /* GxEPD2_213_B74：0x21 = 0x00, 0x80 */
    .update_ctrl_1 = {0x00, 0x80},

    .wave[EPD_REFRESH_FULL] = {
        .name = "full_v3",
        .vs = &vs_full_v3,
        .grp = &grp_full_v3,
        .volt = &volt_full_v3,
        /* 升压 + Mode 1 显示 + 断电收尾 */
        .update_ctrl = SSD16XX_CTRL2_EN_CLK | SSD16XX_CTRL2_EN_ANALOG |
                       SSD16XX_CTRL2_DISPLAY | SSD16XX_CTRL2_DIS_ANALOG | SSD16XX_CTRL2_DIS_CLK,
        .border = 0x05,
        .mode = EPD_REFRESH_FULL,
    },
    .wave[EPD_REFRESH_FULL_OTP] = {
        .name = "otp_full",
        .update_ctrl = SSD16XX_CTRL2_OTP_FULL,
        .border = 0x05,
        .mode = EPD_REFRESH_FULL_OTP,
    },
    .wave[EPD_REFRESH_PARTIAL] = {
        .name = "quad_hold",
        .vs = &vs_partial_hold,
        .grp = &grp_partial,
        .volt = &volt_partial,
        /* 只显示：升压由 enter_mode 提前接上，这里选 Mode 2 且不断电 */
        .update_ctrl = SSD16XX_CTRL2_SELECT_M2 | SSD16XX_CTRL2_DISPLAY,
        .border = SSD16XX_BORDER_VCOM,
        .mode = EPD_REFRESH_PARTIAL,
    },
    .wave[EPD_REFRESH_PARTIAL_OTP] = {
        .name = "otp_partial",
        /* GxEPD2_213_B74 `_Update_Part`: 0xFC 保持升压/时钟，不是通用 0xFF 断电收尾 */
        .update_ctrl = SSD16XX_CTRL2_OTP_PARTIAL_KEEP,
        .border = 0x05,
        .mode = EPD_REFRESH_PARTIAL_OTP,
    },
    .dose = EPD_DOSE_DEFAULT,
};
