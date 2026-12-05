#!/bin/bash
#
#  ESP-IDF の 2nd stage bootloader と partition table を作り直す．
#
#  使い方: build_bootloader.sh <ESP-IDF の clone>
#    例:   build_bootloader.sh ~/esp/esp-idf
#
#  - IDF は v5.5.4 (コミット下記) に固定．clone の HEAD が違えば止まる．
#  - ツールチェーンは riscv32-esp-elf esp-14.2.0_20260121 (IDF v5.5.4 が
#    この版しか受け付けない)．IDF_TOOLS_PATH (既定 ~/.espressif) に入っていること．
#  - ビルドは一時ディレクトリで行い，このディレクトリには
#    bootloader.bin / partition-table.bin / sdkconfig.bootloader / BUILDINFO
#    だけを書き戻す．
#  - 設定は idf_project/sdkconfig.defaults と idf_project/partitions.csv．
#
set -eu -o pipefail

IDF_TAG=v5.5.4
IDF_COMMIT=735507283d5b2f9fb363a1901172dbd9e847945d
TOOLCHAIN=esp-14.2.0_20260121

if [ $# -ne 1 ]; then
	echo "usage: $0 <ESP-IDF clone ($IDF_TAG)>" >&2
	exit 1
fi
IDF=$(realpath "$1")
HERE=$(cd "$(dirname "$0")" && pwd -P)
export IDF_TOOLS_PATH=${IDF_TOOLS_PATH:-$HOME/.espressif}

head=$(git -C "$IDF" rev-parse HEAD)
if [ "$head" != "$IDF_COMMIT" ]; then
	echo "$IDF: HEAD $head != $IDF_COMMIT ($IDF_TAG)" >&2
	exit 1
fi
RISCV_BIN=$IDF_TOOLS_PATH/tools/riscv32-esp-elf/$TOOLCHAIN/riscv32-esp-elf/bin
[ -x "$RISCV_BIN/riscv32-esp-elf-gcc" ] || { echo "toolchain not found: $RISCV_BIN" >&2; exit 1; }

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
cp -r "$HERE/idf_project/." "$WORK/"
cd "$WORK"

export IDF_PATH=$IDF
export PATH=$RISCV_BIN:$PATH
. "$IDF_PATH/export.sh" > "$WORK/export.log" 2>&1 || { tail -20 "$WORK/export.log" >&2; exit 1; }
idf.py set-target esp32p4 > "$WORK/set-target.log" 2>&1 || { tail -20 "$WORK/set-target.log" >&2; exit 1; }
idf.py bootloader partition-table > "$WORK/build.log" 2>&1 || { tail -30 "$WORK/build.log" >&2; exit 1; }

BL=build/bootloader/bootloader.bin
PT=build/partition_table/partition-table.bin
cp "$BL" "$HERE/bootloader.bin"
cp "$PT" "$HERE/partition-table.bin"
cp sdkconfig "$HERE/sdkconfig.bootloader"

# flash にマップするセグメントが 2 本ちょうどでないと止まる assert が
# この bootloader で生きているかを記録する (アプリのリンカスクリプトの前提)．
# (grep -q は一致した時点で終わり strings が SIGPIPE で落ちるので，
#  pipefail の下では「一致したのに偽」になる．文字列をファイルに落としてから数える)
strings -a build/bootloader/bootloader.elf > "$WORK/bootloader.strings"
if [ "$(grep -c -F 'rom_index == 2' "$WORK/bootloader.strings")" -gt 0 ]; then
	assert_state='live (assert(rom_index == 2) is compiled in)'
else
	assert_state='absent'
fi

{
	echo "ESP-IDF:     $IDF_TAG ($IDF_COMMIT)"
	echo "toolchain:   riscv32-esp-elf $TOOLCHAIN ($("$RISCV_BIN/riscv32-esp-elf-gcc" -dumpversion))"
	echo "chip:        ESP32-P4 rev v1.x (CONFIG_ESP32P4_SELECTS_REV_LESS_V3, REV_MIN_100)"
	echo "flash:       0x2000 bootloader.bin, 0x8000 partition-table.bin, 0x10000 app"
	echo "rom_index assert: $assert_state"
	echo
	(cd "$HERE" && sha256sum bootloader.bin partition-table.bin)
} > "$HERE/BUILDINFO"
cat "$HERE/BUILDINFO"
