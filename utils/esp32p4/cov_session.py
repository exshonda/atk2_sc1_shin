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


"""ESP32-P4 のカバレッジの 1 回の計測 (OpenOCD でリセット・トレース・gcov の読み出し).

cov_run.py (sample1) と, AKTSP の run_test.py --coverage (aktsp_shin) が使う.
シリアルの扱いは呼び出し側が行う. 使い方:

    s = CovSession('localhost:6766', 'obj/.../atk2-sc1', out='runs/x',
                   expect_mac='30:ED:A0:EA:95:48')
    s.prepare()     # 接続先の MAC を確かめ, 解析に要るもの (ELF, .lst, .gcno) を out へ写す
    s.arm()         # reset halt -> _start で止める -> トレースを設定して開始 (止めたまま)
    ...             # ここでシリアルを開く (以後の出力を取りこぼさない)
    s.go()          # 再開. トレースの書き込みが進むことを確かめる
    ...             # テストを動かす
    s.finish()      # 止める -> トレースの残り -> gcov のカウンタ -> 再開. run.json を書く

out に作るもの (utils/coverage/cov_report.py の入力):
    atk2-sc1, atk2-sc1.lst, gcno/*.gcno, gcda/*.gcda, gcov_mem.bin,
    trace.bin, trace.json, run.json

止めてからトレースの停止と gcov の読み出しを行うので, 両者は同じ瞬間までの値になる.
"""
import json
import os
import shutil
import subprocess
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import trace_ocd  # noqa: E402

GCOV_FROM_MEM = os.path.join(HERE, '..', 'gcov', 'gcov_from_mem.py')


class CovError(Exception):
    """計測の前提が崩れた (別のボード, 別のビルド, リセットできない, トレースが詰まった 等)"""


class StreamThread(threading.Thread):
    """ループモードのトレースのバッファを別スレッドで追いかけて読む"""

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


class CovSession:
    def __init__(self, openocd, elf, out, expect_mac, trace=True, interval=0.5,
                 gcno_dir=None, reset_tries=3, peek=()):
        self.hostport = openocd
        self.elf = os.path.abspath(elf)
        self.lst = self.elf + '.lst'
        self.gcno_dir = gcno_dir or os.path.join(os.path.dirname(self.elf), 'objs')
        self.out = os.path.abspath(out)
        self.expect_mac = expect_mac
        self.trace = trace
        self.interval = interval
        self.reset_tries = reset_tries
        self.peek = list(peek)       # 止めたときに 1 語読むシンボル (run.json の halt_mem)
        self.stream = None
        self.t0 = time.time()
        self.run = {}

    def mark(self, name, **kw):
        self.run.setdefault('marks', []).append(dict(name=name, t=round(time.time() - self.t0, 3), **kw))

    def prepare(self):
        for p in (self.elf, self.lst):
            if not os.path.exists(p):
                raise CovError(f'{p} が無い (Makefile.cov でビルドしたか)')
        self.lay = trace_ocd.elf_layout(self.elf)
        self.ocd = trace_ocd.OpenOcd(self.hostport)
        mac = self.ocd.mac()
        if mac.upper() != self.expect_mac.upper():
            raise CovError(f'OpenOCD の接続先の MAC が {mac} (期待 {self.expect_mac})')
        name = os.path.basename(self.elf)
        os.makedirs(os.path.join(self.out, 'gcno'), exist_ok=True)
        os.makedirs(os.path.join(self.out, 'gcda'), exist_ok=True)
        shutil.copy2(self.elf, os.path.join(self.out, name))
        shutil.copy2(self.lst, os.path.join(self.out, name + '.lst'))
        n = 0
        for g in sorted(os.listdir(self.gcno_dir)):
            if g.endswith('.gcno'):
                shutil.copy2(os.path.join(self.gcno_dir, g), os.path.join(self.out, 'gcno', g))
                n += 1
        if n == 0:
            raise CovError(f'{self.gcno_dir} に .gcno が無い (計装してビルドしたか)')
        self.run.update({'build': os.path.dirname(self.elf), 'elf_sha256': self.lay['sha256'],
                         'mac': mac, 'trace': self.trace, 'start': time.strftime('%Y-%m-%dT%H:%M:%S'),
                         'marks': []})

    def arm(self, tries=3):
        """リセットして _start で止め, トレースを開始する (止めたまま返る).
        トレースを使わないときも同じ手順で起動する (起動の条件をそろえるため).

        _start で止まらないことがある (AKTSP を流していて 2026-12-06 に 1 回: 書込み後の
        リセットの直後に reset halt → resume したが 10 秒止まらなかった). 止まらないまま
        rbp all を送ると「動作中なので外せない」でブレークポイントが残り, 以後の
        bp が Duplicate で全部失敗したので, 止めてから外し, 最初からやり直す."""
        last = None
        for t in range(tries):
            try:
                self._arm_once()
                if t:
                    self.run['arm_retries'] = t
                self.mark('armed')
                return
            except CovError as e:
                last = e
                self.ocd.cmd('halt')
                self.ocd.cmd('rbp all')
                time.sleep(1.0)
        raise CovError(f'{last} ({tries} 回)')

    def _arm_once(self):
        ocd = self.ocd
        ocd.cmd('halt')
        ocd.cmd('rbp all')
        # カーネルが core1 を止めた後 (前回の実行の後) の reset halt は, まれに
        # 失敗する (dmstatus=0 で止まらない. 2026-12-06 に 1 回). 繰り返す
        for i in range(self.reset_tries):
            ocd.cmd('reset halt')
            if ocd.state() == 'halted':
                break
            self.run['reset_retries'] = self.run.get('reset_retries', 0) + 1
            time.sleep(1.0)
        else:
            raise CovError(f'reset halt で止まらなかった ({self.reset_tries} 回)')
        r = ocd.cmd(f'bp 0x{self.lay["_start"]:08x} 2 hw')
        if 'breakpoint set' not in r:
            raise CovError(f'ブレークポイントを置けなかった: {r.strip()}')
        ocd.cmd('resume')
        pc = trace_ocd.wait_halt_at(ocd, self.lay['_start'], 10.0)
        if pc is None:
            raise CovError('_start で止まらなかった (10 秒)')
        ocd.cmd('rbp all')
        if pc != self.lay['_start']:
            raise CovError(f'_start で止まらなかった (pc=0x{pc:08x})')
        trace_ocd.verify_image(ocd, self.elf)
        if self.trace:
            trace_ocd.configure(ocd, self.lay, True, 0x80, 0, True)
            trace_ocd.trace_on(ocd, True)
            self.stream = StreamThread(self.hostport, self.lay, os.path.join(self.out, 'trace.bin'),
                                       self.interval)
            self.stream.start()

    def go(self):
        self.mark('resume')
        self.ocd.cmd('resume')
        if self.trace:
            # 書き込みが進むこと (エンコーダが詰まっていないこと) を確かめる
            err = trace_ocd.check_progress(self.ocd, self.lay, 1.0)
            if err:
                raise CovError(err)

    def finish(self, resume=True):
        """止めて, トレースの残りと gcov のカウンタを読む. 成功なら True."""
        ok = True
        ocd = self.ocd
        ocd.cmd('halt')
        if ocd.state() != 'halted':
            raise CovError('halt できなかった')
        self.mark('halt')
        self.record_halt_state()
        if self.stream is not None:
            meta = self.stream.finish()
            self.stream = None
            self.run['trace_meta'] = meta
            with open(os.path.join(self.out, 'trace.json'), 'w') as f:
                json.dump(dict(meta, elf_sha256=self.lay['sha256'],
                               asm_start=self.lay['__asm_text_start'], asm_end=self.lay['__asm_text_end']),
                          f, indent=1)
            if meta.get('error') or meta.get('overflow'):
                ok = False
        r = subprocess.run([sys.executable, GCOV_FROM_MEM, '--elf', self.elf, '--openocd', self.hostport,
                            '--halt', '--outdir', os.path.join(self.out, 'gcda'),
                            '--save-mem', os.path.join(self.out, 'gcov_mem.bin')],
                           capture_output=True, text=True)
        self.run['gcov_from_mem'] = {'rc': r.returncode, 'stdout': r.stdout[-2000:], 'stderr': r.stderr[-2000:]}
        if r.returncode != 0:
            ok = False
        self.mark('gcov')
        if resume:
            ocd.cmd('resume')
        return ok

    HALT_REGS = ('pc', 'mtvec', 'mcause', 'mepc', 'mtval', 'mstatus')

    def record_halt_state(self):
        """止めた時点の CPU のレジスタと, --peek のシンボルの値を run.json に残す
        (戻らない経路 (例外で止まったまま等) の判定に使う)"""
        regs = {}
        for r in self.HALT_REGS:
            v = self.ocd.cmd(f'reg {r}').split(':')[-1].strip()
            try:
                regs[r] = int(v, 16)
            except ValueError:
                regs[r] = v
        self.run['halt_regs'] = regs
        if self.peek:
            syms = trace_ocd.Elf(self.elf).symbols
            mem = {}
            for name in self.peek:
                if name not in syms:
                    raise CovError(f'--peek: {name} が ELF に無い')
                mem[name] = self.ocd.r32(syms[name])
            self.run['halt_mem'] = mem

    def abort(self):
        if self.stream is not None and self.stream.is_alive():
            self.stream.stop_req.set()

    def write_run(self, **extra):
        self.run.update(extra)
        self.run['end'] = time.strftime('%Y-%m-%dT%H:%M:%S')
        with open(os.path.join(self.out, 'run.json'), 'w') as f:
            json.dump(self.run, f, indent=1)
