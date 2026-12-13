#!/usr/bin/env python3
"""公开头只放类型与 static inline 访问器，不放有状态的实现。

判据：include/ 下的头文件里出现非 `static inline` 的函数定义。
"""

import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent / "lib"))

from common import finding, run

# ── 路径与常量 ──────────────────────────────────────────────────────────────

ALLOWED_PREFIX = ("static inline", "typedef", "#", "*", "/*", "//")
CONTROL_KEYWORDS = ("if", "for", "while", "switch", "else", "do")


# ── 函数 ───────────────────────────────────────────────────────────────────


def looks_like_control(stripped):
    return stripped.split(" ", 1)[0].split("(", 1)[0] in CONTROL_KEYWORDS


def collect(root):
    findings = []
    include_dir = Path(root) / "include"
    if not include_dir.is_dir():
        return findings

    for path in sorted(include_dir.glob("*.h")):
        try:
            lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
        except OSError:
            continue
        for index, line in enumerate(lines):
            stripped = line.strip()
            if not stripped.endswith(")") or stripped.startswith(ALLOWED_PREFIX):
                continue
            if looks_like_control(stripped):
                continue
            following = lines[index + 1].strip() if index + 1 < len(lines) else ""
            if not following.startswith("{"):
                continue
            findings.append(
                finding(
                    "PUBLIC-1",
                    path,
                    root,
                    index + 1,
                    stripped,
                    "改成 static inline，或把实现挪进 src/",
                )
            )
    return findings


# ── main ──────────────────────────────────────────────────────────────────

if __name__ == "__main__":
    sys.exit(run(collect))
