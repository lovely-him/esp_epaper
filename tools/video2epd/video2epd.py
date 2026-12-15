#!/usr/bin/env python3
"""视频 → 1bpp 帧序列，供 esp_epaper 从 Flash 逐帧播放。

ffmpeg 按最短边居中裁剪成正方形，缩放到面板分辨率后二值化并打包成 1bpp。
输出为裸帧数据，每帧 `ceil(W/8) * H` 字节，不含头部；帧数与时序写进同目录的
`<output>_info.h`，固件包含它即可。

到达 `--max-bytes` 时停止并丢弃剩余时间轴。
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

# 1bpp 里 1 = 白（与 epd_draw_bitmap 的约定一致）
WHITE_LEVEL = 128


def parse_args() -> argparse.Namespace:
    p = argparse.ArgumentParser(
        description="视频转 1bpp 帧序列（每帧行优先打包，bit1 = 白）",
        formatter_class=argparse.ArgumentDefaultsHelpFormatter,
    )
    p.add_argument("input", type=Path, help="视频 / GIF / 图片序列")
    p.add_argument("-o", "--output", type=Path, required=True, help="输出 .bin 路径")
    p.add_argument("-r", "--fps", type=int, required=True, help="抽帧率")
    p.add_argument("-m", "--max-bytes", type=int, required=True, help="帧数据体积上限")
    p.add_argument("-w", "--width", type=int, default=200, help="目标宽度")
    p.add_argument("-g", "--height", type=int, default=200, help="目标高度")
    p.add_argument(
        "-d",
        "--dither",
        choices=("bayer4", "threshold"),
        default="bayer4",
        help="二值化方式：bayer4 适合灰度/彩色，threshold 适合纯线稿",
    )
    return p.parse_args()


def require_tool(name: str) -> str:
    exe = shutil.which(name)
    if exe is None:
        sys.exit("video2epd: 找不到 %s，请先安装（Debian/Ubuntu: apt install ffmpeg）" % name)
    return exe


def probe_duration(ffprobe: str, path: Path) -> float:
    result = subprocess.run(
        [
            ffprobe,
            "-v", "error",
            "-show_entries", "format=duration",
            "-of", "default=noprint_wrappers=1:nokey=1",
            str(path),
        ],
        capture_output=True,
        text=True,
        check=True,
    )
    try:
        return float(result.stdout.strip())
    except ValueError:
        sys.exit("video2epd: 读不出视频时长：%r" % result.stdout.strip())


def gray_to_1bpp(gray: bytes, width: int, height: int, dither: str) -> bytes:
    stride = (width + 7) // 8
    out = bytearray(stride * height)

    if dither == "threshold":
        for y in range(height):
            base = y * stride
            row = gray[y * width:(y + 1) * width]
            for x, level in enumerate(row):
                if level >= WHITE_LEVEL:
                    out[base + (x >> 3)] |= 0x80 >> (x & 7)
        return bytes(out)

    # bayer4：阈值 = (矩阵值 * 16) + 8，落在 8..248，覆盖整段灰度
    for y in range(height):
        base = y * stride
        matrix_row = BAYER4[y & 3]
        row_off = y * width
        for x in range(width):
            if gray[row_off + x] >= matrix_row[x & 3] * 16 + 8:
                out[base + (x >> 3)] |= 0x80 >> (x & 7)
    return bytes(out)


def write_info_header(path: Path, width: int, height: int, fps: int, frames: int) -> None:
    path.write_text(
        "/* 由 tools/video2epd 生成，请勿手工编辑 */\n"
        "#ifndef _VIDEO_INFO_H_\n"
        "#define _VIDEO_INFO_H_\n"
        "\n"
        "#define VIDEO_WIDTH       %d\n"
        "#define VIDEO_HEIGHT      %d\n"
        "#define VIDEO_FPS         %d\n"
        "#define VIDEO_FRAME_COUNT %d\n"
        "#define VIDEO_FRAME_BYTES ((VIDEO_WIDTH + 7) / 8 * VIDEO_HEIGHT)\n"
        "\n"
        "#endif /* _VIDEO_INFO_H_ */\n"
        % (width, height, fps, frames),
        encoding="utf-8",
    )


def main() -> int:
    args = parse_args()

    if not args.input.exists():
        sys.exit("video2epd: 输入不存在：%s" % args.input)
    if args.fps <= 0:
        sys.exit("video2epd: --fps 必须为正")
    if args.width <= 0 or args.height <= 0:
        sys.exit("video2epd: 尺寸必须为正")

    ffmpeg = require_tool("ffmpeg")
    ffprobe = require_tool("ffprobe")
    duration = probe_duration(ffprobe, args.input)

    frame_bytes = ((args.width + 7) // 8) * args.height
    max_frames = args.max_bytes // frame_bytes
    if max_frames <= 0:
        sys.exit(
            "video2epd: --max-bytes %d 装不下一帧（每帧 %d 字节）"
            % (args.max_bytes, frame_bytes)
        )

    # 按最短边居中裁成正方形；逗号在 filtergraph 里是分隔符，用引号保护
    vf = (
        "crop='min(iw,ih)':'min(iw,ih)',"
        "scale=%d:%d:flags=area" % (args.width, args.height)
    )
    # 用 -t 限定输出时长，让 ffmpeg 自己收尾，避免提前关闭管道触发 broken pipe
    clip_seconds = max_frames / float(args.fps)
    cmd = [
        ffmpeg,
        "-v", "error",
        "-i", str(args.input),
        "-vf", vf,
        "-pix_fmt", "gray",
        "-r", str(args.fps),
        "-t", "%.6f" % clip_seconds,
        "-f", "rawvideo",
        "pipe:1",
    ]

    args.output.parent.mkdir(parents=True, exist_ok=True)
    raw_frame_size = args.width * args.height
    frames = 0
    written = 0

    proc = subprocess.Popen(cmd, stdout=subprocess.PIPE)
    assert proc.stdout is not None
    truncated_early = False
    try:
        with args.output.open("wb") as out:
            while frames < max_frames:
                gray = proc.stdout.read(raw_frame_size)
                if len(gray) < raw_frame_size:
                    break
                out.write(gray_to_1bpp(gray, args.width, args.height, args.dither))
                frames += 1
                written += frame_bytes
                if frames % 100 == 0:
                    print("  ... %d 帧 / %.1f MB" % (frames, written / 1048576.0))
            else:
                # 达到上限而 ffmpeg 可能还有帧，主动收尾
                truncated_early = True
    finally:
        proc.stdout.close()
        if truncated_early:
            proc.kill()
        proc.wait()

    if frames == 0:
        sys.exit("video2epd: 没有取到任何帧，检查输入或 --fps")

    info_path = args.output.with_name(args.output.stem + "_info.h")
    write_info_header(info_path, args.width, args.height, args.fps, frames)

    clipped = frames >= max_frames
    print()
    print("输出      %s" % args.output)
    print("帧数      %d 帧（每帧 %d 字节）" % (frames, frame_bytes))
    print("体积      %.2f MB" % (written / 1048576.0))
    print("时间轴    %.1f 秒 @ %d fps" % (frames / float(args.fps), args.fps))
    if clipped:
        print(
            "已截断    到达 --max-bytes 上限，原片 %.1f 秒只保留了前 %.1f 秒"
            % (duration, frames / float(args.fps))
        )
    print("头文件    %s" % info_path)
    return 0


if __name__ == "__main__":
    sys.exit(main())
