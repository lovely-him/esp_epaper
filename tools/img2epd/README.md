# img2epd

把任意图片转换成 esp_epaper 的 4 级灰度 2bpp C 头文件，供 `EXAMPLE_TEST_GRAY` 测试直接显示。

## 依赖

系统级 `ffmpeg`（Debian/Ubuntu：`apt install ffmpeg`）。脚本本身只用 Python 标准库。

## 用法

```sh
./img2epd.py photo.png
```

参数：

| 参数 | 默认 | 说明 |
| --- | --- | --- |
| `<input>` | 必填 | 输入图片（PNG/JPG/BMP 等 ffmpeg 支持的格式） |
| `-o`, `--output` | 仓库内 `examples/esp32s3_gdey0154d67/image/gray_image.h` | 输出 C 头文件路径 |
| `-w`, `--width` | 200 | 目标宽度 |
| `-g`, `--height` | 200 | 目标高度 |
| `--fit` | `contain` | `contain`：整图等比缩放并补黑边；`crop`：居中裁成目标宽高比 |
| `-d`, `--dither` | `none` | 4 级量化：`none`（直接分档，真 4 级）、`fs`（Floyd-Steinberg）、`bayer4`（有序抖动） |
| `--invert` | 关 | 反相后再量化 |

## 输出格式

- 源图先转成 200×200 灰度，再量化到 4 档：`0=K 黑 / 1=D 暗灰 / 2=L 亮灰 / 3=W 白`。
- 每像素 2 bit，每字节 4 像素，最左像素占 bit7:6；行宽 `(width + 3) / 4`。
- 输出头文件包含 `GRAY_IMAGE_WIDTH/HEIGHT/BYTES` 和 `gray_image[]`，与
  `epd_draw_level_bitmap()` 的输入一致。

`EXAMPLE_TEST_GRAY` 使用 `image/gray_image.h`；文件缺失或尺寸不符时告警并跳过。
改图后重新 `idf.py build` 即可，无需改分区表或重新烧录视频分区。
