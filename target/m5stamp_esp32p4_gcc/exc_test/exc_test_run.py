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

"""CPU 例外の経路の試験 (exc_test) を, 実機 (カバレッジつき) かエミュレータで流して判定する.

場合ごとに obj/obj_m5stamp_esp32p4_exc_test を make clean してから
make EXC_TEST=<場合> でビルドし (同じ作業ツリーで並列にビルドしない),

  実機:          esptool で書き込み (ポートは MAC で決める), utils/esp32p4/cov_run.py で
                 実行してトレースと gcov を <out>/<場合>/ に取り, 止めた時点のレジスタと
                 カーネルの変数 (--peek) で判定する
  エミュレータ:  esp-emu を GDB スタブつきで起動し, 出力を待ってから GDB で pc と
                 カーネルの変数を読んで判定する (CSR は GDB スタブから読めない)

判定 (check):
  - 出力 (exc_test: で始まる行など) が決まった順に出ること, 出てはいけない行が無いこと
  - 戻らない場合 (before_main, before_return) は, 止めた (エミュレータは GDB で
    つないだ) 時点の pc が exc_before_start で, カーネルが例外の入口で保存した
    mcause / mepc が例外を起こした命令のものであること. 実機は mtvec が
    kernel_trap_entry (CLIC モード) であることも見る
  - 実機は, 最初の main の出力の後にリセット (ROM の "rst:" 行) が無いこと

  exc_test_run.py --board 30:ED:A0:EA:98:86 --openocd localhost:6666 --out runs
  exc_test_run.py --emu --out emu
  exc_test_run.py --check-only runs/ill32 --case ill32     (判定だけやり直す)

終了コード: 0 = 全部 PASS, 1 = FAIL あり, 2 = 前提の誤り.
"""
import argparse
import json
import os
import re
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
SRCDIR = os.path.abspath(os.path.join(HERE, '..', '..', '..'))
sys.path.insert(0, os.path.join(SRCDIR, 'utils', 'esp32p4'))
from etrace_decode import Elf  # noqa: E402

BUILD = os.path.join(SRCDIR, 'obj', 'obj_m5stamp_esp32p4_exc_test')
HOME = os.path.expanduser('~')
ESPTOOL = [os.path.join(HOME, '.espressif/python_env/idf6.1_py3.12_env/bin/python'), '-m', 'esptool']
ESP_EMU = os.environ.get('ESP_EMU', os.path.join(HOME, 'tools/esp-emulator/bin-v1.4.0/esp-emu'))
ESP_EMU_ROM = os.environ.get('ESP_EMU_ROM', os.path.join(HOME, '.espressif/tools/esp-rom-elfs/20241011/esp32p4_rev0_rom.elf'))
MAKE_EFUSE = os.environ.get('ESP_EMU_MAKE_EFUSE', os.path.join(HOME, 'tools/esp-emulator/tools/make-efuse.py'))
GDB = os.environ.get('GDB', os.path.join(HOME, '.espressif/tools/riscv32-esp-elf-gdb/16.3_20250913/'
                                         'riscv32-esp-elf-gdb/bin/riscv32-esp-elf-gdb'))

CASES = ['ill32', 'fetch', 'fetch_shutdown', 'before_main', 'before_return']
CASE_NO = {c: i + 1 for i, c in enumerate(CASES)}
PEEK = ['kernel_prc_exc_mcause', 'kernel_prc_exc_mepc', 'kernel_kerflg']

# cov_run.py のスクリプト (実機): 終わり (または止まったこと) が分かる行を待つ
SCRIPTS = {
    'ill32': 'wait Kernel Exit\n',
    'fetch': 'wait Kernel Exit\n',
    'fetch_shutdown': 'wait Kernel Exit\n',
    # 戻らない: 例外を起こす直前の行を待ち, 5 秒止まったままであることを見る
    'before_main': 'wait exc_test: raise before StartOS\nsleep 5\n',
    'before_return': 'wait exc_test: raise before StartOS\nsleep 5\n',
}
# エミュレータ: この行が出たら (戻らない場合は 5 秒後に) GDB で読む
EMU_LAST = {'ill32': 'Kernel Exit', 'fetch': 'Kernel Exit', 'fetch_shutdown': 'Kernel Exit',
            'before_main': 'exc_test: raise before StartOS', 'before_return': 'exc_test: raise before StartOS'}

# 32 ビット命令の場合: (名前, 期待する例外コード)
PROBES = [('c16', 2), ('csr0', 2), ('cycle', 2), ('ecall', 11)]
# エミュレータ (esp-emulator v1.4.0) の既知の違い: csrrw x0, 0x000, x0 で例外を起こさない
# (実機は不正命令の例外. mtval = 0x1073). エミュレータではこの probe は例外なしで
# 次へ進むことを期待する (実機を正とし, doc/esp32p4_notes.md 16 章に記録)
EMU_NO_EXCEPTION = {'csr0'}


def expected(case, emu=False):
    """(順に出るべき行の正規表現のリスト, 出てはいけない行の正規表現のリスト)"""
    seq = [rf'^exc_test: main boot=1 case={CASE_NO[case]}$']
    never = [r'^## ', r'returned from the']
    if case == 'ill32':
        seq += [r'^exc_test: StartupHook$', r'^exc_test: MainTask$']
        n = 0
        for name, code in PROBES:
            if emu and name in EMU_NO_EXCEPTION:
                seq += [rf'^exc_test: probe {name} ret=1 hooks=0 mepc_ok=0$']
                continue
            n += 1
            seq += [rf'^exc_test: ProtectionHook ercd=22 mcause=0x[0-9a-f]*{code:03x} mepc=0x[0-9a-f]+ mtval=0x[0-9a-f]+$',
                    rf'^exc_test: probe {name} ret=1 hooks=1 mepc_ok=1$',
                    rf'^exc_test: probe {name} mcause=0x[0-9a-f]*{code:03x} mtval=0x[0-9a-f]+$']
        seq += [rf'^exc_test: hooks total={n}$', r'^exc_test: ShutdownOS$',
                rf'^exc_test: ShutdownHook ercd=0 hooks={n}$', r'^Kernel Exit\.\.\.$']
    elif case in ('fetch', 'fetch_shutdown'):
        ercd = 23 if case == 'fetch' else 22      # E_OS_PROTECTION_FATAL / E_OS_PROTECTION_EXCEPTION
        seq += [r'^exc_test: StartupHook$', r'^exc_test: MainTask$', r'^exc_test: call 0x0$',
                r'^exc_test: ProtectionHook ercd=22 mcause=0x[0-9a-f]*001 mepc=0x0 mtval=0x[0-9a-f]+$',
                rf'^exc_test: ShutdownHook ercd={ercd} hooks=1$', r'^Kernel Exit\.\.\.$']
        never += [r'^exc_test: ShutdownOS$']
    elif case == 'before_main':
        seq += [r'^exc_test: raise before StartOS$']
        never += [r'^exc_test: StartupHook$', r'^core1: ']
    elif case == 'before_return':
        seq += [r'^exc_test: StartupHook$', r'^exc_test: MainTask$', r'^exc_test: ShutdownOS$',
                r'^exc_test: ShutdownHook ercd=0 hooks=0$', r'^Kernel Shutdown\.\.\.$',
                r'^exc_test: main boot=2 case=5$', r'^exc_test: raise before StartOS$']
        never += [r'^exc_test: main boot=3']
    return seq, never


def hx(v):
    return f'0x{v:08x}' if isinstance(v, int) else repr(v)


def check(case, lines, state, elf, board):
    """lines: 受信した行 (時刻なし). state: {'pc':, 'mtvec': (実機のみ), シンボル名: 値}.
    戻り値: 失敗の理由のリスト (空なら PASS)"""
    errs = []
    seq, never = expected(case, emu=not board)
    i = 0
    for pat in seq:
        r = re.compile(pat)
        while i < len(lines) and not r.search(lines[i]):
            i += 1
        if i == len(lines):
            errs.append(f'missing (in order): {pat}')
            break
        i += 1
    for pat in never:
        r = re.compile(pat)
        bad = [x for x in lines if r.search(x)]
        if bad:
            errs.append(f'unexpected: {bad[0]!r}')
    # 最初の main の出力の後のリセット (実機は ROM が "rst:" を出す)
    first = next((k for k, x in enumerate(lines) if x.startswith('exc_test: main boot=1')), None)
    if first is not None and any(x.startswith('rst:') for x in lines[first:]):
        errs.append('reset after the first main')
    sym = elf.symbols
    if case.startswith('before_'):
        if state.get('pc') != sym['exc_before_start']:
            errs.append(f'pc={hx(state.get("pc"))} (expected exc_before_start 0x{sym["exc_before_start"]:08x})')
        mc = state.get('kernel_prc_exc_mcause')
        if mc is None or (mc & 0xfff) != 2:
            errs.append(f'kernel_prc_exc_mcause={hx(mc)} (expected illegal instruction 2)')
        if state.get('kernel_prc_exc_mepc') != sym['exc_test_insn_c16']:
            errs.append(f'kernel_prc_exc_mepc={hx(state.get("kernel_prc_exc_mepc"))} '
                        f'(expected exc_test_insn_c16 0x{sym["exc_test_insn_c16"]:08x})')
        kf = state.get('kernel_kerflg')
        if kf is None or (kf & 0xff) != 0:
            errs.append(f'kernel_kerflg={hx(kf)} (expected FALSE)')
        if board and state.get('mtvec') != (sym['kernel_trap_entry'] | 3):
            errs.append(f'mtvec={hx(state.get("mtvec"))} (expected kernel_trap_entry | 3)')
    else:
        # 終わった後は target_exit の無限ループ
        lo = sym['kernel_target_exit']
        hi = min(a for a in elf.symbols.values() if a > lo)
        if not (isinstance(state.get('pc'), int) and lo <= state['pc'] < hi):
            errs.append(f'pc={hx(state.get("pc"))} (expected in kernel_target_exit)')
    return errs


def run(cmd, log, cwd=None):
    with open(log, 'w') as f:
        return subprocess.run(cmd, cwd=cwd, stdout=f, stderr=subprocess.STDOUT).returncode


def build(case, outdir, extra=()):
    if run(['make', 'clean'], os.path.join(outdir, 'clean.log'), cwd=BUILD) != 0:
        raise SystemExit('make clean failed')
    rc = run(['make', '-j8', f'EXC_TEST={case}', *extra], os.path.join(outdir, 'build.log'), cwd=BUILD)
    if rc != 0:
        raise SystemExit(f'build failed ({outdir}/build.log)')
    for f in ('atk2-sc1', 'atk2-sc1_flash.bin', 'atk2-sc1.lst'):
        p = os.path.join(BUILD, f)
        if not os.path.exists(p) or os.path.getmtime(p) < os.path.getmtime(os.path.join(outdir, 'clean.log')):
            raise SystemExit(f'{p} was not rebuilt')


def lines_of(path, timestamped):
    out = []
    for x in open(path, encoding='utf-8', errors='replace'):
        x = x.rstrip('\n').replace('\r', '')
        if timestamped:
            m = re.match(r'^\s*[0-9.]+ (.*)$', x)
            if not m or m.group(1).startswith('>>> '):
                continue
            x = m.group(1)
        out.append(x)
    return out


def run_board(case, outdir, args):
    port = f'/dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_{args.board}-if00'
    if not os.path.exists(port):
        raise SystemExit(f'{port} not found')
    users = subprocess.run(['fuser', port], capture_output=True, text=True).stdout.strip()
    if users:
        raise SystemExit(f'{port} is open by {users}')
    rc = run([*ESPTOOL, '--chip', 'esp32p4', '--port', port, 'write-flash', '0x2000',
              os.path.join(BUILD, 'atk2-sc1_flash.bin')], os.path.join(outdir, 'flash.log'))
    if rc != 0 or 'Hash of data verified' not in open(os.path.join(outdir, 'flash.log')).read():
        raise SystemExit(f'flash failed ({outdir}/flash.log)')
    script = os.path.join(outdir, 'script.txt')
    with open(script, 'w') as f:
        f.write(SCRIPTS[case])
    cov = os.path.join(outdir, 'cov')
    rc = run([sys.executable, os.path.join(SRCDIR, 'utils/esp32p4/cov_run.py'), '--build', BUILD,
              '--port', os.path.realpath(port), '--usb-serial', args.board, '--openocd', args.openocd,
              '--script', script, '--boot-wait', 'exc_test: main boot=1', '--peek', ','.join(PEEK),
              '--out', cov], os.path.join(outdir, 'cov_run.log'))
    return cov, rc


def state_of_cov(cov):
    r = json.load(open(os.path.join(cov, 'run.json')))
    st = dict(r.get('halt_regs', {}))
    st.update(r.get('halt_mem', {}))
    return st, r


def run_emu(case, outdir, args):
    rc = run(['make', f'EXC_TEST={case}', 'emu-image'], os.path.join(outdir, 'emu_image.log'), cwd=BUILD)
    if rc != 0:
        raise SystemExit(f'emu-image failed ({outdir}/emu_image.log)')
    efuse = os.path.join(outdir, 'emu.efuse')
    subprocess.run([sys.executable, '-I', MAKE_EFUSE, '--chip', 'esp32p4', '--chip-rev', '1.3', '-o', efuse],
                   check=True, capture_output=True)
    # 標準出力 = USB-Serial/JTAG の出力．エミュレータ自身の警告 (標準エラー) は別にする
    # (混ぜると行の途中に入る)
    log = os.path.join(outdir, 'emu.log')
    lf = open(log, 'w')
    ef = open(os.path.join(outdir, 'emu_stderr.log'), 'w')
    emu = subprocess.Popen([ESP_EMU, '--chip', 'esp32p4', '--firmware', os.path.join(BUILD, 'atk2-sc1_emu.bin'),
                            '--rom', ESP_EMU_ROM, '--efuse', efuse, '--console', 'usb-jtag',
                            '--timeout', '120s', '--gdb', str(args.gdb_port)],
                           stdout=lf, stderr=ef)
    try:
        t_end = time.time() + 60
        while time.time() < t_end and EMU_LAST[case] not in open(log, errors='replace').read():
            if emu.poll() is not None:
                break
            time.sleep(0.5)
        time.sleep(5)            # 戻らない場合は止まったままであること, 終わる場合は無限ループに入ったこと
        elf = os.path.join(BUILD, 'atk2-sc1')
        cmds = ['target remote :%d' % args.gdb_port, 'p/x $pc'] + [f'p/x {s}' for s in PEEK]
        g = subprocess.run([GDB, '-q', '-batch', '-nx'] + sum([['-ex', c] for c in cmds], []) + [elf],
                           capture_output=True, text=True, timeout=60)
        open(os.path.join(outdir, 'gdb.log'), 'w').write(g.stdout + g.stderr)
    finally:
        emu.kill()
        emu.wait()
        lf.close()
        ef.close()
    vals = re.findall(r'^\$\d+ = (0x[0-9a-f]+)$', g.stdout, re.M)
    names = ['pc'] + PEEK
    st = {n: int(v, 16) for n, v in zip(names, vals)}
    return log, st


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--board', help='MAC (USB serial number) of the board')
    ap.add_argument('--openocd', help='OpenOCD Tcl port of that board (HOST:PORT)')
    ap.add_argument('--emu', action='store_true')
    ap.add_argument('--gdb-port', type=int, default=3999)
    ap.add_argument('--out')
    ap.add_argument('--cases', default=','.join(CASES))
    ap.add_argument('--check-only', metavar='DIR', help='judge an existing <out>/<case> directory')
    ap.add_argument('--case', help='case for --check-only')
    args = ap.parse_args()

    if args.check_only:
        d = args.check_only
        res = json.load(open(os.path.join(d, 'result.json')))
        case = args.case or res['case']
        elf = Elf(res['elf'])
        if res['mode'] == 'board':
            lines = lines_of(os.path.join(d, 'cov', 'serial.log'), True)
            st, _ = state_of_cov(os.path.join(d, 'cov'))
        else:
            lines = lines_of(os.path.join(d, 'emu.log'), False)
            st = res['state']
        errs = check(case, lines, st, elf, res['mode'] == 'board')
        print(f'{case}: {"PASS" if not errs else "FAIL"}' + ''.join(f'\n  {e}' for e in errs))
        return 0 if not errs else 1

    if not args.out or (not args.emu and not (args.board and args.openocd)):
        ap.error('--out and either --emu or --board/--openocd are needed')
    cases = [c for c in args.cases.split(',') if c]
    for c in cases:
        if c not in CASES:
            ap.error(f'unknown case {c}')
    fails = 0
    for case in cases:
        outdir = os.path.abspath(os.path.join(args.out, case))
        os.makedirs(outdir, exist_ok=True)
        build(case, outdir)
        elf_path = os.path.join(BUILD, 'atk2-sc1')
        if args.emu:
            log, st = run_emu(case, outdir, args)
            lines = lines_of(log, False)
            elf_copy = os.path.join(outdir, 'atk2-sc1')
            subprocess.run(['cp', elf_path, elf_copy], check=True)
            res = {'case': case, 'mode': 'emu', 'state': st, 'elf': elf_copy}
        else:
            cov, rc = run_board(case, outdir, args)
            lines = lines_of(os.path.join(cov, 'serial.log'), True)
            st, r = state_of_cov(cov)
            res = {'case': case, 'mode': 'board', 'cov_run_rc': rc, 'cov_error': r.get('error'),
                   'trace': r.get('trace_meta', {}).get('error'), 'gcov_rc': r.get('gcov_from_mem', {}).get('rc'),
                   'elf': os.path.join(cov, 'atk2-sc1')}
        errs = check(case, lines, st, Elf(res['elf']), not args.emu)
        if not args.emu:
            if res['cov_run_rc'] != 0 or res['gcov_rc'] != 0 or res['trace']:
                errs.append(f'coverage run failed: rc={res["cov_run_rc"]} error={res["cov_error"]} '
                            f'gcov_rc={res["gcov_rc"]} trace={res["trace"]}')
        res['errors'] = errs
        res['result'] = 'PASS' if not errs else 'FAIL'
        json.dump(res, open(os.path.join(outdir, 'result.json'), 'w'), indent=1)
        print(f'{case}: {res["result"]}' + ''.join(f'\n  {e}' for e in errs), flush=True)
        fails += bool(errs)
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())
