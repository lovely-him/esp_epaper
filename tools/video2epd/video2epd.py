#!/usr/bin/env python3
"""视频 → 统一 2bpp EPD 画布帧序列（200x200，K/D/L/W，每帧 10000 字节）。

输入任意视频，只需 --levels 2|4：
  2 = 只用 K/W 两档；4 = K/D/L/W 四档。
输出路径与可存帧数由分区表自动决定，按 30 fps 自动填满对应分区。
"""

from __future__ import annotations

import argparse
import shutil
import subprocess
import sys
from pathlib import Path

WIDTH = 200
HEIGHT = 200
FPS = 30
FRAME_BYTES = ((WIDTH + 3) // 4) * HEIGHT
RAW_BYTES = WIDTH * HEIGHT

ROOT = Path(__file__).resolve().parents[2]
PARTITIONS = ROOT / "examples/esp32s3_gdey0154d67/partitions.csv"
VIDEO_DIR = ROOT / "examples/esp32s3_gdey0154d67/video"
MODES = {
    2: ("video_bw", "VIDEO_BW"),
    4: ("video_gray", "VIDEO_GRAY"),
}


def parse_args() -> argparse.Namespace:
    p = argparse.ArgumentParser(
        description="视频转统一 2bpp EPD 画布帧（200x200，自动按分区容量填满）",
        formatter_class=argparse.ArgumentDefaultsHelpFormatter,
    )
    p.add_argument("input", type=Path, help="视频 / GIF / 图片序列")
    p.add_argument("--levels", type=int, choices=(2, 4), required=True,
                   help="2=仅黑白(K/W)，4=四级灰度(K/D/L/W)")
    return p.parse_args()


def find_partition_size(name: str) -> int:
    for line in PARTITIONS.read_text(encoding="utf-8").splitlines():
        fields = [f.strip() for f in line.split("#", 1)[0].split(",")]
        if len(fields) >= 5 and fields[0] == name:
            return int(fields[4], 0)
    sys.exit("video2epd: 分区表中找不到 %s" % name)


def build_lut(levels: int) -> bytes:
    if levels == 2:
        return bytes(3 if g >= 128 else 0 for g in range(256))
    return bytes((g * 3 + 127) // 255 for g in range(256))


def pack_frame(gray: bytes, lut: bytes) -> bytes:
    out = bytearray(FRAME_BYTES)
    stride = WIDTH // 4
    for y in range(HEIGHT):
        src = y * WIDTH
        dst = y * stride
        for x in range(0, WIDTH, 4):
            out[dst + x // 4] = (
                (lut[gray[src + x]] << 6)
                | (lut[gray[src + x + 1]] << 4)
                | (lut[gray[src + x + 2]] << 2)
                | lut[gray[src + x + 3]]
            )
    return bytes(out)


def write_info(path: Path, macro: str, frames: int) -> None:
    path.write_text(
        "/* 由 tools/video2epd 生成，请勿手工编辑 */\n"
        f"#ifndef _{macro}_INFO_H_\n"
        f"#define _{macro}_INFO_H_\n\n"
        f"#define {macro}_WIDTH {WIDTH}\n"
        f"#define {macro}_HEIGHT {HEIGHT}\n"
        f"#define {macro}_FPS {FPS}\n"
        f"#define {macro}_FRAME_COUNT {frames}\n"
        f"#define {macro}_FRAME_BYTES ((({macro}_WIDTH + 3) / 4) * {macro}_HEIGHT)\n\n"
        "#endif\n",
        encoding="utf-8",
    )


def main() -> int:
    args = parse_args()
    if not args.input.exists():
        sys.exit("video2epd: 输入不存在：%s" % args.input)
    ffmpeg = shutil.which("ffmpeg")
    if ffmpeg is None:
        sys.exit("video2epd: 找不到 ffmpeg，请先安装（Debian/Ubuntu: apt install ffmpeg）")

    part_name, macro = MODES[args.levels]
    max_frames = find_partition_size(part_name) // FRAME_BYTES
    if max_frames <= 0:
        sys.exit("video2epd: %s 分区装不下一帧" % part_name)

    VIDEO_DIR.mkdir(parents=True, exist_ok=True)
    out_path = VIDEO_DIR / (part_name + ".bin")
    info_path = VIDEO_DIR / (part_name + "_info.h")
    vf = "crop='min(iw,ih)':'min(iw,ih)',scale=%d:%d:flags=area" % (WIDTH, HEIGHT)
    cmd = [
        ffmpeg, "-v", "error", "-i", str(args.input), "-vf", vf,
        "-pix_fmt", "gray", "-r", str(FPS), "-frames:v", str(max_frames),
        "-f", "rawvideo", "pipe:1",
    ]
    lut = build_lut(args.levels)
    proc = subprocess.Popen(cmd, stdout=subprocess.PIPE)
    assert proc.stdout is not None
    frames = 0
    try:
        with out_path.open("wb") as out:
            while frames < max_frames:
                gray = proc.stdout.read(RAW_BYTES)
                if len(gray) < RAW_BYTES:
                    break
                out.write(pack_frame(gray, lut))
                frames += 1
    finally:
        proc.stdout.close()
        proc.wait()

    if frames == 0:
        sys.exit("video2epd: 没有取到任何帧，检查输入视频")
    write_info(info_path, macro, frames)
    written = frames * FRAME_BYTES
    print("输出      %s" % out_path)
    print("头文件    %s" % info_path)
    print("帧数      %d（每帧 %d 字节）" % (frames, FRAME_BYTES))
    print("体积      %.2f MB / 分区上限 %.2f MB" % (written / 1048576.0,
                                                   max_frames * FRAME_BYTES / 1048576.0))
    print("时间轴    %.2f 秒 @ %d fps" % (frames / float(FPS), FPS))
    print("状态      %s" % ("已自动填满分区" if frames >= max_frames else "源视频已结束，未填满分区"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
