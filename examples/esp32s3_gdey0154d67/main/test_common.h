/**
 * @file test_common.h
 * @brief 示例测试公共件：1bpp 画布、方向标、矩形填充、视频数据探测。
 */

#ifndef _TEST_COMMON_H_
#define _TEST_COMMON_H_

#include <stdbool.h>
#include <stdint.h>

/** 所有测试段共用的日志 TAG */
#define TEST_TAG "b1"

/** 示例面板尺寸 200x200 */
#define TEST_WIDTH  200
#define TEST_HEIGHT 200
/** 1bpp 画布字节数 */
#define TEST_FB_BYTES (TEST_WIDTH / 8 * TEST_HEIGHT)

/* 帧参数由 tools/video2epd 生成；缺失时视频测试跳过，其余照常编译 */
#if defined(__has_include)
#  if __has_include("video_info.h")
#    include "video_info.h"
#    define HAVE_VIDEO_DATA 1
#  endif
#endif

/** F 与 P 测试共用的 1bpp 画布 */
extern uint8_t test_bitmap[TEST_FB_BYTES];

/** 方向标：左上 40x40 黑块 + 底部靠左 40x10 黑条（上下左右不对称，判方向用） */
void make_orient(uint8_t *buf, int w, int h);

/** 在 buf 上填一个矩形：white=true 填白(1)，false 填黑(0) */
void fill_rect(uint8_t *buf, int w, int x0, int y0, int rw, int rh, bool white);

#endif /* _TEST_COMMON_H_ */
