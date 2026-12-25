/**
 * @file test_common.h
 * @brief 示例测试公共件：2bpp 4 级画布与统一画布视频播放。
 */

#ifndef _TEST_COMMON_H_
#define _TEST_COMMON_H_

#include <stdbool.h>
#include <stdint.h>

#include "epaper.h"

/** 所有测试段共用的日志 TAG */
#define TEST_TAG "b1"

/** 示例面板尺寸 200x200 */
#define TEST_WIDTH  200
#define TEST_HEIGHT 200
/** 2bpp 画布字节数：(width + 3) / 4 * height */
#define TEST_CANVAS_BYTES (((TEST_WIDTH + 3) / 4) * TEST_HEIGHT)
/** 1bpp 控制平面 / 校准掩码字节数 */
#define TEST_MASK_BYTES ((TEST_WIDTH + 7) / 8 * TEST_HEIGHT)

/* 两个统一 2bpp 画布视频的数据头由 tools/video2epd 生成；缺失时对应段跳过 */
#if defined(__has_include)
#  if __has_include("video_bw_info.h")
#    include "video_bw_info.h"
#    define HAVE_VIDEO_BW 1
#  endif
#  if __has_include("video_gray_info.h")
#    include "video_gray_info.h"
#    define HAVE_VIDEO_GRAY 1
#  endif
#endif

/** 测试共用的 2bpp 4 级画布 */
extern uint8_t test_canvas[TEST_CANVAS_BYTES];

/** 用一档 K/D/L/W 填满整块 2bpp 画布 */
void canvas_fill(uint8_t *buf, int w, int h, uint8_t level);

/** 在 2bpp 画布上填充矩形 [x0,x0+rw) × [y0,y0+rh) 为目标档 */
void canvas_rect(uint8_t *buf, int w, int x0, int y0, int rw, int rh, uint8_t level);

/** 方向标：左上 40x40 色块 + 底部靠左 40x10 色条（上下左右不对称，判方向用） */
void make_orient(uint8_t *buf, int w, int h, uint8_t background, uint8_t foreground);

/** 从 Flash 分区逐帧读取统一 2bpp 画布并播放（结束时自动收尾到 IDLE） */
bool test_video_play(epd_device_t *dev, const char *name, const char *partition,
                     unsigned fps, unsigned frames);

#endif /* _TEST_COMMON_H_ */
