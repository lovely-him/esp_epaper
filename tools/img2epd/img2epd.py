#!/usr/bin/env python3
"""把任意图片转换成 4 级灰度 2bpp C 头文件，供 esp_epaper 显示。

像素取值 0=K 黑、1=D 暗灰、2=L 亮灰、3=W 白；每字节 4 个像素，
最左像素占 bit7:6，与 `epd_draw_level_bitmap()` 的输入格式一致。
"""

from __future__ import annotations

import argparse
import shutil
import subprocess
import sys
from pathlib import Path

# 4x4 Bayer 有序抖动矩阵，元素取值 0..15
BAYER4 = (
    (0, 8, 2, 10),
    (12, 4, 14, 6),
    (3, 11, 1, 9),
    (15, 7, 13, 5),
)


def parse_args() -> argparse.Namespace:
    p = argparse.ArgumentParser(
        description="图片 → 4 级灰度 2bpp C 头（K/D/L/W，每字节 4 像素）",
        formatter_class=argparse.ArgumentDefaultsHelpFormatter,
    )
    p.add_argument("input", type=Path, help="输入图片（PNG/JPG/BMP 等 ffmpeg 支持的格式）")
    p.add_argument(
        "-o",
        "--output",
        type=Path,
        default=Path(__file__).resolve().parents[2]
        / "examples"
        / "esp32s3_gdey0154d67"
        / "image"
        / "gray_image.h",
        help="输出 .h 路径",
    )
    p.add_argument("-w", "--width", type=int, default=200, help="目标宽度")
    p.add_argument("-g", "--height", type=int, default=200, help="目标高度")
    p.add_argument(
        "--fit",
        choices=("contain", "crop"),
        default="contain",
        help="整图等比缩放置于黑边内（contain），或居中裁成目标宽高比（crop）",
    )
    p.add_argument(
        "-d",
        "--dither",
        choices=("fs", "bayer4", "none"),
        default="none",
        help="4 级量化：fs=Floyd-Steinberg，bayer4=有序抖动，none=直接分档",
    )
    p.add_argument("--invert", action="store_true", help="灰度反相后再量化")
    return p.parse_args()


def require_tool(name: str) -> str:
    exe = shutil.which(name)
    if exe is None:
        sys.exit("img2epd: 找不到 %s，请先安装（Debian/Ubuntu: apt install ffmpeg）" % name)
    return exe


def load_gray(ffmpeg: str, path: Path, width: int, height: int, fit: str) -> bytes:
    if fit == "crop":
        vf = (
            "crop='min(iw,ih)':'min(iw,ih)',"
            "scale=%d:%d:flags=lanczos" % (width, height)
        )
    else:
        vf = (
            "scale=%d:%d:force_original_aspect_ratio=decrease:flags=lanczos,"
            "format=gray,pad=%d:%d:(ow-iw)/2:(oh-ih)/2:color=black" % (width, height, width, height)
        )
    cmd = [
        ffmpeg,
        "-v", "error",
        "-i", str(path),
        "-frames:v", "1",
        "-vf", vf,
        "-pix_fmt", "gray",
        "-f", "rawvideo",
        "pipe:1",
    ]
    res = subprocess.run(cmd, capture_output=True)
    if res.returncode != 0:
        msg = res.stderr.decode("utf-8", "replace").strip()
        sys.exit("img2epd: ffmpeg 解码失败：%s" % msg)
    need = width * height
    if len(res.stdout) < need:
        sys.exit("img2epd: ffmpeg 输出不足：%d < %d" % (len(res.stdout), need))
    return res.stdout[:need]


def quantize(gray: bytes, width: int, height: int, dither: str, invert: bool) -> list[int]:
    if invert:
        gray = bytes(255 - g for g in gray)

    if dither == "none":
        return [(g * 3 + 127) // 255 for g in gray]

    if dither == "bayer4":
        out: list[int] = []
        for y in range(height):
            row = gray[y * width:(y + 1) * width]
            mat = BAYER4[y & 3]
            for x, g in enumerate(row):
                v = g * 3.0 / 255.0
                threshold = (mat[x & 3] + 0.5) / 16.0
                level = int(v + threshold)
                out.append(0 if level < 0 else 3 if level > 3 else level)
        return out

    # Floyd-Steinberg 误差扩散到 4 级（每级间隔 85）
    buf = [float(g) for g in gray]
    out = [0] * (width * height)
    for y in range(height):
        for x in range(width):
            idx = y * width + x
            old = buf[idx]
            level = int(old / 85.0 + 0.5)
            if level < 0:
                level = 0
            elif level > 3:
                level = 3
            out[idx] = level
            err = old - level * 85.0
            if x + 1 < width:
                buf[idx + 1] += err * 7.0 / 16.0
            if y + 1 < height:
                if x > 0:
                    buf[idx + width - 1] += err * 3.0 / 16.0
                buf[idx + width] += err * 5.0 / 16.0
                if x + 1 < width:
                    buf[idx + width + 1] += err * 1.0 / 16.0
    return out


def pack_2bpp(levels: list[int], width: int, height: int) -> bytes:
    stride = (width + 3) // 4
    out = bytearray(stride * height)
    for y in range(height):
        base = y * stride
        for x in range(width):
            out[base + (x >> 2)] |= (levels[y * width + x] & 3) << (6 - 2 * (x & 3))
    return bytes(out)


def write_header(path: Path, source: str, width: int, height: int, data: bytes) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    lines = [
        "/* 由 tools/img2epd 生成，请勿手工编辑 */",
        "/* 源图：%s */" % source,
        "#ifndef _GRAY_IMAGE_H_",
        "#define _GRAY_IMAGE_H_",
        "",
        "#include <stdint.h>",
        "",
        "#define GRAY_IMAGE_WIDTH  %d" % width,
        "#define GRAY_IMAGE_HEIGHT %d" % height,
        "#define GRAY_IMAGE_BYTES  ((GRAY_IMAGE_WIDTH + 3) / 4 * GRAY_IMAGE_HEIGHT)",
        "",
        "static const uint8_t gray_image[GRAY_IMAGE_BYTES] = {",
    ]
    for i in range(0, len(data), 16):
        chunk = data[i:i + 16]
        lines.append("    " + ", ".join("0x%02X" % b for b in chunk) + ",")
    lines += ["};", "", "#endif /* _GRAY_IMAGE_H_ */", ""]
    path.write_text("\n".join(lines), encoding="utf-8")


def main() -> int:
    args = parse_args()
    if not args.input.exists():
        sys.exit("img2epd: 输入不存在：%s" % args.input)
    if args.width <= 0 or args.height <= 0:
        sys.exit("img2epd: 宽高必须为正")

    ffmpeg = require_tool("ffmpeg")
    gray = load_gray(ffmpeg, args.input, args.width, args.height, args.fit)
    levels = quantize(gray, args.width, args.height, args.dither, args.invert)
    data = pack_2bpp(levels, args.width, args.height)
    write_header(args.output, args.input.name, args.width, args.height, data)

    hist = [levels.count(level) for level in range(4)]
    print("输出  %s" % args.output)
    print("尺寸  %dx%d，%d 字节（2bpp 4 级）" % (args.width, args.height, len(data)))
    print("像素  K=%d D=%d L=%d W=%d" % tuple(hist))
    return 0


if __name__ == "__main__":
    sys.exit(main())
