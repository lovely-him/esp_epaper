/**
 * @file test_full.c
 * @brief FULL 测试：F1 全白 / F2 全黑 / F3 方向标。
 */

#include "test_full.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "epaper.h"
#include "epaper_probe.h"

#include "test_common.h"

static const char *TAG = TEST_TAG;

void test_full_run(epd_device_t *dev, epd_refresh_mode_t mode)
{
    ESP_LOGI(TAG, "== F1 full white");
    epd_fill_level(dev, EPD_LEVEL_W);
    epd_refresh(dev, mode, true, NULL);
    vTaskDelay(pdMS_TO_TICKS(1500));

    ESP_LOGI(TAG, "== F2 full black");
    epd_fill_level(dev, EPD_LEVEL_K);
    epd_refresh(dev, mode, true, NULL);
    vTaskDelay(pdMS_TO_TICKS(1500));

    ESP_LOGI(TAG, "== F3 full orient");
    make_orient(test_canvas, TEST_WIDTH, TEST_HEIGHT, EPD_LEVEL_W, EPD_LEVEL_K);
    epd_draw_level_bitmap(dev, test_canvas, sizeof(test_canvas));
    epd_refresh(dev, mode, true, NULL);
    vTaskDelay(pdMS_TO_TICKS(1500));
    epd_probe_dump();
}
