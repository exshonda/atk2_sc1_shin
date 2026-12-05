#!/usr/bin/env python3
"""ESP32-P4 (rev v1.x) のトレースエンコーダの出力をデコードする.

パケットの形式は ESP32-P4 Chip Revision v1.3 TRM 2 章
"RISC-V Trace Encoder (TRACE)" 2.6 節 (Efficient Trace for RISC-V v2.0 の
te_inst を ESP 独自の枠に入れたもの):

  header (1 バイト: length[4:0] = パケット全体のバイト数, flow[6:5], timestamp[7])
  index  (2 バイト: パケットの通し番号)
  payload (1..10 バイト: te_inst. LSB から順に詰める)

パケットの間には 0 のバイトが入りうる (128 パケットごとに 14 バイトの 0 =
アンカー). header の length は 4 以上なので, 0 のバイトはパケットの先頭に
ならない. よって 0 を読み飛ばしながら先頭から順に読める.

デコードは E-Trace v2.0 の参照デコーダ (Chapter "Decoder") の
アルゴリズムを, この実装のパラメータ (分岐予測・ジャンプ先キャッシュ・
暗黙の return・sijump なし, iaddress_lsb_p = 1) に絞って写したもの.
ELF から命令を読み, 分岐の taken/not-taken をパケットの branch_map で,
jalr / mret の飛び先をパケットのアドレスで決めて, 実行された命令の
アドレス列を再構成する.

  etrace_decode.py --elf trace --bin run.bin [--len N] [--start OFF]
                   [--full-address] [--packets] [--trace-out pcs.txt]
                   [--count-between SYM0 SYM1] [--json out.json]

ライブラリとしても使える (parse_packets, Decoder, Elf).
"""
import argparse
import json
import struct
import sys


# ---------------------------------------------------------------- ELF

class Elf:
    """ELF32 (リトルエンディアン) の割り当てセクションとシンボルだけを読む"""

    def __init__(self, path):
        with open(path, 'rb') as f:
            d = f.read()
        if d[:4] != b'\x7fELF' or d[4] != 1 or d[5] != 1:
            raise ValueError('not ELF32 LE')
        shoff, = struct.unpack_from('<I', d, 0x20)
        shentsize, shnum, shstrndx = struct.unpack_from('<HHH', d, 0x2e)
        secs = []
        for i in range(shnum):
            secs.append(struct.unpack_from('<IIIIIIIIII', d, shoff + i * shentsize))
        shstr = secs[shstrndx]

        def name(off, tab):
            end = d.index(b'\0', tab[4] + off)
            return d[tab[4] + off:end].decode()

        self.mem = []      # (addr, bytes)
        self.symbols = {}  # name -> addr
        self.funcs = []    # (addr, size, name)
        strtab = None
        symtab = None
        for s in secs:
            nm = name(s[0], shstr)
            sh_type, flags, addr, off, size = s[1], s[2], s[3], s[4], s[5]
            if sh_type == 1 and (flags & 0x2) and (flags & 0x4):   # PROGBITS, ALLOC, EXEC
                self.mem.append((addr, d[off:off + size]))
            if nm == '.symtab':
                symtab = s
            if nm == '.strtab':
                strtab = s
        if symtab is not None and strtab is not None:
            for i in range(symtab[5] // 16):
                st_name, st_value, st_size, st_info, _o, st_shndx = \
                    struct.unpack_from('<IIIBBH', d, symtab[4] + i * 16)
                if st_name == 0 or st_shndx == 0:
                    continue
                n = name(st_name, strtab)
                if n.startswith('$') or n.startswith('.L'):
                    continue
                self.symbols.setdefault(n, st_value)
                if (st_info & 0xf) == 2:   # FUNC
                    self.funcs.append((st_value, st_size, n))
        self.funcs.sort()
        self.labels = sorted((a, n) for n, a in self.symbols.items())

    def read16(self, addr):
        for base, b in self.mem:
            if base <= addr and addr + 2 <= base + len(b):
                return b[addr - base] | (b[addr - base + 1] << 8)
        raise KeyError(f'no code at {addr:#x}')

    def instr(self, addr):
        lo = self.read16(addr)
        if (lo & 3) != 3:
            return lo, 2
        return lo | (self.read16(addr + 2) << 16), 4

    def where(self, addr):
        """addr を '関数+オフセット' で表す (直前の大域ラベルを使う)"""
        best = None
        for a, n in self.labels:
            if a <= addr:
                if best is None or a >= best[0]:
                    best = (a, n)
            else:
                break
        if best is None:
            return f'{addr:#x}'
        return f'{best[1]}+{addr - best[0]:#x}'


# ------------------------------------------------------- instruction kinds

def sext(v, bits):
    return v - (1 << bits) if v & (1 << (bits - 1)) else v


def classify(ins, size):
    """('branch', imm) / ('jump', imm) / ('uninferable', None) / ('other', None)"""
    if size == 4:
        op = ins & 0x7f
        if op == 0x63:
            imm = (((ins >> 31) & 1) << 12) | (((ins >> 7) & 1) << 11) | \
                  (((ins >> 25) & 0x3f) << 5) | (((ins >> 8) & 0xf) << 1)
            return 'branch', sext(imm, 13)
        if op == 0x6f:
            imm = (((ins >> 31) & 1) << 20) | (((ins >> 12) & 0xff) << 12) | \
                  (((ins >> 20) & 1) << 11) | (((ins >> 21) & 0x3ff) << 1)
            return 'jump', sext(imm, 21)
        if op == 0x67:
            return 'uninferable', None
        if ins in (0x30200073, 0x10200073, 0x00200073, 0x7b200073):   # mret sret uret dret
            return 'uninferable', None
        return 'other', None
    q = ins & 3
    f3 = (ins >> 13) & 7
    if q == 1 and f3 in (1, 5):          # c.jal (RV32), c.j
        i = ins
        imm = (((i >> 12) & 1) << 11) | (((i >> 11) & 1) << 4) | (((i >> 9) & 3) << 8) | \
              (((i >> 8) & 1) << 10) | (((i >> 7) & 1) << 6) | (((i >> 6) & 1) << 7) | \
              (((i >> 3) & 7) << 1) | (((i >> 2) & 1) << 5)
        return 'jump', sext(imm, 12)
    if q == 1 and f3 in (6, 7):          # c.beqz, c.bnez
        i = ins
        imm = (((i >> 12) & 1) << 8) | (((i >> 10) & 3) << 3) | (((i >> 5) & 3) << 6) | \
              (((i >> 3) & 3) << 1) | (((i >> 2) & 1) << 5)
        return 'branch', sext(imm, 9)
    if q == 2 and f3 == 4:
        rs1 = (ins >> 7) & 0x1f
        rs2 = (ins >> 2) & 0x1f
        if rs2 == 0 and rs1 != 0:        # c.jr, c.jalr
            return 'uninferable', None
    return 'other', None


# ------------------------------------------------------------ packets

BMAP_WIDTH = [(1, 1, 6), (3, 3, 4), (7, 7, 0), (15, 15, 0), (31, 31, 0)]


def _bm_width(branches):
    if branches == 1:
        return 1, 6
    if branches <= 3:
        return 3, 4
    if branches <= 7:
        return 7, 0
    if branches <= 15:
        return 15, 0
    return 31, 0


def bits(v, lo, n):
    if n <= 0:
        return 0
    return (v >> lo) & ((1 << n) - 1)


def parse_packet(pkt):
    """1 パケット (header から) を辞書にする"""
    length = pkt[0] & 0x1f
    p = {'len': length, 'flow': (pkt[0] >> 5) & 3, 'ts': pkt[0] >> 7,
         'index': pkt[1] | (pkt[2] << 8), 'raw': pkt.hex()}
    pay = pkt[3:]
    v = int.from_bytes(pay, 'little')
    nb = len(pay) * 8
    fmt = v & 3
    p['format'] = fmt
    if fmt == 3:
        sub = bits(v, 2, 2)
        p['subformat'] = sub
        if sub == 0:
            p['branch'] = bits(v, 4, 1)
            p['privilege'] = bits(v, 5, 1)
            p['address'] = bits(v, 6, 31) << 1
        elif sub == 1:
            p['branch'] = bits(v, 4, 1)
            p['privilege'] = bits(v, 5, 1)
            p['ecause'] = bits(v, 6, 6)
            p['interrupt'] = bits(v, 12, 1)
            p['thaddr'] = bits(v, 13, 1)
            p['address'] = bits(v, 14, 31) << 1
            if not p['interrupt']:
                p['tval'] = bits(v, 45, 32)
        elif sub == 3:
            p['enable'] = bits(v, 4, 1)
            p['encoder_mode'] = bits(v, 5, 1)
            p['qual_status'] = bits(v, 6, 2)
            p['ioptions'] = bits(v, 8, 6)
        return p
    if fmt == 2:
        aw = nb - 8
        p['notify_bit'] = bits(v, 2, 1)
        p['updiscon_bit'] = bits(v, 3, 1)
        p['zero_ext'] = bits(v, 4, 4)
        p['addr_field'] = bits(v, 8, aw)
        p['addr_width'] = aw
    elif fmt == 1:
        br = bits(v, 2, 5)
        p['branches'] = br
        if br == 0:
            p['branch_map'] = bits(v, 7, 31)
            p['bm_width'] = 31
            return p
        w, z = _bm_width(br)
        p['branch_map'] = bits(v, 7, w)
        p['bm_width'] = w
        p['notify_bit'] = bits(v, 7 + w, 1)
        p['updiscon_bit'] = bits(v, 8 + w, 1)
        lo = 9 + w + z
        p['zero_ext'] = bits(v, 9 + w, z)
        p['addr_field'] = bits(v, lo, nb - lo)
        p['addr_width'] = nb - lo
    else:
        p['error'] = 'format 0 is not supported by this encoder'
        return p
    if p['addr_width'] <= 0:
        p['error'] = f'packet too short for format {fmt}'
        return p
    msb = (p['addr_field'] >> (p['addr_width'] - 1)) & 1
    p['notify'] = p['notify_bit'] != msb
    p['updiscon'] = p['updiscon_bit'] != p['notify_bit']
    return p


def find_start_after_anchor(data, start):
    """start から (循環して) 14 個以上の 0 の後の最初の非 0 の位置"""
    n = len(data)
    zeros = 0
    for k in range(n):
        b = data[(start + k) % n]
        if b == 0:
            zeros += 1
        else:
            if zeros >= 14:
                return (start + k) % n
            zeros = 0
    return None


def find_start_by_index(data, cur, maxskip=16):
    """循環バッファ (大きさ len(data), 次の書き込み位置 cur) の最古のパケットの先頭を探す.

    アンカー (14 個の 0) がバッファに残っていないときに使う. cur から k バイト
    進めた位置から読んで, ヘッダが正しく, index が連番で, ちょうど cur で
    終わる最小の k を返す (見つからなければ None).
    """
    n = len(data)
    for k in range(maxskip):
        pk = parse_packets(data, (cur + k) % n, n - k)
        if not pk or any('error' in p or 'truncated' in p for p in pk):
            continue
        idx = [p['index'] for p in pk]
        if all(idx[i + 1] == (idx[i] + 1) & 0xffff for i in range(len(idx) - 1)):
            return (cur + k) % n, n - k
    return None


def parse_packets(data, start=0, length=None):
    """data[start:start+length] (循環) からパケットを順に取り出す"""
    n = len(data)
    if length is None:
        length = n - start
    out = []
    pos = 0
    zeros = 0
    while pos < length:
        b = data[(start + pos) % n]
        if b == 0:
            zeros += 1
            pos += 1
            continue
        ln = b & 0x1f
        if ln < 4 or ln > 13:
            out.append({'error': f'bad header {b:#04x} at +{pos:#x}', 'offset': pos})
            break
        if pos + ln > length:
            # 末尾で切れたパケット (ループしないモードでバッファが満ちたとき)
            out.append({'truncated': True, 'offset': pos, 'need': ln, 'have': length - pos})
            break
        pkt = bytes(data[(start + pos + i) % n] for i in range(ln))
        p = parse_packet(pkt)
        p['offset'] = pos
        if 'error' in p:
            out.append(p)
            break
        p['zeros_before'] = zeros
        zeros = 0
        out.append(p)
        pos += ln
    return out


# ------------------------------------------------------------ decoder

class DecodeError(Exception):
    pass


class Decoder:
    """E-Trace v2.0 参照デコーダの写し (分岐予測・暗黙 return なし)"""

    def __init__(self, elf, full_address=False, on_pc=None):
        self.elf = elf
        self.full = full_address
        self.on_pc = on_pc or (lambda pc: None)
        self.pc = None
        self.last_pc = None
        self.address = 0
        self.branches = 0
        self.branch_map = 0
        self.stop_at_last_branch = False
        self.inferred_address = False
        self.start_of_trace = True
        self.events = []

    # 命令の種別
    def kind(self, addr):
        ins, size = self.elf.instr(addr)
        k, imm = classify(ins, size)
        return k, imm, size

    def is_branch(self, addr):
        return self.kind(addr)[0] == 'branch'

    def report(self, pc):
        self.on_pc(pc)

    def next_pc(self, address):
        k, imm, size = self.kind(self.pc)
        this_pc = self.pc
        stop_here = False
        if k == 'jump':
            self.pc = (self.pc + imm) & 0xffffffff
        elif k == 'uninferable':
            if self.stop_at_last_branch:
                raise DecodeError(f'unexpected uninferable discontinuity at {self.pc:#x}')
            self.pc = address
            stop_here = True
        elif k == 'branch':
            if self.branches == 0:
                raise DecodeError(f'branch at {self.pc:#x} with no branch information left')
            taken = (self.branch_map & 1) == 0
            self.branch_map >>= 1
            self.branches -= 1
            self.pc = (self.pc + imm) & 0xffffffff if taken else self.pc + size
        else:
            self.pc += size
        self.last_pc = this_pc
        return stop_here

    def follow(self, address, p):
        previous_address = self.pc
        guard = 0
        while True:
            guard += 1
            if guard > 50_000_000:
                raise DecodeError('runaway')
            if self.inferred_address:
                stop_here = self.next_pc(previous_address)
                self.report(self.pc)
                if stop_here:
                    self.inferred_address = False
            else:
                stop_here = self.next_pc(address)
                self.report(self.pc)
                here_br = 1 if self.is_branch(self.pc) else 0
                if self.branches == 1 and here_br and self.stop_at_last_branch:
                    self.stop_at_last_branch = False
                    return
                if stop_here:
                    if self.branches > here_br:
                        raise DecodeError(f'unprocessed branches ({self.branches}) at {self.pc:#x}')
                    return
                if p['format'] != 3 and self.pc == address and not self.stop_at_last_branch \
                        and p.get('notify') and self.branches == here_br:
                    return
                if p['format'] != 3 and self.pc == address and not self.stop_at_last_branch \
                        and self.kind(self.last_pc)[0] != 'uninferable' \
                        and not p.get('updiscon') and self.branches == here_br:
                    self.inferred_address = True
                    return
                if p['format'] == 3 and self.pc == address and self.branches == here_br:
                    return

    def packet(self, p):
        if 'error' in p:
            raise DecodeError(p['error'])
        fmt = p['format']
        if fmt == 3:
            sub = p['subformat']
            if sub == 3:
                self.stop_at_last_branch = False
                self.events.append(('support', p['index'], p['qual_status'], p['enable']))
                if p['qual_status'] != 0:
                    self.start_of_trace = True
                return
            if sub == 2:
                raise DecodeError('format 3 subformat 2 (context) is not expected')
            self.inferred_address = False
            self.address = p['address']
            if sub == 1 or self.start_of_trace:
                self.branches = 0
                self.branch_map = 0
            if self.is_branch(self.address):
                self.branch_map |= p['branch'] << self.branches
                self.branches += 1
            if sub == 1:
                self.events.append(('trap', p['index'], p['ecause'], p['interrupt'],
                                    p['thaddr'], p['address']))
            if sub == 0 and not self.start_of_trace:
                self.follow(self.address, p)
            else:
                self.pc = self.address
                self.report(self.pc)
                self.last_pc = self.pc
            self.start_of_trace = False
            return
        if self.start_of_trace:
            return
        if fmt == 2 or p['branches'] != 0:
            self.stop_at_last_branch = False
            a = p['addr_field'] << 1
            if self.full:
                self.address = a & 0xffffffff
            else:
                self.address = (self.address + sext(a, p['addr_width'] + 1)) & 0xffffffff
        if fmt == 1:
            self.stop_at_last_branch = (p['branches'] == 0)
            self.branch_map |= p['branch_map'] << self.branches
            self.branches += 31 if p['branches'] == 0 else p['branches']
        self.follow(self.address, p)


# ------------------------------------------------------------ CLI

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--elf', required=True)
    ap.add_argument('--bin', required=True)
    ap.add_argument('--start', type=lambda s: int(s, 0), default=0, help='読み始めのオフセット')
    ap.add_argument('--len', type=lambda s: int(s, 0), help='読む長さ (既定: ファイル全体)')
    ap.add_argument('--anchor', action='store_true', help='start の後の 14 個の 0 の後から読む (循環バッファ用)')
    ap.add_argument('--full-address', action='store_true')
    ap.add_argument('--packets', action='store_true', help='パケットを表示する')
    ap.add_argument('--trace-out', help='実行された命令のアドレス列を書き出す')
    ap.add_argument('--count-between', nargs=2, metavar=('SYM0', 'SYM1'),
                    help='SYM0 から SYM1 の直前までの命令数を数える (最初の 1 区間)')
    ap.add_argument('--json', help='結果 (アドレスごとの実行回数など) を JSON で書く')
    args = ap.parse_args()

    elf = Elf(args.elf)
    data = open(args.bin, 'rb').read()
    start = args.start
    length = args.len if args.len is not None else len(data) - start
    if args.anchor:
        s = find_start_after_anchor(data[:length] if args.len else data, start)
        if s is None:
            sys.exit('no anchor found')
        length = (length - ((s - start) % length)) if args.len else len(data) - s
        start = s
    pkts = parse_packets(data, start, length)

    seq = []
    dec = Decoder(elf, args.full_address, on_pc=seq.append)
    err = None
    if pkts and 'truncated' in pkts[-1]:
        print(f'# last packet truncated at +{pkts[-1]["offset"]:#x} (buffer full)')
        pkts = pkts[:-1]
    prev_index = None
    lost_index = []
    for p in pkts:
        if 'index' in p:
            if prev_index is not None and p['index'] != (prev_index + 1) & 0xffff:
                lost_index.append((prev_index, p['index']))
            prev_index = p['index']
        if args.packets:
            q = {k: (hex(v) if isinstance(v, int) and k in ('address', 'addr_field', 'branch_map', 'tval') else v)
                 for k, v in p.items()}
            if 'address' in p:
                q['where'] = elf.where(p['address'])
            print(q)
        try:
            dec.packet(p)
        except DecodeError as e:
            err = f'packet index {p.get("index")}: {e}'
            break
        except KeyError as e:
            err = f'packet index {p.get("index")}: {e}'
            break
        if args.packets and seq:
            print(f'    -> pc {seq[-1]:#x} {elf.where(seq[-1])}  (total {len(seq)})')

    counts = {}
    for pc in seq:
        counts[pc] = counts.get(pc, 0) + 1
    res = {'packets': len(pkts), 'instructions': len(seq), 'unique': len(counts),
           'error': err, 'index_gaps': lost_index, 'events': dec.events,
           'pending_branches': dec.branches}
    if args.count_between:
        a0 = elf.symbols[args.count_between[0]]
        a1 = elf.symbols[args.count_between[1]]
        try:
            i0 = seq.index(a0)
            i1 = seq.index(a1, i0)
            res['count_between'] = i1 - i0
        except ValueError:
            res['count_between'] = None
    print(json.dumps({k: v for k, v in res.items() if k != 'events'}))
    for e in dec.events:
        print('event', e)
    if args.trace_out:
        with open(args.trace_out, 'w') as f:
            for pc in seq:
                f.write(f'{pc:08x} {elf.where(pc)}\n')
    if args.json:
        res['counts'] = {f'{k:#x}': v for k, v in sorted(counts.items())}
        with open(args.json, 'w') as f:
            json.dump(res, f, indent=1)
    sys.exit(1 if err else 0)


if __name__ == '__main__':
    main()
