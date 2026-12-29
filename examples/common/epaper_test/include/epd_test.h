/**
 * @file epd_test.h
 * @brief 共用示例测试套件：面板无关画布与全部测试流程。
 */
#ifndef _EPD_TEST_H_
#define _EPD_TEST_H_
#include <stddef.h>
#include <stdint.h>
#include "epaper.h"

typedef struct {
    epd_device_t *dev;
    const epd_panel_desc_t *panel;
    int width, height, stride, stride_level;
    size_t canvas_bytes;
    uint8_t *canvas;
} epd_test_t;

#define EPD_TEST_MAX_VIDEOS 4
typedef struct {
    const char *name;
    const char *partition;
    unsigned fps, frames;
    uint8_t levels;
} epd_test_video_t;

typedef struct {
    const uint8_t *gray_image;
    int gray_w, gray_h;
    size_t gray_bytes;
    epd_test_video_t videos[EPD_TEST_MAX_VIDEOS];
    int video_count;
} epd_test_assets_t;

#define EPD_TEST_SET_IMAGE(a, img, m) do { \
    (a)->gray_image = (img); \
    (a)->gray_w = m##_WIDTH; \
    (a)->gray_h = m##_HEIGHT; \
    (a)->gray_bytes = m##_BYTES; \
} while (0)

#define EPD_TEST_ADD_VIDEO(a, panel, tag, part, m, lv) do { \
    if (m##_WIDTH == (panel)->width && m##_HEIGHT == (panel)->height && \
        (a)->video_count < EPD_TEST_MAX_VIDEOS) { \
        epd_test_video_t *v = &(a)->videos[(a)->video_count++]; \
        v->name = (tag); \
        v->partition = (part); \
        v->fps = m##_FPS; \
        v->frames = m##_FRAME_COUNT; \
        v->levels = (lv); \
    } \
} while (0)

esp_err_t epd_test_init(epd_test_t *t, epd_device_t *dev, const epd_panel_desc_t *panel);
void epd_test_free(epd_test_t *t);
void epd_test_run_all(epd_test_t *t, const epd_test_assets_t *assets);
#endif
