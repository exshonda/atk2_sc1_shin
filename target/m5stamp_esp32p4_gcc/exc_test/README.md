# CPU 例外の経路の試験（exc_test，M5Stamp P4，フェーズ 7）

プロセッサ依存部（`arch/riscv_gcc/common/prc_support.S`）の CPU 例外の処理のうち，
AKTSP では通らない経路を通す ATK2 のアプリケーション．実機ではカバレッジ
（gcov とトレース）を取りながら流し，出力と止めた時点の CPU の状態で判定する．
結果と見つかった不具合は [`doc/esp32p4_notes.md`](../../../doc/esp32p4_notes.md) 16 章．

## 場合

`make EXC_TEST=<場合>` でビルド時に 1 つ選ぶ（`obj/obj_m5stamp_esp32p4_exc_test/`）．
期待する動作は，2026-12-06 に実機（2 台のうち 1 台目）で確かめたもの．

| 場合 | 起こすもの | 期待する動作（実機で確認） | 通す所 |
|---|---|---|---|
| `ill32` | タスクで c.unimp（16 ビット．対照），`csrrw x0, 0x000, x0`（0x00001073），`csrrw x0, cycle, x0`（0xc0001073），`ecall`（0x00000073）を 1 つずつ．フックは `PRO_IGNORE` | 4 回ともフックが 1 回呼ばれ，例外を起こした命令の次から続く．mcause の例外コードは 2，2，2，11．mtval は 0，0x1073，0xc0001073，0 | `prc_support.S` 628（32 ビット命令の次へ進める．3 回） |
| `fetch` | タスクで番地 0 の関数を呼ぶ（NULL の関数ポインタ）．フックは `PRO_IGNORE` | 例外コード 1（命令のアクセスフォールト），mepc = 0．フックが戻った後 `exc_fatal` から `ShutdownHook(E_OS_PROTECTION_FATAL = 23)`，`Kernel Exit...` | 634〜636（`exc_fatal`） |
| `fetch_shutdown` | 同じ例外．フックは `PRO_SHUTDOWN`（対照） | `ShutdownHook(E_OS_PROTECTION_EXCEPTION = 22)`．`exc_fatal` は通らない（トレースで 0 回） | — |
| `before_main` | `main` の中（StartOS の前）で c.unimp | 出力はそこで止まり，リセットもされない．pc は `exc_before_start`，カーネルが保存した mcause は 2，mepc は c.unimp の番地 | 638（`exc_before_start`） |
| `before_return` | `ENABLE_RETURN_MAIN` で 1 回目の ShutdownOS の後 `main` に戻り，2 回目の StartOS の前に c.unimp | 同上 | 638 |

`before_main` は，この試験で見つけた不具合（StartOS の中の `prc_initialize` まで
`mtvec` が ROM のままで，`main` の中の例外が ROM の処理へ行っていた）を直した後の動作．
直す前は pc が ROM の中（`mtvec` = 0x4fc00b03）で，カーネルの入口を通らない
（notes 16 章）．

## 置き場所をここにした理由

- AKTSP の既存のテスト（共通の YAML）は書き換えない．32 ビット命令の例外は，AKTSP の
  ターゲット依存部に「CPU 例外を起こす命令を 32 ビットにする」選択肢（`CPU_EXC_INSN32=1`）を
  足して，cpu_exception の 2 群をそのまま流した（YAML は同じで，タスク・C1ISR・C2ISR・
  フックの中の例外をすべて 32 ビット命令で起こす）．本プログラムの `ill32` は，それとは
  別に，再開した番地そのもの・命令ごとの mcause / mtval・途中（2 バイト目）からの
  再開の検出を 1 つずつ確かめる．
- `fetch`（フックが `PRO_IGNORE` を返すと続けられずにシャットダウンする）は，AKTSP の
  cpu_exception の YAML が「フックの後に続く」ことを期待しているので，例外の種類だけ
  替えても使えない．新しい YAML が要り，AKTSP にはターゲット依存の YAML を置く場所が無い．
- StartOS の前の例外は，AKTSP のチェックポイントが StartOS の後にしか無く，結果が
  「止まったまま（出力なし）」なので，AKTSP のログの判定では扱えない．デバッガで
  止めて CPU の状態を読む必要がある（`bringup/`，`gcov_test/`，`trace/` と同じく，
  この移植専用の試験プログラムとして atk2 側に置く）．

## 手順

OpenOCD をボードごとに起動しておく（`arch/riscv_gcc/esp32p4/coverage/README.md` 3.1 節）．

```sh
# 実機（全部の場合．ビルド→書き込み→cov_run.py→判定．<out>/<場合>/cov/ がカバレッジの実行ディレクトリ）
python3 target/m5stamp_esp32p4_gcc/exc_test/exc_test_run.py \
    --board 30:ED:A0:EA:98:86 --openocd localhost:6666 --out runs
# エミュレータ（GDB スタブで pc とカーネルの変数を読む）
python3 target/m5stamp_esp32p4_gcc/exc_test/exc_test_run.py --emu --out emu
# 判定だけやり直す
python3 target/m5stamp_esp32p4_gcc/exc_test/exc_test_run.py --check-only runs/fetch
# カバレッジ（AKTSP の実行ディレクトリと足せる）
python3 utils/coverage/cov_report.py --out report runs/*/cov
```

場合ごとに `make clean` してからビルドする（`ENABLE_RETURN_MAIN` がカーネル側の
コンパイルに効くため．違う場合のビルドが残っていると make が止まる）．

## 判定

- 出力（`exc_test: ` で始まる行，`Kernel Exit...` など）が決まった順に出ること，
  出てはいけない行（`returned from the ...`，`##` など）が無いこと．
- 実機は，最初の `main` の出力の後に ROM の `rst:` 行（リセット）が無いこと．
- 戻らない場合（`before_*`）は，`cov_run.py` が止めた時点の pc（`run.json` の
  `halt_regs`）が `exc_before_start`，`--peek` で読んだ `kernel_prc_exc_mcause` の
  例外コードが 2，`kernel_prc_exc_mepc` が `exc_test_insn_c16`，`kernel_kerflg` が
  FALSE，`mtvec` が `kernel_trap_entry | 3`（CLIC モード）．終わる場合は pc が
  `kernel_target_exit`（終わった後の無限ループ）の中．
- エミュレータは CSR を GDB スタブから読めないので `mtvec` は見ない．

陽性対照（2026-12-06）: 判定に渡す実機のログ・状態を 1 か所ずつ変えた 5 通り
（`probe cycle ret=3`，`ShutdownHook ercd=22`，`fetch` の結果を `fetch_shutdown` として
判定，リセットの行を挟む，pc を 2 ずらす）がすべて FAIL，元のままは 5 つとも PASS．
修正前の版の `before_main` は実機・エミュレータとも FAIL（pc が ROM の中）．

## エミュレータとの違い（実機を正とする）

| 項目 | 実機 | エミュレータ（esp-emulator v1.4.0） |
|---|---|---|
| `csrrw x0, 0x000, x0` | 不正命令の例外（mcause 2，mtval 0x1073） | 例外にならず次へ進む |

`exc_test_run.py --emu` はこの違いを既知として扱う（エミュレータでは `csr0` の
probe に「例外なし」を期待する）．ほかの 4 つの場合と `ill32` の残り 3 命令は，
出力と最後の状態が実機と同じ．

## ファイル

| ファイル | 役割 |
|---|---|
| `exc_test.c` / `exc_test.h` | アプリケーション（main，タスク，フック） |
| `exc_test_asm.S` | 例外を起こす命令を 1 つ実行して戻る関数（途中からの再開を検出する作り） |
| `exc_test.yaml` → `exc_test.arxml` | OS の構成（`utils/abrex/abrex.py` で作る．YAML の真偽値は引用符で囲む: abrex.py が `True` と書き cfg が受け付けないため） |
| `exc_test_run.py` | ビルド・実行・判定 |
| `../../../obj/obj_m5stamp_esp32p4_exc_test/Makefile` | ビルド（sample1 の Makefile を読み，アプリケーションを差し替え，カバレッジ用に計装） |
