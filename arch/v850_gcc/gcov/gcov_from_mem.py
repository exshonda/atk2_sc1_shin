#!/usr/bin/env python3
"""デバッガで読んだカウンタ領域と ELF から .gcda を生成する.

-fprofile-info-section でビルドした ELF から gcov_info / gcov_fn_info を
静的に読み (ファイル名・ident・チェックサム・カウンタ配列の位置と個数),
カウンタ値だけをメモリダンプから取り, libgcov の write_one_data()
(GCC 16.2, libgcc/libgcov-driver.c) と同じ形式で .gcda を書く.
ターゲット側に gcov 出力ルーチンは不要.

使い方:
  # カウンタ領域を表示 (読み出し範囲を知る)
  gcov_from_mem.py --elf atk2-sc1 --range
  # MCP の read_memory で直接読んで .gcda を作る (ターゲットは停止中であること)
  gcov_from_mem.py --elf atk2-sc1 --mcp http://<WINDOWS_IP>:8765/mcp --save-mem mem.bin
  # 保存済みのダンプから作る
  gcov_from_mem.py --elf atk2-sc1 --mem-bin mem.bin --mem-base 0xfedf10a0
  gcov_from_mem.py --elf atk2-sc1 --mem-json read_memory_result.json --mem-base 0xfedf10a0

注意:
  --elf には CS+ 用に .data のアドレスを付け替える前の ELF を渡すこと
  (付け替え後の ELF では .data 内のポインタ先がずれる).
  前提: ELF32 リトルエンディアン, ポインタ 4 バイト, gcov_type 8 バイト.
"""
import argparse
import json
import os
import struct
import sys
import urllib.request

GCOV_DATA_MAGIC = 0x67636461          # "gcda"
GCOV_TAG_FUNCTION = 0x01000000
GCOV_TAG_FUNCTION_LENGTH = 12
GCOV_TAG_COUNTER_BASE = 0x01a10000
GCOV_COUNTERS = 10                    # gcc/gcov-counter.def (GCC 16.2)
GCOV_COUNTER_V_TOPN = 3
GCOV_COUNTER_V_INDIR = 4
GCOV_INFO_SIZE = 4 * 5 + 4 * GCOV_COUNTERS + 4 * 2


class Elf:
    """必要最小限の ELF32 LE リーダ (アドレス → 初期値, シンボル)."""

    def __init__(self, path):
        self.b = b = open(path, 'rb').read()
        if b[:4] != b'\x7fELF' or b[4] != 1 or b[5] != 1:
            sys.exit(f'{path}: ELF32 little-endian ではない')
        shoff, = struct.unpack_from('<I', b, 0x20)
        shentsize, shnum, shstrndx = struct.unpack_from('<HHH', b, 0x2e)
        secs = [struct.unpack_from('<10I', b, shoff + i * shentsize) for i in range(shnum)]
        names = secs[shstrndx]
        def nm(off, strsec):
            s = strsec[4] + off
            return b[s:b.index(b'\0', s)].decode()
        self.secs = []
        for s in secs:
            name, typ, flags, addr, off, size = s[0], s[1], s[2], s[3], s[4], s[5]
            self.secs.append(dict(name=nm(name, names), type=typ, flags=flags,
                                  addr=addr, off=off, size=size, link=s[6]))
        self.syms = {}
        for s in self.secs:
            if s['type'] == 2:  # SHT_SYMTAB
                strsec = secs[s['link']]
                for i in range(s['size'] // 16):
                    n, val, sz, info, oth, shn = struct.unpack_from('<IIIBBH', b, s['off'] + i * 16)
                    if n:
                        self.syms[nm(n, strsec)] = (val, sz)

    def section_of(self, addr):
        for s in self.secs:
            if s['flags'] & 2 and s['addr'] <= addr < s['addr'] + s['size']:
                return s
        return None

    def read(self, addr, n):
        s = self.section_of(addr)
        if s is None or addr + n > s['addr'] + s['size']:
            sys.exit(f'address 0x{addr:08x} (+{n}) は ELF の割付けセクション外'
                     ' (CS+ 用に .data を付け替えた ELF を渡していないか)')
        if s['type'] == 8:  # SHT_NOBITS (.bss)
            sys.exit(f'address 0x{addr:08x} は {s["name"]} (初期値なし). 付け替え後の ELF を渡していないか')
        o = s['off'] + addr - s['addr']
        return self.b[o:o + n]

    def u32(self, addr):
        return struct.unpack('<I', self.read(addr, 4))[0]

    def cstr(self, addr):
        out = bytearray()
        while True:
            c = self.read(addr, 1)[0]
            if c == 0:
                return out.decode()
            out.append(c)
            addr += 1

    def sym(self, *names):
        for n in names:
            if n in self.syms:
                return self.syms[n][0]
        sys.exit(f'symbol not found: {names}')


def parse_infos(elf):
    """全 gcov_info を読み, カウンタ配列の (アドレス, 個数) も集める."""
    start = elf.sym('___gcov_info_start', '__gcov_info_start')
    end = elf.sym('___gcov_info_end', '__gcov_info_end')
    infos = []
    for p in range(start, end, 4):
        gi = elf.u32(p)
        raw = elf.read(gi, GCOV_INFO_SIZE)
        version, _next, stamp, checksum, fname = struct.unpack_from('<5I', raw, 0)
        merge = struct.unpack_from(f'<{GCOV_COUNTERS}I', raw, 20)
        n_functions, functions = struct.unpack_from('<2I', raw, 20 + 4 * GCOV_COUNTERS)
        active = [t for t in range(GCOV_COUNTERS) if merge[t]]
        for t in active:
            if t in (GCOV_COUNTER_V_TOPN, GCOV_COUNTER_V_INDIR):
                sys.exit(f'{elf.cstr(fname)}: topn/indirect カウンタは未対応 (--coverage のみで計装すること)')
        fns = []
        for f in range(n_functions):
            gfi = elf.u32(functions + 4 * f)
            if gfi == 0 or elf.u32(gfi) != gi:   # key != gi_ptr → 長さ 0 で出力
                fns.append(None)
                continue
            ident, lineno_ck, cfg_ck = struct.unpack('<3I', elf.read(gfi + 4, 12))
            ctrs = []
            for k, t in enumerate(active):
                num, values = struct.unpack('<2I', elf.read(gfi + 16 + 8 * k, 8))
                ctrs.append((t, num, values))
            fns.append((ident, lineno_ck, cfg_ck, ctrs))
        infos.append(dict(version=version, stamp=stamp, checksum=checksum,
                          filename=elf.cstr(fname), fns=fns))
    return infos


def counter_range(infos):
    lo, hi = None, None
    for gi in infos:
        for fn in gi['fns']:
            if fn:
                for _t, num, a in fn[3]:
                    if num:
                        lo = a if lo is None else min(lo, a)
                        hi = a + 8 * num if hi is None else max(hi, a + 8 * num)
    return lo, hi


def write_gcda(gi, mem, base):
    out = bytearray()
    w = lambda v: out.extend(struct.pack('<I', v & 0xffffffff))
    w(GCOV_DATA_MAGIC); w(gi['version']); w(gi['stamp']); w(gi['checksum'])
    for fn in gi['fns']:
        w(GCOV_TAG_FUNCTION)
        if fn is None:
            w(0)
            continue
        ident, lineno_ck, cfg_ck, ctrs = fn
        w(GCOV_TAG_FUNCTION_LENGTH); w(ident); w(lineno_ck); w(cfg_ck)
        for t, num, addr in ctrs:
            o = addr - base
            if num and (o < 0 or o + 8 * num > len(mem)):
                sys.exit(f"{gi['filename']}: カウンタ 0x{addr:08x}+{8*num} がダンプ範囲外")
            vals = struct.unpack_from(f'<{num}Q', mem, o) if num else ()
            w(GCOV_TAG_COUNTER_BASE + (t << 17))
            if not any(vals):
                w(-(num * 8))                   # 全ゼロは負の長さ・データなし
            else:
                w(num * 8)
                for v in vals:
                    w(v); w(v >> 32)            # dump_counter: 下位→上位
    w(0)
    return bytes(out)


def mcp_read(url, addr, length):
    def rpc(method, params, i=[0]):
        i[0] += 1
        req = urllib.request.Request(url, json.dumps(
            {"jsonrpc": "2.0", "id": i[0], "method": method, "params": params}).encode(),
            {'Content-Type': 'application/json', 'Accept': 'application/json, text/event-stream'})
        with urllib.request.urlopen(req, timeout=600) as r:
            body = r.read().decode()
        if body.startswith(('event:', 'data:')):
            body = [l[5:] for l in body.splitlines() if l.startswith('data:')][-1]
        return json.loads(body)
    rpc('initialize', {"protocolVersion": "2025-06-18", "capabilities": {},
                       "clientInfo": {"name": "gcov_from_mem", "version": "0.1"}})
    r = rpc('tools/call', {"name": "read_memory", "arguments": {"address": addr, "length": length}})
    return parse_mcp_result(r)


def parse_mcp_result(r):
    res = r.get('result', {})
    if res.get('isError'):
        sys.exit(f'read_memory error: {res}')
    payload = json.loads(res['content'][0]['text'])
    if not payload.get('ok'):
        sys.exit(f'read_memory failed: {payload}')
    return bytes(int(x) for x in payload['result'])


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--elf', required=True)
    src = ap.add_mutually_exclusive_group()
    src.add_argument('--range', action='store_true', help='カウンタ領域を表示して終了')
    src.add_argument('--mcp', metavar='URL')
    src.add_argument('--mem-bin')
    src.add_argument('--mem-json', help='MCP tools/call read_memory の応答 JSON')
    ap.add_argument('--mem-base', type=lambda s: int(s, 0))
    ap.add_argument('--save-mem', help='--mcp で読んだダンプを保存')
    ap.add_argument('--outdir', help='.gcda の出力先 (既定: ELF に記録されたパス)')
    args = ap.parse_args()

    infos = parse_infos(Elf(args.elf))
    lo, hi = counter_range(infos)
    if lo is None:
        sys.exit('カウンタが見つからない')
    if args.range:
        print(f'counters: 0x{lo:08x} - 0x{hi:08x} ({hi - lo} bytes), {len(infos)} files')
        return

    if args.mcp:
        mem, base = mcp_read(args.mcp, lo, hi - lo), lo
        if args.save_mem:
            open(args.save_mem, 'wb').write(mem)
    elif args.mem_bin or args.mem_json:
        if args.mem_base is None:
            sys.exit('--mem-base が必要')
        base = args.mem_base
        mem = (open(args.mem_bin, 'rb').read() if args.mem_bin
               else parse_mcp_result(json.load(open(args.mem_json))))
    else:
        sys.exit('--range / --mcp / --mem-bin / --mem-json のいずれかを指定')
    if base > lo or base + len(mem) < hi:
        sys.exit(f'ダンプ 0x{base:08x}+{len(mem)} がカウンタ領域 0x{lo:08x}-0x{hi:08x} を覆っていない')

    for gi in infos:
        path = gi['filename']
        if args.outdir:
            path = os.path.join(args.outdir, os.path.basename(path))
        os.makedirs(os.path.dirname(path) or '.', exist_ok=True)
        data = write_gcda(gi, mem, base)
        open(path, 'wb').write(data)
        print(f'{len(data):7d} {path}')
    print(f'{len(infos)} files')


if __name__ == '__main__':
    main()
