#!/usr/bin/env python3
#
#  TOPPERS ATK2
#      Toyohashi Open Platform for Embedded Real-Time Systems
#      Automotive Kernel Version 2
#
#  Copyright (C) 2026 by Center for Embedded Computing Systems
#              Graduate School of Information Science, Nagoya Univ., JAPAN
#
#  上記著作権者は，以下の(1)～(4)の条件を満たす場合に限り，本ソフトウェ
#  ア（本ソフトウェアを改変したものを含む．以下同じ）を使用・複製・改
#  変・再配布（以下，利用と呼ぶ）することを無償で許諾する．
#  (1) 本ソフトウェアをソースコードの形で利用する場合には，上記の著作
#      権表示，この利用条件および下記の無保証規定が，そのままの形でソー
#      スコード中に含まれていること．
#  (2) 本ソフトウェアを，ライブラリ形式など，他のソフトウェア開発に使
#      用できる形で再配布する場合には，再配布に伴うドキュメント（利用
#      者マニュアルなど）に，上記の著作権表示，この利用条件および下記
#      の無保証規定を掲載すること．
#  (3) 本ソフトウェアを，機器に組み込むなど，他のソフトウェア開発に使
#      用できない形で再配布する場合には，次のいずれかの条件を満たすこ
#      と．
#    (a) 再配布に伴うドキュメント（利用者マニュアルなど）に，上記の著
#        作権表示，この利用条件および下記の無保証規定を掲載すること．
#    (b) 再配布の形態を，別に定める方法によって，TOPPERSプロジェクトに
#        報告すること．
#  (4) 本ソフトウェアの利用により直接的または間接的に生じるいかなる損
#      害からも，上記著作権者およびTOPPERSプロジェクトを免責すること．
#      また，本ソフトウェアのユーザまたはエンドユーザからのいかなる理
#      由に基づく請求からも，上記著作権者およびTOPPERSプロジェクトを
#      免責すること．
#
#  本ソフトウェアは，AUTOSAR（AUTomotive Open System ARchitecture）仕
#  様に基づいている．上記の許諾は，AUTOSARの知的財産権を許諾するもので
#  はない．AUTOSARは，AUTOSAR仕様に基づいたソフトウェアを商用目的で利
#  用する者に対して，AUTOSARパートナーになることを求めている．
#
#  本ソフトウェアは，無保証で提供されているものである．上記著作権者お
#  よびTOPPERSプロジェクトは，本ソフトウェアに関して，特定の使用目的
#  に対する適合性も含めて，いかなる保証も行わない．また，本ソフトウェ
#  アの利用により直接的または間接的に生じたいかなる損害に関しても，そ
#  の責任を負わない．
#

"""ESP32-P4 で ATK2 を 1 回動かしてカバレッジを取る (C は gcov, アセンブリはトレース).

前提: arch/riscv_gcc/esp32p4/coverage/Makefile.cov でビルドし, 書き込み済み.
OpenOCD を対象のボードにつないで起動しておく (Tcl ポートを --openocd で指す).

流れ:
  1. 接続先の確認 (シリアルの USB シリアル番号と, OpenOCD で読む eFuse の MAC)
  2. シリアルを開き (他のプロセスが開いていないことを fuser で確かめる),
     受信を時刻つきで serial.log に記録する
  3. OpenOCD でリセットして _start で止め, トレースをループモードで開始して
     再開する. 以後, 別スレッドでトレースのバッファを追いかけて読む
     (trace_ocd.py の Streamer)
  4. スクリプト (--script) に従ってコマンドを送る
  5. OpenOCD で止め, トレースを止めて残りを読み, gcov のカウンタを読む
     (gcov_from_mem.py) → 再開する. 止めてから両方を読むので, トレースと
     gcov は同じ瞬間までの値になる
  6. 出力ディレクトリに, 結果の解析に要るものをすべて置く:
       atk2-sc1 (ELF), atk2-sc1.lst (アセンブリの命令一覧), gcno/*.gcno,
       gcda/*.gcda, trace.bin / trace.json, serial.log (行ごとに受信時刻つき),
       serial.raw (受信したバイト列そのまま), run.json

スクリプトの書式 (1 行 1 命令, # 以降は注釈):
  cmd <文字列>          sample1 のプロンプト (--prompt の正規表現) を待ってから
                        1 文字ずつ送る (1 文字ごとに次のプロンプトを待つ)
  send <文字列>         すぐに送る (\\r \\n \\xHH が使える)
  wait <正規表現> [秒]  その行が来るまで待つ (前回の wait 以降に来た行から探す)
  sleep <秒>            待つ
  mark <名前>           run.json の marks に時刻と受信行数を記録する

  cov_run.py --build obj/obj_m5stamp_esp32p4_cov --port /dev/ttyACM1 \\
      --usb-serial 30:ED:A0:EA:95:48 --openocd localhost:6766 \\
      --script arch/riscv_gcc/esp32p4/coverage/sample1_full.txt --out runs/full

終了コード: 0 = 完了, 1 = スクリプトの待ちがタイムアウトした等 (結果は残す), 2 = 前提の誤り.
"""
import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import trace_ocd  # noqa: E402

GCOV_FROM_MEM = os.path.join(HERE, '..', 'gcov', 'gcov_from_mem.py')


def udev_serial(port):
    r = subprocess.run(['udevadm', 'info', '-q', 'property', '-n', port],
                       capture_output=True, text=True)
    for line in r.stdout.splitlines():
        if line.startswith('ID_SERIAL_SHORT='):
            return line.split('=', 1)[1]
    return None


def port_users(port):
    r = subprocess.run(['fuser', port], capture_output=True, text=True)
    return r.stdout.strip()


class SerialLog:
    """受信を行単位で時刻つきに記録する (CR は捨てる)"""

    def __init__(self, port, path):
        import serial
        self.ser = serial.Serial(port, 115200, timeout=0.05)
        self.f = open(path, 'w', encoding='utf-8', errors='replace')
        # 受信したバイト列そのまま (gcov_extract.py に渡せる形)
        self.raw = open(os.path.splitext(path)[0] + '.raw', 'wb')
        self.t0 = time.time()
        self.lines = []          # (秒, 文字列)
        self.partial = ''
        self.lock = threading.Lock()
        self.cond = threading.Condition(self.lock)
        self.stop = False
        self.th = threading.Thread(target=self._run, daemon=True)
        self.th.start()

    def _run(self):
        while not self.stop:
            try:
                d = self.ser.read(4096)
            except Exception as e:          # USB の切断など
                self.f.write(f'# serial read error: {e}\n')
                break
            if not d:
                continue
            self.raw.write(d)
            self.raw.flush()
            s = d.decode('utf-8', errors='replace').replace('\r', '')
            with self.cond:
                self.partial += s
                while '\n' in self.partial:
                    line, self.partial = self.partial.split('\n', 1)
                    t = time.time() - self.t0
                    self.lines.append((t, line))
                    self.f.write(f'{t:10.3f} {line}\n')
                    self.f.flush()
                    self.cond.notify_all()

    def send(self, data):
        self.ser.write(data)
        self.ser.flush()
        t = time.time() - self.t0
        with self.lock:
            self.f.write(f'{t:10.3f} >>> {data!r}\n')

    def wait_for(self, regex, start, timeout):
        """lines[start:] から regex に合う行を待つ. 見つかればその添字+1"""
        pat = re.compile(regex)
        t_end = time.time() + timeout
        with self.cond:
            i = start
            while True:
                while i < len(self.lines):
                    if pat.search(self.lines[i][1]):
                        return i + 1
                    i += 1
                rest = t_end - time.time()
                if rest <= 0:
                    return None
                self.cond.wait(rest)

    def close(self):
        self.stop = True
        self.th.join(2)
        self.ser.close()
        self.raw.close()
        if self.partial:
            self.f.write(f'{time.time() - self.t0:10.3f} {self.partial}\n')
        self.f.close()


def unescape(s):
    return s.encode('latin-1').decode('unicode_escape').encode('latin-1')


def run_script(slog, path, prompt, timeout, marks):
    pos = 0              # wait / cmd が探し始める受信行
    for lineno, raw in enumerate(open(path, encoding='utf-8'), 1):
        line = raw.split('#', 1)[0].strip()
        if not line:
            continue
        op, _, arg = line.partition(' ')
        arg = arg.strip()
        if op == 'cmd':
            for ch in arg:
                k = slog.wait_for(prompt, pos, timeout)
                if k is None:
                    return f'{path}:{lineno}: prompt timeout before {ch!r}'
                pos = k
                slog.send(ch.encode())
        elif op == 'send':
            slog.send(unescape(arg))
        elif op == 'wait':
            parts = arg.rsplit(' ', 1)
            to = timeout
            if len(parts) == 2:
                try:
                    to = float(parts[1])
                    arg = parts[0]
                except ValueError:
                    pass
            k = slog.wait_for(arg, pos, to)
            if k is None:
                return f'{path}:{lineno}: wait timeout: {arg}'
            pos = k
        elif op == 'sleep':
            time.sleep(float(arg))
        elif op == 'mark':
            marks.append({'name': arg, 't': round(time.time() - slog.t0, 3),
                          'lines': len(slog.lines)})
        else:
            return f'{path}:{lineno}: unknown op {op!r}'
    return None


class StreamThread(threading.Thread):
    def __init__(self, hostport, lay, path, interval):
        super().__init__(daemon=True)
        self.ocd = trace_ocd.OpenOcd(hostport)
        self.lay = lay
        self.f = open(path, 'wb')
        self.st = trace_ocd.Streamer(self.ocd, lay, self.f, from_start=True)
        self.interval = interval
        self.stop_req = threading.Event()
        self.error = None

    def run(self):
        try:
            while not self.stop_req.is_set():
                self.st.poll()
                self.stop_req.wait(self.interval)
        except BaseException as e:      # noqa: BLE001  記録して呼び出し元で失敗にする
            self.error = repr(e)

    def finish(self):
        """トレースを止め, FIFO が空になるのを待って残りを読む"""
        self.stop_req.set()
        self.join()
        ocd = self.ocd
        trig = trace_ocd.tr(ocd, trace_ocd.R_TRIGGER)
        trace_ocd.tw(ocd, trace_ocd.R_TRIGGER, (trig & trace_ocd.TRIG_MEM_LOOP) | trace_ocd.TRIG_OFF)
        wait = 0
        while (trace_ocd.tr(ocd, trace_ocd.R_FIFO_STATUS) & 1) == 0 and wait < 100:
            wait += 1
            time.sleep(0.01)
        self.st.poll()
        self.f.close()
        meta = trace_ocd.status(ocd, self.lay)
        meta.update({'mode': 'stream', 'bytes': self.st.total, 'polls': self.st.polls,
                     'max_delta': self.st.max_delta, 'ring': self.st.size, 'fifo_wait': wait,
                     'overflow': bool(meta['raw'] & trace_ocd.INTR_FIFO_OVERFLOW),
                     'error': self.error})
        return meta


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--build', required=True, help='Makefile.cov でビルドした build ディレクトリ')
    ap.add_argument('--elf-name', default='atk2-sc1')
    ap.add_argument('--port', required=True)
    ap.add_argument('--usb-serial', required=True, help='ポートの USB シリアル番号 (= MAC) の期待値')
    ap.add_argument('--openocd', required=True, metavar='HOST:PORT')
    ap.add_argument('--script', required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--prompt', default=r'Input Command:')
    ap.add_argument('--timeout', type=float, default=20.0, help='待ちの既定の上限 (秒)')
    ap.add_argument('--boot-wait', default=r'Input Command:', help='起動したとみなす行 (正規表現)')
    ap.add_argument('--interval', type=float, default=0.5, help='トレースを読む間隔 (秒)')
    ap.add_argument('--no-trace', action='store_true', help='トレースを取らない (比較用)')
    ap.add_argument('--tail', type=float, default=0.5, help='スクリプトの後に待つ秒数')
    args = ap.parse_args()

    build = os.path.abspath(args.build)
    elf = os.path.join(build, args.elf_name)
    lst = elf + '.lst'
    for p in (elf, lst):
        if not os.path.exists(p):
            print(f'{p} が無い (Makefile.cov でビルドしたか)', file=sys.stderr)
            return 2
    got = udev_serial(args.port)
    if got != args.usb_serial:
        print(f'{args.port} の USB シリアル番号が {got} (期待 {args.usb_serial})', file=sys.stderr)
        return 2
    users = port_users(args.port)
    if users:
        print(f'{args.port} を他のプロセス ({users}) が開いている', file=sys.stderr)
        return 2
    lay = trace_ocd.elf_layout(elf)
    ocd = trace_ocd.OpenOcd(args.openocd)
    mac = ocd.mac()
    if mac.upper() != args.usb_serial.upper():
        print(f'OpenOCD の接続先の MAC が {mac} (期待 {args.usb_serial})', file=sys.stderr)
        return 2

    out = os.path.abspath(args.out)
    os.makedirs(os.path.join(out, 'gcno'), exist_ok=True)
    os.makedirs(os.path.join(out, 'gcda'), exist_ok=True)
    shutil.copy2(elf, os.path.join(out, args.elf_name))
    shutil.copy2(lst, os.path.join(out, args.elf_name + '.lst'))
    objs = os.path.join(build, 'objs')
    for n in sorted(os.listdir(objs)):
        if n.endswith('.gcno'):
            shutil.copy2(os.path.join(objs, n), os.path.join(out, 'gcno', n))

    run = {'build': build, 'elf_sha256': lay['sha256'], 'port': args.port, 'mac': mac,
           'script': os.path.abspath(args.script), 'trace': not args.no_trace,
           'start': time.strftime('%Y-%m-%dT%H:%M:%S'), 'marks': []}
    slog = SerialLog(args.port, os.path.join(out, 'serial.log'))
    rc = 0
    stream = None
    try:
        # リセットして _start で止める. トレースを使わないときも同じ手順で起動する
        # (起動の条件をそろえるため)
        # カーネルが core1 を止めた後 (前回の実行の後) の最初の reset halt は,
        # まれに失敗する (dmstatus=0 で止まらない. 2026-12-06 に 1 回). 繰り返す
        ocd.cmd('rbp all')
        for _ in range(3):
            ocd.cmd('reset halt')
            if ocd.state() == 'halted':
                break
            run.setdefault('reset_retries', 0)
            run['reset_retries'] += 1
            time.sleep(1.0)
        else:
            raise SystemExit('reset halt で止まらなかった (3 回)')
        ocd.cmd(f'bp 0x{lay["_start"]:08x} 2 hw')
        ocd.cmd('resume')
        pc = trace_ocd.wait_halt_at(ocd, lay['_start'], 10.0)
        ocd.cmd('rbp all')
        if pc != lay['_start']:
            raise SystemExit(f'_start で止まらなかった (pc={pc})')
        trace_ocd.verify_image(ocd, elf)
        if not args.no_trace:
            trace_ocd.configure(ocd, lay, True, 0x80, 0, True)
            trace_ocd.trace_on(ocd, True)
            stream = StreamThread(args.openocd, lay, os.path.join(out, 'trace.bin'), args.interval)
            stream.start()
        run['marks'].append({'name': 'resume', 't': round(time.time() - slog.t0, 3), 'lines': len(slog.lines)})
        ocd.cmd('resume')
        if not args.no_trace:
            # 書き込みが進むこと (エンコーダが詰まっていないこと) を確かめる
            err = trace_ocd.check_progress(ocd, lay, 1.0)
            if err:
                raise SystemExit(err)
        if slog.wait_for(args.boot_wait, 0, args.timeout) is None:
            run['error'] = f'boot timeout: {args.boot_wait}'
            rc = 1
        else:
            err = run_script(slog, args.script, args.prompt, args.timeout, run['marks'])
            if err:
                run['error'] = err
                rc = 1
        time.sleep(args.tail)
        # 止めてから, トレースの停止と gcov の読み出しを行う (同じ瞬間の値にする)
        ocd.cmd('halt')
        if ocd.state() != 'halted':
            raise SystemExit('halt できなかった')
        run['marks'].append({'name': 'halt', 't': round(time.time() - slog.t0, 3), 'lines': len(slog.lines)})
        if stream is not None:
            run['trace_meta'] = stream.finish()
            with open(os.path.join(out, 'trace.json'), 'w') as f:
                json.dump(dict(run['trace_meta'], elf_sha256=lay['sha256'],
                               asm_start=lay['__asm_text_start'], asm_end=lay['__asm_text_end']),
                          f, indent=1)
            if run['trace_meta'].get('error'):
                rc = 1
        run['marks'].append({'name': 'gcov', 't': round(time.time() - slog.t0, 3), 'lines': len(slog.lines)})
        r = subprocess.run([sys.executable, GCOV_FROM_MEM, '--elf', elf, '--openocd', args.openocd,
                            '--halt', '--outdir', os.path.join(out, 'gcda'),
                            '--save-mem', os.path.join(out, 'gcov_mem.bin')],
                           capture_output=True, text=True)
        run['gcov_from_mem'] = {'rc': r.returncode, 'stdout': r.stdout[-2000:], 'stderr': r.stderr[-2000:]}
        if r.returncode != 0:
            rc = 1
        ocd.cmd('resume')
    finally:
        if stream is not None and stream.is_alive():
            stream.stop_req.set()
        slog.close()
        run['end'] = time.strftime('%Y-%m-%dT%H:%M:%S')
        run['serial_lines'] = len(slog.lines)
        with open(os.path.join(out, 'run.json'), 'w') as f:
            json.dump(run, f, indent=1)
    print(json.dumps({k: run.get(k) for k in ('error', 'serial_lines')}
                     | {'trace_bytes': run.get('trace_meta', {}).get('bytes'),
                        'gcov_rc': run.get('gcov_from_mem', {}).get('rc')}))
    return rc


if __name__ == '__main__':
    sys.exit(main())
