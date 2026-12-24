/**
 * @file test_calib.h
 * @brief 驱动剂量标定测试段接口。
 */

#ifndef _TEST_CALIB_H_
#define _TEST_CALIB_H_

#include "epaper.h"

/** CAL1 端点梯尺（推黑/推白、正反正反）+ CAL2 4×4 十二跃迁矩阵 */
void test_calib_run(epd_device_t *dev);

#endif /* _TEST_CALIB_H_ */
