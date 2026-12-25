/**
 * @file epaper_spi.h
 * @brief SPI 原语：字节收发、DC/CS 时序、复位、BUSY 等待。
 *
 * 本层只认字节，不认任何寄存器语义：命令码在 `ssd16xx_regs.h`，本层不知道 `0x32` 是什么。
 *
 * CS 由 SPI 外设产生（`spics_io_num = pin_cs`）：每次 transmit 自动拉低/拉高，
 * 命令与数据各成一个 CS 周期。BUSY 用 GPIO 中断（上升沿 + 下降沿配对）等待，
 * 等待期间任务阻塞、让出 CPU。
 */

#ifndef _EPAPER_SPI_H_
#define _EPAPER_SPI_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "epaper_config.h"

/** 单次 transmit 的最大字节数；更大的块由实现自动切分 */
#define EPD_SPI_CHUNK 4096
/** 刷新 BUSY 等待默认超时 */
#define EPD_SPI_BUSY_TIMEOUT_MS 4000u

/** SPI 原语上下文。字段全部由 `epd_spi_init()` 填写。 */
typedef struct {
    spi_device_handle_t dev; /**< 已添加的 SPI 设备 */
    int pin_dc;              /**< 数据/命令选择 */
    int pin_cs;              /**< 硬件片选 */
    int pin_busy;            /**< BUSY 输入 */
    int pin_rst;             /**< 硬复位输出 */
    bool busy_active_high;   /**< true = 高电平表示忙 */
    int host;                /**< spi_host_device_t 数值，反初始化时用 */

    SemaphoreHandle_t busy_rise_sem; /**< BUSY 上升沿 */
    SemaphoreHandle_t busy_done_sem; /**< 一次完整脉冲结束 */
    portMUX_TYPE busy_lock;          /**< 保护下面三个标志 */
    volatile bool busy_armed;        /**< 已布防：ISR 只在布防期间计数 */
    volatile bool busy_rise;         /**< 已见到忙电平 */
    volatile bool busy_done;         /**< 已见到回落 */
} epd_spi_t;

/** 初始化 GPIO 与 SPI 总线/设备。 */
esp_err_t epd_spi_init(epd_spi_t *spi, const epd_config_t *cfg);

/** 反初始化：删除设备并释放总线。 */
void epd_spi_deinit(epd_spi_t *spi);

/**
 * @brief 下发一条命令及其数据。CS 由 SPI 外设按每次 transmit 自动产生。
 * @param data 可为 NULL（`len == 0` 表示纯命令）
 */
esp_err_t epd_spi_cmd(epd_spi_t *spi, uint8_t cmd, const uint8_t *data, size_t len);

/** 硬复位：RST 拉低 10ms 后抬高 10ms。 */
void epd_spi_reset(epd_spi_t *spi);

/** 布防一次 BUSY 脉冲；在触发激活/复位命令后调用。 */
void epd_spi_busy_arm(epd_spi_t *spi);

/**
 * @brief 等待已布防的 BUSY 脉冲结束。
 * @return 超时返回 `ESP_ERR_TIMEOUT`，否则 `ESP_OK`
 */
esp_err_t epd_spi_busy_wait(epd_spi_t *spi, uint32_t timeout_ms);

#endif /* _EPAPER_SPI_H_ */
