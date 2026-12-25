# video2epd

把任意视频转成**统一的 2bpp EPD 画布帧序列**（200×200，每帧 10000 字节），供固件直接逐帧 `epd_draw_level_bitmap()` 播放。

- 只有一个格式：2bpp EPD 画布（K/D/L/W）
- 只有一个模式参数：`--levels 2` 只输出黑/白两档，`--levels 4` 输出四级灰度
- 画布帧大小、信息头字段、固件播放路径全部统一
- 固定按 30 fps 抽帧；可存帧数由 **分区表自动计算**，不需要指定 `--max-bytes` 或固定时长

## 依赖

系统级 `ffmpeg`（Debian/Ubuntu：`apt install ffmpeg`）。脚本本身只用 Python 标准库。

## 用法

```sh
# 二值画布（只使用 K/W 两档）→ video_bw 分区数据
tools/video2epd/video2epd.py tools/video2epd/resource/Bad_Apple_480x360.mp4 --levels 2

# 4 级灰度画布（K/D/L/W）→ video_gray 分区数据
tools/video2epd/video2epd.py tools/video2epd/resource/"only my railgun 1920x1080.mp4" --levels 4
```

参数只有：

| 参数 | 说明 |
| --- | --- |
| `<input>` | 输入视频、GIF 或图片序列 |
| `--levels 2\|4` | 2=仅黑/白(K/W)；4=四级灰度(K/D/L/W) |

画面按最短边居中裁剪成正方形后缩放到 200×200；不抖动，直接量化到目标档位。

## 自动容量

工具读取 `examples/esp32s3_gdey0154d67/partitions.csv`，按模式选择分区并自动计算最多可存帧数：

| 模式 | 分区 | 每帧字节 | 分区大小 | 最多帧数 | 30 fps 时长 |
|---|---|---:|---:|---:|---:|
| `--levels 2` | `video_bw` | 10000 | 0x6F8000（7,307,264 B） | 730 帧 | 24.33 s |
| `--levels 4` | `video_gray` | 10000 | 0x6F8000（7,307,264 B） | 730 帧 | 24.33 s |

源视频短于容量时全部转换；长于容量时自动截到刚好装满分区。

## 输出

```text
examples/esp32s3_gdey0154d67/video/
├── video_bw.bin         二值画布裸帧数据
├── video_bw_info.h      VIDEO_BW_* 常量头
├── video_gray.bin       灰度画布裸帧数据
└── video_gray_info.h    VIDEO_GRAY_* 常量头
```

帧格式与 `epd_draw_level_bitmap()` 完全一致：每像素 2 bit，K/D/L/W = 0/1/2/3，每字节 4 像素，最左像素占 bit7:6，行宽 50 字节，每帧 10000 字节。

## 烧录

`examples/esp32s3_gdey0154d67/CMakeLists.txt` 会在两个 `.bin` 存在时分别把
`video_bw.bin` / `video_gray.bin` 写入 `video_bw` / `video_gray` 分区，随：

```sh
idf.py flash
```

一起烧录。分区未写入时内容为 `0xFF`，播放端无法把它与合法画面区分。

## 播放速度

30 fps 是数据时间轴与抽帧率，不代表屏幕能达到 30 FPS。固件不做限速，每读一帧就调用一次局部刷新状态机，实际播放速度取决于画面变化量和剂量推进，播放日志会打印实际 FPS。
