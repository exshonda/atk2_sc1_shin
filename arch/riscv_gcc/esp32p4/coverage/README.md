# ESP32-P4 で ATK2 のカバレッジを取る（C は gcov，アセンブリはトレース）

M5Stamp P4（ESP32-P4 rev v1.3）の実機で ATK2 を動かし，

- **C の部分**（`kernel/`，`arch/riscv_gcc/` と `target/` の C）は GCC の gcov 計装で
  行・分岐・条件（MC/DC）を，
- **アセンブリの部分**（`arch/riscv_gcc/common/` の `start.S` と `prc_support.S`）は
  CPU のトレースエンコーダ（TRACE0）で命令を

測り，1 つのレポートにまとめる仕組み．複数回の実行（書き込み直しを含む）の結果を
足し合わせられる．フェーズ 5（2026-12-06）で sample1 を使って実機確認した．

ハードウェアの事実（実測）は [`doc/esp32p4_notes.md`](../../../../doc/esp32p4_notes.md) の
6 章（トレースエンコーダ），12 章（OpenOCD），13 章（gcov），14 章（このカバレッジ）．
gcov の仕組みそのものは [`arch/riscv_gcc/gcov/README.md`](../../gcov/README.md)．

## 1. 全体の流れ

```
make（Makefile.cov）            C を計装，トレースの書き込み先を確保，アセンブリの命令一覧（.lst）
        │
make flash（esptool）           書き込み
        │
utils/esp32p4/cov_run.py        1 回の実行（OpenOCD とシリアルを使う）
  ├ OpenOCD で reset halt → _start で止める（ハードウェアブレークポイント）
  ├ トレースを OpenOCD から設定して開始（ループモード，アドレスのフィルタ = アセンブリの範囲）
  ├ 再開．動作中にトレースのバッファを OpenOCD で追いかけて読む（別スレッド）
  ├ スクリプトどおりにシリアルへコマンドを送る
  └ 止める → トレースの残りと gcov のカウンタを読む（同じ瞬間）→ 再開
        │
        ▼  実行ディレクトリ（ELF, .lst, .gcno, .gcda, trace.bin, serial.log, run.json）
utils/coverage/cov_report.py    1 個以上の実行ディレクトリ → レポート（足し合わせ）
```

**ターゲット側にカバレッジ用のコードは要らない**（トレースの設定・開始・停止・
読み出しも，gcov のカウンタの読み出しも OpenOCD で行う）．カーネル共通部も
変更していない．USB-Serial/JTAG へ .gcda を流す経路（保険）だけはターゲット側の
コード（`gcov_dump()`）を使う（2.3 節）．

## 2. ビルド

build ディレクトリの Makefile の**末尾**で読む．

```make
include $(SRCDIR)/arch/riscv_gcc/esp32p4/coverage/Makefile.cov
```

sample1 用は `obj/obj_m5stamp_esp32p4_cov/`（`obj/obj_m5stamp_esp32p4/Makefile` を
読んでから上の 1 行を読むだけ）．

```sh
cd obj/obj_m5stamp_esp32p4_cov
make                              # atk2-sc1, atk2-sc1_flash.bin, atk2-sc1.lst
make flash PORT=/dev/ttyACM1
```

| 変数 | 既定値 | 内容 |
|---|---|---|
| `COV_GCOV_FLAGS` | `--coverage -fprofile-info-section -fcondition-coverage` | 計装（行・分岐・条件） |
| `COV_RANDOM_SEED` | `atk2-cov` | `-frandom-seed` に渡す．空にすると付けない（2.2 節） |
| `COV_DUMP_AT_EXIT` | 空 | `true` で `target_exit()` から `gcov_dump()` を呼ぶ（2.3 節） |
| `GCOV_OBJS` | カーネル側（`arch/riscv_gcc/gcov/Makefile.gcov`） | 計装するオブジェクト |

Makefile.cov がすること:

- `arch/riscv_gcc/gcov/Makefile.gcov` を読む（計装，`.gcov_info` を集める
  リンカスクリプト，`__gcov_merge_add` の空定義）．
- `esp32p4_trace_buf.ld` を元のリンカスクリプトの**後**に読み，`.stack` の後ろから
  sram_high の終わり（`0x4FFA0000`，L2 キャッシュの手前）までをトレースの
  書き込み先 `.trace_buf`（NOLOAD）にする．範囲は `__trace_buf_start` /
  `__trace_buf_end` として ELF に残り，PC 側はそれを読む．`.bss` のゼロ埋めの
  範囲に入らず，CPU も触らない（キャッシュとの不整合が起きない）．
- `atk2-sc1.lst`（`objdump -d -l` の `[__asm_text_start, __asm_text_end)`）を作る．
  レポートがアセンブリの命令一覧と行番号に使う．

チップ依存部のリンカスクリプト（`esp32p4_l2mem.ld`）は，`.text` の先頭に
`.text.start` とプロセッサ依存部の `.text.prc_asm.*`（`prc_support.S`）をまとめ，
`__asm_text_start` / `__asm_text_end` で囲む（フェーズ 5 で変更．通常のビルドにも
効くが，並び順が変わるだけ）．この範囲をトレースのアドレスのフィルタにする．

### 2.1 最適化と計装の種類の選び方

**`-O2`（build ディレクトリの既定のまま）で，行・分岐・条件を計装する．**

| 理由 | 根拠 |
|---|---|
| 通常のビルドと同じ最適化の形を測る（`-O0` で測ると，出荷するコードと分岐の形が違う） | — |
| L2MEM のロード領域（183,248 バイト）に収まる．sample1 で text 58,350 + rodata 10,164 + `.gcov_info` 72 + data 6,528 = 75,114 バイト（41%．計装なしは 36,434 バイト = 20%） | 実測（`size -A`） |
| `.bss` 23,456 + スタック 8,192 の後に，トレースの書き込み先 360,448 バイトが取れる | 実測（`nm`） |
| `-O0` の条件込みはロード領域をあふれる（231KB） | `arch/riscv_gcc/gcov/README.md` 8 章 |
| `-Os` は，計装と無関係に `kernel/task.c` の構造体コピーが `memcpy` になり，`-nostdlib` でリンクできない | 同上．フェーズ 3 |

`-Os` で測りたい場合は，**カーネル共通部は変えずに**ターゲット依存部（またはテストの
アプリケーション側）で `memcpy` を定義する必要がある（未実装．`-O2` で足りるので
入れていない）．`-O0` で測りたい場合は条件カバレッジ（`-fcondition-coverage`）を
外すか，計装するファイルを 2 回のビルドに分けて結果を足す（5 章の仕組みで足せる）．

### 2.2 `-frandom-seed` を固定する理由

既定では `.gcno`（と `.o`）に入る stamp がコンパイルのたびに変わる．
`-frandom-seed=<文字列>` を付けると stamp は `0xffffffff` に固定され，**同じソース・
同じオプション・同じ出力パスなら `.o` と `.gcno` がバイト単位で一致する**
（`kernel/task.c` を 2 回ずつコンパイルして確認．付けないと `.gcno` の 9 バイト目から
違う）．build ディレクトリが違っても，`.gcno` の違いは作業ディレクトリ（cwd）の
記録だけになる（5 章）．

stamp が固定なので，「別のビルドの ELF を読んでしまう」誤りは stamp では
見分けられない．`gcov_from_mem.py` は ELF とターゲットの `.gcov_info` の表・
`gcov_info` の中身（チェックサムを含む）を照合し，`trace_ocd.py` はアセンブリの
範囲の命令を ELF と照合してから読む．

### 2.3 保険: USB-Serial/JTAG へのダンプ（`COV_DUMP_AT_EXIT=true`）

OpenOCD が使えないとき用．`gcov_dump_esp32p4.c` をリンクし，`target_exit()`
（ShutdownOS の最後）で，`chip_terminate()` / `prc_terminate()` の後に `gcov_dump()` を
呼ぶ（その後は計装したコードを通らない）．`serial.raw` を
`utils/gcov/gcov_extract.py` に渡すと .gcda に戻る．

実機確認（2026-12-06）: `q` で終了させた直後に OpenOCD で読んだ .gcda と，ダンプから
戻した .gcda が **18 ファイルともバイト単位で一致**（別の実行の .gcda と比べると
17 ファイルが違う）．ShutdownOS を呼ばない実行ではダンプは出ない．

## 3. 1 回の実行（`utils/esp32p4/cov_run.py`）

### 3.1 OpenOCD を起動しておく

```sh
OCD=$HOME/.espressif/tools/openocd-esp32/v0.12.0-esp32-20260424/openocd-esp32
$OCD/bin/openocd -s $OCD/share/openocd/scripts \
    -c "gdb port 3433" -c "telnet port 4544" -c "tcl port 6766" \
    -f board/esp32p4-builtin.cfg \
    -c "adapter serial 30:ED:A0:EA:95:48" -c "adapter usb location 1-1.2"
```

- 2 台以上つないでいるときは `adapter serial`（= MAC）で 1 台に絞り，ポートを既定から
  ずらす（`arch/riscv_gcc/gcov/README.md` 3.1 節）．起動したら
  `Listening on port 6766` が出たことを確かめる（**同じポートの古い OpenOCD が
  残っていると，新しい方は bind に失敗して終わり，古い方に話しかけ続ける**．
  2026-12-06 にこれで別の設定の OpenOCD を使い続けた）．
- `-c "set ESP_ONLYCPU 1"`（core1 を扱わない設定）は使わない．この設定の下で
  トレースが書き込みを始めない状態になった（`doc/esp32p4_notes.md` 14.4 節）．

### 3.2 実行する

```sh
python3 utils/esp32p4/cov_run.py --build obj/obj_m5stamp_esp32p4_cov \
    --port /dev/ttyACM1 --usb-serial 30:ED:A0:EA:95:48 --openocd localhost:6766 \
    --script arch/riscv_gcc/esp32p4/coverage/sample1_full.txt --out runs/full
```

- 前提の確認: ポートの USB シリアル番号（udev の `ID_SERIAL_SHORT`）と OpenOCD で
  読んだ eFuse の MAC が `--usb-serial` と同じこと，ポートを他のプロセスが開いて
  いないこと（`fuser`），ターゲットのアセンブリの範囲の命令が ELF と同じこと．
- リセットは OpenOCD の `reset halt`（USB は再接続されないので，ROM のバナーから
  ログに残る）．`_start` にハードウェアブレークポイントを置いて止め，トレースを
  設定・開始してから再開する．**スタートアップの最初の命令から測れる**
  （`.bss` のゼロ埋めのループが `.bss` の語数ちょうど回る: 5,864 回 = 23,456 / 4）．
- `--no-trace` でトレースを取らない（比較用）．gcov は取る．
- 止めた時点（gcov を読む直前）の `pc`，`mtvec`，`mcause`，`mepc`，`mtval`，`mstatus` を
  `run.json` の `halt_regs` に残す．`--peek sym1,sym2` で指定した変数（ELF のシンボル）を
  1 語ずつ読んで `halt_mem` に残す（戻らない経路の判定用．exc_test が使う）．
- 実行ディレクトリに，結果の解析に要るものをすべて写す（ELF，.lst，.gcno）．
  build ディレクトリを作り直しても後から解析できる．

スクリプトの書式（1 行 1 命令，`#` 以降は注釈）:

| 命令 | 意味 |
|---|---|
| `cmd <文字列>` | プロンプト（既定 `Input Command:`）を待ってから 1 文字送る，を文字ごとに繰り返す |
| `send <文字列>` | すぐ送る（`\r` `\n` `\xHH`） |
| `wait <正規表現> [秒]` | その行が来るまで待つ |
| `sleep <秒>` / `mark <名前>` | 待つ / run.json に時刻を記録 |

sample1 用のスクリプトはこのディレクトリの `sample1_*.txt`（`full`: ShutdownOS の前まで
一通り，`idle`: タスクを起動しない・CPU 例外を起こさない，`part1` / `part2`: 合算の
確認用に分けたもの，`timing`: 周期の精度）．

### 3.3 トレースの設定と読み出し（`utils/esp32p4/trace_ocd.py`）

| 項目 | 設定 |
|---|---|
| 書き込み先 | `__trace_buf_start` 〜 `__trace_buf_end`（352KB）．`END_ADDR` は `__trace_buf_end - 4`（END の 1 語にも書くため） |
| モード | ループモード．定期同期なし（追いかけて全部読むので要らない．フィルタの範囲に入るたびに同期パケットが出る） |
| フィルタ | アドレス範囲 `[__asm_text_start, __asm_text_end)`（`FILTER_CONTROL`=3，`COMPARATOR_CONTROL`=`0x10814`） |
| 読み出し | 0.5 秒ごとに `MEM_CURRENT_ADDR` を読み，前回からの分をシステムバス経由で読む（動作中に読める．キャッシュを通らない） |
| エンコーダのリセット | 設定の前に `RST_EN_CORETRACE0` を立てて戻す（チップのリセットでは初期化されない．14.4 節） |
| 詰まりの検出 | 開始の 1 秒後に書き込み位置が進まず FIFO が空でなければ止める（`trace_ocd.py chip-reset` で復旧） |

あふれの扱いは実測で決めた（14.3 節）: アセンブリの範囲に絞っても sample1 は
**8〜17KB/s** を出し，352KB は 20〜40 秒で一周する．「満ちたら止めて吐き出す」は
止めている間の実行を失い，ループモードだけでは最後の 352KB しか残らない．
OpenOCD のシステムバス読み出しは約 23〜33KB/s で生成より速いので，**ループモードで
動作中に追いかけて読み，1 本の列につなぐ**方式にした．1 回のポーリングで進んだ量の
最大は 31KB（環の 9%）．取りこぼしは index の連番で検出する（欠番があれば次の同期から
読み直し，レポートに「欠番」として出る）．

単体でも使える（AKTSP などに組み込むとき）:

```sh
T="python3 utils/esp32p4/trace_ocd.py --openocd localhost:6766 --elf atk2-sc1 --expect-mac 30:ED:A0:EA:95:48"
$T stream --arm --out run/trace &    # リセットして _start から．SIGINT/SIGTERM で止めて残りを読む
...（テストを動かす）...
kill -INT %1; wait
$T chip-reset                         # エンコーダが詰まったときだけ（RWDT でチップ全体をリセット）
```

## 4. レポート（`utils/coverage/cov_report.py`）

```sh
python3 utils/coverage/cov_report.py --out report runs/full            # 1 回
python3 utils/coverage/cov_report.py --out report runs/a runs/b ...    # 足し合わせ
```

| 出力 | 中身 |
|---|---|
| `summary.txt` / `index.html` | ファイルごとの表．C: 行・分岐（1 回以上通った枝）・条件（満たした結果）・関数．アセンブリ: 命令 |
| `c/<ソース>.txt` | C の注釈つきソース（足し合わせた後の値．書式は `gcov -b -c -g` に準じる） |
| `asm/<ソース>.txt` | アセンブリの注釈つきソース（行ごとの実行回数）と命令ごとの一覧（アドレス，関数 + オフセット，回数） |
| `gcov/<翻訳単位>.<ハッシュ>.gcov` | `riscv32-esp-elf-gcov -b -c -g` 自身の出力（5 章の組ごと） |
| `uncovered.txt` | 未実行の行・関数・通らなかった分岐・満たされなかった条件（実行した行のもの）・未実行の行にある分岐と条件の件数・未実行の命令（連続する命令はまとめる） |
| `summary.json` | 数値（検証用．関数ごと・行ごとの回数，命令ごとの回数．`uncovered_branches` / `uncovered_conditions` は通らなかった分岐・満たされなかった条件の結果を未実行の行のものも含めて 1 件ずつ並べたもので，件数は summary の（全体 - 通った数）と一致する） |

読み方:

- **アセンブリの行の回数**はその行の最初の命令の回数．行の中の命令で回数がそろわない
  ときは `[min .. max ..]` を付ける．マクロ（`save_caller_regs` など）は呼んだ行に
  まとまる．別の節にある番地への条件分岐（`bleu sp, t1, stack_monitoring_error` など）は
  アセンブラが「逆の条件の分岐 + `j`」に展開するので，1 行が 2 命令になり，`j` の側が
  未実行として残る（エラー経路を通らなかったという正しい結果）．
- **推定で数えた call**: 範囲外の関数から戻った直後の 1 命令が `call` で，すぐまた
  範囲外へ出る場合，エンコーダはその命令を報告しない（14.5 節）．`cov_report.py` は
  範囲を call で出るたびにその戻り番地を覚えておき，範囲に戻った番地の直前の命令が
  call で，その call 自身の戻り番地を覚えていた（＝その call に戻ってから，報告されずに
  また出た）ときに，その call を 1 回数え，summary に「推定で数えた call」として出す．
  `prc_support.S` では C2ISR の後の `call exit_isr2` が該当し，推定した回数は gcov で数えた
  `kernel_exit_isr2` の回数と一致した（6 章，AKTSP の 281 回．8.3 節）．
- **トレースの復元**の行に欠番・復元の誤りがあれば，その区間の実行は数えられていない
  （回数は下限）．
- C は gcov の行の定義に従う（最適化で消えた行は数えない）．ヘッダのインライン関数は
  ヘッダのファイルとして出る（`include/queue.h` など）．

## 5. 足し合わせ（複数の実行，複数のビルド）

| | 同じビルド | 違うビルド（テストごとに arxml が違う等） |
|---|---|---|
| C | 翻訳単位ごとに `.gcno` の内容（cwd を除いた `gcov-dump` の出力）が同じものを組にし，`gcov-tool merge` で .gcda を足す | 組が分かれた翻訳単位も，gcov の JSON を（ファイル，行）で足す．分岐は（ファイル，行，番号）で足し，同じ行の分岐の数が違えば別の形として並べる．条件は「満たされなかった結果」の共通部分 |
| アセンブリ | 命令を（ファイル，行，その行の何番目の命令か）で表して回数を足す | 同じ．アドレスがずれても合う．片方のビルドにしかない命令（`#ifdef` で消えた等）は全体の命令数に足される |

実測（2026-12-06．sample1，すべて実機）:

| 確認 | 結果 |
|---|---|
| 同じビルドの 2 回（`part1` = タスク・リソース・イベント，`part2` = アラーム・カウンタ・CPU 例外・スケジュールテーブル） | 関数 127 個・行 1,727 個・命令 652 個のすべてで「合算 = 2 回の和」．実行された集合は和集合（C の行: 733 + 774 → 961，うち片方だけ 187 / 228．命令: 521 + 529 → 652，片方だけ 123 / 131） |
| 比較の陽性対照 | 合算の結果を別の組（`part1` + `idle`）の和と比べると，関数 50・行 577・命令 470 が食い違う |
| arxml のタスクのスタックサイズだけを変えた別ビルド（別の build ディレクトリ）の 2 回 | 18 翻訳単位すべてが同じ組になった（`.gcno` は cwd 以外一致）．gcov-tool で足せた |
| `OsPostTaskHook` を false にした別ビルド | `kernel/osctl.c` だけが別の組になり（`.gcno` が違う），他の 17 は同じ組．合算後の命令は 760（片方は 757），C の行は 1,727（片方は 1,722）．和・和集合とも成立 |

`-frandom-seed` を外すと stamp が毎回変わるので，同じソースでも組が分かれる（JSON での
足し合わせになるだけで，結果は変わらない）．

## 6. 検証（`sample1_check.py`）

```sh
python3 utils/coverage/cov_report.py --out rep runs/full
python3 arch/riscv_gcc/esp32p4/coverage/sample1_check.py runs/full rep
```

計測と独立な数え方と突き合わせる．7 回の実行（`full`，`idle`，`part1`，`part2`，
`timing`，別ビルド 2 つ）すべてで一致した．

| 確認 | 例（`full`） |
|---|---|
| API の呼出し回数（gcov）= sample1 が呼ぶ前に出す `Call <API>` の行数（+ ログなしで呼ぶ分） | ActivateTask 5 = 5，SetRelAlarm 5 = 4 + MainTask 先頭の 1，IncrementCounter 17 = 2 + スケジュールテーブルの `i` 15 など 17 個の API |
| 送っていない API は 0 | ShutdownOS・GetFaultyContext・Disable/EnableInterruptSource |
| トラップの入口の回数（トレース）= C2ISR の出口処理の回数 + プロテクションフックの回数（gcov） | 942 = 941 + 1（`idle`: 192 = 192 + 0） |
| CPU 例外の入口の回数（トレース）= `call RAISE_CPU_EXCEPTION` の行数 | 1 = 1（`idle`: 0 = 0） |
| `call exit_isr2`（推定で数える命令）= `kernel_exit_isr2` の回数 | 941 = 941 |
| 割込みの出口でのディスパッチ（`la t1, ret_int_r`） | `full` 833 回．タスクを起動しない `idle` と `part2` は **0 回** |
| 検査の陰性対照 | 別の実行のレポートと組み合わせると 14 項目が MISMATCH |

トレースの有無で OS の動作が変わらないこと: `full` をトレースあり・なしで 1 回ずつ
動かし，アプリの出力 278 行を比べると，違いは時刻に依存する値（カウンタ値・ティック）の
6 行ずつだけ．`6` コマンド（5 秒ごとに 1 行）の 1 行目から 4 行目までの間隔は PC の
時刻で，トレースあり 15.011 秒，なし 15.026 秒（受信側の時刻の粒度は 50ms）．

トレースなしでは分からない既知の未実行箇所が未実行として出ること:
`prc_support.S` の C1ISR の入口（sample1 に C1ISR が無い），登録されていない線の
割込み，`exc_fatal`（命令の取り出しの例外）と `exc_before_start`，スタックの
オーバフローの処理，`dispatcher_0` の「DisableAllInterrupts を発行したままの終了」，
32 ビット命令で起きた例外の後の 2 バイト目の加算（`unimp` は 16 ビット），
`start.S` の `software_init_hook` の呼出し（未定義で 0）と `main` から戻った後．

## 7. sample1 の結果（`sample1_full.txt`，2026-12-06，実機 2 台目）

C（行・分岐・条件は「実行した / 全体」）:

| ファイル | 行 | 分岐 | 条件 | 関数 |
|---|---:|---:|---:|---:|
| kernel/alarm.c | 138/170 (81.2%) | 47/78 (60.3%) | 45/78 (57.7%) | 7/7 |
| kernel/counter.c | 99/115 (86.1%) | 67/98 (68.4%) | 68/104 (65.4%) | 6/7 |
| kernel/counter.h | 14/15 (93.3%) | 30/56 (53.6%) | 21/36 (58.3%) | 0/0 |
| kernel/counter_manage.c | 74/100 (74.0%) | 22/42 (52.4%) | 22/42 (52.4%) | 5/5 |
| kernel/event.c | 91/116 (78.4%) | 26/50 (52.0%) | 26/50 (52.0%) | 5/5 |
| kernel/interrupt.c | 33/52 (63.5%) | 11/22 (50.0%) | 10/22 (45.5%) | 4/4 |
| kernel/interrupt_manage.c | 69/137 (50.4%) | 23/54 (42.6%) | 23/54 (42.6%) | 7/9 |
| kernel/osctl.c | 43/65 (66.2%) | 6/13 (46.2%) | 5/10 (50.0%) | 5/7 |
| kernel/osctl_manage.c | 33/69 (47.8%) | 4/26 (15.4%) | 4/26 (15.4%) | 2/4 |
| kernel/resource.c | 56/88 (63.6%) | 18/42 (42.9%) | 18/42 (42.9%) | 3/3 |
| kernel/scheduletable.c | 149/248 (60.1%) | 42/100 (42.0%) | 42/100 (42.0%) | 9/11 |
| kernel/task.c | 87/104 (83.7%) | 29/38 (76.3%) | 29/38 (76.3%) | 8/10 |
| kernel/task_manage.c | 90/143 (62.9%) | 29/62 (46.8%) | 28/62 (45.2%) | 7/7 |
| include/queue.h | 21/21 (100%) | 21/28 (75.0%) | 32/36 (88.9%) | 1/1 |
| arch/riscv_gcc/common/prc_config.c | 20/27 (74.1%) | 4/8 (50.0%) | 4/8 (50.0%) | 3/5 |
| arch/riscv_gcc/common/prc_config.h | 16/37 (43.2%) | 3/18 (16.7%) | 3/18 (16.7%) | 2/6 |
| arch/riscv_gcc/common/prc_insn.h，prc_sil.h | 7/7 (100%) | 2/2 | 2/2 | — |
| arch/riscv_gcc/esp32p4/chip_config.c | 23/28 (82.1%) | 8/12 (66.7%) | 8/12 (66.7%) | 2/3 |
| arch/riscv_gcc/esp32p4/chip_config.h | 7/10 (70.0%) | 1/2 | 1/2 | — |
| arch/riscv_gcc/esp32p4/esp32p4_intc.c | 27/60 (45.0%) | 2/6 (33.3%) | 2/6 (33.3%) | 4/10 |
| arch/riscv_gcc/esp32p4/esp32p4_usj.c | 17/26 (65.4%) | 9/16 (56.2%) | 9/16 (56.2%) | 2/3 |
| target/.../target_config.c | 33/45 (73.3%) | 7/10 (70.0%) | 7/10 (70.0%) | 6/9 |
| target/.../target_hw_counter.c | 36/44 (81.8%) | 4/6 (66.7%) | 4/6 (66.7%) | 8/11 |
| **合計** | **1,183/1,727 (68.5%)** | **415/789 (52.6%)** | **413/780 (52.9%)** | **96/127** |

アセンブリ（命令）:

| ファイル | 命令 |
|---|---:|
| arch/riscv_gcc/common/prc_support.S | 630/736 (85.6%) |
| arch/riscv_gcc/common/start.S | 22/24 (91.7%) |
| **合計** | **652/760 (85.8%)** |

未実行の主な内訳:

- C: ShutdownOS 系（`ShutdownOS`，`internal_shutdownos`，`target_exit`，各 `*_terminate`．
  `q` を送らないため），`GetFaultyContext`，`Disable/EnableInterruptSource`，
  スケジュールテーブルの満了点の処理（`schtbl_exppoint_process`．満了前に止めた），
  タスクの資源解放（`release_taskresources`．リソースを持ったまま終了しない），
  ハードウェアカウンタの `stop` / `trigger` / `increment`（sample1 が使わない），
  チップ依存部の立ち上げ用プログラム向けの関数（`esp32p4_clic_config_line` など．
  カーネルからは呼ばれない），`x_disable_int` / `x_enable_int`（Disable/EnableInterruptSource
  から）と `x_set_ipm`（リソースを持ったままの ISR・タスクの終了処理から）など，
  送らなかった操作の先にある関数，エラー経路の多く（分岐の未実行のほとんど）．
- アセンブリ: 6 章の「既知の未実行箇所」がそのまま残る（合計 108 命令）．

## 8. テストスイート（AKTSP）への適用（フェーズ 6）

AKTSP のテストは数百回の書き込み・実行に分かれ，テストごとに `out.arxml`（= `Os_Lcfg.c`）が
違う．この仕組みはそのまま足し合わせられる（5 章）．AKTSP 側（`../aktsp_shin` の
`library/target/m5stamp_esp32p4_gcc/`）に組み込み，SC1 の全テスト群を実機で流した．
手順の詳細はその README の「カバレッジ」．

### 8.1 使い方

```sh
# OpenOCD を台ごとに起動しておく（3.1 節．MAC で台を確かめる）
cd ../aktsp_shin/library/target/m5stamp_esp32p4_gcc
COVERAGE=1 COV_OPENOCD=127.0.0.1:6666 OUT=../../../obj/p6cov ./run_suite.sh syssrv
# 全部の後
python3 utils/coverage/cov_report.py --out report ../aktsp_shin/obj/p6cov/*/b*/cov
python3 arch/riscv_gcc/esp32p4/coverage/cov_check.py --jobs 8 --boot-log ../run.log \
    ../aktsp_shin/obj/p6cov/*/b*/cov
```

- `gen_build.sh`（`COVERAGE=1`）: 生成した Makefile の末尾で `Makefile.cov` を include する
  （置換の行数の検査の後）．ビルドの後に `atk2-sc1.lst` と新しい `objs/*.gcno` があることを
  確かめる．
- `run_test.py --coverage HOST:PORT`: 書き込み（esptool）の後，`utils/esp32p4/cov_session.py`
  で `reset halt` → `_start` で止めてトレースを開始 → シリアルを開いてから再開 → 判定の後に
  止めてトレースの残りと gcov のカウンタを読む．テストごとの `<block>/cov/` が 3 章の
  実行ディレクトリと同じ形になる．`run.log` の最後に `[cov ok: trace N bytes, ...]` を出す．
- `run_suite.sh`: `COVERAGE` / `COV_OPENOCD` を渡すだけで，ほかは今までどおり．
  `SKIP_BUILD=1` / `SKIP_RUN=1` でビルドと実行を分けられる（2 台で分担するため）．

### 8.2 ロード領域に入らないとき（`COV_SPLIT`）

計装でロード領域の使用量はおよそ 2 倍になる．`run_suite.sh` はリンクの失敗
（`is not within region 'sram_low'`，`trace buffer is smaller than 64KB`）で YAML を半分に
分けて作り直す（フェーズ 4 と同じ）．YAML 1 個でもあふれたブロックは，計装する翻訳単位を
半分ずつにした 2 つのビルド（`<block>c1`，`<block>c2`．`make COV_SPLIT=1` / `2`）にして，
同じテストを 2 回流す．

| `COV_SPLIT` | 計装する翻訳単位（`KERNEL_ALL_COBJS` の前半 / 後半） |
|---|---|
| 1 | target_config，target_hw_counter，chip_config，esp32p4_usj，esp32p4_intc，prc_config，counter_manage，counter，alarm |
| 2 | osctl_manage，osctl，task_manage，event，resource，interrupt_manage，interrupt，task，scheduletable |

- アセンブリのトレースは両方で取るので，そのテストの命令の実行回数は 2 倍に数えられる
  （実行したかどうかは変わらない）．
- 今回これが要ったのは add_hwcounter_3 の 3 件と add_merge の IncrementCounter_N_004 系 3 件．
  IncrementCounter の `c2` はそれでもあふれたので，`COV_GCOV_FLAGS="--coverage
  -fprofile-info-section"`（条件カバレッジなし）で作った（後半の翻訳単位の条件は，この 3 件の分を
  数えていない）．

### 8.3 検証（`cov_check.py`）

1 回の実行ごとに，トレース（アセンブリ）と gcov（C）の別々の計器で同じ出来事を数えて比べる．

| 記号 | 比べるもの |
|---|---|
| T | トレースの欠番・復元の誤り・途中切れ・FIFO のあふれが無い，gcov の読み出しの終了コード 0 |
| I | `call exit_isr2` の回数 = gcov の `kernel_exit_isr2` |
| P | `call call_protectionhk_main` の呼出し元（CPU 例外，スタックモニタリング）の回数の和 = gcov の `kernel_call_protectionhk_main` |
| H | `la a0, call_pretaskhook` / `call call_posttaskhook` = gcov の各フックの呼出し |
| B | `call main`（`start.S` + `return_main`）= シリアルの `AKTSP: boot` 行 = gcov の `kernel_target_initialize` +（強制マージなら 1） |

- 計装していない翻訳単位があるとき（`COV_SPLIT` の片方）は，その検査を飛ばして件数を出す．
- `--negative`: 実行 i のトレースと実行 i+1 の gcov を比べる（不一致になるはず＝陽性対照）．
- `StartOS` の回数ではなく `target_initialize` を使うのは，起動後に呼んだ `StartOS`
  （エラー）も数えるため（syssrv の StartOS のテストで 10 対 1 になった）．

### 8.4 AKTSP 全体の結果（2026-12-06，実機 2 台）

281 回の実行（ブロック）．全部 `cov ok`（欠番 0，復元の誤り 0，FIFO のあふれ 0）．
テストの合否はフェーズ 4（計装なし）と全件一致（11,246 PASS / 1 FAIL．`compare_results.py`）．
`cov_check.py` は 281 回とも一致（`--negative` では 195 回が不一致）．

| | AKTSP 全体 | AKTSP + sample1 | sample1 だけ（7 章） |
|---|---:|---:|---:|
| C 行 | 1,575/1,631 (96.6%) | 1,656/1,740 (95.2%) | 1,183/1,727 (68.5%) |
| C 分岐 | 720/777 (92.7%) | 733/791 (92.7%) | 415/789 (52.6%) |
| C 条件 | 703/784 (89.7%) | 722/798 (90.5%) | 413/780 (52.9%) |
| C 関数 | 102/106 | 115/127 | 96/127 |
| アセンブリ 命令 | 796/821 (97.0%) | 796/821 (97.0%) | 652/760 (85.8%) |

- 分母が違うのは，ビルドに入る翻訳単位・コードがテストごとに違うため．AKTSP のビルドは
  `OMIT_HW_COUNTER = true` なので `target_hw_counter.c` が無く，`esp32p4_intc.c` も
  リンクされない（どの実行にも `.gcda` が無い）．逆に `prc_support.S` はスタック
  モニタリング・`return_main` などの分だけ命令が多い．
- 未実行の分類は `doc/esp32p4_notes.md` 15 章．レポート一式は
  `/home/honda/TOPPERS/atk2_p4_coverage_aktsp/`（リポジトリ外）．

### 8.5 CPU 例外の残りの経路（フェーズ 7，2026-12-06）

AKTSP で通らなかった `prc_support.S` の 628（32 ビット命令の例外），634〜636（`exc_fatal`），
638（`exc_before_start`）を，AKTSP の `CPU_EXC_INSN32=1`（cpu_exception の 2 群）と
試験プログラム `target/m5stamp_esp32p4_gcc/exc_test/`（`exc_test_run.py` が `cov_run.py` で
実行する）で通した．どちらの実行ディレクトリも AKTSP のものと足せる．

| | AKTSP 281 | + `CPU_EXC_INSN32` 5 + exc_test 5 |
|---|---:|---:|
| アセンブリ 命令 | 802/827（未実行 25） | 818/827（未実行 9） |
| C（AKTSP の分母） | 行 1,575/1,631，分岐 720/777，条件 703/784 | 同じ |

フェーズ 6 から `start.S` が 6 命令増えた（`mtvec` の設定）．未実行の分岐・条件の 1 件ずつの
分類と結果の詳細は `doc/esp32p4_notes.md` 16 章．戻らない経路の判定には `cov_run.py --peek`
（止めた時点のカーネルの変数）と `run.json` の `halt_regs` を使う．

## 9. 既知の制約・未確認

- 1 命令だけ範囲内に戻ってすぐ出る `call` はトレースに現れない（推定で数える．4 章）．
  `jal` / `jalr` 以外（`j` など）では推定しない．推定は「範囲を call で出たときの戻り番地」を
  覚えておき，戻った番地の直前の call 自身が覚えた戻り番地だったときだけ数える
  （フェーズ 5 の版は，call で範囲を出た後の割込み・例外の処理で二重に数えることがあった．
  notes 15 章）．
- アセンブリの分岐カバレッジ（taken / not-taken）はレポートに出していない（デコーダは
  復元できる）．
- OpenOCD の `ESP_ONLYCPU=1` の下ではトレースが動かなかった（原因未確認．14.4 節）．
- `-Os` / `-O0` の ATK2 を実機で計装して動かしたことは無い．
- FIFO のあふれ（lost パケット）は観測していない（欠番 0）．
- PSRAM への書き込み，core1 の TRACE1 は使っていない．
- `cov_report.py` の C の注釈つきソースは足し合わせた値から作る独自の出力で，
  `gcov/` の下の `riscv32-esp-elf-gcov` 自身の出力は組ごと（足し合わせは同じ組の中だけ）．

## 10. ファイル

| ファイル | 役割 |
|---|---|
| `Makefile.cov` | カバレッジ用の追加定義（gcov の計装，トレースの書き込み先，`.lst`） |
| `esp32p4_trace_buf.ld` | トレースの書き込み先 `.trace_buf` の確保 |
| `sample1_*.txt` | sample1 に送るコマンド列（`cov_run.py --script`） |
| `sample1_check.py` | sample1 の結果の検証（6 章） |
| `cov_check.py` | 実行ごとのトレースと gcov の突き合わせ（8.3 節） |
| `../../../../utils/esp32p4/trace_ocd.py` | トレースの OpenOCD からの操作（設定・開始・追いかけ読み・停止・チップのリセット） |
| `../../../../utils/esp32p4/cov_run.py` | 1 回の実行（シリアル + トレース + gcov） |
| `../../../../utils/coverage/cov_report.py` | レポートと足し合わせ |
| `../../../../obj/obj_m5stamp_esp32p4_cov/` | sample1 のカバレッジ用 build ディレクトリ |
| `../../../../target/m5stamp_esp32p4_gcc/target_config.c` | `TOPPERS_COV_DUMP_AT_EXIT` のときの `gcov_dump()` 呼出し |

最終更新: 2026-12-06
