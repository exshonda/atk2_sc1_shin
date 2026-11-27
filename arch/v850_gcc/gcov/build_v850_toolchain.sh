#!/bin/bash
#
#  v850-elf (RH850) 向け GCC ツールチェーンをソースからビルドする．
#
#  使い方: build_v850_toolchain.sh <インストール先> <作業ディレクトリ>
#    例:   build_v850_toolchain.sh $HOME/opt/v850-elf /tmp/v850-build
#
#  - binutils / gcc / newlib を取得し，binutils → gcc(1段目) → newlib →
#    gcc(最終段) の順にビルドする．
#  - 最終段は C のみ．GCC 16.2.0 では C++ を有効にすると libstdc++ の
#    PCH 生成中に cc1plus が ICE (Segmentation fault) で落ちる．
#  - --with-headers を付けないため libgcov は inhibit_libc 版になる
#    (ファイル出力の __gcov_exit は無い)．ATK2 では使わないので問題ない．
#  - ホストに gmp/mpfr/mpc の開発パッケージは不要
#    (contrib/download_prerequisites で GCC と一緒にビルドする)．
#  - 動作確認: Ubuntu 24.04 (gcc 13.3) で約 11〜20 分 (12 並列)．
#
set -eu -o pipefail

if [ $# -ne 2 ]; then
	echo "usage: $0 <prefix> <workdir>" >&2
	exit 1
fi
PREFIX=$(realpath -m "$1")
WORK=$(realpath -m "$2")
TARGET=v850-elf
BINUTILS=binutils-2.47
GCC=gcc-16.2.0
NEWLIB=newlib-4.6.0.20260123
JOBS=${JOBS:-$(nproc)}

export PATH=$PREFIX/bin:$PATH
step() { echo "=== $1 $(date +%T)"; }
run() {	# run <log> <command...> : 失敗したらログ末尾を出して止まる
	local log=$1; shift
	if ! "$@" > "$log" 2>&1; then
		echo "FAILED: $* (log: $log)" >&2
		tail -20 "$log" >&2
		exit 1
	fi
}

mkdir -p "$WORK/src" "$WORK/build"
cd "$WORK/src"
step download
[ -f $BINUTILS.tar.xz ] || wget -q https://ftp.gnu.org/gnu/binutils/$BINUTILS.tar.xz
[ -f $GCC.tar.xz ]      || wget -q https://ftp.gnu.org/gnu/gcc/$GCC/$GCC.tar.xz
[ -f $NEWLIB.tar.gz ]   || wget -q ftp://sourceware.org/pub/newlib/$NEWLIB.tar.gz
for f in $BINUTILS.tar.xz $GCC.tar.xz $NEWLIB.tar.gz; do
	[ -d "${f%.tar.*}" ] || tar xf "$f"
done
[ -d $GCC/gmp ] || (cd $GCC && run ../prereq.log ./contrib/download_prerequisites)

step binutils
mkdir -p "$WORK/build/binutils" && cd "$WORK/build/binutils"
run configure.log "$WORK/src/$BINUTILS/configure" --target=$TARGET --prefix="$PREFIX" \
	--disable-nls --disable-werror --disable-gdb --disable-sim
run make.log make -j"$JOBS"
run install.log make install

step gcc-stage1
mkdir -p "$WORK/build/gcc1" && cd "$WORK/build/gcc1"
run configure.log "$WORK/src/$GCC/configure" --target=$TARGET --prefix="$PREFIX" \
	--disable-nls --enable-languages=c --without-headers --with-newlib \
	--disable-shared --disable-threads --disable-libssp
run make.log make -j"$JOBS" all-gcc
run install.log make install-gcc

step newlib
mkdir -p "$WORK/build/newlib" && cd "$WORK/build/newlib"
run configure.log "$WORK/src/$NEWLIB/configure" --target=$TARGET --prefix="$PREFIX" --disable-nls
run make.log make -j"$JOBS"
run install.log make install

step gcc-final
mkdir -p "$WORK/build/gcc2" && cd "$WORK/build/gcc2"
run configure.log "$WORK/src/$GCC/configure" --target=$TARGET --prefix="$PREFIX" \
	--disable-nls --enable-languages=c --with-newlib \
	--disable-shared --disable-threads --disable-libssp
run make.log make -j"$JOBS"
run install.log make install

step check
"$PREFIX/bin/$TARGET-gcc" --version | head -1
"$PREFIX/bin/$TARGET-gcc" -print-multi-lib | grep -q v850e3v5 || { echo "v850e3v5 multilib missing" >&2; exit 1; }
ls "$("$PREFIX/bin/$TARGET-gcc" -mv850e3v5 -msoft-float -print-file-name=libgcov.a)" > /dev/null
step done
