#!/usr/bin/env python3
"""UART (RH850) や USB-Serial/JTAG (ESP32-P4) のログから gcov_dump() の出力を取り出し
.gcda ファイルを復元する.

使い方: gcov_extract.py <uart.log> [--prefix-map OLD=NEW]

各ファイルごとにバイト数と総和を照合し, 1 つでも合わなければ
異常終了する (UART の取りこぼしを黙って通さないため).
"""
import argparse
import os
import sys


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('log')
    ap.add_argument('--prefix-map', action='append', default=[],
                    help='gcda パスの置換 OLD=NEW')
    args = ap.parse_args()

    text = open(args.log, 'rb').read().decode('ascii', 'replace')
    lines = [l.strip() for l in text.replace('\r', '\n').split('\n')]

    try:
        begin = max(i for i, l in enumerate(lines) if l == '#GCOV-BEGIN')
    except ValueError:
        sys.exit('#GCOV-BEGIN not found')

    files = []
    cur = None
    end_count = None
    for l in lines[begin + 1:]:
        if not l:
            continue
        if l.startswith('#F '):
            cur = {'name': l[3:], 'hex': []}
        elif l.startswith('#E '):
            n, s = (int(x, 16) for x in l[3:].split())
            data = bytes.fromhex(''.join(cur['hex']))
            if len(data) != n or (sum(data) & 0xffffffff) != s:
                sys.exit(f"check failed: {cur['name']}: "
                         f"len {len(data)}/{n} sum {sum(data):x}/{s:x}")
            files.append((cur['name'], data))
            cur = None
        elif l.startswith('#GCOV-END'):
            end_count = int(l.split()[1], 16)
            break
        elif l.startswith('#'):
            sys.exit(f'unexpected marker: {l}')
        elif cur is not None:
            cur['hex'].append(l)
        else:
            sys.exit(f'data outside file block: {l[:40]}')

    if end_count is None:
        sys.exit('#GCOV-END not found (truncated?)')
    if end_count != len(files):
        sys.exit(f'file count mismatch: {len(files)}/{end_count}')

    for name, data in files:
        for m in args.prefix_map:
            old, new = m.split('=', 1)
            if name.startswith(old):
                name = new + name[len(old):]
        os.makedirs(os.path.dirname(name) or '.', exist_ok=True)
        with open(name, 'wb') as f:
            f.write(data)
        print(f'{len(data):7d} {name}')
    print(f'{len(files)} files OK')


if __name__ == '__main__':
    main()
