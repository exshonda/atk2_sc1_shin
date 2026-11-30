# RH850/F1KM-S1 ターゲット依存部 (GCC 版)

RH850/F1KM-S1 (R7F701684) を GCC 16.2 (v850-elf) でビルドするための
ターゲット依存部．主な用途は gcov によるカバレッジ計測
([`arch/v850_gcc/gcov/README.md`](../../arch/v850_gcc/gcov/README.md))．

**状態: 通常版 (`-O2`) と gcov 版 (`-O0`) が実機で起動し，TAUB の割込みで
アラームが進むことを確認した (2026-11-30)．** 確認はデバッガで RAM と PC を
読んで行った．UART のバナーとコマンド応答はまだ見ていない (4 章)．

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

## 4. 実機確認 (2026-11-30)

CS+ V8.16 + E2 で書き込み，CS+ の MCP サーバー (rh850-csplus-mcp) 経由で
Linux から操作した．UART は Windows 側にしかつないでいなかったので，
動作はデバッガで RAM・PC・レジスタを読んで判断した．

### 4.1 確認できたこと

| 項目 | 通常版 (`-O2`) | gcov 版 (`-O0`) |
|---|---|---|
| CS+ での書込み (SHA-256 照合) | ○ | ○ |
| 起動して OS がアイドルループに入る | ○ (PC = dispatcher の `halt` 直後) | ○ (sample1 の `WaitEvent` まで到達) |
| TAUB0 ch14 の割込みが入る | ○ (EIIC = 0x109C = ch.156 = TAUB0I0 + 14) | ○ (同左) |
| 周期アラームが進む | ○ (`MainCycArm` の満了ティックが 2 秒で変化) | ○ (`kernel_notify_hardware_counter` → `kernel_set_event_action` に到達) |
| gcov カウンタを読んでレポートを作る | － | ○ (`gcov_from_mem.py --mcp` で 10,400 バイト，16 ファイル) |
| 3 分間連続で動かす | － | ○ (下記) |

- 通常版は `.bss` 全体 (0xfede0000〜0xfede26e4) を run の前後で読んで
  差分を取った．変化したのは `_kernel_almcb_table+0x8` (MainCycArm の
  次の満了ティック，0xdaa0 → 0x22da) と，割込み処理で使う OS スタックだけ．
- gcov 版は reset から halt まで約 182 秒動かした．UART から何も送って
  いないので，動くのは起動処理と 10ms 周期の MainCycArm だけである．
  `kernel_notify_hardware_counter` と `kernel_set_event_action` は
  18,214 回，`WaitEvent` は 18,215 回 (最初の 1 回の分だけ多い) で，
  182 秒 ÷ 10ms ≒ 18,200 と合う．`ActivateTask` / `GetResource` /
  `SetEvent` は 0 回．このときの行カバレッジは `.c` 16 ファイルの合計で
  443 / 1,465 行 (約 30%．ヘッダは含めない)．
- 10 分間の連続実行は 2 回とも 9〜10 分で MCP サーバーとの通信が切れて
  取れなかった (gcov の README の 9 章)．
- RAM 先頭 `0xFEDE0000` は読み書きできた．gcov 版で使うのは 0xfedeb4c0 付近
  までで，128KB 全体があるかは確かめていない (3 章の推定のまま)．

### 4.2 まだ確かめていないこと

1. UART (RLIN32，P10_14 = TX，115200bps 8N1) にバナー
   `TOPPERS/ATK2-SC1 Release 1.4.2 for RH850/F1KM-S1` が出ること．
2. sample1 の `B` で `MainCycArm` の残りカウントが減ること．
3. gcov 版で [`arch/v850_gcc/gcov/README.md`](../../arch/v850_gcc/gcov/README.md)
   の 8 章にある API 呼出し回数の照合 (コマンド列を UART から送る必要がある)．
4. rfp-cli での書込み: `rfp-cli -device RH850 -tool e2 -osc 20.0 -auto -run atk2-sc1.srec`
   (メイン OSC 20MHz)．

### 4.3 CS+ で書き込むときの ELF

GCC の ELF は CS+ にそのまま渡せない (`.data` を VMA に書くため，起動時の
初期値コピーが消去済みフラッシュで上書きされる)．gcov 版は `make csplus-elf`
で `atk2-sc1.elf` を作る．通常版にはこのターゲットが無いので，同じ処理を
手で行う．

```sh
cp atk2-sc1 atk2-sc1.elf
v850-elf-objcopy -R .bss atk2-sc1.elf
v850-elf-objcopy --change-section-vma .data=0x$(v850-elf-objdump -h atk2-sc1 | awk '$2==".data"{print $5}') atk2-sc1.elf
```

動かないときにまず疑う所:

- RAM 容量の推定違い (リンカスクリプトの `INTRAM`)．
- `-O2` 版で初めて表に出る最適化起因の問題．先に gcov 版 (`-O0`) で
  動くかを見ると切り分けやすい．
