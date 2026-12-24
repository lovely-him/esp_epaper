/**
 * @file epaper_panel.h
 * @brief 面板描述：波形组合与面板静态参数。
 *
 * 只放类型与 static inline 访问器，不放有状态的实现。
 *
 * 自定义面板直接在 examples/ 里构造 `epd_panel_desc_t` 并传给 `epd_init()`，
 * 不需要改本组件。
 */

#ifndef _EPAPER_PANEL_H_
#define _EPAPER_PANEL_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "sdkconfig.h"

/* 低于 C99 直接失败，不做静默降级。 */
#if !defined(__STDC_VERSION__) || __STDC_VERSION__ < 199901L
#error "esp_epaper requires C99 or later (designated array initializers)"
#endif

/** 完整波形字节数：前 153 走 0x32，后 6 走 0x3F/0x03/0x04/0x2C */
#define EPD_WAVE_BYTES 159
/** 走 0x32 一次写入的部分 */
#define EPD_LUT_BYTES  153
/**  打包的 LUT 行数 */
#define EPD_VS_LUTS    5
/** 时间组的数量 */
#define EPD_GRP_COUNT  12

/** 波形表里 2bit 电平编码。 */
typedef enum {
    EPD_VS_VSS  = 0, /**< 00 源极接地，不驱动 */
    EPD_VS_VSH1 = 1, /**< 01 正向，推黑 */
    EPD_VS_VSL  = 2, /**< 10 负向，推白 */
    EPD_VS_VSH2 = 3, /**< 11 第二正向档（灰度弱剂量） */
} epd_vs_t;

/* ── 打包字节的构造与拆解 ──────────────────────────────────────── */

/** 相位 `p`（0=A 1=B 2=C 3=D）在一个组字节里的右移位数 */
#define EPD_VS_SHIFT(p) (6 - 2 * (p))
/** 单个相位电平的位宽 */
#define EPD_VS_MASK     0x03u

/** 一个组的 A/B/C/D 四相位 → 1 字节 */
#define EPD_VS_ABCD(a, b, c, d)                           \
    ((uint8_t)((((a) & EPD_VS_MASK) << EPD_VS_SHIFT(0)) | \
               (((b) & EPD_VS_MASK) << EPD_VS_SHIFT(1)) | \
               (((c) & EPD_VS_MASK) << EPD_VS_SHIFT(2)) | \
               ((d) & EPD_VS_MASK)))

/** 从组字节取出相位 `p` 的电平编码 */
#define EPD_VS_GET(byte, p) \
    ((uint8_t)(((uint8_t)(byte) >> EPD_VS_SHIFT(p)) & EPD_VS_MASK))

/** FR 字段宽一个半字节：组 2n 在高半字节，组 2n+1 在低半字节 */
#define EPD_FR_MASK 0x0Fu

/** 相邻两组的帧率 → 1 字节 */
#define EPD_FR_PAIR(f0, f1) \
    ((uint8_t)((((f0) & EPD_FR_MASK) << 4) | ((f1) & EPD_FR_MASK)))

/** 取相邻两组中的一个：`odd` = 1 取低半字节，0 取高半字节 */
#define EPD_FR_GET(byte, odd) \
    ((uint8_t)(((odd) ? (uint8_t)(byte) : ((uint8_t)(byte) >> 4)) & EPD_FR_MASK))

/** 每组占 2 bit：组内 A/B 相在低位、C/D 相在次低位 */
#define EPD_XON_SHIFT(g, cd) ((g) * 2 + ((cd) ? 1 : 0))

/** 一个字节装 4 组（组 0..3）的全 gate 开启位 */
#define EPD_XON_QUAD(ab0, cd0, ab1, cd1, ab2, cd2, ab3, cd3)              \
    ((uint8_t)(((ab0) & 1u) | (((cd0) & 1u) << EPD_XON_SHIFT(0, 1)) |     \
               (((ab1) & 1u) << EPD_XON_SHIFT(1, 0)) |                    \
               (((cd1) & 1u) << EPD_XON_SHIFT(1, 1)) |                    \
               (((ab2) & 1u) << EPD_XON_SHIFT(2, 0)) |                    \
               (((cd2) & 1u) << EPD_XON_SHIFT(2, 1)) |                    \
               (((ab3) & 1u) << EPD_XON_SHIFT(3, 0)) |                    \
               (((cd3) & 1u) << EPD_XON_SHIFT(3, 1))))

/** 取 `byte` 内第 `g` 组（0..3）的 `cd` 相位 */
#define EPD_XON_GET(byte, g, cd) \
    ((uint8_t)(((uint8_t)(byte) >> EPD_XON_SHIFT(g, cd)) & 0x01u))

/* 位序自证：基准字节取自已在上机验证的 1.54" 全刷表，位序一改就编不过 */
_Static_assert(EPD_VS_ABCD(EPD_VS_VSL, EPD_VS_VSS, EPD_VS_VSS, EPD_VS_VSS) == 0x80,
               "VS layout: phase A must occupy bit7:6");
_Static_assert(EPD_VS_ABCD(EPD_VS_VSH1, EPD_VS_VSS, EPD_VS_VSL, EPD_VS_VSS) == 0x48,
               "VS layout: phase order must be A/B/C/D from MSB");
_Static_assert(EPD_VS_GET(0x48, 0) == EPD_VS_VSH1 && EPD_VS_GET(0x48, 2) == EPD_VS_VSL,
               "VS get/put must agree");
_Static_assert(EPD_FR_PAIR(2, 2) == 0x22, "FR layout: even group in high nibble");
_Static_assert(EPD_FR_GET(0x22, 0) == 2 && EPD_FR_GET(0x22, 1) == 2,
               "FR get/put must agree");
_Static_assert(EPD_XON_QUAD(1, 0, 0, 1, 0, 0, 1, 0) == 0x49,
               "XON layout: group 0 in bit1:0, A/B before C/D");
_Static_assert(EPD_XON_GET(0x49, 3, 0) == 1 && EPD_XON_GET(0x49, 3, 1) == 0,
               "XON get/put must agree");

/* ── 波形由三个正交集合组成 ──────────────────────────────────────── */

/** 一条 LUT 的 12 组电平；每字节含 4 个相位 A/B/C/D，按 (6,4,2,0) 移位取 */
typedef struct {
    uint8_t phases[EPD_GRP_COUNT];
} epd_lut_t;

typedef struct {
    epd_lut_t lut[EPD_VS_LUTS];
} epd_vs_set_t;

/** 一组的时间结构：4 个相位 + 2 个相间重复 + 1 个整组重复 */
typedef struct {
    uint8_t tp_a, tp_b, sr_ab;
    uint8_t tp_c, tp_d, sr_cd;
    uint8_t rp;
} epd_grp_t;

typedef struct {
    epd_grp_t g[EPD_GRP_COUNT];
} epd_grp_set_t;

/** 表尾：帧率、全 gate 开启、四个电压档 */
typedef struct {
    uint8_t fr[6];  /**< 半字节打包 12 组 FR */
    uint8_t xon[3]; /**< 每字节 4 组 */
    uint8_t eopt;   /**< → 0x3F */
    uint8_t vgh;    /**< → 0x03 */
    uint8_t vsh1;   /**< → 0x04 A */
    uint8_t vsh2;   /**< → 0x04 B */
    uint8_t vsl;    /**< → 0x04 C */
    uint8_t vcom;   /**< → 0x2C */
} epd_volt_t;

#if CONFIG_EPAPER_ENABLE_GRAY
/** 灰度档位：2bpp 帧缓冲里的像素取值，也是灰度目标档 */
typedef enum {
    EPD_GRAY_K = 0, /**< 黑 */
    EPD_GRAY_D = 1, /**< 暗灰 */
    EPD_GRAY_L = 2, /**< 亮灰 */
    EPD_GRAY_W = 3, /**< 白 */
    EPD_GRAY_SHADE_COUNT,
} epd_gray_shade_t;

/**
 * 默认灰度 dose 表 [src][tgt]：K/D/L/W，单位 = 一次灰度扫描；
 * 非对角值来自 Kconfig（EPAPER_GRAY_DOSE_*），对角线固定 0。
 * 面板表若需要专属标定，直接填具体的 .gray_dose（优先级更高）。
 */
#define EPD_GRAY_DOSE_DEFAULT                                            \
    {                                                                    \
        {0, CONFIG_EPAPER_GRAY_DOSE_KD, CONFIG_EPAPER_GRAY_DOSE_KL,      \
         CONFIG_EPAPER_GRAY_DOSE_KW},                                    \
        {CONFIG_EPAPER_GRAY_DOSE_DK, 0, CONFIG_EPAPER_GRAY_DOSE_DL,      \
         CONFIG_EPAPER_GRAY_DOSE_DW},                                    \
        {CONFIG_EPAPER_GRAY_DOSE_LK, CONFIG_EPAPER_GRAY_DOSE_LD, 0,      \
         CONFIG_EPAPER_GRAY_DOSE_LW},                                    \
        {CONFIG_EPAPER_GRAY_DOSE_WK, CONFIG_EPAPER_GRAY_DOSE_WD,         \
         CONFIG_EPAPER_GRAY_DOSE_WL, 0},                                 \
    }
#endif /* CONFIG_EPAPER_ENABLE_GRAY */

/** 刷新语义：驱动方向与目标档位。 */
typedef enum {
    EPD_REFRESH_FULL = 0,       /**< 自建波形：双向推到饱和，一次到位 */
    EPD_REFRESH_FULL_OTP,       /**< 控制器 OTP 内建全刷波形（Mode 1） */
#if CONFIG_EPAPER_ENABLE_PARTIAL
    EPD_REFRESH_PARTIAL,        /**< 自建波形：单向逐帧推向目标，二值（K/W 两档） */
    EPD_REFRESH_PARTIAL_OTP,    /**< 控制器 OTP 内建局刷波形（Mode 2） */
#endif /* CONFIG_EPAPER_ENABLE_PARTIAL */
#if CONFIG_EPAPER_ENABLE_GRAY
    EPD_REFRESH_GRAY,           /**< 自建波形：单向逐帧推向目标，4 级灰度（K/D/L/W 四档） */
#endif /* CONFIG_EPAPER_ENABLE_GRAY */
    EPD_REFRESH_MODE_COUNT,
    EPD_REFRESH_NONE = EPD_REFRESH_MODE_COUNT,
} epd_refresh_mode_t;

/** 是否为控制器 OTP 内建波形模式（不使用自建 LUT 表）。 */
static inline bool epd_refresh_is_otp(epd_refresh_mode_t mode)
{
    return mode == EPD_REFRESH_FULL_OTP
#if CONFIG_EPAPER_ENABLE_PARTIAL
           || mode == EPD_REFRESH_PARTIAL_OTP
#endif /* CONFIG_EPAPER_ENABLE_PARTIAL */
        ;
}

/** 一套波形 = 电平 + 时间 + 电压 + 两条控制字节。 */
typedef struct {
    const char          *name;  /**< 日志与探针里显示的名字 */
    const epd_vs_set_t  *vs;    /**< 自建波形表；OTP 模式不用（可留 NULL） */
    const epd_grp_set_t *grp;
    const epd_volt_t    *volt;
    uint8_t update_ctrl;        /**< → 0x22 更新序列 */
    uint8_t border;             /**< → 0x3C 边框波形；0 表示不下发 */
    epd_refresh_mode_t mode;    /**< 决定 epd_refresh 走哪条流程 */
} epd_wave_t;

/** 下发顺序的字节布局。 */
typedef struct __attribute__((packed)) {
    epd_vs_set_t  vs;
    epd_grp_set_t grp;
    epd_volt_t    volt;
} epd_wave_layout_t;

typedef union {
    uint8_t raw[EPD_WAVE_BYTES];
    epd_wave_layout_t f;
} epd_wave_bin_t;

_Static_assert(sizeof(epd_wave_bin_t) == EPD_WAVE_BYTES, "wave layout must stay 159 bytes");

/* ── 访问器：越界与未配置一律返回 0 ─────────────────────────────── */

/** 取 LUT `lut`(0..3)、组 `grp`(0..11)、相 `phase`(0=A .. 3=D) 的电平编码 */
static inline uint8_t epd_wave_vs(const epd_wave_t *w, int lut, int grp, int phase)
{
    if (w == NULL || w->vs == NULL) {
        return 0;
    }
    if (lut < 0 || lut >= EPD_VS_LUTS || grp < 0 || grp >= EPD_GRP_COUNT || phase < 0 ||
        phase > 3) {
        return 0;
    }
    return EPD_VS_GET(w->vs->lut[lut].phases[grp], phase);
}

/** 取组 `grp`、相 `phase`(0=A 1=B 2=C 3=D) 的持续帧周期数；0 表示跳过该相 */
static inline uint8_t epd_wave_tp(const epd_wave_t *w, int grp, int phase)
{
    const epd_grp_t *g;
    if (w == NULL || w->grp == NULL || grp < 0 || grp >= EPD_GRP_COUNT) {
        return 0;
    }
    g = &w->grp->g[grp];
    switch (phase) {
    case 0:  return g->tp_a;
    case 1:  return g->tp_b;
    case 2:  return g->tp_c;
    case 3:  return g->tp_d;
    default: return 0;
    }
}

/** 取组 `grp` 的相间重复次数；`cd` = 0 指 A/B 之间，1 指 C/D 之间。值为 0 表示重复 1 次 */
static inline uint8_t epd_wave_sr(const epd_wave_t *w, int grp, int cd)
{
    if (w == NULL || w->grp == NULL || grp < 0 || grp >= EPD_GRP_COUNT) {
        return 0;
    }
    return cd ? w->grp->g[grp].sr_cd : w->grp->g[grp].sr_ab;
}

/** 取组 `grp` 的整组重复次数。值为 0 表示重复 1 次 */
static inline uint8_t epd_wave_rp(const epd_wave_t *w, int grp)
{
    if (w == NULL || w->grp == NULL || grp < 0 || grp >= EPD_GRP_COUNT) {
        return 0;
    }
    return w->grp->g[grp].rp;
}

/** 取组 `grp` 的帧率选择值（0..7）；高半字节 = FR[0]，低半字节 = FR[1]。 */
static inline uint8_t epd_wave_fr(const epd_wave_t *w, int grp)
{
    uint8_t b;
    if (w == NULL || w->volt == NULL || grp < 0 || grp >= EPD_GRP_COUNT) {
        return 0;
    }
    b = w->volt->fr[grp >> 1];
    return EPD_FR_GET(b, grp & 1);
}

/** 取组 `grp` 的全 gate 开启位；`cd` = 0 指 A/B 相，1 指 C/D 相。 */
static inline uint8_t epd_wave_xon(const epd_wave_t *w, int grp, int cd)
{
    if (w == NULL || w->volt == NULL || grp < 0 || grp >= EPD_GRP_COUNT) {
        return 0;
    }
    return EPD_XON_GET(w->volt->xon[grp >> 2], grp & 3, cd);
}

/** 所有相的 TP 之和 = 单次扫描的帧周期数。 */
static inline int epd_wave_tp_sum(const epd_wave_t *w)
{
    int sum = 0;
    if (w == NULL) {
        return sum;
    }
    for (int n = 0; n < EPD_GRP_COUNT; n++) {
        sum += epd_wave_tp(w, n, 0) + epd_wave_tp(w, n, 1) + epd_wave_tp(w, n, 2) +
               epd_wave_tp(w, n, 3);
    }
    return sum;
}

/** 把三个集合拼成 159 字节下发顺序。 */
static inline void epd_wave_pack(const epd_wave_t *w, epd_wave_bin_t *bin)
{
    memset(bin, 0, sizeof(*bin));
    if (w != NULL && w->vs != NULL && w->grp != NULL && w->volt != NULL) {
        bin->f.vs = *w->vs;
        bin->f.grp = *w->grp;
        bin->f.volt = *w->volt;
    }
}

/** 电平编码的可读名字，调试打印用 */
static inline const char *epd_vs_name(epd_vs_t v)
{
    switch (v) {
    case EPD_VS_VSS:  return "VSS";
    case EPD_VS_VSH1: return "VSH1";
    case EPD_VS_VSL:  return "VSL";
    case EPD_VS_VSH2: return "VSH2";
    default:          return "?";
    }
}

/** 一块屏的全部静态参数。 */
typedef struct {
    const char *name;                           /**< 注册名，如 "GDEY0154D67" */
    uint16_t width, height;                     /**< 逻辑像素，不要求 8 的倍数 */
    uint16_t mux;                               /**< → 0x01 的 (mux - 1) */
    uint8_t scan_dir;                           /**< → 0x01 第 3 字节 B[2:0]：GD/SM/TB，含面板固有极性 */
    uint8_t entry_mode;                         /**< → 0x11 A[2:0]：AM + ID[1:0]；本项目取 0x03（逐行、X增、Y增） */
    uint8_t temp_sensor;                        /**< → 0x18 */
    uint8_t booster[4];                         /**< → 0x0C；全 0 表示不下发 */
    epd_wave_t wave[EPD_REFRESH_MODE_COUNT];    /**< 按 epd_refresh_mode_t 索引；必填槽由 epd_init 校验 */
#if CONFIG_EPAPER_ENABLE_GRAY
    uint8_t gray_dose[EPD_GRAY_SHADE_COUNT][EPD_GRAY_SHADE_COUNT]; /**< 灰度 dose 表 [src][tgt] */
#endif /* CONFIG_EPAPER_ENABLE_GRAY */
} epd_panel_desc_t;

#endif /* _EPAPER_PANEL_H_ */
