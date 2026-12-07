/**
 * @file ssd16xx_regs.h
 * @brief SSD1680 / SSD1681 的命令码与位定义。
 *
 * 整个仓库的最底层：纯 `#define`，不 include 任何头。
 */

#ifndef _SSD16XX_REGS_H_
#define _SSD16XX_REGS_H_

/* ── 命令码 ─────────────────────────────────────────────────────── */
#define SSD16XX_CMD_DRIVER_OUTPUT   0x01u  /**< 驱动输出长度 / gate 数 / 扫描方向 */
#define SSD16XX_CMD_GATE_VOLTAGE    0x03u  /**< VGH */
#define SSD16XX_CMD_SOURCE_VOLTAGE  0x04u  /**< VSH1 / VSH2 / VSL */
#define SSD16XX_CMD_BOOSTER         0x0Cu  /**< 升压软启动（4 字节） */
#define SSD16XX_CMD_DEEP_SLEEP      0x10u  /**< 参数见 SSD16XX_SLEEP_MODE_* */
#define SSD16XX_CMD_DATA_ENTRY      0x11u  /**< 数据入口模式（X/Y 增减顺序） */
#define SSD16XX_CMD_SW_RESET        0x12u  /**< 软复位，RAM 内容不受影响 */
#define SSD16XX_CMD_TEMP_SENSOR     0x18u  /**< 内建温度传感器控制 */
#define SSD16XX_CMD_MASTER_ACTIVATE 0x20u  /**< 按 0x22 的序列启动 */
#define SSD16XX_CMD_UPDATE_CTRL_1   0x21u  /**< 显示更新控制 1 */
#define SSD16XX_CMD_UPDATE_CTRL_2   0x22u  /**< 显示更新控制 2（位义见下） */
#define SSD16XX_CMD_WRITE_RAM_BW    0x24u  /**< 写 BW 平面 */
#define SSD16XX_CMD_WRITE_RAM_RED   0x26u  /**< 写 RED 平面 */
#define SSD16XX_CMD_WRITE_VCOM      0x2Cu  /**< VCOM */
#define SSD16XX_CMD_STATUS_READ     0x2Fu  /**< 读状态字节（仅调试探针用） */
#define SSD16XX_CMD_WRITE_LUT       0x32u  /**< 写 153 字节波形区 */
#define SSD16XX_CMD_DISPLAY_OPTION  0x37u  /**< 显示选项（含 RAM ping-pong） */
#define SSD16XX_CMD_BORDER          0x3Cu  /**< 边框波形 */
#define SSD16XX_CMD_LUT_END         0x3Fu  /**< LUT 结束选项 EOPT */
#define SSD16XX_CMD_SET_RAM_X       0x44u  /**< 窗口 X 起止（字节列） */
#define SSD16XX_CMD_SET_RAM_Y       0x45u  /**< 窗口 Y 起止（行） */
#define SSD16XX_CMD_SET_X_COUNTER   0x4Eu  /**< 写指针 X */
#define SSD16XX_CMD_SET_Y_COUNTER   0x4Fu  /**< 写指针 Y */

/* ── 0x22 · 显示更新控制 2 的位定义 ───────────────────────────────── */
#define SSD16XX_CTRL2_EN_CLK      (1u << 7) /**< 启动内部时钟 */
#define SSD16XX_CTRL2_EN_ANALOG   (1u << 6) /**< 启动升压 */
#define SSD16XX_CTRL2_LOAD_TEMP   (1u << 5) /**< 读温度传感器 */
#define SSD16XX_CTRL2_LOAD_LUT    (1u << 4) /**< 装载 LUT */
#define SSD16XX_CTRL2_DISPLAY_M2  (1u << 3) /**< 显示（模式 2） */
#define SSD16XX_CTRL2_DISPLAY_M1  (1u << 2) /**< 显示（模式 1） */
#define SSD16XX_CTRL2_DIS_ANALOG  (1u << 1) /**< 关闭升压 */
#define SSD16XX_CTRL2_DIS_CLK     (1u << 0) /**< 关闭时钟 */

/* ── 0x01 第 3 字节 · B[2:0] —— 手册 P24 ────────────────────────── */
#define SSD16XX_SCAN_TB  (1u << 0) /**< 1 = 扫描 G199→G0（上下镜像） */
#define SSD16XX_SCAN_SM  (1u << 1) /**< 1 = gate 交错顺序 */
#define SSD16XX_SCAN_GD  (1u << 2) /**< 1 = 首 gate 为 G1 */

/* ── 0x11 · A[2:0] —— 手册 P26 ──────────────────────────────────── */
#define SSD16XX_ENTRY_AM   (1u << 2) /**< 1 = 地址沿 Y 更新；0 = 沿 X（逐行） */
#define SSD16XX_ENTRY_ID_Y (1u << 1) /**< 1 = Y 递增；0 = Y 递减（写指针起点须随之一致） */
#define SSD16XX_ENTRY_ID_X (1u << 0) /**< 1 = X 递增；0 = X 递减 */

/* ── 0x10 · 深度睡眠参数 ─────────────────────────────────────────── */
#define SSD16XX_SLEEP_MODE_1  0x01u  /**< 保留波形，唤醒后可继续用 LUT */
#define SSD16XX_SLEEP_MODE_2  0x11u  /**< 释放更多内部电路 */

/* ── 0x3F · LUT 结束选项（EOPT）的已知取值 ────────────────────────── */
#define SSD16XX_EOPT_POR        0x02u  /**< 上电复位默认值 */
#define SSD16XX_EOPT_NORMAL     0x22u  /**< 手册标注的 Normal */
#define SSD16XX_EOPT_KEEP_SRC   0x07u  /**< 断电时保持源输出电平 */

#endif /* _SSD16XX_REGS_H_ */
