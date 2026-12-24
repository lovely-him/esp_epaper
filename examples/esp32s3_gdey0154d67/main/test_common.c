/**
 * @file test_common.c
 * @brief 示例测试公共件：1bpp 画布、方向标、矩形填充。
 */

#include "test_common.h"

#include <string.h>

uint8_t test_bitmap[TEST_FB_BYTES];

/**
 * 方向标：左上 40x40 黑块 + 底部靠左 40x10 黑条。上下、左右都不对称，
 * 所以四个方向在屏幕上互不相同，一眼可判。白 = 1，黑 = 0。
 */
void make_orient(uint8_t *buf, int w, int h)
{
    const int stride = (w + 7) / 8;
    memset(buf, 0xFF, (size_t)stride * (size_t)h); /* 白底 */

    for (int y = 0; y < 40; y++) { /* 左上大方块 */
        for (int x = 0; x < 40; x++) {
            const uint8_t mask = (uint8_t)(0x80u >> (x & 7));
            buf[(size_t)y * (size_t)stride + (size_t)(x >> 3)] &= (uint8_t)~mask;
        }
    }
    for (int y = h - 10; y < h; y++) { /* 底部靠左长条，故意与上方方块错位 */
        for (int x = 40; x < 80; x++) {
            const uint8_t mask = (uint8_t)(0x80u >> (x & 7));
            buf[(size_t)y * (size_t)stride + (size_t)(x >> 3)] &= (uint8_t)~mask;
        }
    }
}

/** 在 buf 上填一个矩形：white=true 填白(1)，false 填黑(0) */
void fill_rect(uint8_t *buf, int w, int x0, int y0, int rw, int rh, bool white)
{
    const int stride = (w + 7) / 8;
    for (int y = y0; y < y0 + rh; y++) {
        for (int x = x0; x < x0 + rw; x++) {
            const uint8_t mask = (uint8_t)(0x80u >> (x & 7));
            uint8_t *p = &buf[(size_t)y * (size_t)stride + (size_t)(x >> 3)];
            *p = white ? (uint8_t)(*p | mask) : (uint8_t)(*p & ~mask);
        }
    }
}
