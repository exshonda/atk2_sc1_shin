#!/bin/bash
#
#  トレース実験の一式を実機で流し，既知の経路と突き合わせる
#
#  trace_matrix.sh SERIAL OUTDIR [PYTHON]
#    SERIAL  実機の USB シリアル番号 (MAC, 例 30:ED:A0:EA:95:48)
#    OUTDIR  結果の置き場 (無ければ作る)
#    PYTHON  pyserial の入った Python (既定 python3)
#
#  前提: obj/obj_m5stamp_esp32p4_trace をビルドして書き込み済み．
#  陽性: 各条件が PASS すること．陰性対照: 別の条件の期待値で判定すると
#  FAIL すること，データを 1 ビット壊すと FAIL すること．
#  終了コード: すべて期待どおりなら 0
#
set -u
SERIAL=$1
OUT=$2
PY=${3:-python3}
HERE=$(cd "$(dirname "$0")" && pwd)
ELF=$HERE/../../obj/obj_m5stamp_esp32p4_trace/trace
mkdir -p "$OUT"
cp "$ELF" "$OUT/trace.elf"
H() { "$PY" "$HERE/trace_host.py" --serial "$SERIAL" --timeout 120 "$@"; }
C() { python3 -I "$HERE/trace_check.py" --elf "$OUT/trace.elf" "$@"; }
bad=0

H --out "$OUT/filter_off" "f 0" > /dev/null || bad=$((bad + 1))

#  名前  コマンド (t test a0 a1 cfg trig resync size fill)
while read -r name cmd; do
	[ -z "$name" ] && continue
	if ! H --out "$OUT/$name" "$cmd" > "$OUT/$name.out" 2>&1; then
		echo "HOST-FAIL $name [$cmd]"; bad=$((bad + 1)); continue
	fi
	C "$OUT/$name" > "$OUT/$name.chk"; rc=$?
	echo "$(head -1 "$OUT/$name.chk")  [$cmd]"
	[ $rc -eq 0 ] || bad=$((bad + 1))
done <<'LIST'
loop0      t 1 0 0 0 0 80 1000 0
loop1      t 1 1 0 0 0 80 1000 0
loop10m0   t 1 a 0 0 0 80 1000 0
loop10m1   t 1 a 1 0 0 80 1000 0
loop10mf   t 1 a ffffffff 0 0 80 1000 0
loop100m3  t 1 64 3 0 0 80 1000 0
loop1000m5 t 1 3e8 5 0 0 80 1000 0
full1000m5 t 1 3e8 5 10 0 80 1000 0
full100m3  t 1 64 3 10 0 80 1000 0
ind0       t 2 0 0 0 0 80 1000 0
ind1       t 2 1 0 0 0 80 1000 0
fullind0   t 2 0 0 10 0 80 1000 0
fullind1   t 2 1 0 10 0 80 1000 0
irq28      t 3 100000 28 0 0 80 1000 0
irq190     t 3 100000 190 0 0 80 1000 0
irqfa0     t 3 100000 fa0 0 0 80 4000 0
fullirqfa0 t 3 100000 fa0 10 0 80 4000 0
resyncpkt  t 1 3e8 5 0 0 2000010 1000 0
resynccyc  t 1 3e8 5 0 0 3000100 1000 0
wrap       t 1 3e8 5 0 4 2000010 100 55
noloop     t 1 3e8 5 0 0 80 100 55
LIST

#  陰性対照 1: 別の条件の期待値で判定する (FAIL になるべき)
neg() {
	if C "$@" > /dev/null; then
		echo "NEG-CONTROL-PASSED (bad) $*"; bad=$((bad + 1))
	else
		echo "neg control ok (FAIL as expected): $*"
	fi
}
neg "$OUT/loop10m1" --as 1 a 0
neg "$OUT/loop10m0" --as 1 b 0
neg "$OUT/loop1000m5" --as 1 3e8 1
neg "$OUT/ind0" --as 2 1
neg "$OUT/ind1" --as 2 0

#  陰性対照 2: branch_map の 1 ビットを壊す (FAIL になるべき)
python3 -I - "$OUT" "$HERE" <<'PY'
import shutil, sys
out, here = sys.argv[1], sys.argv[2]
sys.path.insert(0, here)
from etrace_decode import parse_packets
shutil.copy(f'{out}/loop10m1.json', f'{out}/corrupt.json')
d = bytearray(open(f'{out}/loop10m1.bin', 'rb').read())
# 最初の format 1 (分岐 8 個以上) の branch_map の最初のビット (payload の bit 7)
p = next(p for p in parse_packets(bytes(d), 0, 0x100) if p.get('format') == 1 and p.get('branches', 0) >= 8)
d[p['offset'] + 3] ^= 0x80
print(f'corrupt: flipped branch_map bit 0 of packet index {p["index"]} at +{p["offset"] + 3:#x}')
open(f'{out}/corrupt.bin', 'wb').write(d)
PY
neg "$OUT/corrupt"

#  巻き戻し (wrap) のデコードが，一周しない同条件 (resyncpkt) の末尾と一致すること
python3 -I - "$OUT" "$HERE" <<'PY' || bad=$((bad + 1))
import sys
out, here = sys.argv[1], sys.argv[2]
sys.path.insert(0, here)
from etrace_decode import Elf
from trace_check import decode_run
e = Elf(f'{out}/trace.elf')
w = decode_run(e, f'{out}/wrap')[2]
f = decode_run(e, f'{out}/resyncpkt')[2]
ok = len(w) > 0 and w == f[-len(w):]
print(f'wrap tail check: wrapped={len(w)} full={len(f)} equal_to_tail={ok}')
sys.exit(0 if ok else 1)
PY

echo "problems: $bad"
exit $((bad != 0))
