# ESP32-P4 チップ依存部（`arch/riscv_gcc/esp32p4/`）

ESP32-P4 **rev v1.x** の HP コア core0（RISC-V RV32IMAFC，CLIC）で ATK2 を動かすための
チップ依存部．ESP-IDF には依存しない（取り込むのはレジスタ定義のヘッダだけ）．
プロセッサ依存部との境界は [`../common/README.md`](../common/README.md)，
ハードウェアの確認記録は [`doc/esp32p4_notes.md`](../../../doc/esp32p4_notes.md)．

| ファイル | 内容 |
|---|---|
| `chip_config.h` / `chip_config.c` | 割込み番号の範囲，CLIC の線とレベルとしきい値の操作，割込みマトリクスの接続，core1 の停止 |
| `chip_asm.inc` | `chip_set_thresh`（しきい値の書き込み．アセンブリ言語用） |
| `chip.tf` | 有効な割込み番号，`TNUM_INTPRI` = 7，CLIC の線の割り当てと割込みマトリクスの接続表の生成 |
| `Makefile.chip` | `-march=rv32imafc_zicsr_zifencei -mabi=ilp32f -mcmodel=medany`，コンパイラの場所，リンカスクリプト |
| `esp32p4_l2mem.ld` | リンカスクリプト（すべて L2MEM．XIP なし） |
| `esp32p4_init.c` | `hardware_init_hook`: RWDT（ブートローダが 9 秒で有効にして渡す）の停止 |
| `esp32p4_usj.c` | USB-Serial/JTAG への出力（ポーリング）と，USB ホストの再接続待ち |
| `esp32p4_intc.c` | CLIC・割込みマトリクス・SYSTIMER の低水準の操作 |
| `esp32p4_app_desc.c` | ブートローダが検査するアプリ記述子と，flash の 2 本目のセグメント |
| `esp32p4.h` | 上の関数の宣言と定数 |
| `vendor/` | ESP-IDF v5.5.4 から取り込んだレジスタ定義（`utils/esp32p4/import_esp32p4.py` で取り込む．手で編集しない） |

## 割込み番号と割込みマトリクス

- **割込み番号（`OsIsrInterruptNumber`）は割込みマトリクスの割込み源の番号**
  （`vendor/.../soc/interrupts.h` の `ETS_*_INTR_SOURCE`．C の範囲は列挙型に合わせて 0〜135 だが，
  rev v1.x でマップのレジスタがあるのは 0〜127 なので，cfg（`chip.tf` の `INTNO_VALID`）は 0〜127 だけを受け付ける）．
  例: USB-Serial/JTAG = 22，SYSTIMER のアラーム 0/1/2 = 53/54/55．
  列挙型は行を数えると 1 ずれるので，値は C の `_Static_assert` で確かめる
  （`target_config.c`，`target_hw_counter.c`）．
- CLIC の外部割込みの線（16〜47）は **cfg が静的に割り当てる**．`chip.tf` が，ISR に使われた
  割込み源を番号の小さい順に線 16, 17, ... へ割り当て（32 本を超えたら cfg のエラー），
  `Os_Lcfg.c` に接続表 `kernel_esp32p4_intmtx_tbl[]`（{割込み源, 線}，終端は
  `ESP32P4_INTMTX_END`）を出す．実行時に割り当てる仕組みは無い．
- `chip_initialize()` は，rev v1.x の 128 の割込み源（0〜127）を「切り離し」（値 6 = 内部の線 6．外部の線に
  来ないことを実測済み）にしてから，接続表どおりにつなぐ．CLIC の線 0〜47 は
  すべて禁止にしてから始める（カーネルが `x_config_int` で必要な線だけ設定・許可する）．
- マトリクスに書く値は CLIC の線番号そのもの（`doc/esp32p4_notes.md` 2 章）．

sample1 の場合の生成結果（`obj/obj_m5stamp_esp32p4/Os_Lcfg.c`）:

```
const ESP32P4_INTMTX_ROUTE kernel_esp32p4_intmtx_tbl[] = {
	{ 22U, 16U },     /* USB-Serial/JTAG -> 線 16 */
	{ 53U, 17U },     /* SYSTIMER アラーム 0 -> 線 17 */
	{ ESP32P4_INTMTX_END, 0U }
};
```

## 優先度とレベル

| ATK2 | CLIC |
|---|---|
| 割込み優先度 1〜7（`TNUM_INTPRI` = 7） | レベル 1〜7（`clicintctl` = `(l << 5) \| 0x1f`） |
| OS 割込み禁止 | しきい値 = `(C2ISR の最高レベル << 5) \| 0x1f` |
| 割込み優先度マスク l | しきい値 = `(l << 5) \| 0x1f`（l = 0 で何も止めない） |

しきい値はメモリマップドの `CLIC_INT_THRESH_REG`（0x20800008）の [31:24]．v1.x には
`mintthresh` CSR が無い．書いた後に読み戻す．

## その他

- **core1**: `chip_initialize()` が IDF の single core mode と同じ手順（クロック停止・
  リセット保持）で止め，LP_AON の起動番地を 0 にする．実測ではブートローダから渡った時点で
  既に止まっていた（`doc/esp32p4_notes.md` 9 章）．`esp32p4_core1_state_at_boot` に記録する．
- **CPU クロック**: ブートローダが設定した 90MHz のまま（変えない）．
- **ウォッチドッグ**: RWDT だけ止める（`esp32p4_init.c`）．MWDT0 はブートローダが止める．
- **v3.x は対象外**（CLIC とレジスタ定義が違う．`doc/esp32p4_notes.md` 0, 1 章）．
