#!/usr/bin/env python3
"""ESP32-P4 トレース実験プログラム (target/m5stamp_esp32p4_gcc/trace) の PC 側.

USB-Serial/JTAG のポートを USB のシリアル番号 (チップの MAC) で探して開き,
コマンドを 1 行送り, "END" までの応答を受け取る. 応答にダンプがあれば
行ごとのオフセットの連続と CRC-32 を検査して, バイナリに戻して保存する.

  trace_host.py --serial 30:ED:A0:EA:95:48 --out runs/loop10 "t 1 a 0"

出力 (--out PREFIX を付けたとき):
  PREFIX.log   受け取った行 (CR を除く)
  PREFIX.bin   ダンプの中身 (検査に通ったときだけ)
  PREFIX.json  CFG / RUN 行の値とダンプの検査結果

終了コード: 0 = 正常, 1 = 取りこぼし・CRC 不一致・タイムアウト, 2 = ポートが無い
"""
import argparse
import glob
import json
import re
import subprocess
import sys
import time
import zlib

import serial


def find_port(serial_no):
    for dev in sorted(glob.glob('/dev/ttyACM*')):
        prop = subprocess.run(['udevadm', 'info', '-q', 'property', '-n', dev],
                              capture_output=True, text=True).stdout
        for line in prop.splitlines():
            if line.startswith('ID_SERIAL_SHORT=') and line.split('=', 1)[1].upper() == serial_no.upper():
                return dev
    return None


def kv(line):
    return {k: int(v, 16) for k, v in re.findall(r'(\w+)=0x([0-9a-fA-F]+)', line)}


def parse(lines):
    res = {'cfg': None, 'run': None, 'dump': None, 'errors': [], 'other': []}
    data = bytearray()
    expect_off = 0
    dump_hdr = None
    for ln in lines:
        if ln.startswith('CFG'):
            res['cfg'] = kv(ln)
        elif ln.startswith('RUN'):
            res['run'] = kv(ln)
        elif ln.startswith('DUMP'):
            dump_hdr = kv(ln)
            data = bytearray()
            expect_off = 0
        elif ln.startswith('D '):
            parts = ln.split()
            if len(parts) != 3:
                res['errors'].append(f'bad line: {ln!r}')
                continue
            off = int(parts[1], 16)
            if off != expect_off:
                res['errors'].append(f'offset {off:#x} != expected {expect_off:#x}')
            chunk = bytes.fromhex(parts[2])
            data += chunk
            expect_off = off + len(chunk)
        elif ln.startswith('S '):
            s = kv(ln)
            ok_len = (s.get('len') == len(data) == (dump_hdr or {}).get('len'))
            crc = zlib.crc32(bytes(data)) & 0xffffffff
            ok_crc = (s.get('crc') == crc)
            res['dump'] = {'addr': (dump_hdr or {}).get('addr'), 'len': len(data),
                           'len_ok': ok_len, 'crc_ok': ok_crc, 'crc': crc}
            if not ok_len:
                res['errors'].append(f'length mismatch: S={s.get("len")} got={len(data)}')
            if not ok_crc:
                res['errors'].append(f'crc mismatch: S={s.get("crc"):#x} got={crc:#x}')
        elif ln.startswith('EXCEPTION') or ln.startswith('ERR'):
            res['errors'].append(ln)
            res['other'].append(ln)
        elif ln.strip():
            res['other'].append(ln)
    if dump_hdr is not None and res['dump'] is None:
        res['errors'].append('dump without S line (truncated)')
    return res, bytes(data)


def transact(port, cmd, timeout):
    lines = []
    with serial.Serial(port, 115200, timeout=0.2) as ser:
        ser.reset_input_buffer()
        ser.write(b'\n')            # 途中までの行を捨てさせる
        time.sleep(0.1)
        ser.reset_input_buffer()
        ser.write(cmd.encode() + b'\n')
        buf = b''
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            buf += ser.read(4096)
            while b'\n' in buf:
                ln, buf = buf.split(b'\n', 1)
                ln = ln.replace(b'\r', b'').decode('ascii', 'replace')
                lines.append(ln)
                if ln == 'END':
                    return lines, True
    return lines, False


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--serial', required=True, help='USB のシリアル番号 (MAC)')
    ap.add_argument('--out', help='保存先の接頭辞')
    ap.add_argument('--timeout', type=float, default=60.0)
    ap.add_argument('cmd')
    args = ap.parse_args()

    port = find_port(args.serial)
    if port is None:
        print(f'no tty with serial {args.serial}', file=sys.stderr)
        sys.exit(2)
    lines, done = transact(port, args.cmd, args.timeout)
    res, data = parse(lines)
    res.update({'port': port, 'serial': args.serial, 'cmd': args.cmd, 'complete': done,
                'time': time.strftime('%Y-%m-%dT%H:%M:%S')})
    if not done:
        res['errors'].append('timeout before END')
    if args.out:
        with open(args.out + '.log', 'w') as f:
            f.write('\n'.join(lines) + '\n')
        if res['dump'] is not None and not res['errors']:
            with open(args.out + '.bin', 'wb') as f:
                f.write(data)
        with open(args.out + '.json', 'w') as f:
            json.dump(res, f, indent=1)
    for ln in lines:
        if not ln.startswith('D '):
            print(ln)
    print(f'# port={port} lines={len(lines)} dump={res["dump"]} errors={res["errors"]}')
    sys.exit(1 if res['errors'] else 0)


if __name__ == '__main__':
    main()
