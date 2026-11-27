# RH850/F1KM-S1 ターゲット依存部 (GCC 版)

RH850/F1KM-S1 (R7F701684) を GCC 16.2 (v850-elf) でビルドするための
ターゲット依存部．主な用途は gcov によるカバレッジ計測
([`arch/v850_gcc/gcov/README.md`](../../arch/v850_gcc/gcov/README.md))．

**状態: ビルドまで確認．実機での動作は未確認 (2026-11-28)．**
実機で動いているのは CC-RH 版 ([`../rh850f1kms1_ccrh/`](../rh850f1kms1_ccrh/README.md)) だけ．

## 1. ビルド

```sh
export PATH=$HOME/opt/v850-elf/bin:$PATH     # arch/v850_gcc/gcov/build_v850_toolchain.sh で作ったもの
cd obj/obj_rh850f1kms1_gcc        # 通常版 (-O2)
make -j4
cd obj/obj_rh850f1kms1_gcc_cov    # gcov 計装版 (-O0)
make -j4
```

どちらの build ディレクトリも `Makefile` だけを持ち，アプリは
`sample/` から読む．gcov 版は，スタックを 2048 バイトに増やした
`sample1.arxml` を自分のディレクトリに置いている．

## 2. CC-RH 版との関係

F1K では GCC 版 (`hsbrh850f1k_gcc`) の上に CC-RH 用の差分
(`hsbrh850f1k_ccrh`) を重ねる二層構成だが，F1KM-S1 の CC-RH 版は 1 つの
ディレクトリにまとまっている．GCC 版は次のように作った．

| ファイル | 出どころ |
|---|---|
| `rh850f1kms1.h`, `target_config.{c,h}`, `target_hw_counter.{h,arxml,yaml}`, `target_kernel.h`, `target_serial.{h,arxml,yaml}`, `target_sysmod.h`, `target_rename.{h,def}`, `target_unrename.h` | CC-RH 版をそのまま複写．F1K の GCC 版との差分は F1KM 対応 (クロック・RLIN32・TAUB・LED 削除) だけで，CC-RH 固有の記述は無い |
| `target.tf`, `target_check.tf`, `target_offset.tf`, `target_cfg1_out.h` | F1K の GCC 版を複写し，コメントのボード名だけ変更．CC-RH 版は `arch/v850_ccrh/` 側のテンプレートや `ccrh/tool_cfg1_out.h` を読むので使えない |
| `target_test.h` | F1K の GCC 版を複写し，`COUNTER_MIN_CYCLE` を CC-RH 版と同じ 31250 (約 50ms) にした．CC-RH 版は `#pragma inline_asm` を使うので使えない |
| `Makefile.target` | F1K の GCC 版を雛形に書き直した (athrill 関連は削除) |
| `target_asm.tf`, `target_inline_symbols.h`, `target.py` | 持ち込まない (CC-RH 専用) |

チップ依存部 (`arch/v850_gcc/rh850_f1km.{c,h}`, `taub_hw_counter.c`) と
UART ドライバ (`arch/v850_gcc/uart_rlin.c`) は CC-RH 版と共通．

## 3. GCC 版で決めたこと

- **リンカスクリプトは `arch/v850_gcc/rh850_f1km_s1_1m.ld`．** RAM を
  `0xFEDE0000` から 128KB，ROM を 1MB とした．RAM 先頭は実機で動いた
  CC-RH 版に合わせたもので，そこから 128KB と ROM 1MB は推定 (品種の
  資料では未確認)．GCC が出す `.text.*` / `.rodata.*` / `.data.*` /
  `.bss.*` も拾うようにしてある．
- **浮動小数点はソフトウェア (`-msoft-float`)．** `arch/v850_gcc/Makefile.prc`
  に `RH850G3KH` の分岐が無いので `Makefile.target` で指定している．カーネルは
  FPU レジスタを保存しないので，アプリで FPU を使うなら別途対応が要る．
- **最適化は既定で `-O2`．** gcov 版の build ディレクトリだけ
  `OMIT_OPTIMIZATION = true` で `-O0` にしている．

## 4. 実機確認の手順 (未実施)

1. 通常版を書き込み，UART (RLIN32，P10_14 = TX，115200bps 8N1) にバナー
   `TOPPERS/ATK2-SC1 Release 1.4.2 for RH850/F1KM-S1` が出ることを見る．
   - rfp-cli: `rfp-cli -device RH850 -tool e2 -osc 20.0 -auto -run atk2-sc1.srec`
     (メイン OSC 20MHz)
   - CS+: `make csplus-elf` は gcov 版にしか無いので，通常版では
     `arch/v850_gcc/conv2cs+.rb` 相当の変換を行う
     (`.bss` を除き，`.data` の VMA を LMA に付け替える)．
2. sample1 の `B` で `MainCycArm` の残りカウントが減ることを見る (TAUB の
   割込みで周期アラームが進んでいる)．
3. gcov 版で [`arch/v850_gcc/gcov/README.md`](../../arch/v850_gcc/gcov/README.md)
   の 8 章の検証 (API 呼出し回数の照合) を行う．

動かないときにまず疑う所:

- RAM 容量の推定違い (リンカスクリプトの `INTRAM`)．
- `-O2` 版で初めて表に出る最適化起因の問題．先に gcov 版 (`-O0`) で
  動くかを見ると切り分けやすい．
