# M5Stamp P4 (ESP32-P4) ターゲット依存部

TOPPERS/ATK2 SC1 を ESP32-P4（HP コア，RISC-V）に移植するためのターゲット．
ESP-IDF には依存しない（ブートローダのバイナリとレジスタ定義だけを使う）．

**状態: フェーズ 4 完了．ATK2 SC1 の sample1 が実機で動き，テストスイート AKTSP の SC1 の全テスト群を
実機とエミュレータで流した（11,248 件中 11,246 件 PASS．下の「テストスイート AKTSP」）．**
コマンドへの応答，75 秒の連続動作，周期の正しさ（PC の時計との差 0.1% 以内）を実機で確かめた．
設計の前提と確認記録は [`doc/esp32p4_notes.md`](../../doc/esp32p4_notes.md)（10 章が sample1 の結果）．
チップ依存部は [`arch/riscv_gcc/esp32p4/README.md`](../../arch/riscv_gcc/esp32p4/README.md)，
プロセッサ依存部は [`arch/riscv_gcc/common/README.md`](../../arch/riscv_gcc/common/README.md)．

## ボード

- M5Stamp P4．ESP32-P4 **revision v1.3**（v1.x 用に作る．v3.x とは互換でない）
- USB は ESP32-P4 内蔵の USB-Serial/JTAG だけ（書き込み・ログ・JTAG とも）．
  **コンソールも USB-Serial/JTAG**（UART0 は PC につながっていない）

## ブートローダ（`boot/`）

ESP-IDF の 2nd stage bootloader と partition table を，バイナリで置いている．

| ファイル | フラッシュの番地 |
|---|---|
| `boot/bootloader.bin` | 0x2000 |
| `boot/partition-table.bin` | 0x8000（factory アプリ 0x10000，1MB） |

作成に使った IDF の版・ツールチェーン・ハッシュは `boot/BUILDINFO`．
設定は `boot/idf_project/sdkconfig.defaults` で，要点は次のとおり．

- チップリビジョン v1.x を受け付ける（`CONFIG_ESP32P4_SELECTS_REV_LESS_V3`，`REV_MIN_100`）
- RTC WDT は既定のまま有効（9 秒）．**アプリの起動処理で止める**
- ログは USB-Serial/JTAG へ
- 再現可能なビルド（同じ IDF とツールチェーンならバイト単位で一致）

作り直すとき:

```sh
target/m5stamp_esp32p4_gcc/boot/build_bootloader.sh <ESP-IDF v5.5.4 の clone>
```

## カーネル（sample1）のビルドと実行

```sh
cd obj/obj_m5stamp_esp32p4
make                           # atk2-sc1 (ELF), atk2-sc1.bin, atk2-sc1_flash.bin を作る
make flash PORT=/dev/ttyACM0   # フラッシュの 0x2000 番地から書き込む
make emu                       # esp-emulator で動かす (EMU_TIMEOUT=30s)
```

- cfg は Python 版（`cfg/cfg_py`）．3 パスの流れは他のターゲットと同じ．
- cfg_py は `.tf` の `$ERROR$` で終了コード 1 を返す（以前は 0 だった）．この Makefile はそれに加えて，cfg の標準エラーに
  `error:` が出たら失敗にする（`CFG_CHECK_ERR`）．
- 端末は USB-Serial/JTAG（`/dev/ttyACM0`）．通信速度の設定は効かない（USB）．
  書き込み直後のリセットでは USB が約 1 秒切れるので，アプリは再接続を待ってから出力する．

出力（実機）:

```
core1: held in reset at boot (kept stopped)

TOPPERS/ATK2-SC1 Release 1.4.2 for M5Stamp P4(ESP32-P4 RISC-V) (...)

Input Command:
```

### ターゲット依存部のファイル

| ファイル | 内容 |
|---|---|
| `Makefile.target` | ターゲット名，チップ・プロセッサの選択 |
| `m5stamp_esp32p4.h` | `TARGET_NAME`，CPU クロック（90MHz），USB の再接続待ちの設定 |
| `target_config.c` / `.h` | 初期化（USB の再接続待ち，チップ，プロセッサの順），`target_exit`，ログの文字出力，USB-Serial/JTAG の受信割込み（`RxHwSerialInt`） |
| `target_hw_counter.c` / `.h` / `.arxml` | `MAIN_HW_COUNTER`（SYSTIMER） |
| `target_serial.h` / `.arxml` | 受信割込みの ISR（割込み番号 22，優先度 2） |
| `target_kernel.h` | スタックの最小値・既定値 |
| `target_test.h` | `RAISE_CPU_EXCEPTION`（`unimp`），`COUNTER_MIN_CYCLE`（1 秒） |
| `target.tf` / `target_check.tf` / `target_offset.tf` / `target_cfg1_out.h` | cfg |

### 割込み番号と優先度

| ISR | 割込み番号（割込み源） | 優先度（= CLIC のレベル） | CLIC の線（cfg が割り当て） |
|---|---|---|---|
| `C2ISR_for_MAIN_HW_COUNTER` | 53（SYSTIMER アラーム 0） | 1 | 17 |
| `RxHwSerialInt` | 22（USB-Serial/JTAG） | 2 | 16 |

割込み番号は割込みマトリクスの割込み源の番号で，CLIC の線は cfg が静的に割り当てる
（`arch/riscv_gcc/esp32p4/README.md`）．OS 割込み禁止はレベル 2 以下を止める．
C1ISR を足すときはレベル 3〜7 にする．

### ハードウェアカウンタ（MAIN_HW_COUNTER）

- SYSTIMER（XTAL 40MHz / 2.5 = 16MHz，CPU クロックに依存しない）のユニット 0 の
  フリーランカウンタを 16 で割り，**1 ティック = 1us**（NUCLEO-H563ZI と同じ刻み）．
  カウンタ値は起動からのティック数の下位 32bit（`OsCounterMaxAllowedValue` = 0x7fffffff）．
- 満了はアラーム 0 のワンショット．過ぎた時刻を設定するとすぐ割込みが立つ（実測）ので，
  強制割込み（`trigger`）もこれで行う．周期モードは使わない（`doc/esp32p4_notes.md` 3 章の罠）．
- sample1 の `v`（500 ティック）は 500us 後，`N`（周期 `COUNTER_MIN_CYCLE`）は 1 秒周期．
  sample1 の冒頭のコメントにある「500ms」は 1 ティック 1ms のターゲットでの値．

### スタック

- 割込み・例外は割り込まれたタスクのスタックに 160 バイト，割込みの出口でのディスパッチで
  さらに 112 バイト積んでから，非タスクコンテキスト用スタック（cfg が確保．sample1 では
  3584 バイト）へ切り替える．`TARGET_MIN_STKSZ` は 512．
- `main` から `StartOS` と StartupHook までは，リンカスクリプトの `_kernel_stack`
  （8KB）を使う．タスクが動き始めた後は使わない．

## テストスイート AKTSP

ATK2 のテストスイート AKTSP は別リポジトリ `aktsp_shin`（この木と並べて置く）の
`library/target/m5stamp_esp32p4_gcc/` で動かす．手順・合否判定・結果の表・既知の失敗は
その README．

```sh
cd ../aktsp_shin
T=library/target/m5stamp_esp32p4_gcc
$T/run_suite.sh all                  # SC1 の全テスト群を実機で（約 35 分）
$T/run_suite.sh --emu all -- obj/p4emu   # esp-emulator で
```

- ビルドはこの木の `obj/obj_m5stamp_esp32p4/Makefile` を置換して作る（置換が外れたら止まる）．
  この Makefile の行を変えるときは `gen_build.sh` の置換も直すこと．
- 強制マージ（シャットダウンで終わるテストを 1 つのロードモジュールにまとめる）のため，
  `ENABLE_RETURN_MAIN` を定義すると `target_exit` が main からやり直す（`return_main`）．
- テスト用の割込みは，使われない割込み源（95, 96, 100, 115〜126）を CLIC の線につなぎ，
  線をエッジ検出にして `IP` をソフトウェアで立てて起こす．
- AKTSP で見つけて直した移植の不具合は `doc/esp32p4_notes.md` 11 章．

## カバレッジ（C は gcov，アセンブリはトレース）

`obj/obj_m5stamp_esp32p4_cov/` で sample1 を計装してビルドし，OpenOCD とシリアルを
使って実行・計測する．手順・レポートの読み方・テストスイートへの適用は
[`arch/riscv_gcc/esp32p4/coverage/README.md`](../../arch/riscv_gcc/esp32p4/coverage/README.md)．
ターゲット依存部が持つのは，`COV_DUMP_AT_EXIT=true` のときに `target_exit()` から
`gcov_dump()` を呼ぶ部分（USB-Serial/JTAG へのダンプ．保険）だけ．
gcov の試験プログラムは `gcov_test/`（`obj/obj_m5stamp_esp32p4_gcov_test/`），
トレースエンコーダの実験プログラムは `trace/`（`obj/obj_m5stamp_esp32p4_trace/`）．

## 立ち上げ用プログラム（`bringup/`，カーネルなし）

CLIC・割込みマトリクス・SYSTIMER の挙動を確かめる試験プログラム
（スタートアップ・RWDT の停止・USB-Serial/JTAG への出力はフェーズ 1 で確認済み）．
`make BRINGUP_MAIN=phase3_probe` で，フェーズ 3 の事前確認（core1，CPU クロック，
SYSTIMER の過去の時刻，`wfi`，`mret` での mil の戻り）の試験プログラムになる
（結果は `doc/esp32p4_notes.md` 8, 9 章）．

```sh
cd obj/obj_m5stamp_esp32p4_bringup
make                           # bringup -> bringup.bin -> bringup_flash.bin
make flash PORT=/dev/ttyACM0   # フラッシュの 0x2000 番地から書き込む
make emu                       # esp-emulator で動かす (EMU_TIMEOUT=30s)
```

出力（USB-Serial/JTAG，実機）:

```
phase2 start
T1 map=17 -> line=17 ...           割込みマトリクスのマップ値 = CLIC の線番号
T2 level=2 thresh=0x40 ... count=21   しきい値ごとの割込み回数（0x5f 以上で 0）
T3 low(...) count=21 ... | high(...) count=204 ... high_in_low=71 ... low_in_high=0
T4 ticks=1000 systimer_ms=999      以後 1 秒ごと（1ms 周期の割込み 1000 回ごと）
```

各試験の意味と結果の読み方は `doc/esp32p4_notes.md` の 1〜3 章．

- コンパイラ: riscv32-esp-elf GCC（既定は `~/.espressif` の esp-14.2.0_20260121．
  `TOOLCHAIN_BIN` で変えられる）
- esptool: 既定は `~/.espressif/python_env/idf6.1_py3.12_env` の Python の `-m esptool`（`ESPTOOL` で変えられる．フェーズ 5 で sample1 の build ディレクトリと既定をそろえた）
- esp-emulator: v1.4.0 以降（`ESP_EMU`）．v1.x 用のイメージなので，IDF の
  `esp-rom-elfs` の rev0 ROM（`ESP_EMU_ROM`）と，esp-emulator の
  `tools/make-efuse.py`（`ESP_EMU_MAKE_EFUSE`）で作る v1.3 の eFuse を使う．
  詳しくは `doc/esp32p4_notes.md` の 7 章．
- `make BRINGUP_CDEFS=-DESP32P4_KEEP_RWDT` で RWDT を止めない版になる
  （約 10 秒ごとにリセットされる．RWDT が原因であることの確認用）．

### ログの取り方の注意

チップをリセットすると USB が再接続され，約 1 秒間の出力が失われる．
ROM のバナーとブートローダのログは，書き込み直後のリセットでは見えない
（WDT によるリセットでは見える）．アプリは USB の再接続を待ってから出力するので，
`hello` は見える．
