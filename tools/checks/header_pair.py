#!/usr/bin/env python3
"""每个 .c 必须有同名 .h，位于同目录或 include/。

例外：文件内没有对外符号（全部 static）时不要求配对头。
"""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent / "lib"))

from common import finding, run, walk

# ── 路径与常量 ──────────────────────────────────────────────────────────────

# 列 0 开始、含括号、不以分号结尾 = 疑似函数定义
TOP_LEVEL_CALL = "("


# ── 函数 ───────────────────────────────────────────────────────────────────


def has_external_symbol(text):
    """粗略判断文件里有没有非 static 的顶层定义；只用于决定要不要配对头。"""
    for line in text.splitlines():
        if not line or line[0] in " \t#/}":
            continue
        if TOP_LEVEL_CALL not in line or line.rstrip().endswith(";"):
            continue
        if not line.startswith("static"):
            return True
    return False


def collect(root):
    findings = []
    for path in walk(root, {".c"}):
        relative = path.relative_to(root)
        if relative.parts[0] != "src":
            continue

        partner_name = path.with_suffix(".h").name
        candidates = (path.with_suffix(".h"), root / "include" / partner_name)
        if any(candidate.is_file() for candidate in candidates):
            continue

        try:
            text = path.read_text(encoding="utf-8", errors="replace")
        except OSError:
            continue
        if not has_external_symbol(text):
            continue

        findings.append(
            finding(
                "PAIR-1",
                path,
                root,
                1,
                relative.as_posix(),
                f"补一个同名头（同目录或 include/{partner_name}）",
            )
        )
    return findings


# ── main ──────────────────────────────────────────────────────────────────

if __name__ == "__main__":
    sys.exit(run(collect))
