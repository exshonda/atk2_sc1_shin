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

"""sample1 のカバレッジの実行結果を, 計測と独立な数え方と突き合わせる.

  sample1_check.py <実行ディレクトリ> <レポートディレクトリ>

実行ディレクトリは utils/esp32p4/cov_run.py の出力 (serial.log),
レポートディレクトリはその実行 1 つだけを cov_report.py にかけた出力
(summary.json).

確かめること:
  1. API の呼出し回数 (gcov) と, sample1 が呼ぶ直前に出す "Call <API>(" の
     行数 (シリアルのログ．DisableAllInterrupts などは "(" なし) が一致する. ログに出さずに呼ぶ分は下の EXTRA で
     足す. 送ったコマンドに無い API は 0.
  2. トラップの入口 (prc_support.S の trap_entry の最初の命令) の実行回数
     (トレース) = C2ISR の出口処理 kernel_exit_isr2 の回数 + CPU 例外の
     プロテクションフック呼出しの回数 (gcov). sample1 に C1ISR は無い.
  3. CPU 例外の入口 (exc_entry の最初の命令) の回数 (トレース) = ログの
     "call RAISE_CPU_EXCEPTION" の行数.
  4. C2ISR の後の call exit_isr2 (トレースは報告しない. cov_report.py が
     推定で数える) の回数 = kernel_exit_isr2 の回数 (gcov).
  5. 割込みの出口でのディスパッチ (ret_int_r を TCB に積む命令) の回数を出す
     (タスクを起動しない実行では 0 になるはず. 判定は呼び出し側).
終了コード: 1〜4 がすべて一致すれば 0.
"""
import json
import os
import re
import sys

# ログに "Call <API>(" を出す API (sample1.c)
LOGGED = ['ActivateTask', 'ChainTask', 'Schedule', 'GetResource', 'ReleaseResource',
          'SetEvent', 'SetRelAlarm', 'SetAbsAlarm', 'CancelAlarm', 'IncrementCounter',
          'DisableAllInterrupts', 'EnableAllInterrupts',
          'SuspendOSInterrupts', 'ResumeOSInterrupts', 'GetTaskID', 'GetTaskState']
# 送らない限り呼ばれない API (sample1 の初期化・周期処理からは呼ばれない)
NEVER_UNLESS_SENT = ['ShutdownOS', 'GetFaultyContext', 'DisableInterruptSource',
                     'EnableInterruptSource', 'StartScheduleTableRel', 'StartScheduleTableAbs',
                     'StopScheduleTable', 'NextScheduleTable', 'GetScheduleTableStatus']


def count_lines(lines, pat):
    r = re.compile(pat)
    return sum(1 for ln in lines if r.search(ln))


def main():
    run, rep = sys.argv[1], sys.argv[2]
    lines = []
    for ln in open(os.path.join(run, 'serial.log'), encoding='utf-8', errors='replace'):
        body = ln[11:].rstrip('\n')
        if not body.startswith('>>>'):
            lines.append(body)
    s = json.load(open(os.path.join(rep, 'summary.json')))
    fn = {k.split(':', 1)[1]: v for k, v in s['c_functions'].items()}
    asm = s['asm_counts']
    ok = True

    # スケジュールテーブルのサブメニューの中の 'i' (IncrementCounter と
    # GetCounterValue をログなしで呼ぶ) の数
    in_sub = False
    sub_i = 0
    for ln in lines:
        if 'schedule table sample routine IN' in ln:
            in_sub = True
        elif 'schedule table sample routine OUT' in ln:
            in_sub = False
        elif in_sub and ln == 'i':
            sub_i += 1
    extra = {
        # MainTask の先頭で MainCycArm を設定する (ログなし)
        'SetRelAlarm': 1,
        'IncrementCounter': sub_i,
        # j の "GetCounterValue(MAIN_HW_COUNTER, val)" と 6 の 5 秒ごとの行
        'GetCounterValue': sub_i + count_lines(lines, r'^GetCounterValue\(MAIN_HW_COUNTER')
        + count_lines(lines, r'sec elapsed'),
    }
    # GetTaskID / GetTaskState はログに "TaskID:" / " State:" を出す
    logged = {a: count_lines(lines, rf'Call {a}\b') for a in LOGGED}
    logged['GetTaskID'] = count_lines(lines, r'^TaskID:')
    logged['GetTaskState'] = count_lines(lines, r'^ State:')
    print(f'{"API":<26} {"log":>6} {"+extra":>6} {"gcov":>6}')
    for a in LOGGED + ['GetCounterValue']:
        want = logged.get(a, 0) + extra.get(a, 0)
        got = fn.get(a)
        mark = 'ok' if got == want else 'MISMATCH'
        ok &= (got == want)
        print(f'{a:<26} {logged.get(a, 0):>6} {extra.get(a, 0):>6} {got!s:>6}  {mark}')
    for a in NEVER_UNLESS_SENT:
        want = 0 if not any(a in ln for ln in lines) else None
        got = fn.get(a)
        if want is None:
            print(f'{a:<26} {"(sent)":>6} {"":>6} {got!s:>6}')
            continue
        mark = 'ok' if got == 0 else 'MISMATCH'
        ok &= (got == 0)
        print(f'{a:<26} {0:>6} {"":>6} {got!s:>6}  {mark} (not sent)')

    # アセンブリ: 行番号はソースから探す
    src = open(os.path.join(os.path.dirname(os.path.abspath(__file__)),
                            '..', '..', 'common', 'prc_support.S'), encoding='utf-8').read().split('\n')

    def line_of(pat, after=None):
        start = 0
        if after is not None:
            start = next(i for i, ln in enumerate(src) if re.search(after, ln))
        for i in range(start, len(src)):
            if re.search(pat, src[i]):
                return i + 1
        raise SystemExit(f'prc_support.S: {pat} not found')
    key = 'arch/riscv_gcc/common/prc_support.S:{}:0'
    l_trap = line_of(r'^\s*save_caller_regs', after=r'^trap_entry:')
    l_exc = line_of(r'^\s*la\s+t2, prc_exc_mcause', after=r'^exc_entry:')
    l_rint = line_of(r'^\s*la\s+t1, ret_int_r')
    l_call = line_of(r'^\s*call\s+exit_isr2')
    trap = asm.get(key.format(l_trap), 0)
    exc = asm.get(key.format(l_exc), 0)
    rint = asm.get(key.format(l_rint), 0)
    isr2 = fn.get('kernel_exit_isr2', 0)
    prot = fn.get('kernel_call_protectionhk_main', 0)
    raised = count_lines(lines, r'call RAISE_CPU_EXCEPTION')
    print()
    print(f'trap_entry (prc_support.S:{l_trap})        {trap:>8}  '
          f'= exit_isr2 {isr2} + protection hook {prot} = {isr2 + prot}  '
          f'{"ok" if trap == isr2 + prot else "MISMATCH"}')
    ok &= (trap == isr2 + prot)
    print(f'exc_entry  (prc_support.S:{l_exc})        {exc:>8}  '
          f'= "call RAISE_CPU_EXCEPTION" {raised}  {"ok" if exc == raised else "MISMATCH"}')
    ok &= (exc == raised)
    call = asm.get(key.format(l_call), 0)
    print(f'call exit_isr2 (prc_support.S:{l_call})    {call:>8}  '
          f'= exit_isr2 {isr2}  {"ok" if call == isr2 else "MISMATCH"}  '
          '(トレースでは報告されず, cov_report.py が推定で数える命令)')
    ok &= (call == isr2)
    print(f'interrupt-exit dispatch (prc_support.S:{l_rint}) {rint:>8}')
    print('RESULT', 'OK' if ok else 'NG')
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
