/**
 * @file test_calib.c
 * @brief 驱动剂量标定测试：CAL1 端点梯尺 + CAL2 4×4 十二跃迁矩阵。
 *
 * 每帧用 `epd_calib_push()` 直接推一剂（不经状态机 / dose 表），
 * 每次刷新后阻塞 `CAL_DELAY_MS` 便于观察或拍照。
 *
 * CAL1（端点梯尺）：屏幕分成 CAL_N 条竖条；第 j 帧只推编号 k ≥ j 的条带，
 *   第 j 帧后条带 k 累计 min(k,j) 剂 → CAL_N 帧跑完，条带 k 累计 k 剂。
 *   连续跑 4 个 pass：推黑 → 推白 → 推黑 → 推白（不清屏），
 *   用于观察每剂效果、饱和阈值（二值）与来回重复性。
 *
 * CAL2（4×4 矩阵）：4 行 = 源档 K/D/L/W，4 列 = 目标档 K/D/L/W，
 *   对角线 4 格不驱动，作为 K/D/L/W 参考色块；其余 12 格各对应一个跃迁。
 *   - 先建立源档行：FULL 白后按行推黑 CAL_SRC_K/D/L_PUSH 剂（W 行 0 剂）；
 *   - 再逐帧把 12 格各向目标推 1 剂（目标更亮 → 推白，更暗 → 推黑；
 *     两张掩码互斥，同帧可混合方向）；
 *   - 某格与目标档的对角参考色块匹配时的帧号，即该跃迁的 dose。
 *
 * 观察结果填 Kconfig 的 12 个 `EPAPER_GRAY_DOSE_*`（或面板表 gray_dose）。
 */

#include "test_calib.h"

#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "test_common.h"

#if CONFIG_EPAPER_ENABLE_GRAY
static const char *TAG = TEST_TAG;

/** 区域数 / 单 pass 最大推数（Kconfig 安全上限 8；先用 4 保守试探） */
#define CAL_N          4
/** 每次刷新后的阻塞延时，便于逐帧观察/拍照 */
#define CAL_DELAY_MS   1500
/** 建立源档时的推黑剂数：K 行推到饱和；D/L 行按 CAL1 端点梯尺读数修改 */
#define CAL_SRC_K_PUSH 4
#define CAL_SRC_D_PUSH 3 /* 默认按 W→D=3，标定后改 */
#define CAL_SRC_L_PUSH 2 /* 默认按 W→L=2，标定后改 */

/** 标定区域占屏幕宽高各 50%（居中；如需左上角对齐把 X/Y 设 0） */
#define CAL_AREA_W (TEST_WIDTH / 2)
#define CAL_AREA_H (TEST_HEIGHT / 2)
#define CAL_AREA_X ((TEST_WIDTH - CAL_AREA_W) / 2)
#define CAL_AREA_Y ((TEST_HEIGHT - CAL_AREA_H) / 2)

#define CAL_STRIDE (TEST_WIDTH / 8)

static uint8_t s_black[TEST_FB_BYTES];
static uint8_t s_white[TEST_FB_BYTES];

static void cal_clear_masks(void)
{
    memset(s_black, 0, sizeof(s_black));
    memset(s_white, 0, sizeof(s_white));
}

/** 在 1bpp 掩码上把矩形 [x0,x1) × [y0,y1) 置 1 */
static void cal_mask_rect(uint8_t *mask, int x0, int x1, int y0, int y1)
{
    for (int y = y0; y < y1; y++) {
        uint8_t *row = mask + (size_t)y * CAL_STRIDE;
        for (int x = x0; x < x1; x++) {
            row[x >> 3] |= (uint8_t)(0x80u >> (x & 7u));
        }
    }
}

/** 打日志 → 推一剂 → 阻塞延时；失败返回 false */
static bool cal_push(epd_device_t *dev, const char *tag, int n)
{
    ESP_LOGI(TAG, "%s n=%d", tag, n);
    esp_err_t err = epd_calib_push(dev, EPD_REFRESH_PARTIAL, s_black, s_white);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "%s n=%d push failed: %s", tag, n, esp_err_to_name(err));
        return false;
    }
    vTaskDelay(pdMS_TO_TICKS(CAL_DELAY_MS));
    return true;
}

/** 置中心 CAL_AREA 之外的全部像素（四周环带：上/下/左/右四条） */
static void cal_mask_outside_center(uint8_t *mask)
{
    cal_mask_rect(mask, 0, TEST_WIDTH, 0, CAL_AREA_Y);                         /* 上 */
    cal_mask_rect(mask, 0, TEST_WIDTH, CAL_AREA_Y + CAL_AREA_H, TEST_HEIGHT);  /* 下 */
    cal_mask_rect(mask, 0, CAL_AREA_X, CAL_AREA_Y, CAL_AREA_Y + CAL_AREA_H);   /* 左 */
    cal_mask_rect(mask, CAL_AREA_X + CAL_AREA_W, TEST_WIDTH,
                  CAL_AREA_Y, CAL_AREA_Y + CAL_AREA_H);                        /* 右 */
}

void test_calib_run(epd_device_t *dev)
{
    char tag[24];

    /* ── CAL1：端点梯尺（4 pass：推黑 → 推白 → 推黑 → 推白，连续不清屏） ── */
    ESP_LOGI(TAG, "== CAL1 full white");
    epd_fill(dev, 1);
    if (epd_refresh(dev, EPD_REFRESH_FULL, NULL) != ESP_OK) {
        return;
    }
    vTaskDelay(pdMS_TO_TICKS(CAL_DELAY_MS));

    for (int pass = 1; pass <= 4; pass++) {
        const bool push_black = (pass == 1 || pass == 3);
        const char *dir = push_black ? "black" : "white";
        for (int j = 1; j <= CAL_N; j++) {
            cal_clear_masks();
            for (int k = j; k <= CAL_N; k++) {
                const int x0 = CAL_AREA_X + ((k - 1) * CAL_AREA_W) / CAL_N;
                const int x1 = CAL_AREA_X + (k * CAL_AREA_W) / CAL_N;
                cal_mask_rect(push_black ? s_black : s_white, x0, x1, CAL_AREA_Y,
                              CAL_AREA_Y + CAL_AREA_H);
            }
            snprintf(tag, sizeof(tag), "== CAL1 p%d %s", pass, dir);
            if (!cal_push(dev, tag, j)) {
                return;
            }
        }
    }

    cal_clear_masks();
    for (int i=0; i<10; i++) {
        cal_push(dev, "hold", 0);
    }
    /* ── CAL1b：中心 25% 之外（四周环带）推白 1 剂 ── */
    cal_clear_masks();
    cal_mask_outside_center(s_white);   /* 中心区域两张掩码都为 0 → 不驱动 */
    if (!cal_push(dev, "== CAL1b outside white", 1)) {
        return;
    }

    return;

    /* ── CAL2：4×4 十二跃迁矩阵（对角 4 格为参考色块） ── */
    ESP_LOGI(TAG, "== CAL2 full white");
    epd_fill(dev, 1);
    if (epd_refresh(dev, EPD_REFRESH_FULL, NULL) != ESP_OK) {
        return;
    }
    vTaskDelay(pdMS_TO_TICKS(CAL_DELAY_MS));

    /* 建立源档行：行 r 的像素全部推黑 need[r] 剂（行 0=K 1=D 2=L 3=W） */
    const int need[4] = {CAL_SRC_K_PUSH, CAL_SRC_D_PUSH, CAL_SRC_L_PUSH, 0};
    for (int j = 1; j <= CAL_SRC_K_PUSH; j++) {
        cal_clear_masks();
        for (int r = 0; r < 4; r++) {
            if (need[r] >= j) {
                const int y0 = CAL_AREA_Y + (r * CAL_AREA_H) / 4;
                const int y1 = CAL_AREA_Y + ((r + 1) * CAL_AREA_H) / 4;
                cal_mask_rect(s_black, CAL_AREA_X, CAL_AREA_X + CAL_AREA_W, y0, y1);
            }
        }
        if (!cal_push(dev, "== CAL2 setup", j)) {
            return;
        }
    }

    /* 扫描：每帧给 12 个非对角格各推 1 剂（目标更亮 → 推白，更暗 → 推黑） */
    for (int j = 1; j <= CAL_N; j++) {
        cal_clear_masks();
        for (int r = 0; r < 4; r++) {
            const int y0 = CAL_AREA_Y + (r * CAL_AREA_H) / 4;
            const int y1 = CAL_AREA_Y + ((r + 1) * CAL_AREA_H) / 4;
            for (int c = 0; c < 4; c++) {
                if (c == r) {
                    continue; /* 对角：参考色块，不动 */
                }
                const int x0 = CAL_AREA_X + (c * CAL_AREA_W) / 4;
                const int x1 = CAL_AREA_X + ((c + 1) * CAL_AREA_W) / 4;
                cal_mask_rect(c > r ? s_white : s_black, x0, x1, y0, y1);
            }
        }
        if (!cal_push(dev, "== CAL2 sweep", j)) {
            return;
        }
    }
}
#endif /* CONFIG_EPAPER_ENABLE_GRAY */
