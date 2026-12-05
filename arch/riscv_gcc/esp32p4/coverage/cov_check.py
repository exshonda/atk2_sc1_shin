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


"""実行ごとに, トレース (アセンブリ) と gcov (C) とシリアルのログの数え方を突き合わせる.

cov_run.py / AKTSP の run_test.py --coverage が作った実行ディレクトリを 1 個以上
受け取り, それぞれを cov_report.py で 1 回分だけ集計して次を確かめる.
どれも「同じ瞬間に止めて両方を読む」ことと「取りこぼしが無い」ことの検査になる.

  T  トレースの復元: 欠番 0, 復元の誤り 0, 末尾の切れ無し, FIFO のあふれ無し, gcov の読み出し rc 0
  I  `call exit_isr2` (トレース, cov_report.py が推定で数える命令) = kernel_exit_isr2 (gcov)
  P  `call call_protectionhk_main` の 2 か所 (トレース) = kernel_call_protectionhk_main (gcov)
  H  `la a0, call_pretaskhook` / `call_posttaskhook` (トレース) = 同名の関数 (gcov)
  (計装しなかった翻訳単位 (COV_SPLIT) の関数がかかわる検査は飛ばす. その実行の数を出す)
  B  `call main` (start.S と return_main．トレース) = "AKTSP: boot" の行数 (シリアル)
     = kernel_target_initialize (gcov) + (強制マージなら 1)
     (--boot-log を与えたときだけ. StartOS の回数は, 起動後に呼んだ StartOS (エラー) も
     数えるので使わない. target_initialize は StartOS が受け付けたときだけ呼ばれる.
     強制マージは最後のテストの後にもう 1 回 main が呼ばれ, StartOS せずに終わる.
     強制マージかどうかはログと同じディレクトリの out.c で決める)

  cov_check.py [--jobs N] [--boot-log ../run.log] [--negative] <run>...

--negative: 陽性対照 (差が出るはずの組で差が出ること). 実行 i のトレースと実行 i+1 の gcov (とログ) を組み合わせて
同じ検査をする. 組み合わせを変えると数が食い違うこと (検査が働くこと) を示す.
終了コード: 0 = すべて一致 (--negative ではすべて不一致を期待しない. 結果の表だけ出す).
"""
import argparse
import concurrent.futures
import json
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
SRCROOT = os.path.normpath(os.path.join(HERE, '..', '..', '..', '..'))
COV_REPORT = os.path.join(SRCROOT, 'utils', 'coverage', 'cov_report.py')
PRC = 'arch/riscv_gcc/common/prc_support.S'
START = 'arch/riscv_gcc/common/start.S'


def src_lines(rel):
    return open(os.path.join(SRCROOT, rel), encoding='utf-8').read().split('\n')


def line_of(src, pat, after=None, name=''):
    start = 0
    if after is not None:
        start = next(i for i, ln in enumerate(src) if re.search(after, ln))
    for i in range(start, len(src)):
        if re.search(pat, src[i]):
            return i + 1
    raise SystemExit(f'{name}: {pat} not found')


PS = src_lines(PRC)
SS = src_lines(START)
L = {
    'exit_isr2': (PRC, line_of(PS, r'^\s*call\s+exit_isr2', name=PRC)),
    'prot1': (PRC, line_of(PS, r'^\s*call\s+call_protectionhk_main', after=r'^exc_entry_3:', name=PRC)),
    'prot2': (PRC, line_of(PS, r'^\s*call\s+call_protectionhk_main', after=r'^stack_monitoring_error:', name=PRC)),
    'post': (PRC, line_of(PS, r'^\s*la\s+a0, call_posttaskhook', name=PRC)),
    'pre': (PRC, line_of(PS, r'^\s*la\s+a0, call_pretaskhook', name=PRC)),
    'main_ret': (PRC, line_of(PS, r'^\s*call\s+main', after=r'^return_main_1:', name=PRC)),
    'main_start': (START, line_of(SS, r'^\s*call\s+main', name=START)),
}


def one(run):
    """1 回分の集計 (cov_report.py --no-gcov-text) から要る数を取り出す"""
    with tempfile.TemporaryDirectory() as td:
        out = os.path.join(td, 'rep')
        r = subprocess.run([sys.executable, COV_REPORT, '--no-gcov-text', '--out', out, run],
                           capture_output=True, text=True)
        if r.returncode != 0:
            return {'run': run, 'error': f'cov_report rc={r.returncode}: {r.stderr[-500:]}'}
        s = json.load(open(os.path.join(out, 'summary.json')))
    fn = {k.split(':', 1)[1]: v for k, v in s['c_functions'].items()}
    files = {k.split(':', 1)[0] for k in s['c_functions']}
    asm = s['asm_counts']
    a = {k: asm.get(f'{f}:{ln}:0', 0) for k, (f, ln) in L.items()}
    tr = s['trace'][0] if s['trace'] else {}
    tj = {}
    p = os.path.join(run, 'trace.json')
    if os.path.exists(p):
        tj = json.load(open(p))
    rj = json.load(open(os.path.join(run, 'run.json')))
    return {'run': run, 'asm': a, 'files': files,
            'fn': {k: fn.get(k, 0) for k in ('kernel_exit_isr2', 'kernel_call_protectionhk_main',
                                             'kernel_call_pretaskhook', 'kernel_call_posttaskhook',
                                             'kernel_target_initialize')},
            'trace': {'present': 'packets' in tr, 'gaps': len(tr.get('gaps', [])),
                      'errors': len(tr.get('errors', [])), 'truncated': tr.get('truncated'),
                      'bytes': tr.get('bytes'), 'instructions': tr.get('instructions'),
                      'overflow': tj.get('overflow'), 'max_delta': tj.get('max_delta'),
                      'ring': tj.get('ring')},
            'gcov_rc': rj.get('gcov_from_mem', {}).get('rc')}


def boots(run, rel):
    """(boot の行数, 強制マージか)"""
    p = os.path.normpath(os.path.join(run, rel))
    if not os.path.exists(p):
        return None
    n = 0
    for ln in open(p, errors='replace'):
        if re.match(r'^\[\s*[0-9.]+\] AKTSP: boot \d+$', ln.rstrip('\n')):
            n += 1
    oc = os.path.join(os.path.dirname(p), 'out.c')
    forced = os.path.exists(oc) and b'ENUM_AKTG_FORCE_MERGE_bootcnt' in open(oc, 'rb').read()
    return n, forced


def check(asm_side, gcov_side, boot):
    """asm_side のトレースと gcov_side のカウンタ (と boot の行数) を比べる. 不一致の一覧."""
    a, f, t = asm_side['asm'], gcov_side['fn'], asm_side['trace']
    bad = []
    if not t['present']:
        bad.append('T: no trace')
    else:
        if t['gaps'] or t['errors'] or t['truncated'] or t['overflow']:
            bad.append(f'T: gaps {t["gaps"]} errors {t["errors"]} truncated {t["truncated"]} '
                       f'overflow {t["overflow"]}')
    if gcov_side['gcov_rc'] != 0:
        bad.append(f'T: gcov rc {gcov_side["gcov_rc"]}')
    # 計装を 2 つのビルドに分けた実行 (COV_SPLIT) では, 計装していない翻訳単位の
    # 関数は数えられないので, その検査を飛ばす
    have = gcov_side['files']
    if 'kernel/interrupt.c' not in have:
        pass
    elif a['exit_isr2'] != f['kernel_exit_isr2']:
        bad.append(f'I: call exit_isr2 {a["exit_isr2"]} != gcov {f["kernel_exit_isr2"]}')
    if 'kernel/osctl.c' not in have:
        pass
    elif a['prot1'] + a['prot2'] != f['kernel_call_protectionhk_main']:
        bad.append(f'P: call call_protectionhk_main {a["prot1"]}+{a["prot2"]} != '
                   f'gcov {f["kernel_call_protectionhk_main"]}')
    if 'kernel/osctl.c' in have and a['pre'] != f['kernel_call_pretaskhook']:
        bad.append(f'H: pretaskhook {a["pre"]} != gcov {f["kernel_call_pretaskhook"]}')
    if 'kernel/osctl.c' in have and a['post'] != f['kernel_call_posttaskhook']:
        bad.append(f'H: posttaskhook {a["post"]} != gcov {f["kernel_call_posttaskhook"]}')
    if boot is not None and 'target/m5stamp_esp32p4_gcc/target_config.c' in have:
        n, forced = boot
        m = a['main_start'] + a['main_ret']
        if not (m == n == f['kernel_target_initialize'] + (1 if forced else 0)):
            bad.append(f'B: call main {a["main_start"]}+{a["main_ret"]}, boot lines {n}, '
                       f'target_initialize {f["kernel_target_initialize"]}{" (forced merge)" if forced else ""}')
    return bad


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('runs', nargs='+')
    ap.add_argument('--jobs', type=int, default=os.cpu_count())
    ap.add_argument('--boot-log', help='実行ディレクトリからのシリアルのログの相対パス (AKTSP: ../run.log)')
    ap.add_argument('--negative', action='store_true', help='陽性対照: 実行 i のトレースと i+1 の gcov で差が出ること')
    ap.add_argument('--json', help='実行ごとの数と結果を書く')
    args = ap.parse_args()
    runs = [os.path.abspath(r) for r in args.runs]
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as ex:
        res = list(ex.map(one, runs))
    errs = [r for r in res if 'error' in r]
    for r in errs:
        print(f'ERROR {r["run"]}: {r["error"]}')
    res = [r for r in res if 'error' not in r]
    nbad = 0
    out = []
    tot = {'exit_isr2': 0, 'prot': 0, 'pre': 0, 'post': 0, 'boot': 0, 'trace_bytes': 0, 'max_delta': 0}
    for i, r in enumerate(res):
        g = res[(i + 1) % len(res)] if args.negative else r
        b = boots(g['run'], args.boot_log) if args.boot_log else None
        bad = check(r, g, b)
        nbad += bool(bad)
        out.append({'run': r['run'], 'bad': bad, 'asm': r['asm'], 'fn': g['fn'], 'boot': b, 'trace': r['trace']})
        tot['exit_isr2'] += r['asm']['exit_isr2']
        tot['prot'] += r['asm']['prot1'] + r['asm']['prot2']
        tot['pre'] += r['asm']['pre']
        tot['post'] += r['asm']['post']
        tot['boot'] += b[0] if b else 0
        tot['trace_bytes'] += r['trace']['bytes'] or 0
        tot['max_delta'] = max(tot['max_delta'], r['trace']['max_delta'] or 0)
        if bad and (not args.negative or nbad <= 5):
            print(f'MISMATCH {r["run"]}' + (f' (gcov/log of {g["run"]})' if args.negative else ''))
            for x in bad:
                print(f'    {x}')
    if args.json:
        json.dump({'runs': out, 'total': tot, 'errors': errs}, open(args.json, 'w'), indent=1)
    need = {'kernel/interrupt.c', 'kernel/osctl.c', 'target/m5stamp_esp32p4_gcc/target_config.c'}
    partial = sum(1 for r in res if not need <= r['files'])
    print(f'{len(res)} runs, {nbad} with mismatches, {len(errs)} errors, '
          f'{partial} runs with some checks skipped (not all of {sorted(need)} instrumented)'
          + (' (positive control: mismatches expected)' if args.negative else ''))
    print(f'  totals: call exit_isr2 {tot["exit_isr2"]}, call_protectionhk_main {tot["prot"]}, '
          f'pretaskhook {tot["pre"]}, posttaskhook {tot["post"]}, boot lines {tot["boot"]}, '
          f'trace {tot["trace_bytes"]} bytes, max bytes per poll {tot["max_delta"]}')
    if args.negative:
        return 0
    return 0 if nbad == 0 and not errs else 1


if __name__ == '__main__':
    sys.exit(main())
