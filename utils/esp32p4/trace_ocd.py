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

"""ESP32-P4 のトレースエンコーダ (TRACE0) を OpenOCD から操作する.

ターゲット側のコードを使わずに, OpenOCD の Tcl ポートからトレースの
レジスタを書いて設定・開始・停止し, 書き込み先のバッファをシステムバス
経由で読み出す. バッファの範囲とアドレスのフィルタの範囲は ELF の
シンボルから取る (arch/riscv_gcc/esp32p4/coverage/ の Makefile.cov で
ビルドした ELF):

  __trace_buf_start / __trace_buf_end   書き込み先 (L2MEM, NOLOAD)
  __asm_text_start / __asm_text_end     フィルタの範囲 (アセンブリの .text)

サブコマンド:
  arm      リセットして _start で止め (ハードウェアブレークポイント),
           トレースを設定して開始し, 再開する. スタートアップの最初の
           命令から記録する.
  start    動作中のままトレースを設定して開始する (リセットしない)
  status   書き込み位置と状態を表示する
  stop     トレースを止めて (FIFO が空になるまで待ち) バッファを読み出し,
           .bin と .json (メタ情報) に保存する
  chip-reset  RWDT でチップ全体をリセットする (エンコーダが詰まったときの復旧)
  stream   ループモード (arm --loop) のバッファを動作中に追いかけて読み,
           止める合図 (SIGINT/SIGTERM, --duration, --until-file) で
           トレースを止めて残りを読む. 長い実行でもあふれない (既定の使い方)

  trace_ocd.py --openocd localhost:6766 --elf atk2-sc1 --expect-mac 30:ED:A0:EA:95:48 arm
  trace_ocd.py --openocd localhost:6766 --elf atk2-sc1 stop --out run1/trace

ループしないモード (既定) では, バッファが満ちると以後の記録は失われる
(エンコーダは END_ADDR の 1 ワードを上書きし続ける). stop はそれを
検出して meta の "full" に記録する. 満ちた後のカバレッジは下限になる.

レジスタの意味と実測は doc/esp32p4_notes.md の 6 章と 13 章.
"""
import argparse
import hashlib
import json
import os
import socket
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from etrace_decode import Elf  # noqa: E402

TRACE_BASE = 0x3FF04000
R_MEM_START = 0x00
R_MEM_END = 0x04
R_MEM_CURRENT = 0x08
R_MEM_ADDR_UPDATE = 0x0c
R_FIFO_STATUS = 0x10
R_INTR_ENA = 0x14
R_INTR_RAW = 0x18
R_INTR_CLR = 0x1c
R_TRIGGER = 0x20
R_CONFIG = 0x24
R_FILTER_CONTROL = 0x28
R_FILTER_MATCH_CONTROL = 0x2c
R_FILTER_COMPARATOR_CONTROL = 0x30
R_FILTER_P = 0x34
R_FILTER_S = 0x38
R_RESYNC = 0x3c

TRIG_ON = 0x1
TRIG_OFF = 0x2
TRIG_MEM_LOOP = 0x4

INTR_FIFO_OVERFLOW = 0x1
INTR_MEM_FULL = 0x2

# HP_SYS_CLKRST: トレースのクロック (bit11 TRACE_CPU_CLK_EN, bit24 TRACE_SYS_CLK_EN)
# とリセット (bit9 RST_EN_CORETRACE0)
CLK_CTRL0 = 0x500E6014
CLK_TRACE_BITS = (1 << 11) | (1 << 24)
RST_EN0 = 0x500E60C0
RST_CORETRACE0 = 1 << 9

# フィルタ: 有効 + 比較器 / P: iaddr >= P, S: iaddr < S, P かつ S
# (doc/esp32p4_notes.md 6 章の実測値)
FILTER_CONTROL_RANGE = 0x3
FILTER_COMPARATOR_RANGE = 0x10814

EFUSE_MAC = 0x5012D044


class OpenOcd:
    """OpenOCD の Tcl ポートの最小クライアント"""

    def __init__(self, hostport):
        host, _, port = hostport.rpartition(':')
        self.s = socket.create_connection((host or 'localhost', int(port or 6666)), timeout=120)

    def cmd(self, c):
        self.s.sendall(c.encode() + b'\x1a')
        buf = bytearray()
        while not buf.endswith(b'\x1a'):
            d = self.s.recv(65536)
            if not d:
                sys.exit('OpenOCD との接続が切れた')
            buf += d
        return buf[:-1].decode()

    def state(self):
        return self.cmd('[target current] curstate').strip()

    def r32(self, addr):
        r = self.cmd(f'read_memory 0x{addr:08x} 32 1').split()
        if len(r) != 1:
            sys.exit(f'read_memory 0x{addr:08x}: {r}')
        return int(r[0], 16)

    def w32(self, addr, val):
        r = self.cmd(f'write_memory 0x{addr:08x} 32 {{0x{val & 0xffffffff:08x}}}')
        if r.strip():
            sys.exit(f'write_memory 0x{addr:08x}: {r.strip()}')

    def read(self, addr, length):
        """addr / length は 4 の倍数. 32bit 単位で読んでリトルエンディアンに並べる."""
        out = bytearray()
        for a in range(addr, addr + length, 4096 * 4):
            n = min(4096, (addr + length - a) // 4)
            r = self.cmd(f'read_memory 0x{a:08x} 32 {n}').split()
            if len(r) != n:
                sys.exit(f'read_memory 0x{a:08x}: {n} 語のはずが {len(r)} 語: {" ".join(r[:8])}')
            for x in r:
                out += struct.pack('<I', int(x, 16))
        return bytes(out)

    def mac(self):
        r = self.cmd(f'read_memory 0x{EFUSE_MAC:08x} 32 2').split()
        lo, hi = int(r[0], 16), int(r[1], 16)
        b = [(hi >> 8) & 0xff, hi & 0xff, (lo >> 24) & 0xff, (lo >> 16) & 0xff,
             (lo >> 8) & 0xff, lo & 0xff]
        return ':'.join(f'{x:02X}' for x in b)


def tr(ocd, off):
    return ocd.r32(TRACE_BASE + off)


def tw(ocd, off, val):
    ocd.w32(TRACE_BASE + off, val)


def elf_layout(path):
    elf = Elf(path)
    need = ('__trace_buf_start', '__trace_buf_end', '__asm_text_start', '__asm_text_end', '_start')
    miss = [n for n in need if n not in elf.symbols]
    if miss:
        sys.exit(f'{path}: シンボル {miss} が無い (Makefile.cov でビルドした ELF か)')
    s = {n: elf.symbols[n] for n in need}
    s['sha256'] = hashlib.sha256(open(path, 'rb').read()).hexdigest()
    return s


def verify_image(ocd, elf_path):
    """ターゲットの asm の範囲の命令が ELF と同じか (別のビルドを読まないため)"""
    elf = Elf(elf_path)
    a0 = elf.symbols['__asm_text_start']
    a1 = elf.symbols['__asm_text_end']
    n = (a1 - a0) & ~3
    want = b''
    for base, b in elf.mem:
        if base <= a0 and a0 + n <= base + len(b):
            want = b[a0 - base:a0 - base + n]
    got = ocd.read(a0, n)
    if got != want:
        sys.exit(f'ターゲットの 0x{a0:08x}+{n} が ELF と違う (別のビルドが書き込まれていないか)')
    return n


def check_mac(ocd, expect):
    if expect is None:
        return
    got = ocd.mac()
    if got.upper() != expect.upper():
        sys.exit(f'接続先の MAC が {got} (期待 {expect}). 別のボードにつながっている')
    print(f'target MAC {got}', file=sys.stderr)


def configure(ocd, lay, loop, resync, config, use_filter):
    """トレースを止めて設定する (開始はしない)"""
    v = ocd.r32(CLK_CTRL0)
    if (v & CLK_TRACE_BITS) != CLK_TRACE_BITS:
        ocd.w32(CLK_CTRL0, v | CLK_TRACE_BITS)
    # エンコーダをリセットしてから使う. エンコーダの状態はチップのリセット
    # (esptool の RTS, OpenOCD の reset) では初期化されず, 書き込みが詰まった
    # 状態 (FIFO が空でないまま進まない) も残る (2026-12-06 実測)
    v = ocd.r32(RST_EN0)
    ocd.w32(RST_EN0, v | RST_CORETRACE0)
    ocd.w32(RST_EN0, v & ~RST_CORETRACE0)
    if tr(ocd, R_FIFO_STATUS) != 1:
        sys.exit(f'エンコーダのリセット後の FIFO_STATUS が 0x{tr(ocd, R_FIFO_STATUS):x} (1 = 空・待機のはず)')
    tw(ocd, R_TRIGGER, TRIG_OFF)
    end = lay['__trace_buf_end'] - 4      # END_ADDR の 1 ワードにも書くため
    tw(ocd, R_MEM_START, lay['__trace_buf_start'])
    tw(ocd, R_MEM_END, end)
    tw(ocd, R_MEM_ADDR_UPDATE, 1)
    tw(ocd, R_CONFIG, config)
    tw(ocd, R_RESYNC, resync)
    if use_filter:
        tw(ocd, R_FILTER_MATCH_CONTROL, 0)
        tw(ocd, R_FILTER_COMPARATOR_CONTROL, FILTER_COMPARATOR_RANGE)
        tw(ocd, R_FILTER_P, lay['__asm_text_start'])
        tw(ocd, R_FILTER_S, lay['__asm_text_end'])
        tw(ocd, R_FILTER_CONTROL, FILTER_CONTROL_RANGE)
    else:
        tw(ocd, R_FILTER_CONTROL, 0)
    tw(ocd, R_INTR_ENA, 0)
    tw(ocd, R_INTR_CLR, INTR_FIFO_OVERFLOW | INTR_MEM_FULL)
    tw(ocd, R_TRIGGER, TRIG_MEM_LOOP if loop else 0)
    # 書いた値が読めること (クロックが入っていないと 0 に読める)
    got = (tr(ocd, R_MEM_START), tr(ocd, R_MEM_END), tr(ocd, R_MEM_CURRENT))
    if got != (lay['__trace_buf_start'], end, lay['__trace_buf_start']):
        sys.exit(f'トレースのレジスタが設定どおりでない: start/end/cur = '
                 f'{" ".join(hex(x) for x in got)}')
    if use_filter and (tr(ocd, R_FILTER_P), tr(ocd, R_FILTER_S)) != \
            (lay['__asm_text_start'], lay['__asm_text_end']):
        sys.exit('フィルタのレジスタが設定どおりでない')


def trace_on(ocd, loop):
    tw(ocd, R_TRIGGER, (TRIG_MEM_LOOP if loop else 0) | TRIG_ON)


def status(ocd, lay):
    cur = tr(ocd, R_MEM_CURRENT)
    return {'cur': cur, 'used': cur - lay['__trace_buf_start'],
            'size': lay['__trace_buf_end'] - lay['__trace_buf_start'],
            'fifo': tr(ocd, R_FIFO_STATUS), 'raw': tr(ocd, R_INTR_RAW),
            'trigger': tr(ocd, R_TRIGGER), 'filter': tr(ocd, R_FILTER_CONTROL),
            'state': ocd.state()}


def wait_halt_at(ocd, addr, timeout):
    t0 = time.time()
    while time.time() - t0 < timeout:
        if ocd.state() == 'halted':
            pc = int(ocd.cmd('reg pc').split(':')[-1].strip(), 16)
            return pc
        time.sleep(0.1)
    return None


def cmd_arm(ocd, args, lay):
    ocd.cmd('rbp all')
    ocd.cmd('reset halt')
    if ocd.state() != 'halted':
        sys.exit('reset halt で止まらなかった')
    r = ocd.cmd(f'bp 0x{lay["_start"]:08x} 2 hw')
    if 'breakpoint set' not in r:
        sys.exit(f'ブレークポイントを置けなかった: {r.strip()}')
    ocd.cmd('resume')
    pc = wait_halt_at(ocd, lay['_start'], args.timeout)
    ocd.cmd('rbp all')
    if pc != lay['_start']:
        sys.exit(f'_start (0x{lay["_start"]:08x}) で止まらなかった (pc={pc})')
    n = verify_image(ocd, args.elf)
    print(f'halted at _start 0x{pc:08x}, asm text matches ELF ({n} bytes)', file=sys.stderr)
    configure(ocd, lay, args.loop, args.resync, args.config, not args.no_filter)
    trace_on(ocd, args.loop)
    if not args.no_resume:
        ocd.cmd('resume')
    print(json.dumps(status(ocd, lay)))


def cmd_start(ocd, args, lay):
    n = verify_image(ocd, args.elf)
    print(f'asm text matches ELF ({n} bytes)', file=sys.stderr)
    configure(ocd, lay, args.loop, args.resync, args.config, not args.no_filter)
    trace_on(ocd, args.loop)
    print(json.dumps(status(ocd, lay)))


def stop_and_read(ocd, lay, keep_on=False):
    """止めて FIFO が空になるのを待ち, [start, cur) を読む"""
    trig = tr(ocd, R_TRIGGER)
    tw(ocd, R_TRIGGER, (trig & TRIG_MEM_LOOP) | TRIG_OFF)
    wait = 0
    while (tr(ocd, R_FIFO_STATUS) & 1) == 0 and wait < 100:
        wait += 1
        time.sleep(0.01)
    st = status(ocd, lay)
    start = lay['__trace_buf_start']
    end = lay['__trace_buf_end']
    cur = st['cur']
    loop = bool(trig & TRIG_MEM_LOOP)
    full = bool(st['raw'] & INTR_MEM_FULL)
    if loop and full:
        # 一周した: 最古のデータは cur から. 環全体を cur から並べ直す
        data = ocd.read(start, end - start)
        k = cur - start
        data = data[k:] + data[:k]
    else:
        data = ocd.read(start, cur - start) if cur > start else b''
    st.update({'loop': loop, 'full': full, 'fifo_wait': wait,
               'overflow': bool(st['raw'] & INTR_FIFO_OVERFLOW), 'bytes': len(data)})
    if keep_on:
        trace_on(ocd, loop)
    return data, st


class Streamer:
    """ループモードのバッファを動作中に追いかけて読み, 1 本の列にする.

    エンコーダは [START, END+4) を環として書き続ける. MEM_CURRENT_ADDR
    (次に書く番地) を読み, 前回読んだ所からそこまでを読む. 1 回の
    ポーリングの間に一周しないこと (環 352KB, sample1 で約 10KB/s に
    対しポーリングは 0.5 秒ごと) を前提にする. 一周を越えて遅れると
    検出できないので, 連続性はデコード時に index の連番で確かめる.
    """

    def __init__(self, ocd, lay, out, from_start=False):
        self.ocd = ocd
        self.start = lay['__trace_buf_start']
        self.size = lay['__trace_buf_end'] - self.start
        # arm の直後なら先頭から (_start で止めている間にも開始のパケットが書かれる)
        self.last = self.start if from_start else tr(ocd, R_MEM_CURRENT)
        self.out = out
        self.total = 0
        self.polls = 0
        self.max_delta = 0

    def _read_ring(self, a, n):
        """環の a から n バイト (折り返しを含む)"""
        off = a - self.start
        first = min(n, self.size - off)
        data = self.ocd.read(a, first) if first else b''
        if n > first:
            data += self.ocd.read(self.start, n - first)
        return data

    def poll(self):
        cur = tr(self.ocd, R_MEM_CURRENT)
        delta = (cur - self.last) % self.size
        if delta:
            data = self._read_ring(self.last, delta)
            self.out.write(data)
            self.out.flush()
            self.total += len(data)
            self.last = cur
        self.polls += 1
        self.max_delta = max(self.max_delta, delta)
        return delta


def cmd_stream(ocd, args, lay):
    """ループモードで動いているトレースを読み続け, 止める合図で止めて残りを読む"""
    import signal
    stop = {'flag': False}

    def on_sig(signum, frame):
        stop['flag'] = True
    signal.signal(signal.SIGINT, on_sig)
    signal.signal(signal.SIGTERM, on_sig)
    if args.arm:
        # リセットして _start で止め, ループモードで開始してから再開する
        args.loop, args.no_resume = True, True
        cmd_arm(ocd, args, lay)
    if not (tr(ocd, R_TRIGGER) & TRIG_MEM_LOOP):
        sys.exit('ループモードで開始されていない (stream --arm か arm --loop)')
    t0 = time.time()
    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    with open(args.out + '.bin', 'wb') as f:
        st = Streamer(ocd, lay, f, from_start=args.arm)
        if st.last != lay['__trace_buf_start']:
            print(f'warning: 開始時の書き込み位置が先頭でない (+{st.last - lay["__trace_buf_start"]:#x}). '
                  'それより前の記録は失われている (stream --arm を使うこと)', file=sys.stderr)
        if ocd.state() == 'halted':
            ocd.cmd('resume')
        if args.arm:
            err = check_progress(ocd, lay)
            if err:
                sys.exit(err)
        while not stop['flag']:
            if args.duration and time.time() - t0 >= args.duration:
                break
            if args.until_file and os.path.exists(args.until_file):
                break
            st.poll()
            time.sleep(args.interval)
        trig = tr(ocd, R_TRIGGER)
        tw(ocd, R_TRIGGER, (trig & TRIG_MEM_LOOP) | TRIG_OFF)
        wait = 0
        while (tr(ocd, R_FIFO_STATUS) & 1) == 0 and wait < 100:
            wait += 1
            time.sleep(0.01)
        st.poll()
    meta = status(ocd, lay)
    meta.update({'mode': 'stream', 'bytes': st.total, 'polls': st.polls,
                 'max_delta': st.max_delta, 'ring': st.size, 'seconds': round(time.time() - t0, 3),
                 'overflow': bool(meta['raw'] & INTR_FIFO_OVERFLOW), 'fifo_wait': wait,
                 'elf': os.path.abspath(args.elf), 'elf_sha256': lay['sha256'],
                 'buf_start': lay['__trace_buf_start'], 'buf_end': lay['__trace_buf_end'],
                 'asm_start': lay['__asm_text_start'], 'asm_end': lay['__asm_text_end'],
                 'time': time.strftime('%Y-%m-%dT%H:%M:%S')})
    with open(args.out + '.json', 'w') as f:
        json.dump(meta, f, indent=1)
    print(json.dumps(meta))
    if st.max_delta > st.size // 2:
        print(f'warning: 1 回のポーリングで環の半分以上 ({st.max_delta} バイト) 進んだ. '
              '取りこぼしの恐れ (--interval を短く)', file=sys.stderr)


LP_WDT_CONFIG0 = 0x50116000
LP_WDT_CONFIG1 = 0x50116004
LP_WDT_WPROTECT = 0x50116018
LP_WDT_WKEY = 0x50D83AA1


def chip_reset(ocd):
    """RWDT のステージ 0 を RESET_RTC (4) にしてチップ全体をリセットする.

    エンコーダが書き込みを止めたまま戻らなくなったとき, esptool の RTS や
    OpenOCD の reset (デジタル系のリセット) では戻らず, これで戻った
    (doc/esp32p4_notes.md 13 章). USB は再接続される.
    """
    ocd.w32(LP_WDT_WPROTECT, LP_WDT_WKEY)
    ocd.w32(LP_WDT_CONFIG1, 20000)                     # ステージ 0 の時間 (LP の低速クロック)
    ocd.w32(LP_WDT_CONFIG0, (1 << 31) | (4 << 28) | (1 << 16) | (1 << 13))


def check_progress(ocd, lay, seconds=1.0):
    """開始後に書き込み位置が進むか. 進まず FIFO が空でなければ詰まっている"""
    c0 = tr(ocd, R_MEM_CURRENT)
    time.sleep(seconds)
    c1 = tr(ocd, R_MEM_CURRENT)
    fifo = tr(ocd, R_FIFO_STATUS)
    if c1 == c0 and (fifo & 1) == 0:
        return (f'トレースの書き込みが進まない (cur=0x{c1:08x}, FIFO_STATUS=0x{fifo:x}). '
                'エンコーダが詰まっている. trace_ocd.py chip-reset でチップをリセットしてやり直すこと')
    return None


def cmd_stop(ocd, args, lay):
    data, st = stop_and_read(ocd, lay)
    st.update({'elf': os.path.abspath(args.elf), 'elf_sha256': lay['sha256'],
               'buf_start': lay['__trace_buf_start'], 'buf_end': lay['__trace_buf_end'],
               'asm_start': lay['__asm_text_start'], 'asm_end': lay['__asm_text_end'],
               'time': time.strftime('%Y-%m-%dT%H:%M:%S')})
    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    with open(args.out + '.bin', 'wb') as f:
        f.write(data)
    with open(args.out + '.json', 'w') as f:
        json.dump(st, f, indent=1)
    print(json.dumps(st))
    if st['full'] and not st['loop']:
        print('warning: バッファが満ちた. 満ちた後の記録は無い (カバレッジは下限)', file=sys.stderr)
    if st['overflow']:
        print('warning: FIFO があふれた (パケットが欠けている)', file=sys.stderr)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--openocd', default='localhost:6666', metavar='HOST:PORT')
    ap.add_argument('--elf', required=True)
    ap.add_argument('--expect-mac', help='接続先の eFuse の MAC (違えば何もしない)')
    sub = ap.add_subparsers(dest='cmd', required=True)
    for name in ('arm', 'start'):
        p = sub.add_parser(name)
        p.add_argument('--loop', action='store_true', help='ループモード (定期同期を --resync で)')
        p.add_argument('--resync', type=lambda s: int(s, 0), default=0x80,
                       help='TRACE_RESYNC_PROLONGED (既定 0x80 = 定期同期なし)')
        p.add_argument('--config', type=lambda s: int(s, 0), default=0, help='TRACE_CONFIG')
        p.add_argument('--no-filter', action='store_true', help='アドレスのフィルタを使わない')
        if name == 'arm':
            p.add_argument('--no-resume', action='store_true', help='_start で止めたままにする')
            p.add_argument('--timeout', type=float, default=10.0)
    sub.add_parser('status')
    sub.add_parser('chip-reset', help='RWDT でチップ全体をリセットする (エンコーダが詰まったとき)')
    p = sub.add_parser('stop')
    p.add_argument('--out', required=True, help='出力の接頭辞 (<out>.bin と <out>.json)')
    p = sub.add_parser('stream')
    p.add_argument('--arm', action='store_true',
                   help='先に arm (リセットして _start から) を行い, 読み始めてから再開する')
    p.add_argument('--resync', type=lambda s: int(s, 0), default=0x80)
    p.add_argument('--config', type=lambda s: int(s, 0), default=0)
    p.add_argument('--no-filter', action='store_true')
    p.add_argument('--timeout', type=float, default=10.0)
    p.add_argument('--out', required=True, help='出力の接頭辞 (<out>.bin と <out>.json)')
    p.add_argument('--interval', type=float, default=0.5, help='ポーリングの間隔 (秒)')
    p.add_argument('--duration', type=float, help='この秒数で止める (既定: SIGINT/SIGTERM まで)')
    p.add_argument('--until-file', help='このファイルができたら止める')
    args = ap.parse_args()

    lay = elf_layout(args.elf)
    ocd = OpenOcd(args.openocd)
    check_mac(ocd, args.expect_mac)
    if args.cmd == 'arm':
        cmd_arm(ocd, args, lay)
    elif args.cmd == 'start':
        cmd_start(ocd, args, lay)
    elif args.cmd == 'status':
        print(json.dumps(status(ocd, lay)))
    elif args.cmd == 'stop':
        cmd_stop(ocd, args, lay)
    elif args.cmd == 'stream':
        cmd_stream(ocd, args, lay)
    elif args.cmd == 'chip-reset':
        chip_reset(ocd)
        print('chip reset requested (RWDT RESET_RTC)', file=sys.stderr)


if __name__ == '__main__':
    main()
