#!/usr/bin/env python3
"""包含方向严格递减：文件 A 出现 `#include "B"` 时，B 的层号必须小于 A。

层号表与工程结构文档同步；新增源文件先登记层号，否则检查会报「未登记」。
"""

import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent / "lib"))

from common import C_SUFFIXES, finding, run, walk

# ── 路径与常量 ──────────────────────────────────────────────────────────────

LAYERS = {
    "src/controllers/ssd16xx_regs.h": 0,
    "include/epaper_panel.h": 0,
    "include/epaper_config.h": 0,
    "include/epaper_probe.h": 1,
    "include/epaper.h": 1,
    "src/epaper_probe.c": 2,
    "src/epaper_spi.h": 3,
    "src/epaper_spi.c": 3,
    "src/epd_device.h": 4,
    "src/controllers/ssd16xx.h": 5,
    "src/controllers/ssd16xx.c": 5,
    "src/panels/gdey0154d67.h": 6,
    "src/panels/gdey0154d67.c": 6,
    "src/panels/gdem0213b74wt.h": 6,
    "src/panels/gdem0213b74wt.c": 6,
    "src/epaper_fast.h": 8,
    "src/epaper_fast.c": 8,
    "src/epaper_registry.h": 9,
    "src/epaper_registry.c": 9,
    "src/epaper.c": 10,
    "include/epaper_lvgl.h": 11,
    "src/epaper_lvgl.c": 12,
}

INCLUDE_RE = re.compile(r'^\s*#\s*include\s+"([^"]+)"')


# ── 函数 ───────────────────────────────────────────────────────────────────


def resolve(raw, current, root):
    """把 include 的短名解析成仓库相对路径；解析不到就返回 None（系统头）。"""
    for candidate in (
        current.parent / raw,
        root / "include" / raw,
        root / "src" / raw,
        root / raw,
    ):
        if candidate.is_file():
            return candidate.relative_to(root).as_posix()
    return None


def collect(root):
    findings = []
    registered = set(LAYERS)

    for path in walk(root, C_SUFFIXES):
        relative = path.relative_to(root).as_posix()
        if relative.startswith(("src/", "include/")) and relative not in registered:
            findings.append(
                finding(
                    "LAYER-0",
                    path,
                    root,
                    1,
                    relative,
                    "在层号表里登记这个文件，否则依赖方向无从判定",
                )
            )
            continue

        own = LAYERS.get(relative)
        if own is None:
            continue

        try:
            text = path.read_text(encoding="utf-8", errors="replace")
        except OSError:
            continue

        for number, line in enumerate(text.splitlines(), start=1):
            matched = INCLUDE_RE.match(line)
            if not matched:
                continue
            target = resolve(matched.group(1), path, root)
            if target is None or target not in LAYERS:
                continue
            other = LAYERS[target]
            if other < own:
                continue
            if Path(target).stem == Path(relative).stem:
                continue  # 同一模块的 .c 引自己的 .h
            findings.append(
                finding(
                    "LAYER-1",
                    path,
                    root,
                    number,
                    line,
                    f"引用了 {target}（层号 {other}），不高于本文件的 {own}",
                )
            )
    return findings


# ── main ──────────────────────────────────────────────────────────────────

if __name__ == "__main__":
    sys.exit(run(collect))
