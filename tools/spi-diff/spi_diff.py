#!/usr/bin/env python3
"""
spi-diff：对比电子纸驱动的 SPI 下发序列。

子命令：
    spi-diff capture <工程目录> <输出日志> [--seconds N] [--port P]
    spi-diff diff    <日志A> <日志B> [--seg F1,P1,G1] [--full]

日志由板端 trace 产生，格式见 README。
"""

import argparse
import difflib
import os
import pty
import re
import shutil
import subprocess
import sys
import time

RE_SEG_P = re.compile(r'==\s*(P\d+)\s+partial', re.I)
RE_SEG_F = re.compile(r'==\s*(F\d+)\b', re.I)
RE_SEG_G = re.compile(r'==\s*(G\d+)\b', re.I)
RE_SEG_DONE = re.compile(r'==\s*CAPTURE\s+DONE', re.I)

RE_LINE_C = re.compile(r'^\[SPI\]\s+C\s+([0-9A-Fa-f]{2})\s*$')
RE_LINE_D = re.compile(r'^\[SPI\]\s+D\s+(.*)$')
RE_BODY = re.compile(r'n=(\d+)\s+(?:crc=([0-9A-Fa-f]+)|(.*))$')

PRE_SEG = '(HEAD)'


def seg_name(line):
    """若该行是分段标记则返回段名，否则 None。"""
    m = RE_SEG_P.search(line)
    if m:
        return m.group(1).upper()
    m = RE_SEG_F.search(line)
    if m:
        return m.group(1).upper()
    m = RE_SEG_G.search(line)
    if m:
        return m.group(1).upper()
    if RE_SEG_DONE.search(line):
        return 'DONE'
    return None


def norm_data(body):
    """把 'n=1 B1' / 'n=5000 crc=XXXX' 归一成紧凑形式。"""
    m = RE_BODY.match(body.strip())
    if not m:
        return body.strip().upper()
    count = int(m.group(1))
    if m.group(2):
        return '<%dB crc=%s>' % (count, m.group(2).upper())
    hexes = (m.group(3) or '').split()
    return ' '.join(h.upper() for h in hexes)


def parse_log(path):
    """返回 (段顺序, {段名: [[命令, 数据], ...]})。命令与紧随的数据合并成一条记录。"""
    order = [PRE_SEG]
    segs = {PRE_SEG: []}
    cur = PRE_SEG

    with open(path, 'r', errors='replace') as fh:
        for raw in fh:
            line = raw.replace('\r', '').rstrip()

            name = seg_name(line)
            if name is not None:
                cur = name
                if cur not in segs:
                    order.append(cur)
                    segs[cur] = []
                continue

            m = RE_LINE_C.match(line)
            if m:
                segs[cur].append([m.group(1).upper(), ''])
                continue

            m = RE_LINE_D.match(line)
            if m and segs[cur]:
                segs[cur][-1][1] = norm_data(m.group(1))

    return order, segs


def fmt_record(rec):
    cmd, data = rec
    return ('%s = %s' % (cmd, data)) if data else cmd


def cmd_diff(args):
    try:
        order_a, segs_a = parse_log(args.a)
        order_b, segs_b = parse_log(args.b)
    except OSError as exc:
        print('spi-diff: %s' % exc, file=sys.stderr)
        return 2

    common = [s for s in order_a if s in segs_b and s != PRE_SEG]
    if not common:
        print('spi-diff: 两份日志没有可对齐的段落，检查 == F1 / == P1 / == G1 标记', file=sys.stderr)
        return 2

    want = None
    if args.seg:
        want = {s.strip().upper() for s in args.seg.split(',') if s.strip()}

    print('spi-diff diff')
    print('  %-8s %s' % (args.a_name, args.a))
    print('  %-8s %s' % (args.b_name, args.b))
    print()

    rows = []
    diffs = []
    for seg in common:
        if want and seg not in want:
            continue
        left = [fmt_record(r) for r in segs_a[seg]]
        right = [fmt_record(r) for r in segs_b[seg]]
        same = left == right
        rows.append((seg, len(left), len(right), same))
        if not same:
            diffs.append((seg, left, right))

    print('%-8s %8s %8s  %s' % ('seg', '%s#' % args.a_name, '%s#' % args.b_name, 'result'))
    for seg, na, nb, same in rows:
        print('%-8s %8d %8d  %s' % (seg, na, nb, 'same' if same else 'DIFF'))
    print()
    print('%d 段一致，%d 段有差异' % (sum(1 for r in rows if r[3]), len(rows) - sum(1 for r in rows if r[3])))

    only_a = [s for s in order_a if s != PRE_SEG and s not in segs_b]
    only_b = [s for s in order_b if s != PRE_SEG and s not in segs_a]
    if only_a:
        print('\n只在 %s 中出现：%s' % (args.a_name, ', '.join(only_a)))
    if only_b:
        print('\n只在 %s 中出现：%s' % (args.b_name, ', '.join(only_b)))

    for seg, left, right in diffs:
        print('\n--- %s ---' % seg)
        for line in difflib.unified_diff(left, right, fromfile=args.a_name,
                                         tofile=args.b_name, lineterm='', n=args.context):
            print(line)

    if args.full:
        for seg in common:
            if want and seg not in want:
                continue
            print('\n=== %s : %s ===' % (seg, args.a_name))
            for rec in segs_a[seg]:
                print('  ' + fmt_record(rec))
            print('=== %s : %s ===' % (seg, args.b_name))
            for rec in segs_b[seg]:
                print('  ' + fmt_record(rec))

    return 0 if not diffs else 1


def _log_has_done(path):
    """输出文件末尾是否已出现 `== CAPTURE DONE`（日志在采集过程中逐行写入）。"""
    try:
        size = os.path.getsize(path)
        with open(path, 'rb') as fh:
            fh.seek(max(0, size - 8192))
            return b'== CAPTURE DONE' in fh.read()
    except OSError:
        return False


def cmd_capture(args):
    proj = os.path.abspath(args.project)
    out = os.path.abspath(args.out)

    if not os.path.isdir(proj):
        print('spi-diff: 工程目录不存在: %s' % proj, file=sys.stderr)
        return 2
    if shutil.which('idf.py') is None:
        print('spi-diff: 找不到 idf.py，先加载 ESP-IDF 环境：', file=sys.stderr)
        print('  . ~/.espressif/tools/activate_idf_v5.5.sh', file=sys.stderr)
        return 2
    if not os.access(args.port, os.R_OK):
        print('spi-diff: 串口不可访问: %s' % args.port, file=sys.stderr)
        return 2

    os.makedirs(os.path.dirname(out), exist_ok=True)

    subprocess.run(['pkill', '-f', 'idf_monitor'], stderr=subprocess.DEVNULL)
    subprocess.run(['pkill', '-f', 'idf.py -p %s' % args.port], stderr=subprocess.DEVNULL)
    time.sleep(1)

    print('>>> build + flash: %s' % proj)
    ret = subprocess.run(['idf.py', '-p', args.port, 'build', 'flash'], cwd=proj)
    if ret.returncode != 0:
        print('spi-diff: 编译或烧录失败', file=sys.stderr)
        return ret.returncode

    subprocess.run(['stty', '-F', args.port, '115200', 'raw', '-echo', '-ixon',
                    'min', '1', 'time', '0'], stderr=subprocess.DEVNULL)

    print('>>> 采集（最长 %ds）-> %s' % (args.seconds, out), flush=True)

    # 用 monitor 而不是 cat：monitor 打开串口后会复位目标，因此日志从
    # bootloader 第一行开始，不会漏掉上电阶段的命令。
    # monitor 要求 stdin 是 TTY，脚本里用 pty 提供。
    # 结束条件三选一：看到 == CAPTURE DONE / 达到 --seconds 上限 / 手动 Ctrl+C。
    master_fd, slave_fd = pty.openpty()
    stop_reason = '超时'
    with open(out, 'wb') as fh:
        proc = subprocess.Popen(['idf.py', '-p', args.port, 'monitor', '--disable-auto-color'],
                                cwd=proj, stdin=slave_fd, stdout=fh, stderr=subprocess.STDOUT)
        os.close(slave_fd)
        try:
            deadline = time.monotonic() + args.seconds
            while True:
                if proc.poll() is not None:
                    stop_reason = 'monitor 已退出'
                    break
                if _log_has_done(out):
                    time.sleep(0.3)  # 让末尾日志刷完
                    stop_reason = '检测到 CAPTURE DONE'
                    break
                if time.monotonic() >= deadline:
                    break
                time.sleep(0.1)
        except KeyboardInterrupt:
            stop_reason = 'Ctrl+C'
            print('\n>>> 收到 Ctrl+C，结束采集', file=sys.stderr)
        finally:
            if proc.poll() is None:
                try:
                    os.write(master_fd, b'\x1d')  # Ctrl+]：monitor 的正常退出键
                except OSError:
                    pass
                try:
                    proc.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    proc.wait()
            os.close(master_fd)

    with open(out, 'r', errors='replace') as fh:
        text = fh.read()
    count = sum(1 for line in text.splitlines() if line.startswith('[SPI]'))
    segs = list(dict.fromkeys(re.findall(r'==\s*(F\d+|P\d+|G\d+|CAPTURE DONE)', text)))
    print('>>> 采集结束（%s）: %d 条 [SPI]，段落: %s' %
          (stop_reason, count, ' '.join(segs) if segs else '无'))

    if count == 0:
        print('spi-diff: 没有采到 [SPI] 行，确认固件 trace 宏已打开', file=sys.stderr)
        return 1
    return 0


def main():
    ap = argparse.ArgumentParser(prog='spi-diff', description='对比电子纸驱动的 SPI 下发序列')
    sub = ap.add_subparsers(dest='cmd', required=True)

    p_cap = sub.add_parser('capture', help='编译+烧录一个 ESP-IDF 工程并采集下发序列')
    p_cap.add_argument('project', help='ESP-IDF 工程目录')
    p_cap.add_argument('out', help='输出日志路径')
    p_cap.add_argument('--seconds', type=int, default=60,
                       help='最长采集秒数，默认 60；检测到 CAPTURE DONE 或 Ctrl+C 会提前结束')
    p_cap.add_argument('--port', default='/dev/ttyACM0', help='串口，默认 /dev/ttyACM0')

    p_diff = sub.add_parser('diff', help='对比两份采集日志')
    p_diff.add_argument('a', help='基准日志（左）')
    p_diff.add_argument('b', help='对照日志（右）')
    p_diff.add_argument('--a-name', default='A', help='左侧显示名，默认 A')
    p_diff.add_argument('--b-name', default='B', help='右侧显示名，默认 B')
    p_diff.add_argument('--seg', default=None, help='只看这些段，逗号分隔，如 F1,P1')
    p_diff.add_argument('--full', action='store_true', help='附带打印两边完整序列')
    p_diff.add_argument('--context', type=int, default=2, help='diff 上下文行数，默认 2')

    args = ap.parse_args()
    if args.cmd == 'capture':
        return cmd_capture(args)
    return cmd_diff(args)


if __name__ == '__main__':
    sys.exit(main())
