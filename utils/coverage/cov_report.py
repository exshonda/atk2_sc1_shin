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

"""C (gcov) とアセンブリ (トレース) のカバレッジを 1 つのレポートにする.

入力は utils/esp32p4/cov_run.py が作る実行ディレクトリ (1 個以上).
複数を渡すと足し合わせる.

  cov_report.py --out report runs/a runs/b ...

実行ディレクトリの中身:
  atk2-sc1, atk2-sc1.lst   ELF と, アセンブリの範囲の objdump -d -l
  gcno/*.gcno, gcda/*.gcda gcov のノートとカウンタ
  trace.bin, trace.json    トレース (無くてもよい. そのときアセンブリは集計しない)
  run.json                 実行の記録

足し合わせの方法:
  C:
    - 翻訳単位ごとに .gcno の内容 (作業ディレクトリを除いた gcov-dump の出力の
      SHA-256) で組に分け, 同じ組の .gcda は gcov-tool merge でカウンタを足す
      (同じビルド, または同じソース・同じオプションでコンパイルしたオブジェクト.
      stamp が一致するよう -frandom-seed を固定してビルドすること).
      組ごとに riscv32-esp-elf-gcov を実行し, その出力 (-b -c -g) を
      gcov/<組>/ に置く.
    - 組をまたぐ集計は gcov の JSON (--json-format) を (ソースファイル, 行)
      で足す. 分岐は (ファイル, 行, 番号) で足し (同じ行の分岐の数が
      組によって違えば別の形として並べる), 条件は「満たされなかった
      結果」の共通部分をとる (どれかの実行で満たされれば満たされた).
  アセンブリ:
    - トレースから命令アドレスごとの実行回数を復元し (etrace_decode.py),
      .lst で (ソースファイル, 行, その行の中で何番目の命令か) に直して
      足す. ビルドによってアドレスがずれても合算できる.
      関数 + オフセットはその実行の ELF での表示用.

出力 (--out):
  summary.txt        ファイルごとの表 (C: 行・分岐・条件, アセンブリ: 命令)
  index.html         同じ表 (各ファイルの注釈つきリスティングへのリンク)
  c/<file>.txt       C の注釈つきソース (gcov の形式に合わせた，足し合わせた後の値)
  asm/<file>.txt     アセンブリの注釈つきソース (行ごとの実行回数) と命令ごとの一覧
  uncovered.txt      未実行の行・分岐・条件・命令の一覧
  gcov/<組>/*.gcov   riscv32-esp-elf-gcov 自身の出力 (組ごと)
  summary.json       数値 (検証用．uncovered_branches / uncovered_conditions は
                     通らなかった分岐・満たされなかった条件の結果を 1 つずつ並べたもの)
"""
import argparse
import gzip
import hashlib
import html
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from collections import defaultdict

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'esp32p4'))
import etrace_decode  # noqa: E402

DEFAULT_SRCROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
TOOLCHAIN_BIN = os.path.expanduser(
    '~/.espressif/tools/riscv32-esp-elf/esp-14.2.0_20260121/riscv32-esp-elf/bin')


# ------------------------------------------------------------------ 共通

def relsrc(path, srcroot):
    p = os.path.normpath(path)
    if p.startswith(srcroot + os.sep):
        return os.path.relpath(p, srcroot)
    return p


def sha256(path):
    return hashlib.sha256(open(path, 'rb').read()).hexdigest()


def gcno_key(path):
    """.gcno の内容から作業ディレクトリ (cwd) を除いたもののハッシュ.

    同じソース・同じオプションでも build ディレクトリが違えば cwd だけが違う.
    それ以外 (stamp, 関数のチェックサム, ブロックと枝) が同じなら, カウンタの
    並びも同じなので .gcda をそのまま足せる.
    """
    r = subprocess.run([gcov_tool('gcov-dump'), path], capture_output=True, text=True)
    if r.returncode != 0 or not r.stdout:
        raise SystemExit(f'gcov-dump {path}: rc={r.returncode} {r.stderr[:300]}')
    lines = []
    for ln in r.stdout.splitlines():
        ln = ln.split(':', 1)[1] if ln.startswith(path) else ln
        if not ln.startswith('cwd:'):
            lines.append(ln)
    return hashlib.sha256('\n'.join(lines).encode()).hexdigest()


def read_source(path):
    try:
        return open(path, encoding='utf-8', errors='replace').read().split('\n')
    except OSError:
        return None


def pct(a, b):
    return f'{100.0 * a / b:5.1f}%' if b else '    -'


# ------------------------------------------------------------- アセンブリ

LST_FILE = re.compile(r'^(/.*|[A-Za-z]:.*|\.\.?/.*):(\d+)( \(discriminator \d+\))?$')
LST_SYM = re.compile(r'^([0-9a-f]+) <(.+)>:$')
LST_INS = re.compile(r'^\s*([0-9a-f]+):\s+([0-9a-f]+)\s+(.*)$')


def parse_lst(path, srcroot):
    """objdump -d -l の出力から, アセンブリのソースに対応する命令を取り出す"""
    out = []
    cur_file = cur_line = None
    sym = None
    sym_addr = 0
    for line in open(path, encoding='utf-8', errors='replace'):
        line = line.rstrip('\n')
        m = LST_SYM.match(line)
        if m:
            sym, sym_addr = m.group(2), int(m.group(1), 16)
            continue
        m = LST_FILE.match(line)
        if m:
            cur_file, cur_line = m.group(1), int(m.group(2))
            continue
        m = LST_INS.match(line)
        if m and cur_file is not None:
            addr = int(m.group(1), 16)
            if not cur_file.endswith(('.S', '.s', '.asm')):
                continue
            out.append({'addr': addr, 'size': len(m.group(2)) // 2,
                        'text': re.sub(r'\s+', ' ', m.group(3)).strip(),
                        'file': relsrc(cur_file, srcroot), 'abs': os.path.normpath(cur_file),
                        'line': cur_line, 'where': f'{sym}+{addr - sym_addr:#x}' if sym else hex(addr)})
    # 同じ (ファイル, 行) の中の順番
    k = defaultdict(int)
    for ins in sorted(out, key=lambda x: x['addr']):
        key = (ins['file'], ins['line'])
        ins['k'] = k[key]
        k[key] += 1
    return out


class CachedDecoder(etrace_decode.Decoder):
    def __init__(self, *a, **kw):
        super().__init__(*a, **kw)
        self._kind = {}

    def kind(self, addr):
        r = self._kind.get(addr)
        if r is None:
            r = super().kind(addr)
            self._kind[addr] = r
        return r


def decode_trace(elf_path, bin_path, instrs=()):
    """アドレスごとの実行回数. index の欠番やデコードの誤りの後は次の同期から読み直す.

    アドレスのフィルタの範囲を出て戻る間に範囲内の命令を 1 つだけ実行すると
    (範囲外の関数から戻った直後の call で再び範囲外へ出る), エンコーダは
    その命令を報告せず, 次に範囲内に戻った所から同期パケットを出す
    (2026-12-06 実測. prc_support.S の C2ISR の後の call exit_isr2).
    そこで, 範囲を call (jal/jalr) で出るたびにその戻り番地を積んでおき
    (影の戻り番地スタック), 範囲に戻った番地 A が
      - 積んだ戻り番地なら: 普通の戻り (そこまで降ろす)
      - そうでなく, A の直前の命令 X が call で, X そのものが積んだ戻り番地なら:
        X に戻って X を報告されずに実行し, その戻りで A に来た. X を 1 回数える
        (inferred に別に記録する)
    とする. 最初の版 (フェーズ 5) は「X が範囲を出る直前に報告された命令で
    なければ数える」だったが, AKTSP で gcov より多く数えた (実測: prc_support.S の
    call call_protectionhk_main が 281 回中 42 回, call exit_isr2 が 1 回.
    2026-12-06). 原因は, X (call) で範囲を出た後, 範囲の外の処理中に割込み・
    例外が入って範囲内のトラップ処理を通ると「直前に報告された命令」が mret に
    なり, X を報告済みと分からなくなるためと推定している. この版で全部一致した
    (doc/esp32p4_notes.md 15.3 節).
    """
    elf = etrace_decode.Elf(elf_path)
    data = open(bin_path, 'rb').read()
    pkts = etrace_decode.parse_packets(data, 0, len(data))
    counts = defaultdict(int)
    inferred = defaultdict(int)
    prev_ins = {}
    order = sorted(instrs, key=lambda x: x['addr'])
    for a, b in zip(order, order[1:]):
        if a['addr'] + a['size'] == b['addr']:
            prev_ins[b['addr']] = a
    last = {'pc': None, 'at_exit': None}
    calls = {i['addr']: i['addr'] + i['size'] for i in order if re.match(r'(c\.)?jalr?\b', i['text'])}
    rstack = []                     # 範囲を call で出たときの戻り番地

    def on_pc(pc):
        counts[pc] += 1
        last['pc'] = pc
    stats = {'bytes': len(data), 'packets': 0, 'gaps': [], 'errors': [], 'traps': 0,
             'truncated': False}
    if pkts and 'truncated' in pkts[-1]:
        stats['truncated'] = True
        pkts = pkts[:-1]
    if pkts and 'error' in pkts[-1] and 'index' not in pkts[-1]:
        stats['errors'].append(pkts[-1]['error'])
        pkts = pkts[:-1]
    dec = CachedDecoder(elf, False, on_pc=on_pc)
    prev = None
    for p in pkts:
        stats['packets'] += 1
        if prev is not None and p['index'] != (prev + 1) & 0xffff:
            stats['gaps'].append((prev, p['index']))
            rstack.clear()
            kind_cache = dec._kind
            dec = CachedDecoder(elf, False, on_pc=on_pc)
            dec._kind = kind_cache
        prev = p['index']
        if p.get('format') == 3 and p.get('subformat') == 3 and p.get('qual_status'):
            last['at_exit'] = last['pc']          # 範囲を出る直前に報告された命令
            if last['pc'] in calls:
                rstack.append(calls[last['pc']])
                del rstack[:-256]
        if p.get('format') == 3 and p.get('subformat') == 0 and dec.start_of_trace \
                and last['at_exit'] is not None:
            a = p['address']
            q = prev_ins.get(a)
            if a in rstack:
                del rstack[len(rstack) - 1 - rstack[::-1].index(a):]
            elif q is not None and q['addr'] in calls and q['addr'] in rstack:
                counts[q['addr']] += 1
                inferred[q['addr']] += 1
                del rstack[len(rstack) - 1 - rstack[::-1].index(q['addr']):]
            last['at_exit'] = None
        try:
            dec.packet(p)
        except (etrace_decode.DecodeError, KeyError) as e:
            stats['errors'].append(f'index {p["index"]}: {e}')
            kind_cache = dec._kind
            dec = CachedDecoder(elf, False, on_pc=on_pc)
            dec._kind = kind_cache
        if p.get('format') == 3 and p.get('subformat') == 1:
            stats['traps'] += 1
    stats['instructions'] = sum(counts.values())
    stats['inferred'] = {f'{a:#x}': c for a, c in sorted(inferred.items())}
    return dict(counts), stats


# --------------------------------------------------------------------- C

def gcov_tool(name):
    return os.path.join(TOOLCHAIN_BIN, f'riscv32-esp-elf-{name}')


def run_gcov_json(objdir, gcnos):
    """objdir の gcno/gcda に対して gcov の JSON を得る (翻訳単位ごと)"""
    res = []
    for g in gcnos:
        r = subprocess.run([gcov_tool('gcov'), '--json-format', '-b', '-c', '-g', '-t',
                            '-o', objdir, os.path.join(objdir, g)],
                           capture_output=True, text=True, cwd=objdir)
        if r.returncode != 0 or not r.stdout.strip():
            raise SystemExit(f'gcov --json-format {g}: rc={r.returncode} {r.stderr[:500]}')
        res.append(json.loads(r.stdout))
    return res


def run_gcov_text(objdir, gcno, cwd):
    """gcov 自身の注釈つき出力 (-b -c -g). ソースは .gcno に記録された作業ディレクトリから引く"""
    r = subprocess.run([gcov_tool('gcov'), '-b', '-c', '-g', '-t', '-o', objdir,
                        os.path.join(objdir, gcno)],
                       capture_output=True, text=True, cwd=cwd if os.path.isdir(cwd) else objdir)
    return r.returncode, r.stdout, r.stderr


def merge_gcda(dirs, outdir):
    """gcov-tool merge で dirs の .gcda を足して outdir へ"""
    if len(dirs) == 1:
        shutil.copytree(dirs[0], outdir)
        return
    tmp = tempfile.mkdtemp(dir=os.path.dirname(outdir))
    acc = dirs[0]
    for i, d in enumerate(dirs[1:]):
        o = os.path.join(tmp, f'm{i}')
        r = subprocess.run([gcov_tool('gcov-tool'), 'merge', '-o', o, acc, d],
                           capture_output=True, text=True)
        if r.returncode != 0:
            raise SystemExit(f'gcov-tool merge {acc} {d}: {r.stderr[:500]}')
        acc = o
    shutil.copytree(acc, outdir)
    shutil.rmtree(tmp)


class CData:
    """(ファイル, 行) をキーにした足し合わせ"""

    def __init__(self):
        self.lines = {}        # (file, line) -> count
        self.funcs = {}        # (file, name) -> {'count', 'start', 'end'}
        self.branches = {}     # (file, line) -> {nbranch: [counts]}
        self.conds = {}        # (file, line) -> {(idx, total): (set not_true, set not_false)}
        self.files = set()

    def add_json(self, j, srcroot):
        cwd = j['current_working_directory']
        for f in j['files']:
            fn = relsrc(os.path.join(cwd, f['file']), srcroot)
            self.files.add(fn)
            for fu in f['functions']:
                k = (fn, fu['name'])
                e = self.funcs.setdefault(k, {'count': 0, 'start': fu['start_line'], 'end': fu['end_line']})
                e['count'] += fu['execution_count']
            for ln in f['lines']:
                k = (fn, ln['line_number'])
                self.lines[k] = self.lines.get(k, 0) + ln['count']
                if ln['branches']:
                    v = self.branches.setdefault(k, {})
                    n = len(ln['branches'])
                    cur = v.setdefault(n, [0] * n)
                    for i, b in enumerate(ln['branches']):
                        cur[i] += b['count']
                for i, c in enumerate(ln['conditions']):
                    v = self.conds.setdefault(k, {})
                    key = (i, c['count'])
                    nt, nf = set(c['not_covered_true']), set(c['not_covered_false'])
                    if key in v:
                        v[key] = (v[key][0] & nt, v[key][1] & nf)
                    else:
                        v[key] = (nt, nf)

    def per_file(self):
        res = {}
        for fn in sorted(self.files):
            ls = [(l, c) for (f, l), c in self.lines.items() if f == fn]
            br = [cnt for (f, l), v in self.branches.items() if f == fn for cs in v.values() for cnt in cs]
            cd_total = cd_cov = 0
            for (f, l), v in self.conds.items():
                if f != fn:
                    continue
                for (i, total), (nt, nf) in v.items():
                    cd_total += total
                    cd_cov += total - len(nt) - len(nf)
            fus = [e for (f, n), e in self.funcs.items() if f == fn]
            res[fn] = {'lines': len(ls), 'lines_hit': sum(1 for _, c in ls if c > 0),
                       'branches': len(br), 'branches_hit': sum(1 for c in br if c > 0),
                       'conditions': cd_total, 'conditions_hit': cd_cov,
                       'functions': len(fus), 'functions_hit': sum(1 for e in fus if e['count'] > 0)}
        return res


# ----------------------------------------------------------------- 出力

def write_c_listing(path, fn, cd, srcroot):
    src = read_source(os.path.join(srcroot, fn) if not os.path.isabs(fn) else fn)
    out = [f'        -:    0:Source:{fn}', '        -:    0:(足し合わせた値．書式は gcov -b -c -g に準じる)']
    nlines = max([l for (f, l) in cd.lines if f == fn] + [len(src) if src else 0])
    funcs = sorted(((e['start'], n, e) for (f, n), e in cd.funcs.items() if f == fn))
    fi = 0
    for ln in range(1, nlines + 1):
        while fi < len(funcs) and funcs[fi][0] == ln:
            _, n, e = funcs[fi]
            out.append(f'function {n} called {e["count"]}')
            fi += 1
        text = src[ln - 1] if src and ln - 1 < len(src) else ''
        c = cd.lines.get((fn, ln))
        mark = '-' if c is None else ('#####' if c == 0 else str(c))
        out.append(f'{mark:>9}:{ln:5d}:{text}')
        for i, (total, cs) in enumerate(sorted(cd.branches.get((fn, ln), {}).items())):
            for j, cnt in enumerate(cs):
                tag = f'branch {j:2d}' + (f' (form {i})' if len(cd.branches[(fn, ln)]) > 1 else '')
                out.append(f'{tag} ' + (f'taken {cnt}' if cnt else 'never executed' if not c else 'taken 0'))
        for (i, total), (nt, nf) in sorted(cd.conds.get((fn, ln), {}).items()):
            cov = total - len(nt) - len(nf)
            out.append(f'condition outcomes covered {cov}/{total}')
            for t in sorted(nt):
                out.append(f'condition {t:2d} not covered (true)')
            for t in sorted(nf):
                out.append(f'condition {t:2d} not covered (false)')
    os.makedirs(os.path.dirname(path), exist_ok=True)
    open(path, 'w').write('\n'.join(out) + '\n')


def write_asm_listing(path, fn, ainfo, acounts):
    """ainfo: そのファイルの命令 (代表のビルドのもの), acounts: (file, line, k) -> 回数"""
    ins = [i for i in ainfo if i['file'] == fn]
    src = read_source(ins[0]['abs']) if ins else None
    by_line = defaultdict(list)
    for i in ins:
        by_line[i['line']].append(i)
    out = [f'        -:    0:Source:{fn}',
           '        -:    0:(行ごとの実行回数 = その行の最初の命令の回数．行の中で回数が',
           '        -:    0: そろわないとき (行の途中までしか実行されない等) は min/max を出す)']
    nlines = max(list(by_line) + [len(src) if src else 0])
    for ln in range(1, nlines + 1):
        text = src[ln - 1] if src and ln - 1 < len(src) else ''
        il = sorted(by_line.get(ln, []), key=lambda x: x['k'])
        if not il:
            out.append(f'{"-":>9}:{ln:5d}:{text}')
            continue
        cs = [acounts.get((fn, ln, i['k']), 0) for i in il]
        first = cs[0]
        mark = '#####' if max(cs) == 0 else str(first)
        extra = '' if min(cs) == max(cs) else f'   [min {min(cs)} max {max(cs)}]'
        out.append(f'{mark:>9}:{ln:5d}:{text}{extra}')
    out.append('')
    out.append('# 命令ごと (アドレスは代表のビルドのもの)')
    for i in sorted(ins, key=lambda x: x['addr']):
        c = acounts.get((fn, i['line'], i['k']), 0)
        out.append(f'{"#####" if c == 0 else c:>9} {i["addr"]:08x} {i["where"]:<40} {i["line"]:5d} {i["text"]}')
    os.makedirs(os.path.dirname(path), exist_ok=True)
    open(path, 'w').write('\n'.join(out) + '\n')


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('runs', nargs='+', help='cov_run.py の出力ディレクトリ')
    ap.add_argument('--out', required=True)
    ap.add_argument('--srcroot', default=DEFAULT_SRCROOT, help='表示するパスの基準 (既定: このリポジトリ)')
    ap.add_argument('--no-gcov-text', action='store_true', help='gcov 自身の出力を作らない')
    args = ap.parse_args()
    srcroot = os.path.normpath(os.path.abspath(args.srcroot))
    out = os.path.abspath(args.out)
    if os.path.exists(out):
        shutil.rmtree(out)
    os.makedirs(out)
    work = os.path.join(out, '.work')
    os.makedirs(work)

    runs = []
    for r in args.runs:
        r = os.path.abspath(r)
        meta = json.load(open(os.path.join(r, 'run.json')))
        elf = os.path.join(r, 'atk2-sc1')
        runs.append({'dir': r, 'meta': meta, 'elf': elf, 'lst': elf + '.lst'})

    # ---- C: 翻訳単位ごとに .gcno の内容で組にする
    groups = defaultdict(list)       # (gcno 名, sha) -> [run dir]
    for r in runs:
        for g in sorted(os.listdir(os.path.join(r['dir'], 'gcno'))):
            if not g.endswith('.gcno'):
                continue
            gd = os.path.join(r['dir'], 'gcda', g[:-5] + '.gcda')
            if not os.path.exists(gd):
                print(f'warning: {r["dir"]}: {g} に対応する .gcda が無い (リンクされていない翻訳単位か)',
                      file=sys.stderr)
                continue
            groups[(g, gcno_key(os.path.join(r['dir'], 'gcno', g)))].append(r['dir'])
    cd = CData()
    group_info = []
    for gi, ((g, h), dirs) in enumerate(sorted(groups.items())):
        stem = g[:-5]
        gdir = os.path.join(work, f'{stem}.{h[:8]}')
        ins = []
        for i, d in enumerate(dirs):
            x = os.path.join(gdir, 'in', str(i))
            os.makedirs(x)
            shutil.copy2(os.path.join(d, 'gcda', stem + '.gcda'), x)
        merged = os.path.join(gdir, 'merged')
        merge_gcda([os.path.join(gdir, 'in', str(i)) for i in range(len(dirs))], merged)
        shutil.copy2(os.path.join(dirs[0], 'gcno', g), merged)
        j = run_gcov_json(merged, [g])[0]
        cd.add_json(j, srcroot)
        group_info.append({'tu': stem, 'gcno_sha256': h, 'runs': dirs,
                           'cwd': j['current_working_directory']})
        if not args.no_gcov_text:
            rc, txt, err = run_gcov_text(merged, g, j['current_working_directory'])
            p = os.path.join(out, 'gcov', f'{stem}.{h[:8]}.gcov')
            os.makedirs(os.path.dirname(p), exist_ok=True)
            open(p, 'w').write(txt if rc == 0 else f'# gcov failed rc={rc}\n{err}')
    cfiles = cd.per_file()

    # ---- アセンブリ
    acounts = defaultdict(int)          # (file, line, k) -> 回数
    auniverse = {}                      # (file, line, k) -> 代表の命令
    ainfo_rep = None
    tstats = []
    for r in runs:
        instrs = parse_lst(r['lst'], srcroot)
        if ainfo_rep is None:
            ainfo_rep = instrs
        for i in instrs:
            auniverse.setdefault((i['file'], i['line'], i['k']), i)
        tb = os.path.join(r['dir'], 'trace.bin')
        if not os.path.exists(tb):
            tstats.append({'run': r['dir'], 'trace': None})
            continue
        counts, st = decode_trace(r['elf'], tb, instrs)
        byaddr = {i['addr']: i for i in instrs}
        outside = 0
        for a, c in counts.items():
            i = byaddr.get(a)
            if i is None:
                outside += c
                continue
            acounts[(i['file'], i['line'], i['k'])] += c
        st['outside_listing'] = outside
        st['run'] = r['dir']
        tstats.append(st)
    # 代表にない命令 (別のビルドにだけある命令) も一覧に入れる
    rep_keys = {(i['file'], i['line'], i['k']) for i in ainfo_rep}
    ainfo = list(ainfo_rep) + [v for k, v in auniverse.items() if k not in rep_keys]
    afiles = {}
    for (f, l, k) in auniverse:
        e = afiles.setdefault(f, {'instructions': 0, 'executed': 0})
        e['instructions'] += 1
        if acounts.get((f, l, k), 0) > 0:
            e['executed'] += 1

    # ---- 出力
    for fn in cfiles:
        write_c_listing(os.path.join(out, 'c', fn + '.txt'), fn, cd, srcroot)
    for fn in afiles:
        write_asm_listing(os.path.join(out, 'asm', fn + '.txt'), fn, ainfo, acounts)

    lines = []
    lines.append(f'カバレッジ ({len(runs)} 実行)')
    for r in runs:
        lines.append(f'  {r["dir"]}  ({r["meta"].get("start", "")}, ELF {r["meta"]["elf_sha256"][:12]})')
    lines.append('')
    lines.append('C (gcov: 行 / 分岐 / 条件 / 関数)')
    hdr = f'  {"file":<48} {"lines":>13} {"":>6} {"branches":>13} {"":>6} {"conditions":>13} {"":>6} {"functions":>9}'
    lines.append(hdr)
    tot = defaultdict(int)
    for fn, v in cfiles.items():
        for k, x in v.items():
            tot[k] += x
        lines.append(f'  {fn:<48} {v["lines_hit"]:>6}/{v["lines"]:<6} {pct(v["lines_hit"], v["lines"])} '
                     f'{v["branches_hit"]:>6}/{v["branches"]:<6} {pct(v["branches_hit"], v["branches"])} '
                     f'{v["conditions_hit"]:>6}/{v["conditions"]:<6} {pct(v["conditions_hit"], v["conditions"])} '
                     f'{v["functions_hit"]:>4}/{v["functions"]:<4}')
    lines.append(f'  {"(total)":<48} {tot["lines_hit"]:>6}/{tot["lines"]:<6} {pct(tot["lines_hit"], tot["lines"])} '
                 f'{tot["branches_hit"]:>6}/{tot["branches"]:<6} {pct(tot["branches_hit"], tot["branches"])} '
                 f'{tot["conditions_hit"]:>6}/{tot["conditions"]:<6} {pct(tot["conditions_hit"], tot["conditions"])} '
                 f'{tot["functions_hit"]:>4}/{tot["functions"]:<4}')
    lines.append('')
    lines.append('アセンブリ (トレース: 命令)')
    atot = defaultdict(int)
    for fn, v in sorted(afiles.items()):
        atot['i'] += v['instructions']
        atot['e'] += v['executed']
        lines.append(f'  {fn:<48} {v["executed"]:>6}/{v["instructions"]:<6} {pct(v["executed"], v["instructions"])}')
    lines.append(f'  {"(total)":<48} {atot["e"]:>6}/{atot["i"]:<6} {pct(atot["e"], atot["i"])}')
    lines.append('')
    lines.append('トレースの復元')
    for st in tstats:
        if st.get('trace') is None and 'packets' not in st:
            lines.append(f'  {st["run"]}: トレースなし')
            continue
        lines.append(f'  {st["run"]}: {st["bytes"]} バイト, {st["packets"]} パケット, '
                     f'{st["instructions"]} 命令, トラップ {st["traps"]}, '
                     f'欠番 {len(st["gaps"])}, 復元の誤り {len(st["errors"])}, 一覧の外 {st["outside_listing"]}'
                     + (' (末尾が切れている)' if st['truncated'] else ''))
        for a, c in st['inferred'].items():
            lines.append(f'    推定で数えた call: {a} {c} 回 (範囲外から戻ってすぐ範囲外へ出た call)')
    warn = [st for st in tstats if st.get('gaps') or st.get('errors')]
    if warn:
        lines.append('  注意: 欠番や復元の誤りがある実行は, その区間の実行が数えられていない (下限)')
    summary = '\n'.join(lines) + '\n'
    open(os.path.join(out, 'summary.txt'), 'w').write(summary)

    # 通らなかった分岐・満たされなかった条件の結果を 1 つずつ (未実行の行のものも含む．
    # summary.json に入れる．個数は summary の分岐・条件の (全体 - 通った数) と一致する)
    unc_br = []
    for (fn, ln), v in sorted(cd.branches.items()):
        for form, (n, cs) in enumerate(sorted(v.items())):
            for i, c in enumerate(cs):
                if c == 0:
                    unc_br.append({'file': fn, 'line': ln, 'form': form, 'of': n, 'branch': i,
                                   'line_count': cd.lines.get((fn, ln), 0)})
    unc_cd = []
    for (fn, ln), v in sorted(cd.conds.items()):
        for (i, total), (nt, nf) in sorted(v.items()):
            for t in sorted(nt):
                unc_cd.append({'file': fn, 'line': ln, 'expr': i, 'outcomes': total, 'term': t,
                               'value': 'true', 'line_count': cd.lines.get((fn, ln), 0)})
            for t in sorted(nf):
                unc_cd.append({'file': fn, 'line': ln, 'expr': i, 'outcomes': total, 'term': t,
                               'value': 'false', 'line_count': cd.lines.get((fn, ln), 0)})

    # 未実行の一覧
    un = ['# 未実行の行 (C)']
    for (fn, ln), c in sorted(cd.lines.items()):
        if c == 0:
            src = read_source(os.path.join(srcroot, fn))
            un.append(f'{fn}:{ln}: {src[ln - 1].strip() if src and ln - 1 < len(src) else ""}')
    un.append('')
    un.append('# 一度も実行されなかった関数 (C)')
    for (fn, n), e in sorted(cd.funcs.items()):
        if e['count'] == 0:
            un.append(f'{fn}:{e["start"]}: {n}')
    un.append('')
    un.append('# 実行された行の, 通らなかった分岐 (C)')
    for (fn, ln), v in sorted(cd.branches.items()):
        if cd.lines.get((fn, ln), 0) == 0:
            continue
        for n, cs in v.items():
            miss = [i for i, c in enumerate(cs) if c == 0]
            if miss:
                un.append(f'{fn}:{ln}: branch {miss} of {n} not taken')
    un.append('')
    un.append('# 満たされなかった条件の結果 (C, 実行された行のみ)')
    for (fn, ln), v in sorted(cd.conds.items()):
        if cd.lines.get((fn, ln), 0) == 0:
            continue
        for (i, total), (nt, nf) in sorted(v.items()):
            if nt or nf:
                un.append(f'{fn}:{ln}: condition not covered true {sorted(nt)} false {sorted(nf)}')
    un.append('')
    un.append('# 未実行の行の分岐・条件 (C．上の 2 つと合わせると summary の未実行の分岐・条件の数になる)')
    for fn, ln in sorted({(e['file'], e['line']) for e in unc_br + unc_cd if e['line_count'] == 0}):
        nb = sum(1 for e in unc_br if (e['file'], e['line']) == (fn, ln))
        nc = sum(1 for e in unc_cd if (e['file'], e['line']) == (fn, ln))
        un.append(f'{fn}:{ln}: branches {nb}, condition outcomes {nc}')
    un.append(f'(uncovered branches {len(unc_br)}, uncovered condition outcomes {len(unc_cd)})')
    un.append('')
    un.append('# 未実行の命令 (アセンブリ．連続する命令はまとめる)')
    prev = None
    run_start = None
    for i in sorted(ainfo, key=lambda x: (x['file'], x['addr'])):
        key = (i['file'], i['line'], i['k'])
        miss = acounts.get(key, 0) == 0
        if miss and run_start is None:
            run_start = i
        if not miss and run_start is not None:
            un.append(f'{run_start["file"]}:{run_start["line"]}-{prev["line"]}: '
                      f'{run_start["where"]} .. {prev["where"]}')
            run_start = None
        prev = i
    if run_start is not None:
        un.append(f'{run_start["file"]}:{run_start["line"]}-{prev["line"]}: {run_start["where"]} .. {prev["where"]}')
    open(os.path.join(out, 'uncovered.txt'), 'w').write('\n'.join(un) + '\n')

    # HTML
    h = ['<!DOCTYPE html><html lang="ja"><head><meta charset="utf-8"><title>coverage</title>',
         '<style>body{font-family:sans-serif} table{border-collapse:collapse} '
         'td,th{border:1px solid #ccc;padding:2px 6px;text-align:right} td.f{text-align:left} '
         'pre{font-size:12px}</style></head><body>',
         f'<h1>カバレッジ（{len(runs)} 実行）</h1><pre>{html.escape(summary)}</pre>',
         '<h2>C</h2><table><tr><th>file</th><th>lines</th><th>%</th><th>branches</th><th>%</th>'
         '<th>conditions</th><th>%</th><th>functions</th></tr>']
    for fn, v in cfiles.items():
        h.append(f'<tr><td class="f"><a href="c/{html.escape(fn)}.txt">{html.escape(fn)}</a></td>'
                 f'<td>{v["lines_hit"]}/{v["lines"]}</td><td>{pct(v["lines_hit"], v["lines"])}</td>'
                 f'<td>{v["branches_hit"]}/{v["branches"]}</td><td>{pct(v["branches_hit"], v["branches"])}</td>'
                 f'<td>{v["conditions_hit"]}/{v["conditions"]}</td><td>{pct(v["conditions_hit"], v["conditions"])}</td>'
                 f'<td>{v["functions_hit"]}/{v["functions"]}</td></tr>')
    h.append('</table><h2>アセンブリ</h2><table><tr><th>file</th><th>instructions</th><th>%</th></tr>')
    for fn, v in sorted(afiles.items()):
        h.append(f'<tr><td class="f"><a href="asm/{html.escape(fn)}.txt">{html.escape(fn)}</a></td>'
                 f'<td>{v["executed"]}/{v["instructions"]}</td><td>{pct(v["executed"], v["instructions"])}</td></tr>')
    h.append('</table><p><a href="uncovered.txt">未実行の一覧</a> / <a href="gcov/">gcov の出力</a></p></body></html>')
    open(os.path.join(out, 'index.html'), 'w').write('\n'.join(h) + '\n')

    json.dump({'runs': [r['dir'] for r in runs], 'c': cfiles, 'asm': afiles,
               'c_functions': {f'{f}:{n}': e['count'] for (f, n), e in cd.funcs.items()},
               'c_lines': {f'{f}:{ln}': c for (f, ln), c in sorted(cd.lines.items())},
               'asm_counts': {f'{f}:{l}:{k}': c for (f, l, k), c in sorted(acounts.items())},
               'trace': tstats, 'gcov_groups': group_info,
               'uncovered_branches': unc_br, 'uncovered_conditions': unc_cd},
              open(os.path.join(out, 'summary.json'), 'w'), indent=1, default=list)
    shutil.rmtree(work)
    sys.stdout.write(summary)
    return 0


if __name__ == '__main__':
    sys.exit(main())
