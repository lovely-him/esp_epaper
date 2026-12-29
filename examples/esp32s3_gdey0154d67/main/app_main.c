/**
 * @file app_main.c
 * @brief GDEY0154D67 示例入口：共用测试套件 + 本示例可选资源。
 */
#include <string.h>
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "epaper.h"
#include "epd_test.h"

#if defined(__has_include)
#if __has_include("gray_image.h")
#include "gray_image.h"
#define HAVE_GRAY_IMAGE 1
#endif
#if __has_include("video_bw_info.h")
#include "video_bw_info.h"
#define HAVE_VIDEO_BW 1
#endif
#if __has_include("video_gray_info.h")
#include "video_gray_info.h"
#define HAVE_VIDEO_GRAY 1
#endif
#endif

static const char *TAG = "gdey";

void app_main(void)
{
    const epd_panel_desc_t *panel = epd_panel_find("GDEY0154D67");
    epd_config_t cfg = EPD_CONFIG_ESP32S3_GDEY0154;
    epd_device_t *dev = NULL;
    epd_test_t test;
    epd_test_assets_t a = {0};
    esp_err_t ret = panel ? epd_init(&dev, &cfg, panel) : ESP_ERR_NOT_FOUND;
    if (ret == ESP_OK) ret = epd_test_init(&test, dev, panel);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "init: %s", esp_err_to_name(ret));
        return;
    }
#if defined(HAVE_GRAY_IMAGE)
    EPD_TEST_SET_IMAGE(&a, gray_image, GRAY_IMAGE);
#endif
#if defined(HAVE_VIDEO_BW)
    EPD_TEST_ADD_VIDEO(&a, panel, "VIDEO[2]", "video_bw", VIDEO_BW, 2);
#endif
#if defined(HAVE_VIDEO_GRAY)
    EPD_TEST_ADD_VIDEO(&a, panel, "VIDEO[4]", "video_gray", VIDEO_GRAY, 4);
#endif
    epd_test_run_all(&test, &a);
    epd_test_free(&test);
    ESP_LOGI(TAG, "== CAPTURE DONE ==");
    while (1) vTaskDelay(pdMS_TO_TICKS(10000));
}
