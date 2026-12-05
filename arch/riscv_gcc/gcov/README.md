# ESP32-P4 で GCC の gcov カバレッジを取る

ESP32-P4 (M5Stamp P4，チップ rev v1.3) で，riscv32-esp-elf GCC 14.2 の
gcov 計装を使ってカバレッジを取る仕組み．RH850 で確立した方式
([`arch/v850_gcc/gcov/README.md`](../../v850_gcc/gcov/README.md)) を移したもので，
PC 側のスクリプト (`utils/gcov/`) は RH850 と共用する．

2026-12-05〜06 に，カーネルを含まない試験プログラムで一巡を実機確認した
(5 章)．ATK2 (フェーズ 3 の sample1) にも同じ Makefile 断片を当て，計装した
カーネルが実機で起動し，OpenOCD 経由で読んだ回数が送ったコマンドと合う
ところまで確かめた (7 章)．

- 初めて使うときは 1〜4 章を順に読む．
- ATK2 に当てるときは 7 章，容量が足りないときは 8 章を引く．
- ATK2 のカバレッジ（アセンブリのトレースと合わせたレポート，複数回の足し合わせ）は
  [`arch/riscv_gcc/esp32p4/coverage/README.md`](../esp32p4/coverage/README.md)（フェーズ 5）．

## 1. 全体の流れ

```
make (Makefile.gcov)        計装してビルド (ELF -> アプリイメージ)     … 2 章
        │
esptool write-flash         USB-Serial/JTAG (CDC-ACM) で書き込む
        │
  ┌─────┴───────────────────────┐
gcov_from_mem.py --openocd      gcov_dump_esp32p4.c + gcov_extract.py   … 3 章
(OpenOCD でカウンタを読む)      (USB-Serial/JTAG に .gcda を流す)
  └─────┬───────────────────────┘
riscv32-esp-elf-gcov             レポート                                … 4 章
```

M5Stamp P4 の USB は内蔵の USB-Serial/JTAG だけで，1 本のケーブルに
コンソール (CDC-ACM) と JTAG の両方が乗っている．両者は同時に使える (6 章)．

## 2. ビルド: Makefile の末尾で Makefile.gcov を include する

```make
include $(SRCDIR)/arch/riscv_gcc/gcov/Makefile.gcov
```

これで次の 4 つが入る．

| 変更 | 内容 |
|---|---|
| 計装 | `GCOV_OBJS` (既定: ATK2 の `KERNEL_ALL_COBJS` から `cfg1_out.o` を除いたもの) に `--coverage -fprofile-info-section` を付ける．`private` 付きの対象別変数なので前提のオブジェクトへ継承しない |
| リンカスクリプト | `esp32p4_gcov.ld` を `LDFLAGS` の**先頭**に `-T` で足す．元の `esp32p4_l2mem.ld` は書き換えない (`INSERT AFTER .rodata`) |
| マージ関数 | `gcov_merge_stub.c` (中身の無い `__gcov_merge_add` / `__gcov_merge_ior`) を常にリンクする |
| ダンプ (任意) | `GCOV_UART_DUMP=true` で `gcov_dump_esp32p4.c` と `-lgcov` (取り込まれるのは `_gcov_info_to_gcda.o` だけ) を足す |

| 変数 | 既定値 | 用途 |
|---|---|---|
| `GCOV_FLAGS` | `--coverage -fprofile-info-section` | 条件カバレッジは `-fcondition-coverage` を足す．パスカバレッジ (`-fpath-coverage`) は GCC 15 からで，このツールチェーンには無い |
| `GCOV_OBJS` | ATK2 のカーネル側 | 計装するオブジェクト |
| `GCOV_CFLAGS_VAR` | `KERNEL_CFLAGS` | 計装オプションを足す変数の名前 |
| `GCOV_UART_DUMP` | 空 | `true` で USB-Serial/JTAG ダンプをリンク (アプリから `gcov_dump()` を呼ぶ) |
| `GCOV_DUMP_ORDER` | `Os_Lcfg.timestamp $(OBJDIR)` | ダンプ・スタブのオブジェクトの order-only 前提 |

計装の有無や `GCOV_FLAGS` を変えたら `make clean` してから作り直す．

### 2.1 RH850 版との違い (ハマりどころ)

- **libgcov をそのまま `-lgcov` するとリンクできない．** ESP-IDF の
  ツールチェーンの `libgcov.a` はファイル出力付きで作られていて，
  `__gcov_merge_add` が `__gcov_read_counter` 経由で `_gcov.o` を引き込み，
  `_gcov.o` が `fopen`・`malloc`・`getenv` などを参照する (`-nostdlib` では
  未定義)．ベアメタルではマージは行わず，`__gcov_info_to_gcda()` も
  マージ関数を呼ばない (ポインタが NULL かどうかだけを見る) ので，
  空の定義 (`gcov_merge_stub.c`) を先にリンクして `_gcov.o` を引き込ませない．
  `_gcov_info_to_gcda.o` が要るのは `abort` と `strlen` だけで，
  `gcov_dump_esp32p4.c` が両方を定義している (`strlen` は弱い定義)．
- **リンカスクリプトは INSERT で足す．** GNU ld は INSERT を含む
  スクリプトを**先に**渡さないと `.rodata not found for insert` で止まる
  (実測: 逆順で再現)．先に渡すスクリプトの中では，後のスクリプトで
  宣言されるリージョン (`> sram_low`) を書くと「not declared」と
  「redeclaration」の警告が出るので書かず，置かれた場所を `ASSERT` で
  確かめている (わざと `INSERT AFTER .data` にすると止まることを確認)．
- **.gcda のパスは絶対パス**で ELF に入る (`-o objs/x.o` でも
  `<build ディレクトリ>/objs/x.gcda`)．別の場所に書き出すときは
  `gcov_from_mem.py --outdir` / `gcov_extract.py --prefix-map` を使う．

## 3. カウンタの取り出し方は 2 通り

| | 3.1 OpenOCD | 3.2 USB-Serial/JTAG |
|---|---|---|
| ターゲット側のコード | 不要 | `gcov_dump()` とその呼び出し |
| 必要なもの | OpenOCD (Espressif 版) | シリアル端末 |
| ターゲットの状態 | 読む間だけ止める (`--halt`) | 動かしたまま出せる (出力中は割込み禁止) |
| 速さ | 約 23KB/s (既定設定，6 章) | 試験プログラムの約 1.2KB の応答が 50ms 以内 (ATK2 の .gcda は計 7.6KB で，16 進にすると約 2 倍) |

同じ瞬間の 2 経路の .gcda はバイト単位で一致した (5 章)．

### 3.1 OpenOCD で読む (gcov_from_mem.py --openocd)

OpenOCD を起動する．ボードを 2 台以上つないでいるときは，**アダプタの
シリアル番号 (= USB-Serial/JTAG の MAC アドレス)** で 1 台に絞る．
`udevadm info -q property -n /dev/ttyACM1 | grep ID_SERIAL_SHORT` で分かる．

```sh
OCD=$HOME/.espressif/tools/openocd-esp32/v0.12.0-esp32-20260424/openocd-esp32
$OCD/bin/openocd -s $OCD/share/openocd/scripts \
    -c "gdb port 3433" -c "telnet port 4544" -c "tcl port 6766" \
    -f board/esp32p4-builtin.cfg \
    -c "adapter serial 30:ED:A0:EA:95:48" \
    -c "adapter usb location 1-1.2"
```

- `adapter serial` も `adapter usb location` も効く (6 章で確かめた)．
  `location` を付けると，ほかのボードは開きもしない．`location` は
  つなぎ直すと変わるので，`serial` だけでもよい．
- 既定のポート (3333 / 4444 / 6666) をほかの OpenOCD が使っているかも
  しれないので，2 台目は番号をずらす．
- 接続しただけではターゲットは止まらない (`curstate` は `running`)．

接続先が意図したチップか，JTAG 経由で eFuse の MAC を読んで確かめる
(`0x5012D044` から 2 語．下の例は 30:ED:A0:EA:95:48)．

```
> read_memory 0x5012D044 32 2
0xa0ea9548 0x30ed
```

カウンタを読んで .gcda を作る．

```sh
python3 utils/gcov/gcov_from_mem.py --elf gcov_test --range
python3 utils/gcov/gcov_from_mem.py --elf gcov_test --openocd localhost:6766 --halt
```

- `--halt` は読む間だけ止めて，止める前に動いていれば再開する
  (エラーで止まっても再開する)．止めずに読むこともできる (既定の
  メモリアクセスはシステムバス経由で，動作中でも読める) が，読む間に
  カウンタが変わる．
- 読む前に，ターゲット上の `.gcov_info` の表と各 `gcov_info` の
  version・stamp・checksum を ELF と照合し，違えば止まる．stamp は
  コンパイルごとに変わるので，同じソースから作り直した ELF でも止まる
  (実測)．省くなら `--no-verify`．
- カウンタ領域 (`--range`) は ELF から求めた最小〜最大番地で，ほかの
  `.bss` が間に混ざる (読むだけなので害は無い)．

### 3.2 USB-Serial/JTAG に流す (gcov_dump_esp32p4.c + gcov_extract.py)

`GCOV_UART_DUMP=true` でビルドし，アプリから `gcov_dump()` を呼ぶ．
mstatus.MIE を 0 にしてから全ファイル分の .gcda を RH850 版と同じ形式の
16 進で EP1 に流し，呼ぶ前の MIE に戻して返る．

```sh
fuser /dev/ttyACM1          # 読み手が居ないことを確かめてから開く
# ログを取りながらダンプのコマンドを送る (試験プログラムなら G)
python3 utils/gcov/gcov_extract.py usj.log --prefix-map $PWD/objs=$PWD/out
```

- 送信は 64 バイトの FIFO が埋まるか改行ごとに `WR_DONE` で送り出す
  (`esp32p4_usj_putc()` は 1 文字ごとに送り出す)．
- PC 側がポートを開いていないと FIFO が空かないので，待つ回数に上限を置き，
  超えた文字は捨てて `gcov_dump_dropped` に数える．`gcov_extract.py` は
  ファイルごとに長さと総和を照合し，1 文字でも欠けると止まる
  (16 進を 1 文字書き換えたログで止まることを確認)．
- ポートは既定の DTR/RTS (両方 1) のまま開いた．pyserial で両方を 0 に
  指定して開くと，DTR，RTS の順に設定されるので RTS=1・DTR=0 の状態を
  一瞬経由し，USB-Serial/JTAG のリセット条件 (esptool のリセットと同じ
  信号) に当たるおそれがある (推測．試していない)．

## 4. レポート

build ディレクトリで実行する (ソースは相対パスで記録されている)．

```sh
riscv32-esp-elf-gcov -b -c -f -o objs objs/*.gcno     # -g で条件カバレッジ
```

試験プログラムの build ディレクトリでは `make report` で `gcov_out/` に出る．

## 5. 試験プログラムでの確認 (2026-12-05〜06，実機 2 台目)

試験プログラムは `target/m5stamp_esp32p4_gcc/gcov_test/`，build ディレクトリは
`obj/obj_m5stamp_esp32p4_gcov_test/`．

- `gcov_test_cov.c` / `gcov_test_cov2.c` だけを計装する．複合条件
  `(a > 0 && b > 0) || c == 7`，ループ，呼ばれない関数，1ms 周期の割込みから
  呼ぶ関数，switch 文を持つ．
- `gcov_test_main.c` は計装しない．USB-Serial/JTAG から 1 文字ずつコマンドを
  受けて計装した関数を指定回数呼び，呼んだ回数を計装とは別に数える．
  コマンド待ちの間は計測値が変わらない (割込みから呼ぶ `cov_tick()` を
  除く．`t` で止められる)．
- `G` で `gcov_dump()` を呼び，割込み禁止のまま `R` を待つ．その間に
  OpenOCD で読めば，2 経路の .gcda が同じ瞬間のものになる．

```sh
cd obj/obj_m5stamp_esp32p4_gcov_test
make ESPTOOL=esptool                         # 条件も: GCOV_FLAGS='... -fcondition-coverage'
make flash PORT=/dev/ttyACM1 ESPTOOL=esptool
# OpenOCD を起動してから (3.1 節)
python3 ../../target/m5stamp_esp32p4_gcc/gcov_test/gcov_test_compare.py \
    --port /dev/ttyACM1 --openocd localhost:6766 --out cmp 5a 12b 0c 1c 1c 7c
```

`gcov_test_compare.py` はコマンドを送り，`G` で止めた瞬間を 2 経路で読み，
ファイルごとにバイト数を出してから比べる (全部一致で終了コード 0)．

### 結果

| 確認 | 結果 |
|---|---|
| 2 経路の一致 (行・分岐) | 2 ファイル (204 / 64 バイト) とも一致．0 でないカウンタ 10 / 13 語 |
| 2 経路の一致 (条件も) | 2 ファイル (300 / 64 バイト) とも一致．0 でないカウンタ 18 / 23 語．別の瞬間 (`R` の後に `3a 3c t G`) でも一致 |
| 比較が差を検出するか | `R` で再開してから読み直すと `cov_tick` の分だけ違う．別ビルドの ELF を渡すと 2 ファイルとも DIFFERENT (終了コード 1) |
| gcov の回数 | `5a 12b 0c 1c 1c 7c` の後: `cov_classify` 5 回 (真 3)，`cov_loop` 1 回 (ループ 12，カウント 4)，`cov_switch` 4 回，`cov_never` 0 回．`cov_tick` は計装と別に数えた回数 (7261) と一致 |
| 回数を変えると変わるか | 続けて `3a 3c` を送ると `cov_classify` 8 回，`cov_switch` 5 回で default の枝が初めて 1 |
| 条件カバレッジ (`-g`) | `cov_classify` の 3 項は 6/6 (4 通りの引数を回すため)，`cov_never` は 0/2 |
| GCC の版の判定 | ELF の version 語を GCC 12 (`B22*`) に書き換えると「未対応」で止まる．16 (`B62*`) に書き換えると構造を読み違えて止まる |
| RH850 を壊していないか | 5.1 節 |

`-Os` では `cov_switch` の switch が表引きになり，case ごとの行が出ない
(分岐は「3 未満か」の 2 本だけ)．最適化後の形を測っていることに注意．

### 5.1 RH850 の使い方を壊していないことの確認

PC 側の 2 つのスクリプトの本体を `utils/gcov/` へ移し，
`arch/v850_gcc/gcov/gcov_from_mem.py` / `gcov_extract.py` は本体を呼ぶだけの
入口にした．従来のコマンド (`python3 arch/v850_gcc/gcov/gcov_from_mem.py ...`)
はそのまま使える．確かめたこと (2026-12-06):

- `obj/obj_hsbrh850f1k_gcc_cov` を GCC 16.2 でビルドし (`Makefile.gcov` は無変更)，
  乱数で作った 10,560 バイトのカウンタ領域から，**移動前のスクリプト**・
  入口・本体の 3 通りで .gcda を作った．16 ファイルとも一致
  (`diff -r`)．カウンタ領域の 1 バイトを変えると 1 ファイルが違うことも確認．
  版の判定は `'B62*' (GCC 16, 10 counter kinds)`．
- `gcov_extract.py` も，移動前と入口とで同じ .gcda を出した (P4 のログで確認)．

## 6. OpenOCD の運用上の注意 (実測)

OpenOCD は Espressif 版 v0.12.0-esp32-20260424，`board/esp32p4-builtin.cfg`．

| 項目 | 結果 |
|---|---|
| 2 台同時接続での指定 | `adapter serial <MAC>` と `adapter usb location 1-1.2` の両方が効く．location を正しく serial を偽にすると「No device matches the serial string」で失敗，serial を正しく location を偽にすると「could not find or open device」で失敗．どちらも他方のボードへはつながらない |
| つながった先の確認 | JTAG で eFuse の MAC (`0x5012D044`) を読むと `0xa0ea9548 0x30ed` (= 30:ED:A0:EA:95:48) |
| コンソールとの同時使用 | 同時に使える．OpenOCD 接続中もコマンド送受信，`gcov_dump()` の受信，esptool での書き込みができた．書き込み時のリセットを OpenOCD は「Hart unexpectedly reset」と表示し，そのまま使い続けられた |
| halt 中のコンソール | halt 中に送った文字は失われず，resume 後に処理されて応答が来た |
| halt 中の SYSTIMER | 止まらない．5.06 秒 halt すると，SYSTIMER は PC の時計と同じだけ (5,177ms / 5,174ms) 進んだ |
| halt 中の割込み | 入らず，後から追いつかない．上の 5.17 秒で 1ms 周期の割込みは 108 回だけ (halt していない約 0.12 秒分)．ATK2 では，halt を挟むとハードウェアカウンタ (SYSTIMER) だけが進み，周期の処理が飛ぶ |
| halt で WDT が止まる | OpenOCD は halt のたびに TG0/TG1/RTC/スーパー WDT を止める (`esp_common.cfg` の halted イベントから `esp32p4.cfg` の `esp32p4_wdt_disable` を呼ぶ)．メモリアクセス方式を abstract だけにしたとき，halt のたびにこの処理が失敗したログ (`Execution of event halted failed: esp32p4.cfg:43`) が出たので，実際に halt で走っている．WDT の振る舞いを試すときは OpenOCD で halt しないこと．WDT の値が変わるところは実測していない |
| 読み出し速度 (既定) | 停止中，32bit 単位で 10KB 0.44 秒，100KB 4.3 秒 (約 23KB/s)．`dump_image` も同じ速さで，内容は `read_memory` と一致 |
| 読み出し速度 (progbuf) | `riscv set_mem_access progbuf` にすると停止中 10KB 0.10 秒，100KB 1.1 秒 (約 93KB/s)．動作中は読めない．使い終わったら既定 (`sysbus progbuf abstract`) に戻す |
| キャッシュとの整合 | 停止中にシステムバス経由と progbuf 経由で読んだカウンタ領域は 5 回とも一致 (毎回 `cov_tick` のカウンタが進んでいる状態で)．2 経路の一致 (5 章) も既定 (システムバス) で得た |

## 7. ATK2 に当てる

フェーズ 3 の ATK2 (`obj/obj_m5stamp_esp32p4/`，コミット 730ebf9) の
build ディレクトリの写しで確かめた手順．

1. build ディレクトリを写し (例: `obj/obj_m5stamp_esp32p4_cov/`)，
   `Makefile` の末尾に `include $(SRCDIR)/arch/riscv_gcc/gcov/Makefile.gcov` を足す．
2. `make` → `make flash PORT=...`．計装されるのはカーネル側 18 ファイル
   (kernel/，prc_config，chip_config，esp32p4_usj，esp32p4_intc，target_config，
   target_hw_counter)．`cfg1_out.o`・sysmod・sample1 は計装しない．
3. OpenOCD を起動し (3.1 節)，止めて読む:
   `python3 ../../utils/gcov/gcov_from_mem.py --elf atk2-sc1 --openocd localhost:6766 --halt`
4. `riscv32-esp-elf-gcov -b -o objs objs/*.gcno` でレポート．
5. USB-Serial/JTAG で取り出すなら `make GCOV_UART_DUMP=true` で作り，
   アプリから `gcov_dump()` を呼ぶ (呼び出しは自分で足す．リンクできる
   ことまでは確認した)．

実機 (2 台目) で `-O2`・行と分岐の計装版を動かした結果 (2026-12-06):
起動してバナーが出て，sample1 に `1 a z z` を送る前後で読んだ回数の差は
`ActivateTask` 1，`GetTaskID` 2，受信割込みの `ISRMainRxHwSerialInt` 4
(送った文字数)．送っていない `GetTaskState`・`TerminateTask`・`SetEvent` は 0，
`StartOS` は 1 のまま．

## 8. 容量: L2MEM のロード領域 (179KB) に収まるか

ブートローダがコピーできるのは `0x4FF00000`〜`0x4FF2CBD0` (183,248 バイト)
で，text・rodata・`.gcov_info`・data がここに入る．カウンタは `.bss`
(sram_high 384KB) に入る．

### 8.1 ATK2 sample1 の実測 (riscv32-esp-elf GCC 14.2，カーネル側 18 ファイルを計装)

「ロード」= text + rodata + `.gcov_info` + data．`-Os` は ATK2 側が
`memcpy` 未定義でリンクできないため (8.3 節)，測定用に `memcpy` を足した．
`-O0` の条件カバレッジはあふれるので `--noinhibit-exec` で大きさだけ出した．

| 最適化 | 計装 | text | rodata | data | ロード | 使用率 | bss |
|---|---|---:|---:|---:|---:|---:|---:|
| -O0 | なし | 36,740 | 8,468 | 224 | 45,432 | 25% | 11,184 |
| -O0 | 行・分岐 | 87,492 | 10,140 | 7,232 | 104,936 | 57% | 19,360 |
| -O0 | +条件 | 212,036 | 10,156 | 8,896 | **231,160** | **126% (47,936 超過)** | 24,768 |
| -Os | なし | 20,968 | 6,892 | 0 | 27,860 | 15% | 11,168 |
| -Os | 行・分岐 | 39,400 | 8,564 | 6,224 | 54,260 | 30% | 18,640 |
| -Os | +条件 | 46,696 | 8,580 | 7,680 | 63,028 | 34% | 24,032 |
| -O2 (既定) | なし | 28,104 | 8,332 | 0 | 36,436 | 20% | 11,168 |
| -O2 | 行・分岐 | 53,192 | 10,004 | 5,328 | 68,596 | 37% | 18,160 |
| -O2 | +条件 | 58,312 | 10,020 | 6,528 | 74,932 | 41% | 23,456 |

計装の単位あたりの増分 (上の表と，ELF の `gcov_info` から数えた関数・
カウンタの数，gcov が数えた分岐の数から割り算した値):

| | -O0 | -Os | -O2 |
|---|---:|---:|---:|
| 計装した関数 / 辺カウンタ / 分岐 (gcov の Branches) | 209 / 1,020 / 729 | 181 / 931 / 755 | 149 / 874 / 859 |
| text 増分 / 辺カウンタ | 49.8 B | 19.8 B | 28.7 B |
| text 増分 / 分岐 | 69.6 B | 24.4 B | 29.2 B |
| 条件カウンタ (条件 1 つに 2 個) | 676 | 674 | 662 |
| text 増分 / 条件カウンタ | **184 B** | 10.8 B | 7.7 B |
| data / 関数 (`gcov_fn_info` 24 B + 表 4 B．条件ありで +8 B) | 28 B | 28 B | 28 B |
| data / ファイル (`gcov_info` 64 B) と rodata / ファイル (絶対パスのファイル名) | 64 B / 約 93 B | 同 | 同 |
| bss / カウンタ | 8 B | 8 B | 8 B |

64 ビットのカウンタを RV32 で足すので，辺カウンタ 1 個が最適化ありでも
20〜29 バイトになる．`-O0` で条件カバレッジを付けると，条件 1 つあたり
約 370 バイト増える．

参考: RH850 (`-O0`) は行・分岐で text 210KB，条件・パス込みで 427KB だった．

### 8.2 見立て

- sample1 はカーネルのほぼ全部をリンクしている．`libkernel.a` の全
  オブジェクトの text の合計 (リンクで捨てられる関数も含む上限) は `-O0` で，
  計装なし 30,854，行・分岐 84,316，条件込み 216,988 バイト．アプリを
  変えても，カーネル側の計装コードはこの上限を超えない．
- **行・分岐はどの最適化でも収まる** (`-O0` で 57%)．
- **条件カバレッジは `-Os` / `-O2` なら収まる** (34% / 41%) が，**`-O0` では
  収まらない** (カーネル側の計装済み text だけで 217KB)．
- カウンタ (`.bss`) は条件込みでも 14KB 程度で，sram_high に十分入る．

### 8.3 収まらないときの対策

| 対策 | 効果 | 確度 |
|---|---|---|
| `-Os` / `-O2` で計装する | `-O0` 条件込み 231KB → 63KB / 75KB | 実測 (8.1 節) |
| 計装するファイルを 2 回のビルドに分け，結果を合わせる | ファイルごとの .gcno/.gcda は独立なので，そのまま集めればよい．`-O0` 条件込みでも半分ずつなら約 140KB の見込み | 推測 (計算のみ) |
| 計装したテキストをフラッシュ (XIP) に置く | 試験プログラムで，計装した関数を `.flash.pad` (2 本目のフラッシュのセグメント，0x40010020〜) に置いて実機で動き，2 経路の .gcda も一致した．factory パーティションは 1MB．キャッシュ経由の実行になるので時間の振る舞いは変わる | 実測 (試験プログラムのみ．ATK2 では未確認) |
| `gcov_info`・`gcov_fn_info`・ファイル名を実機に載せない | OpenOCD だけで読むなら実行時に要らない (ELF にあればよい)．`-O2` で data 5.3KB + rodata 約 1.7KB．USB ダンプ (3.2 節) は使えなくなる | 未実装 |
| ファイル名を短くする (`-fprofile-prefix-map` 等) | 1 ファイル約 90 バイト | 未確認 |

**ATK2 側の注意**: `-Os` でビルドすると `kernel/task.c` の構造体コピーが
`memcpy` の呼び出しになり，`-nostdlib` なので未定義でリンクに失敗する
(計装と無関係．フェーズ 3 のコミット 730ebf9 で確認)．

## 9. 既知の制約・未確認

- GCC は ESP-IDF の riscv32-esp-elf esp-14.2.0_20260121 (14.2) でだけ確認した．
  `gcov_from_mem.py` は GCC 13〜16 の構造に対応する (15 は未確認)．
- パスカバレッジは GCC 15 からで使えない．値プロファイル (topn など) には
  `gcov_from_mem.py` が対応していない (エラーで止まる)．
- `gcov_dump()` を ATK2 から呼んだのは終了時 (`target_exit()`) だけ (フェーズ 5．
  `arch/riscv_gcc/esp32p4/coverage/README.md` 2.3 節．OpenOCD で読んだ .gcda と一致)．
- ATK2 を `-O0` で計装して実機で動かしたことは無い (スタックが足りるかは未確認．
  RH850 では増やす必要があった)．
- 長時間の運転 (カウンタの桁あふれ，OpenOCD の長時間接続) は試していない．

## 10. ファイル

| ファイル | 役割 |
|---|---|
| `Makefile.gcov` | 計装・リンカスクリプトの追加・スタブとダンプのリンク |
| `esp32p4_gcov.ld` | `.gcov_info` を `.rodata` の直後に集める追加スクリプト (INSERT) |
| `gcov_merge_stub.c` | libgcov のマージ関数の代わり (空) |
| `gcov_dump_esp32p4.c` | ターゲット側: .gcda を 16 進で USB-Serial/JTAG に流す (任意) |
| `../../../utils/gcov/gcov_from_mem.py` | ELF + カウンタ領域から .gcda を生成 (OpenOCD / CS+ MCP から直接読める．RH850 と共用) |
| `../../../utils/gcov/gcov_extract.py` | ダンプのログから .gcda を復元 (RH850 と共用) |
| `target/m5stamp_esp32p4_gcc/gcov_test/` | 試験プログラムと 2 経路の比較スクリプト |
| `obj/obj_m5stamp_esp32p4_gcov_test/` | 試験プログラムの build ディレクトリ |

最終更新: 2026-12-06
