/**
 * @file epaper_config.h
 * @brief 运行期硬件配置：引脚、SPI。零依赖。
 *
 * 引脚与总线是硬件差异，只能来自本文件与预设宏，控制器与面板数据都不得出现具体引脚号。
 */

#ifndef _EPAPER_CONFIG_H_
#define _EPAPER_CONFIG_H_

#include <stdbool.h>
#include <stdint.h>

/** `spi_host` 的取值为 ESP-IDF 的 `spi_host_device_t`；常用值 1 = SPI2_HOST */
#define EPD_CONFIG_SPI_HOST_2 1

/**
 * @brief 一次初始化需要的全部硬件参数。
 */
typedef struct {
    int pin_busy;          /**< BUSY 输入 */
    int pin_rst;           /**< 硬复位输出 */
    int pin_dc;            /**< 数据/命令选择 */
    int pin_cs;            /**< 片选 */
    int pin_sclk;          /**< SCLK */
    int pin_mosi;          /**< MOSI */
    int spi_host;          /**< spi_host_device_t 的数值 */
    uint32_t spi_hz;       /**< SCK 频率 */
    bool busy_active_high; /**< true = 高电平表示忙 */
} epd_config_t;

/**
 * @brief ESP32-S3-WROOM + 1.54" GDEY0154D67 的整组预设。
 *
 * 引脚来自本项目实际接线；换板时新增一个预设宏，不要改控制器。
 * `busy_active_high = true` 依据 SSD1681 手册 BUSY 极性（高 = 忙）。
 */
#define EPD_CONFIG_ESP32S3_GDEY0154                            \
    {                                                          \
        .pin_busy = 3,                                         \
        .pin_rst = 46,                                         \
        .pin_dc = 9,                                           \
        .pin_cs = 10,                                          \
        .pin_sclk = 11,                                        \
        .pin_mosi = 12,                                        \
        .spi_host = EPD_CONFIG_SPI_HOST_2,                     \
        .spi_hz = 40 * 1000 * 1000,                            \
        .busy_active_high = true,                              \
    }

#endif /* _EPAPER_CONFIG_H_ */
