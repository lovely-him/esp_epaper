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

/** 一次刷新的快照 */
typedef struct {
    const char *wave;     /**< 波形标识，取自 `epd_wave_t.name`；NULL 表示未选波形 */
    int tp_sum;           /**< TP 合计帧数；OTP 波形无表，为 0 */
    uint8_t update_ctrl;  /**< → 0x22 */
    uint8_t border;       /**< → 0x3C */
    uint32_t duration_us; /**< 控制器激活到 BUSY 释放的实测耗时 */
    uint32_t combo[4];    /**< 平面组合计数，下标 = (0x26 位 << 1) | 0x24 位 */
    uint32_t bits;        /**< 统计的 bit 总数 = fb_size * 8，含每行末尾的填充位 */
} epd_probe_refresh_t;

/** 累计计数 */
typedef struct {
    uint32_t refresh;         /**< 完成的刷新次数 */
    uint32_t bytes;           /**< 写两个平面的 SPI 字节总数 */
    uint32_t busy_timeout;    /**< BUSY 等待超时次数 */
    uint32_t spi_err;         /**< 平面写入失败次数 */
    uint32_t invalid_arg;     /**< 参数校验失败次数 */
    epd_probe_refresh_t last; /**< 最近一次刷新 */
} epd_probe_stats_t;

#if CONFIG_EPAPER_PROBE

extern epd_probe_stats_t g_epd_probe;

#define EPD_PROBE_INC(f)    (g_epd_probe.f++)
#define EPD_PROBE_ADD(f, n) (g_epd_probe.f += (uint32_t)(n))

/** 清零全部计数 */
void epd_probe_reset(void);

/** 记录本次刷新的波形与平面组合分布；不改动计时起点 */
void epd_probe_prepare(const epd_wave_t *wave, const uint8_t *prev, const uint8_t *fb,
                       size_t bytes);

/** 计时起点 */
void epd_probe_begin(void);

/** 计时终点，结果写入 `g_epd_probe.last.duration_us` */
void epd_probe_end(void);

#if CONFIG_EPAPER_PROBE_DUMP
/** 把累计计数与最近一次刷新打到日志 */
void epd_probe_dump(void);
#else
#define epd_probe_dump() do { } while (0)
#endif

#else /* !CONFIG_EPAPER_PROBE */

#define EPD_PROBE_INC(f)                   do { } while (0)
#define EPD_PROBE_ADD(f, n)                do { } while (0)
#define epd_probe_prepare(w, p, f, n)      do { } while (0)
#define epd_probe_begin()                  do { } while (0)
#define epd_probe_end()                    do { } while (0)
#define epd_probe_dump()                   do { } while (0)

#endif /* CONFIG_EPAPER_PROBE */

#endif /* _EPAPER_PROBE_H_ */
