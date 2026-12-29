#!/usr/bin/env python3
"""图片/视频 → 2bpp EPD 画布（K=0/D=1/L=2/W=3，任意分辨率）。"""

import argparse
import shutil
import subprocess
import sys
from pathlib import Path

BAYER4 = ((0, 8, 2, 10), (12, 4, 14, 6), (3, 11, 1, 9), (15, 7, 13, 5))
VIDEO_MODES = {2: ("video_bw", "VIDEO_BW"), 4: ("video_gray", "VIDEO_GRAY")}


def need_ffmpeg() -> str:
    exe = shutil.which("ffmpeg")
    if exe is None:
        sys.exit("media2epd: 缺少 ffmpeg（Debian/Ubuntu: apt install ffmpeg）")
    return exe


def fit_filter(width: int, height: int, fit: str) -> str:
    if fit == "crop":
        return (f"scale={width}:{height}:force_original_aspect_ratio=increase:flags=lanczos,"
                f"crop={width}:{height}")
    return (f"scale={width}:{height}:force_original_aspect_ratio=decrease:flags=lanczos,"
            f"pad={width}:{height}:(ow-iw)/2:(oh-ih)/2:color=black")


def run_image_ffmpeg(ffmpeg: str, path: Path, width: int, height: int, fit: str) -> bytes:
    cmd = [ffmpeg, "-v", "error", "-i", str(path), "-frames:v", "1",
           "-vf", fit_filter(width, height, fit), "-pix_fmt", "gray",
           "-f", "rawvideo", "pipe:1"]
    res = subprocess.run(cmd, capture_output=True)
    if res.returncode != 0:
        sys.exit("media2epd: ffmpeg 解码失败：%s" % res.stderr.decode("utf-8", "replace").strip())
    need = width * height
    if len(res.stdout) < need:
        sys.exit("media2epd: ffmpeg 输出不足：%d < %d" % (len(res.stdout), need))
    return res.stdout[:need]


def quantize_image(gray: bytes, width: int, height: int, dither: str, invert: bool) -> bytes:
    if invert:
        gray = bytes(255 - g for g in gray)
    if dither == "none":
        return bytes((g * 3 + 127) // 255 for g in gray)
    if dither == "bayer4":
        out = bytearray(width * height)
        for y in range(height):
            row = gray[y * width:(y + 1) * width]
            mat = BAYER4[y & 3]
            for x, g in enumerate(row):
                level = int(g * 3.0 / 255.0 + (mat[x & 3] + 0.5) / 16.0)
                out[y * width + x] = 0 if level < 0 else 3 if level > 3 else level
        return bytes(out)
    buf = [float(g) for g in gray]
    out = bytearray(width * height)
    for y in range(height):
        for x in range(width):
            i = y * width + x
            old = buf[i]
            level = min(3, max(0, int(old / 85.0 + 0.5)))
            out[i] = level
            err = old - level * 85.0
            if x + 1 < width:
                buf[i + 1] += err * 7.0 / 16.0
            if y + 1 < height:
                if x > 0:
                    buf[i + width - 1] += err * 3.0 / 16.0
                buf[i + width] += err * 5.0 / 16.0
                if x + 1 < width:
                    buf[i + width + 1] += err * 1.0 / 16.0
    return bytes(out)


def pack_levels(levels: bytes, width: int, height: int) -> bytes:
    stride = (width + 3) // 4
    pad = stride * 4 - width
    out = bytearray(stride * height)
    for y in range(height):
        row = levels[y * width:(y + 1) * width]
        if pad:
            row += b"\0" * pad
        base = y * stride
        out[base:base + stride] = bytes(
            (row[i] << 6) | (row[i + 1] << 4) | (row[i + 2] << 2) | row[i + 3]
            for i in range(0, len(row), 4)
        )
    return bytes(out)


def write_image_header(path: Path, source: str, width: int, height: int, data: bytes) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    lines = [
        "/* 由 tools/media2epd 生成，请勿手工编辑 */",
        "/* 源图：%s */" % source,
        "#ifndef _GRAY_IMAGE_H_",
        "#define _GRAY_IMAGE_H_",
        "#include <stdint.h>",
        "#define GRAY_IMAGE_WIDTH  %d" % width,
        "#define GRAY_IMAGE_HEIGHT %d" % height,
        "#define GRAY_IMAGE_BYTES  ((GRAY_IMAGE_WIDTH + 3) / 4 * GRAY_IMAGE_HEIGHT)",
        "static const uint8_t gray_image[GRAY_IMAGE_BYTES] = {",
    ]
    for i in range(0, len(data), 16):
        lines.append("    " + ", ".join("0x%02X" % b for b in data[i:i + 16]) + ",")
    lines += ["};", "#endif", ""]
    path.write_text("\n".join(lines), encoding="utf-8")


def write_video_info(path: Path, macro: str, width: int, height: int, fps: int,
                     frames: int, levels: int) -> None:
    path.write_text(
        "/* 由 tools/media2epd 生成，请勿手工编辑 */\n"
        f"#ifndef _{macro}_INFO_H_\n#define _{macro}_INFO_H_\n"
        f"#define {macro}_WIDTH {width}\n#define {macro}_HEIGHT {height}\n"
        f"#define {macro}_FPS {fps}\n#define {macro}_LEVELS {levels}\n"
        f"#define {macro}_FRAME_COUNT {frames}\n"
        f"#define {macro}_FRAME_BYTES ((({macro}_WIDTH + 3) / 4) * {macro}_HEIGHT)\n"
        "#endif\n",
        encoding="utf-8",
    )


def read_exact(stream, n: int) -> bytes | None:
    buf = bytearray()
    while len(buf) < n:
        chunk = stream.read(n - len(buf))
        if not chunk:
            return None
        buf.extend(chunk)
    return bytes(buf)


def find_partition_size(out_dir: Path, name: str, partitions: Path | None) -> int | None:
    candidates = [partitions] if partitions is not None else [out_dir.parent / "partitions.csv"]
    for path in candidates:
        if path is None or not path.is_file():
            continue
        for line in path.read_text(encoding="utf-8").splitlines():
            fields = [f.strip() for f in line.split("#", 1)[0].split(",")]
            if len(fields) >= 5 and fields[0] == name:
                return int(fields[4], 0)
    if partitions is not None:
        sys.exit("media2epd: 分区表中找不到 %s：%s" % (name, partitions))
    return None


def run_image(args: argparse.Namespace) -> int:
    if not args.input.exists():
        sys.exit("media2epd: 输入不存在：%s" % args.input)
    if args.width <= 0 or args.height <= 0:
        sys.exit("media2epd: 宽高必须为正")
    ffmpeg = need_ffmpeg()
    gray = run_image_ffmpeg(ffmpeg, args.input, args.width, args.height, args.fit)
    levels = quantize_image(gray, args.width, args.height, args.dither, args.invert)
    data = pack_levels(levels, args.width, args.height)
    write_image_header(args.output, args.input.name, args.width, args.height, data)
    hist = [levels.count(v) for v in range(4)]
    print("输出  %s" % args.output)
    print("尺寸  %dx%d，%d 字节（2bpp 4 级）" % (args.width, args.height, len(data)))
    print("像素  K=%d D=%d L=%d W=%d" % tuple(hist))
    return 0


def run_video(args: argparse.Namespace) -> int:
    if not args.input.exists():
        sys.exit("media2epd: 输入不存在：%s" % args.input)
    if args.width <= 0 or args.height <= 0:
        sys.exit("media2epd: 宽高必须为正")
    if args.fps <= 0:
        sys.exit("media2epd: fps 必须为正")
    ffmpeg = need_ffmpeg()
    part_name, macro = VIDEO_MODES[args.levels]
    frame_bytes = ((args.width + 3) // 4) * args.height
    max_frames = args.max_frames
    if max_frames is None:
        part_size = find_partition_size(args.out_dir, part_name, args.partitions)
        if part_size is not None:
            max_frames = part_size // frame_bytes
            if max_frames <= 0:
                sys.exit("media2epd: %s 分区装不下一帧" % part_name)

    args.out_dir.mkdir(parents=True, exist_ok=True)
    out_path = args.out_dir / (part_name + ".bin")
    info_path = args.out_dir / (part_name + "_info.h")
    cmd = [ffmpeg, "-v", "error", "-i", str(args.input),
           "-vf", fit_filter(args.width, args.height, args.fit),
           "-r", str(args.fps), "-pix_fmt", "gray", "-f", "rawvideo"]
    if max_frames is not None:
        cmd += ["-frames:v", str(max_frames)]
    cmd += ["pipe:1"]

    lut = bytes(3 if g >= 128 else 0 for g in range(256)) if args.levels == 2 else \
        bytes((g * 3 + 127) // 255 for g in range(256))
    raw_bytes = args.width * args.height
    proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    frames = 0
    try:
        with out_path.open("wb") as out:
            while max_frames is None or frames < max_frames:
                raw = read_exact(proc.stdout, raw_bytes)
                if raw is None:
                    break
                out.write(pack_levels(raw.translate(lut), args.width, args.height))
                frames += 1
    finally:
        proc.stdout.close()
        err = proc.stderr.read().decode("utf-8", "replace").strip()
        proc.wait()
    if frames == 0:
        sys.exit("media2epd: 没有取到任何帧：%s" % err)
    write_video_info(info_path, macro, args.width, args.height, args.fps, frames, args.levels)
    print("输出  %s" % out_path)
    print("头文件 %s" % info_path)
    print("帧数  %d（%dx%d，每帧 %d 字节，%.2f 秒 @ %d fps）" %
          (frames, args.width, args.height, frame_bytes, frames / float(args.fps), args.fps))
    print("体积  %.2f MB" % (frames * frame_bytes / 1048576.0))
    return 0


def make_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(
        description="图片/视频 → 2bpp EPD 画布（默认 crop 铺满裁剪，可选 contain）",
        formatter_class=argparse.ArgumentDefaultsHelpFormatter,
    )
    sub = p.add_subparsers(dest="kind", required=True)

    img = sub.add_parser("image", help="图片 → 4 级灰度 2bpp C 头")
    img.add_argument("input", type=Path)
    img.add_argument("-w", "--width", type=int, required=True)
    img.add_argument("--height", type=int, required=True)
    img.add_argument("--fit", choices=("crop", "contain"), default="crop")
    img.add_argument("--dither", choices=("none", "fs", "bayer4"), default="none")
    img.add_argument("--invert", action="store_true")
    img.add_argument("-o", "--output", type=Path, default=Path("image/gray_image.h"))

    vid = sub.add_parser("video", help="视频 → 2bpp 画布帧序列 + 信息头")
    vid.add_argument("input", type=Path)
    vid.add_argument("--levels", type=int, choices=(2, 4), required=True)
    vid.add_argument("-w", "--width", type=int, required=True)
    vid.add_argument("--height", type=int, required=True)
    vid.add_argument("--fps", type=int, default=30)
    vid.add_argument("--fit", choices=("crop", "contain"), default="crop")
    vid.add_argument("--out-dir", type=Path, default=Path("video"))
    vid.add_argument("--partitions", type=Path, default=None)
    vid.add_argument("--max-frames", type=int, default=None)
    return p


def main() -> int:
    args = make_parser().parse_args()
    return run_image(args) if args.kind == "image" else run_video(args)


if __name__ == "__main__":
    sys.exit(main())
