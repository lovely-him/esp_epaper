/**
 * @file test_gray.h
 * @brief 4 级灰度图片测试段接口。
 */

#ifndef _TEST_GRAY_H_
#define _TEST_GRAY_H_

#include "epaper.h"

/**
 * 4 级灰度测试：
 * 1. 从全黑基线推白显示完整灰度图；
 * 2. 从全白基线推黑显示完整灰度图；
 * 3. 左右分屏对比；
 * 4. 4 级灰度画布动画（video_gray 分区，railgun）。
 */
void test_gray_run(epd_device_t *dev);

#endif /* _TEST_GRAY_H_ */
