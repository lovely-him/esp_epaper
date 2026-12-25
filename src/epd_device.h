/**
 * @file epd_device.h
 * @brief 设备内部结构与控制器操作表。
 *
 * 唯一被多层共用的私有头：控制器填写 `ops`，快刷层与编排层通过 `ops` 调用，
 * 三方必须看到同一份定义。
 *
 * 对外只暴露不完整类型 `epd_device_t`（见 `include/epaper.h`），
 * 因此 SPI 句柄与引脚不会泄漏到公开 API。
 */

#ifndef _EPD_DEVICE_H_
#define _EPD_DEVICE_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#include "sdkconfig.h"

#include "epaper_config.h"
#include "epaper_panel.h"

#include "epaper_spi.h"

typedef struct epd_device epd_device_t;

/** 两个 RAM 平面。 */
typedef enum {
    EPD_PLANE_BW = 0,  /**< → 0x24 */
    EPD_PLANE_RED = 1, /**< → 0x26 */
} epd_plane_t;

/** 逐帧推进模式（PARTIAL）的帧间状态。 */
typedef enum {
    EPD_DRIVE_IDLE = 0,        /**< 静止：无待驱动像素，且 HOLD 封口帧已送出 */
    EPD_DRIVE_ACTIVE,          /**< 仍有像素未推完 */
    EPD_DRIVE_ACTIVE_MAINT,    /**< 当前活动帧已合并白维护；本帧结算完直接进 HOLD */
    EPD_DRIVE_MAINT_PENDING,   /**< 活动结束，下一帧做最终白维护 */
    EPD_DRIVE_HOLD_PENDING,    /**< 主动波形结束，下一帧送零掩码 HOLD 封口 */
} epd_drive_state_t;

/** 只写屏幕的硬件健康状态：无法读回，只能尽力而为 */
typedef enum {
    EPD_PANEL_OK = 0,       /**< 正常 */
    EPD_PANEL_NEED_RESET,   /**< BUSY/SPI 出错，下次操作前尝试复位 */
    EPD_PANEL_DEAD,         /**< 复位失败，后续指令全部跳过 */
} epd_panel_health_t;

#define EPD_LEVEL_STEP 64u
#define EPD_WHITE_MAINT_THRESHOLD CONFIG_EPAPER_WHITE_MAINT_THRESHOLD

/** 每像素快刷状态，2 字节 */
typedef struct {
    uint8_t level; /**< 0..192：当前电平，K=0 / D=64 / L=128 / W=192 */
    uint8_t flags; /**< bit7..6 = target；bit5..0 = 剩余扫描次数（0 = 已稳定） */
} epd_pixel_state_t;

static inline unsigned epd_state_target(uint8_t flags)
{
    return (unsigned)(flags >> 6);
}

static inline unsigned epd_state_rem(uint8_t flags)
{
    return (unsigned)(flags & 0x3Fu);
}

static inline uint8_t epd_state_flags(unsigned target, unsigned rem)
{
    return (uint8_t)(((target & 0x03u) << 6) | (rem & 0x3Fu));
}

/** 控制器操作表。 */
typedef struct {
    /** 控制器初始化：硬复位 + 0x12 + 0x01 + 0x11 + 窗口 + 0x18 + booster */
    esp_err_t (*init)(epd_device_t *dev);

    /** 进入某个刷新模式：写 LUT 与尾部电压，并按模式切换 ping-pong 与升压保持 */
    esp_err_t (*enter_mode)(epd_device_t *dev, const epd_wave_t *wave);

    /** 按 wave 的更新序列触发一次激活并布防 BUSY，立即返回；等待由编排层负责 */
    esp_err_t (*refresh)(epd_device_t *dev, const epd_wave_t *wave);

    /** 把一块 1bpp 数据写入指定平面；`buf` 按行连续存放，行宽 = w/8 */
    esp_err_t (*write_plane)(epd_device_t *dev, epd_plane_t plane, int x, int y, int w, int h,
                             const uint8_t *buf);

    /** 进入深度睡眠 */
    esp_err_t (*sleep)(epd_device_t *dev);
} epd_ctrl_ops_t;

struct epd_device {
    /* ── 外部绑定与硬件接口 ─────────────────────────────────── */
    const epd_panel_desc_t *panel;   /**< 静态面板参数 */
    const epd_ctrl_ops_t *ops;       /**< 控制器操作表 */
    epd_spi_t spi;                   /**< SPI 与 BUSY 原语上下文 */

    /* ── 几何尺寸（由 panel 推导） ─────────────────────────── */
    size_t level_size;               /**< stride_level * height（2bpp 画布尺寸） */
    size_t fb_size;                  /**< stride * height（1bpp 平面 / 掩码尺寸） */
    uint16_t stride_level;           /**< (width + 3) / 4 */
    uint16_t stride;                 /**< (width + 7) / 8 */

    /* ── 目标画布（2bpp，FULL / PARTIAL 共享） ─────────────── */
    uint8_t *framebuffer;            /**< 2bpp 目标画布；异步刷新期间允许被改写 */
    uint8_t *target_cache;           /**< 已同步进 pixel 状态的 2bpp 目标快照 */

    /* ── 输出平面与局刷像素状态 ───────────────────────────── */
    uint8_t *mask_white;             /**< 1bpp 平面：FULL 投影 / PARTIAL 推白；收尾前兼作已显示快照 */
    uint8_t *mask_black;             /**< 1bpp 平面：PARTIAL 推黑 */
    epd_pixel_state_t *pixel;        /**< 逐像素局刷状态，width * height 个 */
    uint8_t *settled_white;          /**< 局刷性能缓存：已稳定 W 位图，非硬件平面 */

    /* ── 刷新模式与 PARTIAL 状态机 ─────────────────────────── */
    epd_refresh_mode_t current_mode; /**< 已装载的刷新模式 */
    epd_drive_state_t drive_state;   /**< 逐帧推进状态机 */
    uint8_t maint_ticks;             /**< 距上次白色维护的活动扫描次数 */
    uint32_t partial_changes;        /**< 自上次全刷以来累计变化像素数（饱和） */
    bool canvas_dirty;               /**< 画布自上次 pre_display 消费后有修改 */

    /* ── 异步 BUSY 等待与硬件健康状态 ─────────────────────── */
    bool refresh_pending;            /**< 已激活一帧，BUSY 尚未等待 */
    epd_panel_health_t health;       /**< 只写屏幕的错误状态 */

    /* ── 生命周期 ───────────────────────────────────────────── */
    bool initialized;                /**< 是否已初始化且未休眠 */
};

/** 行跨距：逻辑宽 → 字节数。全仓库只有这一处定义。 */
static inline uint16_t epd_stride_of(uint16_t width)
{
    return (uint16_t)((width + 7u) / 8u);
}

/** 2bpp 行跨距：逻辑宽 → 字节数（4 像素/字节）。 */
static inline uint16_t epd_stride_level_of(uint16_t width)
{
    return (uint16_t)((width + 3u) / 4u);
}

#endif /* _EPD_DEVICE_H_ */
