/**
 * @file app_main.c
 * @brief GDEY0154D67 示例入口：按 Kconfig 单项开关选择测试段，
 *        按 F → P → FP → bench → video → GRAY 顺序执行。
 */

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "epaper.h"
#include "epaper_probe.h"

#include "test_common.h"
#include "test_full.h"
#include "test_partial.h"
#include "test_gray.h"
#include "test_calib.h"

static const char *TAG = TEST_TAG;

void app_main(void)
{
    const epd_panel_desc_t *panel = epd_panel_find("GDEY0154D67");
    if (panel == NULL) {
        ESP_LOGE(TAG, "panel not registered");
        return;
    }

    epd_config_t cfg = EPD_CONFIG_ESP32S3_GDEY0154;
    epd_device_t *dev = NULL;
    esp_err_t ret = epd_init(&dev, &cfg, panel);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "epd_init failed: %s", esp_err_to_name(ret));
        return;
    }

#if CONFIG_EXAMPLE_TEST_OTP && CONFIG_EXAMPLE_TEST_FULL
    test_full_run(dev, EPD_REFRESH_FULL_OTP);
#endif
#if CONFIG_EXAMPLE_TEST_FULL
    test_full_run(dev, EPD_REFRESH_FULL);
#endif
#if CONFIG_EXAMPLE_TEST_PARTIAL
    test_partial_run(dev, EPD_REFRESH_PARTIAL);
#endif
#if CONFIG_EXAMPLE_TEST_FP
    test_fp_run(dev);
#endif
#if CONFIG_EXAMPLE_TEST_BENCH
    test_bench_run(dev, 200);
#endif
#if CONFIG_EXAMPLE_TEST_VIDEO
#  if defined(HAVE_VIDEO_DATA)
    test_video_run(dev);
#  else
    ESP_LOGW(TAG, "video test enabled but video_info.h missing, skipped");
#  endif
#endif
#if CONFIG_EXAMPLE_TEST_GRAY
    test_gray_run(dev);
#endif
#if CONFIG_EXAMPLE_TEST_CALIB
    test_calib_run(dev);
#endif
#if CONFIG_EXAMPLE_TEST_OTP // && CONFIG_EXAMPLE_TEST_PARTIAL
    test_partial_run(dev, EPD_REFRESH_PARTIAL_OTP);
    ESP_LOGI(TAG, "== partial_changes : %d ==", epd_partial_changes(dev));
#endif

    epd_probe_dump();

    ESP_LOGI(TAG, "== CAPTURE DONE ==");
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(10000));
    }
}
