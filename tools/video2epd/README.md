# video2epd

> 推荐测试资源: (Bad Apple!!.mp4)[https://moriyashrine.org/media/bad-apple-mp4.8078/]

把视频转成墨水屏可直接播放的 1bpp 帧序列。

按最短边居中裁剪成正方形，缩放到目标分辨率，二值化后按行打包。输出两份文件：

- `<name>.bin` —— 裸帧数据，每帧 `ceil(W/8) * H` 字节，可直接写入 Flash 分区
- `<name>_info.h` —— 帧数、尺寸、fps 常量，供固件包含

## 依赖

系统级 `ffmpeg` 与 `ffprobe`（Debian/Ubuntu：`apt install ffmpeg`）。脚本本身只用 Python 标准库。

## 参数

| 参数 | 默认 | 说明 |
| --- | --- | --- |
| `<input>` | 必填 | 视频、GIF 或图片序列 |
| `-o`, `--output` | 必填 | 输出 `.bin` 路径 |
| `-r`, `--fps` | 必填 | 抽帧率 |
| `-m`, `--max-bytes` | 必填 | 帧数据体积上限 |
| `-w`, `--width` | 200 | 目标宽度 |
| `-g`, `--height` | 200 | 目标高度 |
| `-d`, `--dither` | `bayer4` | `bayer4` 或 `threshold` |

`--max-bytes` 是硬上限：转换到达上限就停止，剩余时间轴丢弃，并在输出里报告截断了多少。上限该给多少由使用者按目标 Flash 分区自己算——工具不知道硬件布局。

`--dither threshold` 适合纯线稿（黑底白线这类只有两级亮度的画面），`bayer4` 适合灰度或彩色素材。

## 帧格式

行优先，每字节 8 个像素，bit7 是每行最左的像素；`1` = 白，`0` = 黑。与 `epd_draw_bitmap()` 要求的输入一致，读进缓冲区可直接下发，不需转换。

## 用法

```sh
# 200x200 面板，9 fps，上限 14 MB
./video2epd.py "Bad Apple.mp4" -o ~/video/bad_apple.bin -r 9 -m 14600000

# 线稿类素材，12 fps，上限 800 KB（编进 app 分区）
./video2epd.py lineart.mp4 -o out.bin -r 12 -m 800000 -d threshold
```

输出示例：

```
输出      /home/user/video/bad_apple.bin
帧数      2876 帧（每帧 5000 字节）
体积      13.71 MB
时间轴    319.6 秒 @ 9 fps
头文件    /home/user/video/bad_apple_info.h
```

体积超限时会多一行 `已截断`，给出原片时长与保留时长。

## 与固件的配合

`examples/esp32s3_gdey0154d67` 把视频相关文件集中在 `video/`：

```
video/
├── video.bin        帧数据，烧进 video 分区，不进仓库
└── video_info.h     常量头，随源码提交
```

让工具直接输出到该目录，两个文件自然同处：

```sh
./video2epd.py movie.mp4 -o ../../examples/esp32s3_gdey0154d67/video/video.bin \
  -r 9 -m 14600000
```

`video` 分区（偏移 `0x210000`，13.94 MB）通过 `esptool_py_flash_to_partition()`
挂在 `flash` 目标上，烧录只需：

```sh
idf.py flash
```

数据放在别处时用 CMake 变量覆盖：

```sh
idf.py -DEPD_VIDEO_BIN=/path/to/video.bin flash
```

该变量会缓存进 `build/CMakeCache.txt`。要恢复默认值就删掉 `build/` 重新构建，
**不要手改缓存文件**——它的内部索引与行内容是一体的，删行会让 CMake 解析失败。

`main/CMakeLists.txt` 已把 `../video` 加入 include 路径，`video_info.h` 无需再拷到
`main/`。缺少该头文件时视频段整体跳过，其余示例照常构建。

**首次烧录必须带帧数据**：分区未写入时内容为 `0xFF`，播放端无法把它与"全白画面"
区分开，只会安静地播一片白。

## fps 与实播速度

抽帧率只决定数据的**时间轴**，实际播放速度取决于屏幕能跑多快。示例不做限速：屏快于数据就加速播完，慢于数据就慢放。判断 fps 选得合不合适，先看固件里 BENCH 段报告的实际 FPS，再决定抽帧率，而不是反过来。
