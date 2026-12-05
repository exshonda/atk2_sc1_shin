#!/usr/bin/env python3
"""gcov 試験プログラムで 2 つの取り出し経路を同じ瞬間に比べる (ESP32-P4).

  1. USB-Serial/JTAG で COMMANDS を送る (計装した関数を既知の回数呼ぶ)
  2. G を送る: gcov_dump() が .gcda を 16 進で流し, 割込み禁止のまま待つ
  3. 待っている間に OpenOCD でカウンタを読む (gcov_from_mem.py --openocd)
  4. R を送って再開させる
  5. (b) USB ダンプから復元した .gcda と (a) OpenOCD から作った .gcda を
     ファイルごとにバイト数を出してから比べる. 0 でないカウンタの数も出す.

使い方 (obj/obj_m5stamp_esp32p4_gcov_test で, OpenOCD を起動してから):
  python3 ../../target/m5stamp_esp32p4_gcc/gcov_test/gcov_test_compare.py \\
      --port /dev/ttyACM1 --openocd localhost:6666 --out cmp 5a 12b 0c 1c 1c 7c
終了コード: 全ファイル一致なら 0, 不一致・欠落なら 1.
注意: ポートを開く前に fuser で他の読み手が居ないことを確かめること.
"""
import argparse
import os
import struct
import subprocess
import sys
import time

import serial   # pyserial

HERE = os.path.dirname(os.path.abspath(__file__))
UTILS = os.path.join(HERE, '..', '..', '..', 'utils', 'gcov')


def main():
    sys.stdout.reconfigure(line_buffering=True)
    ap = argparse.ArgumentParser()
    ap.add_argument('--port', required=True)
    ap.add_argument('--openocd', default='localhost:6666')
    ap.add_argument('--elf', default='gcov_test')
    ap.add_argument('--objs', default='objs', help='.gcda に記録されたディレクトリ (ビルドの objs)')
    ap.add_argument('--out', default='cmp')
    ap.add_argument('commands', nargs='*')
    args = ap.parse_args()

    # 既定の DTR/RTS (両方 1) のまま開く. 値を変えるとチップがリセットされうる
    s = serial.Serial(args.port, 115200, timeout=0.05)
    log_path = os.path.join(args.out, 'usj.log')
    os.makedirs(args.out, exist_ok=True)
    log = open(log_path, 'wb')

    def send(c, until, tmo=60.0):
        s.write(c.encode())
        buf = bytearray()
        t0 = time.time()
        while time.time() - t0 < tmo:
            d = s.read(65536)
            if d:
                buf += d
                log.write(d)
                if until in buf:
                    return buf.decode('ascii', 'replace').replace('\r', '')
        sys.exit(f'timeout waiting for {until!r} after {c!r}')

    for c in args.commands:
        r = send(c, b'> ')
        print(f'{c!r}: {r.strip().splitlines()[0]}')
    r = send('G', b'#HOLD')
    status = [l for l in r.splitlines() if l.startswith('S ')]
    print('at dump:', status[-1] if status else '(no status)')

    a_dir = os.path.join(args.out, 'a_openocd')
    b_dir = os.path.join(args.out, 'b_usj')
    try:
        subprocess.run([sys.executable, os.path.join(UTILS, 'gcov_from_mem.py'), '--elf', args.elf,
                        '--openocd', args.openocd, '--halt', '--outdir', a_dir,
                        '--save-mem', os.path.join(args.out, 'counters.bin')], check=True)
    finally:
        send('R', b'#RESUMED')
        log.close()
    objs = os.path.abspath(args.objs)
    subprocess.run([sys.executable, os.path.join(UTILS, 'gcov_extract.py'), log_path,
                    '--prefix-map', f'{objs}={os.path.abspath(b_dir)}'], check=True)

    mem = open(os.path.join(args.out, 'counters.bin'), 'rb').read()
    words = struct.unpack(f'<{len(mem) // 8}Q', mem[:len(mem) // 8 * 8])
    print(f'counter area: {len(mem)} bytes, {sum(1 for w in words if w)} of {len(words)} 64-bit words non-zero')
    names = sorted(set(os.listdir(a_dir)) | set(os.listdir(b_dir)))
    ok = bool(names)
    for n in names:
        pa, pb = os.path.join(a_dir, n), os.path.join(b_dir, n)
        if not (os.path.exists(pa) and os.path.exists(pb)):
            print(f'{n}: MISSING (a={os.path.exists(pa)} b={os.path.exists(pb)})')
            ok = False
            continue
        da, db = open(pa, 'rb').read(), open(pb, 'rb').read()
        same = da == db
        ok = ok and same
        print(f'{n}: a={len(da)} b={len(db)} bytes -> {"IDENTICAL" if same else "DIFFERENT"}')
    print('RESULT:', 'all identical' if ok else 'MISMATCH')
    sys.exit(0 if ok else 1)


if __name__ == '__main__':
    main()
