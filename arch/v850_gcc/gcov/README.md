# RH850 で GCC の gcov カバレッジを取る

CC-RH にはカバレッジ計測用の計装オプションが無く，CS+ のカバレッジ機能も
シミュレータ専用で周辺 (タイマ・シリアル) を模擬しない．そこで ATK2 を
**GCC 16.2 (v850-elf) でビルドし，gcov の計装付きで実機を動かして**カバレッジを取る．
計測データは E2 + CS+ でカウンタ領域を読み出す (推奨) か，UART に流して取り出す．

HSB RH850F1K の実機で一巡を確認済み (2026-11-28)．RH850/F1KM-S1 も
実機で起動し，カウンタを読んでレポートを作るところまで確認した (2026-11-30)．
UART からコマンドを送る回数照合は F1KM-S1 では未実施 (8 章)．

- 初めて使うときは 1〜6 章を順に読む．
- F1KM-S1 で動かすときは 8 章，つまずいたときは 9 章を引く．

測っているのは **GCC でビルドしたバイナリ**であり，CC-RH で作る製品バイナリ
そのものではない．また HSB RH850F1K の GCC 版ターゲットは `-O0` 固定なので，
最適化後の分岐形は反映されない．

## 1. 全体の流れ

```
build_v850_toolchain.sh   GCC 16.2 (v850-elf) を作る             … 2 章
        │
make (Makefile.gcov)      kernel/ arch/ target/ を計装してビルド  … 3 章
        │
rfp-cli または CS+         書き込んで実行                          … 4 章
        │
  ┌─────┴──────────────┐
gcov_from_mem.py        gcov_dump.c + gcov_extract.py           … 5 章
(デバッガでカウンタを読む) (UART で .gcda を流す)
  └─────┬──────────────┘
v850-elf-gcov             レポート                                … 6 章
```

計装するのはカーネル側 (kernel/，arch/，target/ の C ファイル) だけで，
sysmod/ とアプリ (sample1.c) は計装しない．

## 2. ツールチェーンは build_v850_toolchain.sh で作る

```sh
arch/v850_gcc/gcov/build_v850_toolchain.sh $HOME/opt/v850-elf /tmp/v850-build
export PATH=$HOME/opt/v850-elf/bin:$PATH
```

binutils 2.47，gcc 16.2.0，newlib 4.6.0.20260123 を取得してビルドする．
Ubuntu 24.04 で約 11〜20 分 (12 並列)．ホストに gmp/mpfr/mpc の開発パッケージは
要らない (GCC 付属の `contrib/download_prerequisites` で一緒にビルドする)．

C コンパイラだけを作る．C++ を有効にすると，libstdc++ のプリコンパイル済み
ヘッダを作る段階で cc1plus が内部エラー (Segmentation fault) で落ちる．
上流 GCC の v850 バックエンドは保守状況が怪しい (2025-12 に gcc ML で
問い合わせが出ている) ので，版を上げるときは C のビルドが通ることから確かめる．

libgcov はファイル出力部分 (`__gcov_exit`) を持たない版になる．ATK2 では
ベアメタル用の `-fprofile-info-section` と `__gcov_info_to_gcda()` を使うので
困らない．

## 3. 計装付きのビルドは Makefile 末尾の 1 行で有効になる

HSB RH850F1K 用の build ディレクトリは `obj/obj_hsbrh850f1k_gcc_cov/` にある．

```sh
cd obj/obj_hsbrh850f1k_gcc_cov
make -j4
```

素の GCC 版 (`obj/obj_hsbrh850f1k_gcc/`) との違いは 2 つだけ．

- **`Makefile` の末尾で `Makefile.gcov` を include している．** これで
  カーネル側の C オブジェクトに `--coverage -fprofile-info-section` が付き，
  リンカスクリプトが gcov 版 (`rh850_f1k_1m_gcov.ld`) に差し替わり，
  `-lgcov` がリンクされる．include は `KERNEL_ALL_COBJS` の定義より後に
  置く必要があるので，必ず末尾に書く．
- **`sample1.arxml` を置き，スタックを 2048 バイトに増やしている．**
  `-O0` で計装するとスタック使用量が増え，元の 592 バイトでは起動直後に
  `E_OS_STACKFAULT` で止まる．build ディレクトリに置いたファイルが
  `sample/sample1.arxml` より優先される．

gcov 版リンカスクリプトの変更点は 3 か所で，元の `rh850_f1k_1m.ld` と diff を
取れば分かる．

| 変更 | 理由 |
|---|---|
| `.rodata` に `.gcov_info` を `KEEP` で集め，前後に `___gcov_info_start` / `___gcov_info_end` を置く | gcov の管理情報 (`gcov_info`) へのポインタ表．両シンボルは `PROVIDE()` にしない (参照が無いと定義されず，gcov_from_mem.py が表を見つけられない) |
| `*(.data .data.*)` | 元は `*(.data)` だけで，GCC が出す `.data.*` が孤立セクションになる |
| `*(.bss .bss.*)` | 同上 |

`Makefile.gcov` の変数で振る舞いを変えられる．

| 変数 | 既定値 | 用途 |
|---|---|---|
| `GCOV_FLAGS` | `--coverage -fprofile-info-section` | 条件・パスを足すなら `-fcondition-coverage -fpath-coverage` を加える (7 章) |
| `GCOV_LDSCRIPT` | `rh850_f1k_1m_gcov.ld` | F1KM-S1 では `rh850_f1km_s1_1m_gcov.ld` を指す (8 章) |
| `GCOV_UART_DUMP` | 空 | `true` で `gcov_dump.c` をリンクする (5.2 節) |

計装の有無や `GCOV_FLAGS` を変えたら `make clean` してから作り直す．
.gcno (コンパイル時に出る構造情報) と .gcda (実行時の計測値) は同じビルドの
組でないと gcov が読まない．

## 4. 書き込み: Linux なら rfp-cli，デバッガで読むなら CS+

カウンタをデバッガで読む (5.1 節) なら CS+ で書き込む．UART で取り出す
(5.2 節) なら，Linux から rfp-cli で書き込めば Windows は要らない．

### rfp-cli (Linux，E2 / E2 Lite)

```sh
rfp-cli -device RH850 -tool e2:<シリアル番号> -osc 16.0 -auto -run atk2-sc1.srec
```

- `-osc` はボードのメインクロック (MHz)．HSB RH850F1K は 16.0．
- E2 と E2 Lite を同時につないでいるときは `-tool e2:<シリアル>` で選ぶ．
- `-auto` はコードフラッシュ全域に加え，データフラッシュとユーザブート領域も
  消去する．
- 初回接続時に，rfp-cli が E2 のファームウェアを断りなく更新した
  (V1.02.00 → V1.05.00)．
- E1 は Linux 版 rfp-cli では使えない (Windows のみ)．

### CS+ (Windows，E1 / E2)

GCC の ELF はそのままでは CS+ で正しく書き込めない．CS+ は `.data` を
VMA (RAM 上の実行時アドレス) に書くため，起動時の初期値コピーが消去済み
フラッシュ (0xFF) で上書きしてしまう．`make csplus-elf` で `.bss` を除き，
`.data` を LMA (ROM 上の初期値の位置) に付け替えた `atk2-sc1.elf` を作って
これを渡す (`arch/v850_gcc/conv2cs+.rb` と同じ処理)．

CS+ では GCC の ELF のソースレベルデバッグはできない (逆アセンブル表示になる)．

## 5. カウンタの取り出し方は 2 通り

| | 5.1 デバッガ | 5.2 UART |
|---|---|---|
| ターゲット側のコード | 不要 | `gcov_dump.c` とその呼び出しが要る |
| 読む量 / 時間 (HSB, sample1) | 10,560 バイト / 0.5 秒 | 30,434 文字 / 3.1 秒 (115200bps, 16 進) |
| ターゲットの状態 | 停止させて読む | 動かしたまま出せる |
| 必要なもの | E1/E2 + CS+ | USB シリアル |

両方式で同じ瞬間を取った .gcda は，16 ファイルすべてがバイト単位で一致した．

### 5.1 デバッガで読む (gcov_from_mem.py)

カウンタの値だけをターゲットの RAM から読み，ファイル名・関数 ID・
チェックサム・カウンタの位置と個数は ELF の `gcov_info` から静的に取る．
.gcda は libgcov の `write_one_data()` (GCC 16.2) と同じ形式で書く．

```sh
# 読む範囲を確かめる
python3 arch/v850_gcc/gcov/gcov_from_mem.py --elf atk2-sc1 --range
# ターゲット停止中に，CS+ の MCP サーバーから直接読む
python3 arch/v850_gcc/gcov/gcov_from_mem.py --elf atk2-sc1 \
        --mcp http://<WINDOWS_IP>:8765/mcp --save-mem mem.bin
# CS+ のメモリ表示などで保存したダンプから作る
python3 arch/v850_gcc/gcov/gcov_from_mem.py --elf atk2-sc1 --mem-bin mem.bin --mem-base 0xfedf0c90
```

`--elf` には **付け替え前の `atk2-sc1`** を渡す (`atk2-sc1.elf` を渡すと
エラーで止まる)．出力先は既定で ELF に記録されたパス (`objs/*.gcda`) なので，
そのまま 6 章へ進める．

`--mcp` は，Windows の CS+ を HTTP の MCP で操作するサーバー
(rh850-csplus-mcp) の `read_memory` を呼ぶ．書き込みからの一連の操作は
そちらの手順に従う (アップロード → `connect_target` →
`download_loadmodule` → `run` → `halt` → 読出し → `disconnect_target`)．

### 5.2 UART で流す (gcov_dump.c + gcov_extract.py)

`make GCOV_UART_DUMP=true` で `gcov_dump.c` がリンクされる．アプリから
`gcov_dump()` を呼ぶと，割込みを止めたまま全ファイル分の .gcda を 16 進で
UART に流す．呼び出しは自分で足す (例: sample1 のコマンド処理に
`case 'G': gcov_dump(); break;`)．

```sh
stty -F /dev/ttyUSB1 115200 cs8 -cstopb -parenb raw -echo
cat /dev/ttyUSB1 > uart.log &      # 受信を始めてからコマンドを送る
python3 arch/v850_gcc/gcov/gcov_extract.py uart.log
```

`gcov_extract.py` はファイルごとにバイト数と総和を照合し，1 文字でも
取りこぼすと止まる．

`gcov_dump.c` は送信に `uart_rlin.h` のポーリング送信を使い，自身は
計装しない．libgcov が参照する `abort()` も自前で定義している (newlib 版は
`_exit` と `sbrk` を引き込み，ATK2 のリンカスクリプトでは解決できない)．

## 6. レポートは build ディレクトリで v850-elf-gcov を実行する

```sh
cd obj/obj_hsbrh850f1k_gcc_cov
mkdir -p gcov_out
v850-elf-gcov -b -p -o objs objs/*.gcno > gcov_out/summary.txt
mv *.gcov gcov_out/
```

ソースは `../../kernel/...` のような相対パスで記録されているので，
build ディレクトリ以外で実行すると `Cannot open source file` になる．
`-b` で分岐，`-f` で関数ごとの要約が出る．

## 7. 取れるカバレッジは 5 種類，条件とパスはスタックと ROM を食う

| 種類 | 計装オプション | gcov の表示 | 実機確認 (HSB) |
|---|---|---|---|
| 行 (文) | `--coverage` | 既定 | 済 |
| 関数 (呼出し回数) | `--coverage` | `-f` | 済 |
| 分岐 (taken / not taken) | `--coverage` | `-b` / `-c` | 済 |
| 条件 (MC/DC，GCC 14 以降) | `-fcondition-coverage` を追加 | `-g` (`--conditions`) | 済 |
| パス (prime path，GCC 15 以降) | `-fpath-coverage` を追加 | `-e` (`--prime-paths`) | 済 |

条件とパスを足すときは `GCOV_FLAGS` ごと渡す．

```sh
make GCOV_FLAGS='--coverage -fprofile-info-section -fcondition-coverage -fpath-coverage'
```

- **条件カバレッジ**は，`if (a && b)` のような複合条件の各項 (`a`，`b`) が，
  判定結果を左右する形で真と偽の両方を取ったかを見る (MC/DC の masking 版)．
- **パスカバレッジ**は，関数内の道筋 (分岐の組み合わせ) を単位にする．
  ループで無限に増えないよう prime path (同じ地点を 2 度通らず，他の道筋の
  一部でもない道筋) に限って数える．分岐が多い関数では本数が跳ね上がる
  ので，`-fpath-coverage-limit=` で関数ごとの上限を決められる．

HSB RH850F1K の sample1 (`-O0`) で 3 種類を同時に計装したときの実測:

| | 行・分岐のみ | 条件・パスも |
|---|---|---|
| text | 210KB | 427KB |
| カウンタ領域 | 10,560 バイト | 18,648 バイト |
| 必要だったスタック | タスク・フック 2048 | タスク・フック 4096，UART の ISR 2048 |

**スタックは 2048 のままだと起動直後に `E_OS_STACKFAULT` で止まった．**
ISR 用スタックは `arch/v850_gcc/uart.arxml` にあるので，写しを build
ディレクトリに置いて値を変える (`sample1.arxml` と同じく，置いた方が優先される)．
HSB の RAM 96KB に対して残りは約 12KB だった．

確認は 5.2 節の UART ダンプ (libgcov 自身の出力) を正解として行った．
`gcov_dump()` の末尾でブレークして同じ瞬間のカウンタを読むと，
gcov_from_mem.py の .gcda は 16 ファイルともバイト単位で一致した．
このとき 0 以外の値を持つカウンタは条件 221 個，パス 172 個あり，
空の比較ではない．

値プロファイル (`-fprofile-generate` で増える topn 等) には
gcov_from_mem.py が対応しておらず，エラーで止まる．

## 8. RH850/F1KM-S1: 実機で起動とカウンタ読出しまで確認

F1KM-S1 には GCC 版ターゲット `target/rh850f1kms1_gcc/` と build ディレクトリ
を用意した．2026-11-30 に CS+ + E2 の実機で次の 1・2 を確かめ，gcov 版を
約 3 分動かしてから `gcov_from_mem.py --mcp` でカウンタを読み，レポートを
作った (10ms 周期のカウンタ通知が 18,214 回で，経過時間と合う)．UART を
Linux 側につないでいなかったため，バナーの確認と 3 の回数照合はまだ
(詳細は [`target/rh850f1kms1_gcc/README.md`](../../../target/rh850f1kms1_gcc/README.md) の 4 章)．ターゲットの作り方と
CC-RH 版との関係は [`target/rh850f1kms1_gcc/README.md`](../../../target/rh850f1kms1_gcc/README.md) にある．

| | HSB RH850F1K | RH850/F1KM-S1 |
|---|---|---|
| ターゲット | `target/hsbrh850f1k_gcc/` | `target/rh850f1kms1_gcc/` |
| gcov 版 build ディレクトリ | `obj/obj_hsbrh850f1k_gcc_cov/` | `obj/obj_rh850f1kms1_gcc_cov/` |
| gcov 版リンカスクリプト | `rh850_f1k_1m_gcov.ld` (既定) | `rh850_f1km_s1_1m_gcov.ld` (`GCOV_LDSCRIPT` で指定) |
| RAM | `0xFEDE8000` から 96KB | `0xFEDE0000` から 128KB (推定) |
| カウンタ領域 (sample1) | `0xfedf0c90` から 10,560 バイト | `0xfede8c20` から 10,400 バイト |
| UART | RLIN31, `RLIN3x_USE_PORT1` | RLIN32 (P10_14 = TX), `RLIN3x_USE_PORT2` |
| rfp-cli の `-osc` | 16.0 | 20.0 |
| 最適化 | `-O0` (ターゲット側で固定) | 通常版 `-O2`，gcov 版は `OMIT_OPTIMIZATION = true` で `-O0` |

カウンタ領域の位置はビルドごとに変わるので，表の値ではなく
`gcov_from_mem.py --range` で毎回確かめる．

実機では次の順に確かめる (1・2 は確認済み，3・4 は未実施)．

1. **計装なしの通常版が起動するか．** `obj/obj_rh850f1kms1_gcc/` を書き込み，
   バナーが出て，sample1 の `B` で `MainCycArm` の残りカウントが減る
   (TAUB の割込みで周期アラームが進む) ところまで．
2. **gcov 版が起動するか．** `obj/obj_rh850f1kms1_gcc_cov/` で同じことを見る．
   起動直後に `E_OS_STACKFAULT` が出るなら `sample1.arxml` のスタックを増やす．
3. **回数を決めたコマンド列で照合する．** HSB では `a` ×1，`k`/`K` ×3 組，
   `z` ×2，`p` ×4 を送ってから halt し，`gcov_from_mem.py --mcp` で読んで
   `v850-elf-gcov -f` の関数要約を見た．期待値は ActivateTask 1，
   GetResource / ReleaseResource 3，GetTaskID 2，GetActiveApplicationMode 4，
   送っていない SetEvent / GetTaskState 0，StartOS 1．
4. **(任意) UART 経由と突き合わせる．** `GCOV_UART_DUMP = true` でビルドし，
   `gcov_dump()` の末尾 (`ResumeAllInterrupts()` を呼ぶ直前) にハードウェア
   ブレークを張ってから読むと，同じ瞬間の 2 つの .gcda をバイト単位で比べられる．
   ブレーク位置のアドレスは `v850-elf-objdump -d atk2-sc1` の `_gcov_dump` で探す．

F1KM の TAUB は 16 ビットなので，カウンタの最大値は 32000 (51.2ms) に
限られる．sample1 の周期アラームも約 50ms になっている．

### さらに別のボードへ移すとき

gcov 部分 (`Makefile.gcov` と 3 つのスクリプト) はボードに依存しない．
用意するのは，GCC 版ターゲット，計装なしのリンカスクリプト，その gcov 版
(3 章の 3 か所を当てたもの) の 3 つで，あとは build ディレクトリの
`Makefile` 末尾で `GCOV_LDSCRIPT` を指してから `Makefile.gcov` を include する．
計装なしで実機起動を確かめてから gcov を足すと，問題の切り分けが楽になる．

## 9. つまずいたとき

- **起動直後に `E_OS_STACKFAULT`** → スタック不足．計装すると増える．
  `sample1.arxml` の `OsTaskStackSize` / `OsHookStackSize` を増やす．
  条件・パスも計装するなら 4096 と，`uart.arxml` の `OsIsrStackSize` も
  2048 に (7 章)．
- **リンクで `__gcov_merge_add` が未定義 (cfg1_out)** → `cfg1_out.o` まで
  計装している．`Makefile.gcov` は除外済み．自前で `KERNEL_CFLAGS` に
  `--coverage` を足すと起きる．
- **リンクで `heap_start` / `__dtors_end` が未定義** → libgcov の `abort()` が
  newlib の `abort()` を引き込んでいる．`gcov_dump.c` を使わずに
  `__gcov_info_to_gcda()` を呼ぶなら，`abort()` を自前で定義する．
- **gcov_from_mem.py が `symbol not found: ___gcov_info_start`** →
  リンカスクリプトで `PROVIDE()` を使っている．普通の代入にする．
- **gcov_from_mem.py が「割付けセクション外」** → CS+ 用に付け替えた
  `atk2-sc1.elf` を渡している．元の `atk2-sc1` を渡す．
- **UART の出力が 1 文字おきに欠ける** → 同じ tty を 2 つのプロセスが
  読んでいる (裏に残った `cat` など)．開く前に `fuser /dev/ttyUSB1` で
  読み手が居ないことを確かめる．
- **UART のログで大文字の `M` だけが消えて見える** → 表示側の問題．
  CR を消すつもりで `tr -d '^M'` と書くと，`tr` は `^` と `M` の 2 文字を
  消す．`tr -d '\r'` と書く．
- **CS+ で止めたくない所で止まる** → 前の作業のブレークポイントが残って
  いる．`list_breakpoints` で有効なものを確かめる．F1KM-S1 の gcov 版では，
  残っていた 0x20800 のブレークで `kernel_set_event_action` の途中に止まり，
  起動直後のカウンタしか取れなかった．
- **`remove_breakpoint` で別のブレークが消えた** → CS+ はブレークの番号を
  接続や書込みのたびに振り直す．`list_breakpoints` の直後に消し，
  もう一度一覧を見て確かめる．古い一覧の番号を使わない．
- **10 分ほど run したままにすると MCP サーバーとの通信が切れる** →
  F1KM-S1 で 2 回とも 9〜10 分で起きた (1 回目は経路が消え，2 回目は
  `initialize` に応答が無かった)．その後は CS+ を再起動しても
  `connect_target` が `CSPLUS_API_ERROR` になり，E2 を USB からつなぎ直すと
  直った．原因は未確認．3 分の計測は通ったので，長く取るなら短い run を
  区切って読む．
- **MCP の `read_memory` が `[null]` を返す** → halt 直後の 1 回目で
  起きることがあった．読み直すと値が返る．
- **gcov が `Cannot open source file`** → build ディレクトリ以外で
  実行している (6 章)．

## 10. ファイル

| ファイル | 役割 |
|---|---|
| `build_v850_toolchain.sh` | GCC 16.2 (v850-elf) をソースからビルド |
| `Makefile.gcov` | 計装・リンカスクリプト差し替え・`-lgcov`・`csplus-elf` ターゲット |
| `rh850_f1k_1m_gcov.ld` | HSB RH850F1K 用の gcov 版リンカスクリプト |
| `rh850_f1km_s1_1m_gcov.ld` | RH850/F1KM-S1 用の gcov 版リンカスクリプト |
| `gcov_from_mem.py` | ELF + カウンタ領域のダンプから .gcda を生成 (MCP から直接読める)．本体は `utils/gcov/gcov_from_mem.py` で，ここにあるのは本体を呼ぶだけの入口 |
| `gcov_dump.c` | ターゲット側: .gcda を 16 進で UART に流す (任意) |
| `gcov_extract.py` | UART ログから .gcda を復元 (長さと総和を照合)．同じく本体は `utils/gcov/` |

PC 側の 2 つのスクリプトは ESP32-P4 と共用するため `utils/gcov/` に移した
(2026-12-06)．`gcov_from_mem.py` は ELF の `gcov_info` の version 語から
GCC の版を判定してカウンタ種別の数を決める (GCC 16 は 10．知らない版では
止まる)．ESP32-P4 での使い方は [`arch/riscv_gcc/gcov/README.md`](../../riscv_gcc/gcov/README.md)．

最終更新: 2026-11-30 (HSB RH850F1K は実機確認済み，RH850/F1KM-S1 は実機で
起動とカウンタ読出しまで．ツールチェーンのビルドスクリプトは試走済み)
