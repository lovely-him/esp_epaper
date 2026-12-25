# spi-diff

对比两个电子纸驱动实现的 **SPI 下发字节流**，找出"同样的屏、同样的图案，为什么效果不同"。

不靠看效果试错，而是把两边真正发出去的命令逐条对齐。

## 原理

板端在 SPI 驱动里加一层 trace，把每条命令和数据打到串口：

```
[SPI] C 22                    命令字节
[SPI] D n=1 B1                短数据（<=32 字节）全打
[SPI] C 32
[SPI] D n=153 crc=2EA1CBEC    大块只打长度 + CRC32
[SPI] D n=5000 crc=338AE894   RAM 平面（5000 字节）
```

工具对两份日志做：去噪 → 归一化 → 按段切分 → 逐段比对。

## 板端 trace 开关

| 工程 | 文件 | 宏 |
|---|---|---|
| esp_epaper | `src/epaper_spi.c` | `EPD_SPI_TRACE`（由 `CONFIG_EPAPER_SPI_TRACE` 控制，默认 n） |
| InkBoy 组件 | `components/ssd1681_fast/ssd1681_fast.c` | `SSD1681_SPI_TRACE`（默认 1） |

关掉后 trace 完全编译掉。

trace 必须挂在 **SPI 唯一出口**上（`epd_spi_cmd()` / `transfer()`），否则会漏掉绕过路径的命令。

## 采集

```bash
. ~/.espressif/tools/activate_idf_v5.5.sh

./spi_diff.py capture ../../examples/esp32s3_gdey0154d67 ./tmp/ours.log
./spi_diff.py capture ../../examples/esp32s3_inkboy   ./tmp/ink.log

# 可调串口与时长
./spi_diff.py capture ../../examples/esp32s3_inkboy ./tmp/ink.log --seconds 90 --port /dev/ttyACM1
```

`capture` 会依次做：释放串口（杀掉残留 monitor）→ `idf.py build flash` →
用 `idf.py monitor` 采集到文件 → 打印 `[SPI]` 行数与段落列表。

`--seconds` 是**最长等待时间**：固件打印 `== CAPTURE DONE` 后脚本检测到会自动收尾
（通常几秒内结束，不会傻等满时长）；中途按 Ctrl+C 也会优雅退出并照常打印已采到的统计。

**用 monitor 而不是 `cat` 的原因**：monitor 在打开串口后会复位目标，
日志从 bootloader 第一行开始，不会漏掉 `epd_init()` 阶段下发的命令。
`cat` 只能读到"接上端口之后"的输出，而 USB-Serial-JTAG 在没有主机读取时
不缓冲，上电那两秒的内容会永久丢失。

monitor 要求 stdin 是 TTY，脚本里通过 `pty` 提供，因此可以无人值守运行。

手动采集（交互终端里）：

```bash
cd <工程目录>
idf.py -p /dev/ttyACM0 build flash monitor --disable-auto-color | tee ./tmp/ours.log
# 采完按 Ctrl+] 退出
```

## 比对

```bash
./spi_diff.py diff ./tmp/ours.log ./tmp/ink.log
./spi_diff.py diff ./tmp/ours.log ./tmp/ink.log --seg F1,P1,G1      # 只看指定段
./spi_diff.py diff ./tmp/ours.log ./tmp/ink.log --full             # 附带完整序列
./spi_diff.py diff ./tmp/ours.log ./tmp/ink.log --a-name ours --b-name inkboy
```

输出：

```
seg           A#       B#  result
-------  -------  -------  ------
F1            27       27  same
F2            27       27  same
P1            13       21  DIFF

2 段一致，1 段有差异

--- P1 ---
--- A
+++ B
@@ -1,3 +1,10 @@
+32 = <153B crc=41FA2B70>
+37 = 00 00 00 00 00 00 00 00 00 00
 44 = 00 18
```

退出码：有差异 `1`，全部一致 `0`，可直接接到 CI 里。

## 段落标记的约定

固件在每个动作**下发之前**打印标记：

```
== F1 full white     全刷
== WHITE 1/16 ...    快刷连续写白
== BLACK 1/16 ...    快刷连续写黑
== MIX run ...       实时双向动画
== CAPTURE DONE      采集中止点
```

**标记必须打在动作之前。** 如果打在动作之后（比如放在日志函数的尾部），
切出来的段会整体错位一段——症状是"全白帧"的 CRC 竟然是全黑的值。

两个工程的测试段标记名保持一致时，工具才能正确对齐。

## CRC32 自查

`n=5000 crc=...` 用的是标准 IEEE CRC32（多项式 `0xEDB88320`），
可以用任何工具独立验算，快速判断某个段落的数据是不是预期的：

```bash
python3 -c "import zlib; print('%08X' % zlib.crc32(b'\xff'*5000))"   # 338AE894 全白
python3 -c "import zlib; print('%08X' % zlib.crc32(b'\x00'*5000))"   # D8E50EA8 全黑
```

## 局限

- **只覆盖 SPI 层**。复位引脚（RST）、BUSY 时序、面板供电这类 GPIO 行为不在
  记录范围内，字节完全一致仍可能因时序不同而效果不同。
- 大块数据只比 CRC，不逐字节展开；如需逐字节，把板端 trace 的 `>32` 分支去掉。
- 段内按顺序比对，段的**位置**错位（比如多一次全刷）只有当段名重复时才会暴露。
