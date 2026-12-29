# media2epd

把图片或视频转换为 esp_epaper 使用的 2bpp 画布：

- 像素格式：`K=0 / D=1 / L=2 / W=3`，每字节 4 像素，最左像素占 bit7:6
- 支持任意目标分辨率，宽度不是 4 的倍数时自动补齐行尾零位
- 默认 `--fit crop`：等比放大覆盖目标尺寸后居中裁剪（铺满屏幕、无变形、无黑边）
- 可选 `--fit contain`：完整显示源画面，空白处补黑边
- 仅依赖系统 `ffmpeg` 与 Python 标准库

## 图片

```sh
python3 tools/media2epd/media2epd.py image tools/media2epd/resource/御坂美琴.jpg \
  --width 122 --height 250 --fit crop \
  --output examples/esp32s3_gdem0213b74wt/image/gray_image.h
```

输出 C 头文件包含 `GRAY_IMAGE_WIDTH/HEIGHT/BYTES` 与 `gray_image[]`，可直接用于 `epd_draw_level_bitmap()`。

常用参数：

| 参数 | 默认 | 说明 |
|---|---|---|
| `-w/--width`、`--height` | 必填 | 目标分辨率 |
| `-o/--output` | `image/gray_image.h` | 输出头文件路径 |
| `--fit` | `crop` | `crop` 铺满裁剪，`contain` 完整显示并补黑边 |
| `--dither` | `none` | `none` 直接量化，`fs` Floyd-Steinberg，`bayer4` 有序抖动 |
| `--invert` | 关 | 灰度反相 |

## 视频

```sh
# 二值视频 → video_bw.bin + video_bw_info.h
python3 tools/media2epd/media2epd.py video tools/media2epd/resource/Bad_Apple_480x360.mp4 \
  --levels 2 --width 122 --height 250 --fps 30 --fit crop \
  --out-dir examples/esp32s3_gdem0213b74wt/video

# 4 级灰度视频 → video_gray.bin + video_gray_info.h
python3 tools/media2epd/media2epd.py video tools/media2epd/resource/only_my_railgun_1920x1080.mp4 \
  --levels 4 --width 122 --height 250 --fps 30 --fit crop \
  --out-dir examples/esp32s3_gdem0213b74wt/video
```

参数：

| 参数 | 默认 | 说明 |
|---|---|---|
| `--levels` | 必填 | `2`=K/W，`4`=K/D/L/W |
| `-w/--width`、`--height` | 必填 | 目标分辨率 |
| `--fps` | `30` | 抽帧率与信息头时间轴 |
| `--fit` | `crop` | `crop` 铺满裁剪，`contain` 留黑边 |
| `--out-dir` | `video` | 输出目录（生成 `<分区>.bin` 与 `<分区>_info.h`） |
| `--partitions` | `--out-dir/../partitions.csv` | 分区表路径；找到同名分区时按容量自动截断帧数 |
| `--max-frames` | 分区容量 | 显式限制最大帧数；无分区表且未指定时转换完整源视频 |

输出帧格式与 `epd_draw_level_bitmap()` 一致，帧大小 `((width + 3) / 4) * height` 字节。
示例工程根 `CMakeLists.txt` 会在 `.bin` 存在时把它烧写到同名分区。
