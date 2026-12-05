# RISC-V プロセッサ依存部（`arch/riscv_gcc/common/`）

RISC-V RV32（CLIC つき，M モードだけ）に共通の処理を置く．**チップ固有の処理は書かない．**
しきい値の書き込みなどチップで違う操作は，チップ依存部が下の「境界」の名前で用意する．
最初の利用者は ESP32-P4（[`../esp32p4/README.md`](../esp32p4/README.md)．確認記録は
[`doc/esp32p4_notes.md`](../../../doc/esp32p4_notes.md)）．

| ファイル | 内容 |
|---|---|
| `start.S` | スタートアップ（gp / sp，FPU 有効化，`.bss` のゼロ埋め，`mtvec` / `mtvt` をカーネルのトラップの入口にする，`main` の呼び出し） |
| `riscv_clic.h` | CLIC 仕様に共通の定義（`mtvt`，`mtvec` の CLIC モード，`mcause` / `mstatus` の欄，レベルからしきい値への変換） |
| `prc_config.h` / `prc_config.c` | カーネルとのインタフェース（OS 割込み禁止，割込み優先度マスク，割込みの許可・禁止・属性，`activate_context`） |
| `prc_support.S` | トラップの入口と出口，ディスパッチャ，アイドル，`start_r`，フック呼び出しのスタック切り替え |
| `prc.tf` / `prc_check.tf` / `prc_offset.tf` / `prc_def.csv` / `prc_cfg1_out.h` | cfg のテンプレートとスタブ |
| `prc_kernel.h` / `prc_sil.h` / `prc_insn.h` / `Platform_Types.h` / `prc_rename.*` | 型・SIL・特殊命令・名前の付け替え |
| `Makefile.prc` | ビルドのプロセッサ依存部（ISA と ABI はチップ依存部が決める） |
| `clic_trap.S` | カーネルを使わない立ち上げ用プログラムのためのトラップ（カーネルは使わない） |

## 割込みの扱い

- **割込み優先度とレベル**: ATK2 の割込み優先度 p（`OsIsrInterruptPriority`，1〜`TNUM_INTPRI`，
  大きいほど高い）をそのまま CLIC の割込みレベル p にする．同じレベルどうしはネストしない．
  受け付けた割込みより高いレベルだけがネストする（CLIC の mil）．
- **割込み優先度マスク**: 内部表現は「止めるレベルの上限」（0 なら何も止めない）．
  CLIC のしきい値に `CLIC_LEVEL_TO_THRESH(nlbits, l)` = `(l << (8 - nlbits)) | 下位を 1` を書く．
  下位を 1 で埋めないと同じレベルの割込みが止まらない（`doc/esp32p4_notes.md` 1 章）．
- **OS 割込み禁止**（SuspendOSInterrupts，カーネル内の排他）: C2ISR の最高レベル以下を止める
  しきい値 `isr2_lock_thresh`（cfg が生成）を書く．C1ISR（C2ISR より高いレベル）は止まらない．
  解除は一番外側で，（モデル上の）割込み優先度マスク `current_iintpri` のしきい値に戻す．
  リソースの上限優先度（`x_set_ipm`）は `current_iintpri` を変え，解除時に反映する．
- **全割込み禁止**: `mstatus.MIE` = 0．
- **C2ISR**: 入口で `callevel_stat`，`p_runisr`，`current_iintpri` を保存して設定し，
  `MIE` = 1 にして ISR を呼ぶ．出口で `exit_isr2` を呼び，タスクへ戻るときに
  `p_runtsk != p_schedtsk` ならディスパッチする．
- **C1ISR と未登録の割込み**: カーネルの状態に触れずに呼ぶ（スタックの切り替えと例外の
  ネスト回数は数える）．出口でディスパッチしない．
- **CPU 例外**: OS 割込み禁止（ネストを数える）にして `call_protectionhk_main(E_OS_PROTECTION_EXCEPTION)`．
  戻ったら例外を起こした命令の次（16bit / 32bit を見分ける）から再開する．
  命令の取り出しでの例外（例外コード 0, 1, 12）は OS を終了する．

## スタック

- タスクに割り込んだ割込み・例外は，割り込まれたタスクのスタックにトラップフレーム
  （呼出し側保存の整数 16 本，`mepc`，`mcause`，浮動小数点 20 本，`fcsr`．160 バイト）を
  積んでから，非タスクコンテキスト用スタック（`ostkpt`）に切り替える．
  割込みの出口でディスパッチするときは，さらに呼出し先保存の整数 13 本と浮動小数点 12 本
  （112 バイト）をタスクのスタックに積む．タスクのスタックはこの 272 バイトを見込むこと
  （`TARGET_MIN_STKSZ` の目安）．
- ネストした割込み，フック（`stack_change_and_call_func_*`），アイドル処理は非タスク
  コンテキスト用スタックを使う．アイドル中は例外のネスト回数を 1 にする（V850 依存部と同じ）．
- RISC-V の呼出規約に合わせ，スタックポインタの初期値は 16 バイト境界に切り下げる
  （`activate_context`，`ostkpt` を使う箇所）．

## ディスパッチ

- タスクから: `dispatch` が呼出し先保存のレジスタを積み，再開番地を `dispatch_r` にする．
- 割込みの出口から: OS 割込み禁止にして呼出し先保存のレジスタを積み，再開番地を
  `ret_int_r` にしてから，**`mcause.mpil` = 0，`mpie` = 1，`mpp` = M にして `mret` で
  ディスパッチャへ抜ける**．こうしないと mil が割込みのレベルのまま残り，それ以下の
  割込みが止まる（`doc/esp32p4_notes.md` 8 章 E3）．`ret_int_r` は残りのレジスタと，
  割り込まれたときの `mepc` / `mcause` を戻して `mret` する．
- アイドル: `MIE` = 0 で OS 割込み禁止を解除して `wfi`，`MIE` = 1 で割込みを受け付ける
  （`wfi` は `MIE` = 0 でも起きる．同 E2）．
- ディスパッチャは PostTaskHook / PreTaskHook を呼び，`DisableAllInterrupts` のまま
  終わったタスクの全割込み禁止を解除する．

## チップ依存部との境界

プロセッサ依存部がチップ依存部（`chip_config.h`，`chip_asm.inc`，`chip.tf`，リンカスクリプト）に
求めるもの．標準の CLIC（しきい値が `mintthresh` CSR，割込みマトリクスが無い）のチップでも，
この表を満たせばプロセッサ依存部はそのまま使える．

### C のマクロと関数（`chip_config.h`．最後に `prc_config.h` を取り込む）

| 名前 | 内容 | ESP32-P4 |
|---|---|---|
| `TMIN_INTNO` / `TMAX_INTNO` / `TNUM_INT` | 割込み番号（`OsIsrInterruptNumber`）の範囲 | 割込み源 0〜135（cfg が受け付けるのは 0〜127） |
| `TBITW_CLIC_LEVEL` | CLIC のレベルのビット数（nlbits） | 3 |
| `TMIN_CLIC_LINE` / `TMAX_CLIC_LINE` / `TNUM_CLIC_LINE` | カーネルが使う CLIC の線の範囲（`mcause` の割込み番号） | 16 / 47 / 32 |
| `chip_clic_set_thresh(thresh)` | しきい値（8bit）を書く．**戻ったときには効いていること** | `CLIC_INT_THRESH_REG[31:24]` に書いて読み戻す |
| `chip_clic_line_config(line, level)` | 線を M モード・レベル検出・レベル `level`・禁止にする | `CLIC_INT_CTRL_REG(line)` |
| `chip_clic_line_enable(line)` / `chip_clic_line_disable(line)` | 線の割込みの許可・禁止 | 同上の IE |

### アセンブリ言語のマクロ（`chip_asm.inc`）

| 名前 | 内容 |
|---|---|
| `chip_set_thresh rv, rt` | しきい値（`rv` の 8bit 値）を書き，効くまで待つ．`rv` と `rt` は壊してよい |
| `chip_exc_allow_nest rt` | CPU 例外の入口（`mepc` / `mcause` / `mtval` を保存した後）と `return_main` で呼ぶ．例外の処理中でも次の例外を受け付けられる状態にする．`rt`，`t6`，`mepc`，`mcause` を壊す．ESP32-P4 は `MEXSTATUS.EXPT_VLD` を `mret` で消す（消さないと，フックの中の例外でロックアップする）．標準の RISC-V では空でよい |

### cfg のテンプレート（`chip.tf`．`target.tf` から `prc.tf` より前に取り込む）

| 名前 | 内容 |
|---|---|
| `INTNO_VALID` / `INTNO_CONTROLLABLE` / `INTNO_CREISR2_VALID` | 有効な割込み番号の並び |
| `TNUM_INTPRI` | 割込み優先度の段数（= 2^nlbits - 1） |
| `TMIN_CLIC_LINE` / `TMAX_CLIC_LINE` | C の同名マクロと同じ値 |
| `INT.CLICLINE[intno]` / `CLIC.INTNO[line]` | ISR の割込み番号と CLIC の線の対応（双方向）．割込み番号 = 線のチップなら恒等にする |
| 関数 `CHIP_GEN_OS_LCFG`（任意） | `prc.tf` が `Os_Lcfg.c` の末尾で呼ぶ．チップ固有の表を出す |

`prc.tf` はこれから次を生成する: `kernel_isr2_lock_thresh`，割込み番号から線への表
`kernel_clic_line_tbl[TNUM_INT]`（0 は割当て無し），線ごとの `kernel_isr_tbl[]` と
`kernel_isr_p_isrcb_tbl[]`（C1ISR と未登録は NULL）．

### リンカシンボルとフック

| 名前 | 種別 | 内容 |
|---|---|---|
| `__global_pointer$`，`_kernel_stack_top`，`__bss_start`，`__bss_end` | リンカシンボル | `start.S` が使う（`_kernel_stack_top` は `main`〜`StartOS` が使うスタック） |
| `hardware_init_hook()` | 関数（弱参照） | `.bss` のゼロ埋めより前に呼ばれる．**弱参照なので，ライブラリに入れるとリンクされない**．オブジェクトのままリンクすること |
| `software_init_hook()` | 関数（弱参照） | `.bss` のゼロ埋めの後，`main` の前に呼ばれる |
| `.text.prc_asm.trap_entry` | 節 | トラップの入口．64 バイト境界（`mtvec` の CLIC モード） |
| `.text.prc_asm.*`（`.text.prc_asm.trap_entry`，`.text.prc_asm.dispatch`，`ENABLE_RETURN_MAIN` のときの `.text.prc_asm.return_main`） | 節 | `prc_support.S` の全コード．チップ依存部のリンカスクリプトが `.text.start` の直後にまとめて置き，`__asm_text_start` / `__asm_text_end` で囲む（任意．トレースによるアセンブリのカバレッジで範囲のフィルタに使う．`arch/riscv_gcc/esp32p4/coverage/README.md`） |

ターゲット依存部は `target_initialize()` の中で，チップの初期化（割込みの線をすべて禁止に
する等）の後に `prc_initialize()`（`mtvec` / `mtvt` の設定）を呼ぶこと．

`start.S` も `.bss` のゼロ埋めの後（`main` の前）に `mtvec` / `mtvt` をカーネルのトラップの
入口 `kernel_trap_entry` にする．`main` の中，StartOS の前の CPU 例外を `exc_before_start`
（無限ループ）で受けるため（`doc/porting.txt` の「StartOS 前の CPU 例外」）．以前は
`prc_initialize()` まで前の段（ESP32-P4 ではブートローダが残した ROM の入口）のままで，
StartOS の前の例外はカーネルの入口を通らなかった（`doc/esp32p4_notes.md` 16 章）．
割込みはこの時点では `mstatus.MIE` = 0 なので来ない．入口は弱参照で，カーネルを
リンクしないプログラム（立ち上げ用など）では 0 になり，設定を飛ばす．

## 立ち上げ用プログラムのためのトラップ（`clic_trap.S`）

カーネルを使わない試験プログラム（`obj/obj_m5stamp_esp32p4_bringup/`）のためのもの．
`clic_trap_init()` で入口を設定し，割込みは `clic_handle_interrupt(intno)`，例外は
`riscv_handle_exception(mcause, mepc, mtval)` を呼ぶ．スタックは切り替えない．
