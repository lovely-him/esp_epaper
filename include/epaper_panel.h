/**
 * @file epaper_panel.h
 * @brief 面板描述：波形表、刷新模式、面板静态参数。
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

/** 完整波形字节数：前 153 走 0x32，后 6 走 0x3F/0x03/0x04/0x2C */
#define EPD_WAVE_BYTES 159
/** 走 0x32 一次写入的部分 */
#define EPD_LUT_BYTES  153

/**
 * @brief 波形表里 2bit 电平编码。
 * 编码含义见 SSD1681 Rev 0.13 Table 6-5。
 */
typedef enum {
    EPD_VS_VSS  = 0, /**< 00 源极接地，不驱动 */
    EPD_VS_VSH1 = 1, /**< 01 正向，推黑 */
    EPD_VS_VSL  = 2, /**< 10 负向，推白 */
    EPD_VS_VSH2 = 3, /**< 11 第二正向档（灰度弱剂量） */
} epd_vs_t;

/**
 * @brief 159 字节波形表。
 */
typedef union {
    uint8_t raw[EPD_WAVE_BYTES];      /**< 下发顺序，可逐字节对照厂商表 */
    struct __attribute__((packed)) {
        uint8_t vs[5][12];            /**<   0.. 59  VS[nX-LUTm] */
        struct {
            uint8_t tp_a, tp_b, sr_ab, tp_c, tp_d, sr_cd, rp;
        } grp[12];                    /**<  60..143  组 n 起点 = 60 + 7n */
        uint8_t fr[6];                /**< 144..149  半字节打包 12 个 FR */
        uint8_t xon[3];               /**< 150..152  每字节 4 组 */
        uint8_t eopt;                 /**< 153  → 0x3F */
        uint8_t vgh;                  /**< 154  → 0x03 */
        uint8_t vsh1, vsh2, vsl;      /**< 155..157 → 0x04 */
        uint8_t vcom;                 /**< 158  → 0x2C */
    } f;
} epd_wave_t;

_Static_assert(sizeof(epd_wave_t) == EPD_WAVE_BYTES, "waveform must stay 159 bytes");

/* ── 访问器：正交于 raw，越界一律返回 0 ─────────────────────────────── */

/** 取 LUT `lut`(0..4)、组 `grp`(0..11)、相 `phase`(0=A .. 3=D) 的电平编码 */
static inline uint8_t epd_wave_vs(const epd_wave_t *w, int lut, int grp, int phase)
{
    if (w == NULL || lut < 0 || lut > 4 || grp < 0 || grp > 11 || phase < 0 || phase > 3) {
        return 0;
    }
    return (uint8_t)((w->f.vs[lut][grp] >> (6 - 2 * phase)) & 0x03u);
}

/** 取组 `grp`、相 `phase`(0=A 1=B 2=C 3=D) 的持续帧周期数；0 表示跳过该相 */
static inline uint8_t epd_wave_tp(const epd_wave_t *w, int grp, int phase)
{
    const uint8_t *g;
    if (w == NULL || grp < 0 || grp > 11) {
        return 0;
    }
    g = &w->raw[60 + 7 * grp];
    switch (phase) {
    case 0:  return g[0]; /* tp_a */
    case 1:  return g[1]; /* tp_b */
    case 2:  return g[3]; /* tp_c */
    case 3:  return g[4]; /* tp_d */
    default: return 0;
    }
}

/** 取组 `grp` 的相间重复次数；`cd` = 0 指 A/B 之间，1 指 C/D 之间 */
static inline uint8_t epd_wave_sr(const epd_wave_t *w, int grp, int cd)
{
    if (w == NULL || grp < 0 || grp > 11) {
        return 0;
    }
    return w->raw[60 + 7 * grp + (cd ? 5 : 2)];
}

/** 取组 `grp` 的整组重复次数 */
static inline uint8_t epd_wave_rp(const epd_wave_t *w, int grp)
{
    if (w == NULL || grp < 0 || grp > 11) {
        return 0;
    }
    return w->raw[60 + 7 * grp + 6];
}

/**
 * @brief 取组 `grp` 的帧率选择值（0..7）。
 * 打包方式：`fr[0]` 高半字节 = FR[0]，低半字节 = FR[1]（SSD1681 Rev 0.13）。
 */
static inline uint8_t epd_wave_fr(const epd_wave_t *w, int grp)
{
    uint8_t b;
    if (w == NULL || grp < 0 || grp > 11) {
        return 0;
    }
    b = w->f.fr[grp >> 1];
    return (uint8_t)((grp & 1) ? (b & 0x0Fu) : (b >> 4));
}

/**
 * @brief 取组 `grp` 的全 gate 开启位；`cd` = 0 指 A/B 相，1 指 C/D 相。
 */
static inline uint8_t epd_wave_xon(const epd_wave_t *w, int grp, int cd)
{
    uint8_t bit;
    if (w == NULL || grp < 0 || grp > 11) {
        return 0;
    }
    bit = (uint8_t)((grp & 3) * 2 + (cd ? 1 : 0));
    return (uint8_t)((w->f.xon[grp >> 2] >> bit) & 0x01u);
}

/**
 * @brief 所有相的 TP 之和 = 单次扫描的帧周期数。
 * 单次耗时估算与 BUSY 超时阈值都由本函数**算出**，不另设派生字段。
 */
static inline int epd_wave_tp_sum(const epd_wave_t *w)
{
    int sum = 0;
    if (w == NULL) {
        return 0;
    }
    for (int n = 0; n < 12; n++) {
        sum += epd_wave_tp(w, n, 0) + epd_wave_tp(w, n, 1) + epd_wave_tp(w, n, 2) +
               epd_wave_tp(w, n, 3);
    }
    return sum;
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

/**
 * @brief 一次刷新的完整配置：波形 + 显示更新序列 + 边框波形。
 *
 * 三者绑定，因为换波形必然要换配套的 0x22 序列。
 */
typedef struct {
    const epd_wave_t *wave;  /**< 波形（含 6 字节电压） */
    uint8_t update_ctrl;     /**< → 0x22 显示更新序列，如 0xC7 / 0xCF */
    uint8_t border;          /**< → 0x3C 边框波形 */
} epd_mode_t;

/**
 * @brief 一块屏的全部静态参数。
 */
typedef struct {
    const char *name;        /**< 注册名，如 "GDEY0154D67" */
    uint16_t width, height;  /**< 逻辑像素，不要求 8 的倍数 */
    uint16_t mux;            /**< → 0x01 的 (mux - 1) */
    uint8_t scan_dir;        /**< → 0x01 第 3 字节 B[2:0]：GD/SM/TB，含面板固有极性 */
    uint8_t entry_mode;      /**< → 0x11 A[2:0]：AM + ID[1:0]；本项目取 0x03（逐行、X增、Y增） */
    uint8_t temp_sensor;     /**< → 0x18 */
    uint8_t booster[4];      /**< → 0x0C；全 0 表示不下发 */
    epd_mode_t full;         /**< 全刷 */
    epd_mode_t partial;      /**< 局刷 */
    epd_mode_t fast_weak;    /**< 快刷 · HOLD 弱推 */
    epd_mode_t fast_silent;  /**< 快刷 · HOLD 静默 */
} epd_panel_desc_t;

#endif /* _EPAPER_PANEL_H_ */
