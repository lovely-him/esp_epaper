/**
 * @file epaper_probe.h
 * @brief 运行期探针：刷新耗时、平面组合分布、错误计数。
 *
 * 库内部只写数据，从不主动打印；需要时由应用层调用 `epd_probe_dump()`。
 */

#ifndef _EPAPER_PROBE_H_
#define _EPAPER_PROBE_H_

#include <stddef.h>
#include <stdint.h>

#include "sdkconfig.h"

#include "epaper_panel.h"

/** `epd_probe_refresh_t.stage_us` 的下标 */
typedef enum {
    EPD_PROBE_STAGE_MASK = 0, /**< 差分掩码与配额汇总 */
    EPD_PROBE_STAGE_PLANE,    /**< 两个平面的 SPI 下发 */
    EPD_PROBE_STAGE_PREPARE,  /**< 平面组合统计（仅探针开启时存在） */
    EPD_PROBE_STAGE_ACTIVATE, /**< 激活与 BUSY 等待，应等于 `duration_us` */
    EPD_PROBE_STAGE_BUDGET,   /**< 显示后回写：配额/灰度状态与屏上快照 */
    EPD_PROBE_STAGE_COUNT,
} epd_probe_stage_t;

/** 一次刷新的快照 */
typedef struct {
    const epd_wave_t *wave; /**< 波形指针；NULL 表示未选波形 */
    uint32_t duration_us;   /**< 控制器激活到 BUSY 释放的实测耗时 */
    uint32_t stage_us[EPD_PROBE_STAGE_COUNT]; /**< 各段耗时，下标见 `epd_probe_stage_t` */
    uint32_t combo[4];      /**< 平面组合计数，下标 = (0x26 位 << 1) | 0x24 位 */
    uint32_t bits;          /**< 统计的 bit 总数 = fb_size * 8，含每行末尾的填充位 */
} epd_probe_refresh_t;

/** 累计计数 */
typedef struct {
    uint32_t refresh;         /**< 完成的刷新次数 */
    uint32_t bytes;           /**< 写两个平面的 SPI 字节总数 */
    uint32_t busy_timeout;    /**< BUSY 等待超时次数 */
    uint32_t spi_err;         /**< SPI 命令/平面写入失败次数 */
    uint32_t invalid_arg;     /**< 参数校验失败次数 */
    epd_probe_refresh_t last; /**< 最近一次刷新 */
} epd_probe_stats_t;

#if CONFIG_EPAPER_PROBE

extern epd_probe_stats_t g_epd_probe;

/* 错误与流量计数：每次刷新几次自增，开销可忽略 */
#if CONFIG_EPAPER_PROBE_COUNTERS
#define EPD_PROBE_INC(f)    (g_epd_probe.f++)
#define EPD_PROBE_ADD(f, n) (g_epd_probe.f += (uint32_t)(n))
#else
#define EPD_PROBE_INC(f)    do { } while (0)
#define EPD_PROBE_ADD(f, n) do { } while (0)
#endif

/** 清零全部计数 */
void epd_probe_reset(void);

#if CONFIG_EPAPER_PROBE_TIMING
/** 记录本次刷新的波形元数据（`dump` 的 last 行使用）；不改动计时起点 */
void epd_probe_meta(const epd_wave_t *wave);
#else
#define epd_probe_meta(w) do { } while (0)
#endif

#if CONFIG_EPAPER_PROBE_COMBO
/** 统计两个 RAM 平面的四种组合占比（`dump` 的 combo 行使用） */
void epd_probe_combo(const uint8_t *prev, const uint8_t *fb, size_t bytes);
#else
#define epd_probe_combo(p, f, n) do { } while (0)
#endif

/* 分段计时：每次刷新约 7 次 esp_timer_get_time */
#if CONFIG_EPAPER_PROBE_TIMING
void epd_probe_timing_begin(void);
void epd_probe_timing_end(void);
void epd_probe_timing_lap_begin(void);
void epd_probe_timing_lap(epd_probe_stage_t stage);

/** 计时起点 */
#define epd_probe_begin()     epd_probe_timing_begin()
/** 计时终点，结果写入 `duration_us` */
#define epd_probe_end()       epd_probe_timing_end()
/** 分段计时起点：清零 `stage_us[]` 并记下时刻 */
#define epd_probe_lap_begin() epd_probe_timing_lap_begin()
/** 结算上一段耗时记到 `stage_us[stage]`，并开始计下一段 */
#define epd_probe_lap(s)      epd_probe_timing_lap(s)
/** 组合统计阶段：未启用 combo 时完全省略 */
#if CONFIG_EPAPER_PROBE_COMBO
#define epd_probe_lap_prepare() epd_probe_timing_lap(EPD_PROBE_STAGE_PREPARE)
#else
#define epd_probe_lap_prepare() do { } while (0)
#endif
#else
#define epd_probe_begin()        do { } while (0)
#define epd_probe_end()          do { } while (0)
#define epd_probe_lap_begin()    do { } while (0)
#define epd_probe_lap(s)         do { } while (0)
#define epd_probe_lap_prepare()  do { } while (0)
#endif

#if CONFIG_EPAPER_PROBE_DUMP
/** 把累计计数与最近一次刷新打到日志 */
void epd_probe_dump(void);
#else
#define epd_probe_dump() do { } while (0)
#endif

#else /* !CONFIG_EPAPER_PROBE */

#define EPD_PROBE_INC(f)                   do { } while (0)
#define EPD_PROBE_ADD(f, n)                do { } while (0)
#define epd_probe_meta(w)                  do { } while (0)
#define epd_probe_combo(p, f, n)           do { } while (0)
#define epd_probe_begin()                  do { } while (0)
#define epd_probe_end()                    do { } while (0)
#define epd_probe_lap_begin()              do { } while (0)
#define epd_probe_lap(s)                   do { } while (0)
#define epd_probe_dump()                   do { } while (0)

#endif /* CONFIG_EPAPER_PROBE */

#endif /* _EPAPER_PROBE_H_ */
