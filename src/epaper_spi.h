/**
 * @file epaper_spi.h
 * @brief SPI 原语：字节收发、DC/CS 时序、复位、BUSY 等待。
 *
 * 本层只认字节，不认任何寄存器语义：命令码在 `ssd16xx_regs.h`，本层不知道 `0x32` 是什么。
 *
 * CS 由软件控制（`spics_io_num = -1`）：SSD16xx 要求「CS 拉低 → 命令 → 数据 → CS 拉高」
 * 期间 CS 不得中途抬起，用硬件 CS 会按每次 transmit 自动抬起。
 */

#ifndef _EPAPER_SPI_H_
#define _EPAPER_SPI_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_err.h"

#include "epaper_config.h"

/** 单次 transmit 的最大字节数；更大的块由实现自动切分 */
#define EPD_SPI_CHUNK 4096

/** SPI 原语上下文。字段全部由 `epd_spi_init()` 填写。 */
typedef struct {
    spi_device_handle_t dev; /**< 已添加的 SPI 设备 */
    int pin_dc;              /**< 数据/命令选择 */
    int pin_cs;              /**< 软件片选 */
    int pin_busy;            /**< BUSY 输入 */
    int pin_rst;             /**< 硬复位输出 */
    bool busy_active_high;   /**< true = 高电平表示忙 */
    int host;                /**< spi_host_device_t 数值，反初始化时用 */
} epd_spi_t;

/** 初始化 GPIO 与 SPI 总线/设备。失败时已占用的资源会被释放。 */
esp_err_t epd_spi_init(epd_spi_t *spi, const epd_config_t *cfg);

/** 反初始化：删除设备并释放总线。 */
void epd_spi_deinit(epd_spi_t *spi);

/**
 * @brief 下发一条命令及其数据，整段期间 CS 保持低。
 * @param data 可为 NULL（`len == 0` 表示纯命令）
 */
esp_err_t epd_spi_cmd(epd_spi_t *spi, uint8_t cmd, const uint8_t *data, size_t len);

/** 硬复位：RST 拉低 10ms 后抬高 10ms。 */
void epd_spi_reset(epd_spi_t *spi);

/** 等待 BUSY 释放。超时返回 `ESP_ERR_TIMEOUT`。 */
esp_err_t epd_spi_wait_busy(epd_spi_t *spi, uint32_t timeout_ms);

#endif /* _EPAPER_SPI_H_ */
