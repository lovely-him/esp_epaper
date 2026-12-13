"""工程检查脚本的共用部分。

放在 lib/ 下：同目录只要有入口脚本，其余源码就不能平铺。
本文件不给命令行了口，不会被当作检查执行。

约定的输出格式（三个检查脚本都遵守）：
    {"findings": [{"rule", "file", "line", "evidence", "hint"}]}
"""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

SKIP_DIRS = {
    ".git",
    ".vscode",
    "build",
    "managed_components",
    "tools",
    "__pycache__",
}

C_SUFFIXES = {".c", ".h"}


def walk(root, suffixes):
    """遍历工程里的 C 源文件，跳过构建产物、依赖目录与工具目录。"""
    root = Path(root)
    for path in sorted(root.rglob("*")):
        if not path.is_file() or path.suffix not in suffixes:
            continue
        relative = path.relative_to(root)
        if any(part in SKIP_DIRS for part in relative.parts):
            continue
        yield path


def finding(rule, path, root, line, evidence, hint):
    return {
        "rule": rule,
        "file": Path(path).relative_to(root).as_posix(),
        "line": line,
        "evidence": evidence.strip()[:120],
        "hint": hint,
    }


def run(collect):
    """统一的命令行入口：`<脚本> --json <工程根>`。"""
    parser = argparse.ArgumentParser()
    parser.add_argument("--json", required=True, metavar="ROOT", help="工程根目录")
    args = parser.parse_args()
    root = Path(args.json).expanduser().resolve()
    if not root.is_dir():
        print(f"工程根不存在：{root}", file=sys.stderr)
        return 2
    print(json.dumps({"findings": collect(root)}, ensure_ascii=False))
    return 0
