/**
 * @file test_gray.h
 * @brief 灰度测试段接口。
 */

#ifndef _TEST_GRAY_H_
#define _TEST_GRAY_H_

#include "epaper.h"

/** G0 全白 → G1 4 级竖条（视口内）→ G2 全 K 三帧 → G3 视口 L / 视口外 K */
void test_gray_run(epd_device_t *dev);

#endif /* _TEST_GRAY_H_ */
