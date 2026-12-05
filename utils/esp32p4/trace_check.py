#!/usr/bin/env python3
"""トレース実験の 1 回分 (trace_host.py の PREFIX.json / PREFIX.bin) をデコードし,
試験関数の既知の経路と突き合わせる.

  trace_check.py --elf trace runs/loop10            # 実行した条件で判定
  trace_check.py --elf trace runs/loop10 --as 1 a 0 # 別の条件の期待値で判定
                                                    # (比較器の陰性対照: FAIL になるべき)

判定:
  test 1 tt_loop(n, mask): tt_loop_head が n+1 回, tt_loop_even / tt_loop_odd が
         (i & mask) の 0 / 非 0 の個数どおり, m0..m1 の命令数 = minstret の差
  test 2 tt_indirect(sel): sel = 0 なら tt_fa だけ, それ以外なら tt_fb だけを通る,
         m0..m1 の命令数 = minstret の差
  test 3 割込み: clic_trap_entry の入口・mret・clic_handle_interrupt を通り,
         例外側 (riscv_handle_exception) を通らない. trap パケットの ecause = 17
共通: デコードエラーなし, index の欠番なし, 未処理の分岐なし.
終了コード: 0 = PASS, 1 = FAIL
"""
import argparse
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from etrace_decode import (Elf, Decoder, DecodeError, parse_packets,  # noqa: E402
                           find_start_after_anchor, find_start_by_index)


def decode_run(elf, prefix, full_address=None):
    meta = json.load(open(prefix + '.json'))
    data = open(prefix + '.bin', 'rb').read()
    run, cfg = meta['run'], meta['cfg']
    size = cfg['end'] - cfg['start']
    wrapped = bool(run['raw'] & 2)
    if full_address is None:
        full_address = bool(cfg['cfg'] & 0x10)
    if wrapped and (cfg['trig'] & 4):
        # ループモードで一周した: 最古のパケットの先頭を探す
        # エンコーダは END_ADDR の 1 ワードにも書く (実測). 環は size + 4 バイト
        cur = run['cur'] - cfg['start']
        size += 4
        buf = data[:size]
        start = find_start_after_anchor(buf, cur)
        if start is not None:
            length = (cur - start) % size
        else:
            start, length = find_start_by_index(buf, cur) or (cur, 0)
        pk = parse_packets(buf, start, length)
    else:
        # ループしないモードで満ちたときも END_ADDR のワードは後のパケットで
        # 上書きされ続ける (実測) ので, END_ADDR より前だけを使う
        pk = parse_packets(data, 0, min(run['used'], size))
    if pk and 'truncated' in pk[-1]:
        pk = pk[:-1]   # ループしないモードで満ちた: 末尾の切れたパケットは捨てる
    seq = []
    dec = Decoder(elf, full_address, on_pc=seq.append)
    err = None
    gaps = []
    prev = None
    for p in pk:
        if 'index' in p:
            if prev is not None and p['index'] != (prev + 1) & 0xffff:
                gaps.append((prev, p['index']))
            prev = p['index']
        try:
            dec.packet(p)
        except (DecodeError, KeyError) as e:
            err = f'index {p.get("index")}: {e}'
            break
    return meta, pk, seq, dec, err, gaps


def count(seq, addr):
    return sum(1 for pc in seq if pc == addr)


def between(seq, a0, a1):
    try:
        i0 = seq.index(a0)
        return seq.index(a1, i0) - i0
    except ValueError:
        return None


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--elf', required=True)
    ap.add_argument('--as', dest='as_', nargs='+', help='期待値に使う test a0 a1 (16 進)')
    ap.add_argument('prefix')
    args = ap.parse_args()

    elf = Elf(args.elf)
    S = elf.symbols
    meta, pk, seq, dec, err, gaps = decode_run(elf, args.prefix)
    test, a0, a1 = meta['cfg']['test'], meta['cfg']['a0'], meta['cfg']['a1']
    if args.as_:
        v = [int(x, 16) for x in args.as_] + [0, 0]
        test, a0, a1 = v[0], v[1], v[2]
    ret = meta['run']['ret']
    partial = bool(meta['run']['raw'] & 2)   # バッファが満ちた (一部だけ残っている)
    checks = []

    def chk(name, got, exp):
        checks.append((name, got, exp, got == exp))

    chk('decode_error', err, None)
    chk('index_gaps', gaps, [])
    if not partial:
        chk('pending_branches', dec.branches, 0)
    if partial and test == 1:
        # 一部だけ: デコードが矛盾なく進み, 回数が上限を超えず, 通らない枝が出ないこと
        even = sum(1 for i in range(a0) if (i & a1) == 0)
        chk('tt_loop_even <= expected', count(seq, S['tt_loop_even']) <= even, True)
        chk('tt_loop_odd <= expected', count(seq, S['tt_loop_odd']) <= a0 - even, True)
        chk('tt_loop_head > 0', count(seq, S['tt_loop_head']) > 0, True)
    elif test == 1:
        even = sum(1 for i in range(a0) if (i & a1) == 0)
        chk('tt_loop_head', count(seq, S['tt_loop_head']), a0 + 1)
        chk('tt_loop_even', count(seq, S['tt_loop_even']), even)
        chk('tt_loop_odd', count(seq, S['tt_loop_odd']), a0 - even)
        chk('insns m0..m1 = minstret', between(seq, S['tt_loop_m0'], S['tt_loop_m1']), ret)
    elif test == 2:
        chk('tt_fa', count(seq, S['tt_fa']), 1 if a0 == 0 else 0)
        chk('tt_fb', count(seq, S['tt_fb']), 0 if a0 == 0 else 1)
        chk('insns m0..m1 = minstret', between(seq, S['tt_ind_m0'], S['tt_ind_m1']), ret)
    elif test == 3:
        traps = [e for e in dec.events if e[0] == 'trap']
        chk('trap packets (ecause, interrupt)', [(e[2], e[3]) for e in traps], [(17, 1)])
        chk('clic_trap_entry', count(seq, S['clic_trap_entry']), 1)
        mret = [a for a in range(S['clic_trap_entry'], S['clic_trap_init'], 2)
                if elf.instr(a) == (0x30200073, 4)]
        chk('mret', count(seq, mret[0]) if mret else None, 1)
        chk('clic_handle_interrupt', count(seq, S['clic_handle_interrupt']), 1)
        chk('riscv_handle_exception', count(seq, S['riscv_handle_exception']), 0)
    ok = all(c[3] for c in checks)
    print(f'{args.prefix}: test={test} a0={a0:#x} a1={a1:#x} packets={len(pk)} insns={len(seq)}'
          f' unique={len(set(seq))} used={meta["run"]["used"]:#x}{" (partial)" if partial else ""}'
          f' -> {"PASS" if ok else "FAIL"}')
    for name, got, exp, good in checks:
        print(f'  {"ok " if good else "NG "} {name}: got={got} expected={exp}')
    sys.exit(0 if ok else 1)


if __name__ == '__main__':
    main()
