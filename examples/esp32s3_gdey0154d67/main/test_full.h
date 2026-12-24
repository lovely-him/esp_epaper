/**
 * @file test_full.h
 * @brief FULL 测试段接口。
 */

#ifndef _TEST_FULL_H_
#define _TEST_FULL_H_

#include "epaper.h"

/** F1 白 → F2 黑 → F3/F4 方向标（mode 为 FULL 或 FULL_OTP） */
void test_full_run(epd_device_t *dev, epd_refresh_mode_t mode);

#endif /* _TEST_FULL_H_ */
