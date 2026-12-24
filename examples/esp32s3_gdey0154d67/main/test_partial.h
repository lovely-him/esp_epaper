/**
 * @file test_partial.h
 * @brief PARTIAL 测试段接口。
 */

#ifndef _TEST_PARTIAL_H_
#define _TEST_PARTIAL_H_

#include "epaper.h"

/** P1–P8 方块增删（mode 为 PARTIAL 或 PARTIAL_OTP；清场/方向标自动选对应 FULL） */
void test_partial_run(epd_device_t *dev, epd_refresh_mode_t mode);

/** FP1 全黑 FULL → FP2 局刷全白 */
void test_fp_run(epd_device_t *dev);

/** 连续局刷 bench（自包含：先 FULL 白屏） */
void test_bench_run(epd_device_t *dev, int frames);

/** 视频播放（自包含：先 FULL 白屏；需要 video_info.h） */
void test_video_run(epd_device_t *dev);

#endif /* _TEST_PARTIAL_H_ */
