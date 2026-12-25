/**
 * @file test_partial.h
 * @brief PARTIAL 测试段接口。
 */

#ifndef _TEST_PARTIAL_H_
#define _TEST_PARTIAL_H_

#include "epaper.h"

/**
 * 自定义快刷演示（mode 为 PARTIAL 或 PARTIAL_OTP）：
 * 1. 连续写白 N 步：静态背景/方向标不变，动态格逐个 K→W；
 * 2. 连续写黑 N 步：静态背景/方向标不变，动态格逐个 W→K；
 * 3. 双向实时动画：移动黑块每帧同时擦除旧位置、写入新位置。
 */
void test_partial_run(epd_device_t *dev, epd_refresh_mode_t mode);

/** 连续局刷 bench（200 帧验收，自包含：先 FULL 白屏） */
void test_bench_run(epd_device_t *dev, int frames);

/** 二值画布动画（Bad Apple；video_bw 分区；自包含 FULL 白屏） */
void test_video_run(epd_device_t *dev);

#endif /* _TEST_PARTIAL_H_ */
