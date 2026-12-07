#!/usr/bin/env python3
"""生成 VS Code 的 C/C++ 索引配置。

从 IDF 工程的编译数据库推导，不猜路径、不写死任何业务目录。
写入 `<workspace>/.vscode/c_cpp_properties.json`：同名条目替换、异名保留、没有则追加。

用法:
    python3 gen_ccpp.py --project <IDF 工程目录> [--workspace <根>] [--name <条目名>] [--dry-run]
"""

from __future__ import annotations

import argparse
import json
import os
import shlex
import sys
from collections import Counter
from pathlib import Path

# ── 路径与常量 ──────────────────────────────────────────────────────────────

CONFIG_REL = Path(".vscode") / "c_cpp_properties.json"
BUILD_DIR = "build"
COMPILE_DB = "compile_commands.json"
SDKCONFIG = Path("config") / "sdkconfig.h"
CONFIG_ENV = "config.env"

CPP_SUFFIXES = {".cpp", ".cc", ".cxx", ".c++", ".hpp", ".hh"}
WRAPPER_TOKENS = {"ccache", "distcc", "env", "time", "nice"}
COMPILER_HINTS = ("gcc", "g++", "clang")

# 编译数据库里没有 -std= 时的兜底
FALLBACK_C_STD = "gnu17"
FALLBACK_CPP_STD = "gnu++2b"

# xtensa 与 riscv 的 IntelliSense 模式不同；其余目标按 riscv 处理
XTENSA_TARGETS = {"esp32", "esp32s2", "esp32s3"}


# ── 函数 ───────────────────────────────────────────────────────────────────


class ToolError(Exception):
    """工具自身出错，与「查不出配置」不是一回事。"""


def parse_args(argv):
    parser = argparse.ArgumentParser(description="生成 VS Code 的 C/C++ 索引配置")
    parser.add_argument("--project", required=True, help="IDF 工程目录（必须已经 build 过）")
    parser.add_argument("--workspace", default=".", help="工作区根，默认当前目录")
    parser.add_argument("--name", help="配置条目名，默认取工程目录名")
    parser.add_argument("--dry-run", action="store_true", help="只打印结果，不写文件")
    return parser.parse_args(argv)


def tokens_of(entry):
    if "arguments" in entry:
        return list(entry["arguments"])
    return shlex.split(entry.get("command", ""))


def compiler_of(tokens):
    """跳过 ccache 一类包装器，取真正的编译器路径。"""
    for token in tokens:
        base = os.path.basename(token)
        if base in WRAPPER_TOKENS:
            continue
        if any(hint in base for hint in COMPILER_HINTS):
            return token
    return None


def read_target(build_dir):
    path = build_dir / CONFIG_ENV
    if not path.is_file():
        return None
    try:
        payload = json.loads(path.read_text(encoding="utf-8", errors="replace"))
    except (OSError, json.JSONDecodeError):
        return None
    return payload.get("IDF_TARGET")


def intellisense_mode(target, compiler):
    if target:
        return "gcc-x86" if target in XTENSA_TARGETS else "gcc-riscv64"
    name = os.path.basename(compiler or "")
    if "riscv" in name:
        return "gcc-riscv64"
    if "arm" in name:
        return "gcc-arm"
    return "gcc-x86"


def standards_of(entries):
    """按源文件后缀分 C / C++ 两组，各取出现最多的 -std=。"""
    c_std, cpp_std = Counter(), Counter()
    for entry in entries:
        flags = [token for token in tokens_of(entry) if token.startswith("-std=")]
        if not flags:
            continue
        suffix = Path(entry.get("file", "")).suffix.lower()
        bucket = cpp_std if suffix in CPP_SUFFIXES else c_std
        bucket[flags[-1][len("-std=") :]] += 1
    return (
        c_std.most_common(1)[0][0] if c_std else FALLBACK_C_STD,
        cpp_std.most_common(1)[0][0] if cpp_std else FALLBACK_CPP_STD,
    )


def workspace_path(path, workspace):
    """工作区内的路径写成 ${workspaceFolder} 相对形式。"""
    try:
        return "${workspaceFolder}/" + path.relative_to(workspace).as_posix()
    except ValueError:
        return str(path)


def build_entry(project, workspace, name):
    build_dir = project / BUILD_DIR
    database = build_dir / COMPILE_DB
    if not database.is_file():
        raise ToolError(
            f"没有找到 {database}\n先构建一次工程，例如：\n  idf.py -C {project} reconfigure"
        )
    try:
        entries = json.loads(database.read_text(encoding="utf-8", errors="replace"))
    except (OSError, json.JSONDecodeError) as exc:
        raise ToolError(f"{database} 读不出来：{exc}") from exc
    if not entries:
        raise ToolError(f"{database} 是空的，重新跑一次 idf.py build")

    compilers = Counter(compiler for compiler in (compiler_of(tokens_of(e)) for e in entries) if compiler)
    if not compilers:
        raise ToolError(f"{database} 里识别不到编译器命令")

    compiler = compilers.most_common(1)[0][0]
    c_std, cpp_std = standards_of(entries)

    entry = {
        "name": name,
        "compileCommands": workspace_path(database, workspace),
        "compilerPath": compiler,
        "intelliSenseMode": intellisense_mode(read_target(build_dir), compiler),
        "cStandard": c_std,
        "cppStandard": cpp_std,
    }

    sdkconfig = build_dir / SDKCONFIG
    if sdkconfig.is_file():
        entry["forcedInclude"] = [workspace_path(sdkconfig, workspace)]
    return entry, len(entries)


def load_config(path):
    if not path.is_file():
        return {"configurations": [], "version": 4}
    try:
        payload = json.loads(path.read_text(encoding="utf-8", errors="replace"))
    except json.JSONDecodeError as exc:
        raise ToolError(f"{path} 不是合法 JSON，先修好它：{exc}") from exc
    if not isinstance(payload, dict) or not isinstance(payload.get("configurations"), list):
        raise ToolError(f"{path} 缺少 configurations 数组")
    payload.setdefault("version", 4)
    return payload


def upsert(config, entry):
    configurations = config["configurations"]
    for index, item in enumerate(configurations):
        if isinstance(item, dict) and item.get("name") == entry["name"]:
            configurations[index] = entry
            return "替换"
    configurations.append(entry)
    return "追加"


# ── main ──────────────────────────────────────────────────────────────────


def main(argv=None):
    args = parse_args(argv)
    workspace = Path(args.workspace).expanduser().resolve()
    project = Path(args.project).expanduser().resolve()

    if not workspace.is_dir():
        print(f"工作区不存在：{workspace}", file=sys.stderr)
        return 2
    if not project.is_dir():
        print(f"工程目录不存在：{project}", file=sys.stderr)
        return 2

    name = args.name or project.name
    try:
        entry, total = build_entry(project, workspace, name)
        config = load_config(workspace / CONFIG_REL)
    except ToolError as exc:
        print(exc, file=sys.stderr)
        return 2

    action = upsert(config, entry)
    text = json.dumps(config, ensure_ascii=False, indent=2) + "\n"
    target = workspace / CONFIG_REL

    if args.dry_run:
        sys.stdout.write(text)
        print(f"dry-run：未写入 {target}；条目 {name} 将{action}", file=sys.stderr)
        return 0

    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(text, encoding="utf-8")
    print(f"{target}：条目 {name} 已{action}（基于 {total} 条编译命令）")
    print("本配置依赖 build 目录：fullclean 之后需要重新跑一次本工具。")
    return 0


if __name__ == "__main__":
    sys.exit(main())
