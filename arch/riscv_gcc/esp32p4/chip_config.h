/*
 *  TOPPERS ATK2
 *      Toyohashi Open Platform for Embedded Real-Time Systems
 *      Automotive Kernel Version 2
 *
 *  Copyright (C) 2026 by Center for Embedded Computing Systems
 *              Graduate School of Information Science, Nagoya Univ., JAPAN
 *
 *  上記著作権者は，以下の(1)～(4)の条件を満たす場合に限り，本ソフトウェ
 *  ア（本ソフトウェアを改変したものを含む．以下同じ）を使用・複製・改
 *  変・再配布（以下，利用と呼ぶ）することを無償で許諾する．
 *  (1) 本ソフトウェアをソースコードの形で利用する場合には，上記の著作
 *      権表示，この利用条件および下記の無保証規定が，そのままの形でソー
 *      スコード中に含まれていること．
 *  (2) 本ソフトウェアを，ライブラリ形式など，他のソフトウェア開発に使
 *      用できる形で再配布する場合には，再配布に伴うドキュメント（利用
 *      者マニュアルなど）に，上記の著作権表示，この利用条件および下記
 *      の無保証規定を掲載すること．
 *  (3) 本ソフトウェアを，機器に組み込むなど，他のソフトウェア開発に使
 *      用できない形で再配布する場合には，次のいずれかの条件を満たすこ
 *      と．
 *    (a) 再配布に伴うドキュメント（利用者マニュアルなど）に，上記の著
 *        作権表示，この利用条件および下記の無保証規定を掲載すること．
 *    (b) 再配布の形態を，別に定める方法によって，TOPPERSプロジェクトに
 *        報告すること．
 *  (4) 本ソフトウェアの利用により直接的または間接的に生じるいかなる損
 *      害からも，上記著作権者およびTOPPERSプロジェクトを免責すること．
 *      また，本ソフトウェアのユーザまたはエンドユーザからのいかなる理
 *      由に基づく請求からも，上記著作権者およびTOPPERSプロジェクトを
 *      免責すること．
 *
 *  本ソフトウェアは，AUTOSAR（AUTomotive Open System ARchitecture）仕
 *  様に基づいている．上記の許諾は，AUTOSARの知的財産権を許諾するもので
 *  はない．AUTOSARは，AUTOSAR仕様に基づいたソフトウェアを商用目的で利
 *  用する者に対して，AUTOSARパートナーになることを求めている．
 *
 *  本ソフトウェアは，無保証で提供されているものである．上記著作権者お
 *  よびTOPPERSプロジェクトは，本ソフトウェアに関して，特定の使用目的
 *  に対する適合性も含めて，いかなる保証も行わない．また，本ソフトウェ
 *  アの利用により直接的または間接的に生じたいかなる損害に関しても，そ
 *  の責任を負わない．
 */

/*
 *		チップ依存モジュール（ESP32-P4 rev v1.x 用）
 *
 *  このインクルードファイルは，target_config.h（または，そこからインク
 *  ルードされるファイル）のみからインクルードされる．
 *
 *  割込み番号（INTNO）は割込みマトリクスの割込み源の番号
 *  （soc/interrupts.h の ETS_*_INTR_SOURCE）．ISR に使う割込み源には，
 *  cfg（chip.tf）が CLIC の外部割込みの線（16〜47）を静的に割り当て，
 *  割込みマトリクスの接続表を生成する．chip_initialize() がその表どおりに
 *  接続する．
 */
#ifndef TOPPERS_CHIP_CONFIG_H
#define TOPPERS_CHIP_CONFIG_H

/*
 *  割込み番号の範囲（割込み源の番号．ETS_MAX_INTR_SOURCE = 136．
 *  chip_config.c で列挙型と一致することを確かめている）
 */
#define TMIN_INTNO		UINT_C(0)
#define TMAX_INTNO		UINT_C(135)
#define TNUM_INT		UINT_C(136)

/*
 *  CLIC
 *  レベルは 3bit（NLBITS = 3）．ATK2 の割込み優先度 1〜7 をレベル 1〜7 にする．
 *  カーネルが使う線は外部割込みの 16〜47．
 */
#define TBITW_CLIC_LEVEL	3
#define TMIN_CLIC_LINE		16
#define TMAX_CLIC_LINE		47
#define TNUM_CLIC_LINE		32

/*
 *  割込みマトリクスで「どの外部の線にもつながない」ときに書く値
 *  （内部の線 6 を指す．実測で，外部の線には来ないことを確かめた）
 */
#define ESP32P4_INTMTX_DISCONNECT	6U

/*
 *  rev v1.x で割込みマトリクスにマップのレジスタがある割込み源の数（0〜127）．
 *  列挙型の 133〜135 は v3.x だけの割込み源で，v1.x ではその番地
 *  （0x500D6200〜）に INTR_STATUS や CLOCK_GATE のレジスタがある
 */
#define ESP32P4_V1_TNUM_INTMTX		128U

#ifndef TOPPERS_MACRO_ONLY

#include <stdint.h>
#include "soc/soc.h"
#include "soc/clic_reg.h"
#include "esp32p4.h"

/*
 *  CLIC のしきい値の設定（8bit）．読み戻して反映を待つ
 */
LOCAL_INLINE void
chip_clic_set_thresh(uint32 thresh)
{
	REG_WRITE(CLIC_INT_THRESH_REG, (thresh & CLIC_CPU_INT_THRESH_V) << CLIC_CPU_INT_THRESH_S);
	(void) REG_READ(CLIC_INT_THRESH_REG);
}

/*
 *  CLIC の線の設定: M モード，レベル検出，割込みレベル level，禁止
 */
LOCAL_INLINE void
chip_clic_line_config(uint32 line, uint32 level)
{
	REG_WRITE(CLIC_INT_CTRL_REG(line),
			  (ESP32P4_CLIC_LEVEL_TO_BYTE(level) << CLIC_INT_CTL_S)
			  | (CLIC_INT_ATTR_MODE_V << CLIC_INT_ATTR_MODE_S));
}

/*
 *  CLIC の線の割込みの許可と禁止
 *  IE のバイト（BYTE_CLIC_INT_IE_REG）だけを書き，保留（IP）には触れない．
 *  以前はワードの読み書きで IP を 0 にしていたが，それではエッジ検出の線で
 *  禁止中に立った要求が許可（EnableInterruptSource）で消え，ISR が
 *  起動しなかった（AKTSP の DisableInterruptSource_nml_1/2 で検出．
 *  doc/esp32p4_notes.md 11 章）．レベル検出の線の IP は入力に従うので，
 *  どちらの書き方でも変わらない．
 */
LOCAL_INLINE void
chip_clic_line_enable(uint32 line)
{
	*((volatile uint8 *) BYTE_CLIC_INT_IE_REG(line)) = 1U;
}

LOCAL_INLINE void
chip_clic_line_disable(uint32 line)
{
	*((volatile uint8 *) BYTE_CLIC_INT_IE_REG(line)) = 0U;
	(void) *((volatile uint8 *) BYTE_CLIC_INT_IE_REG(line));
}

/*
 *  割込みマトリクスの接続表（cfg が chip.tf から生成する）
 *  source が ESP32P4_INTMTX_END の要素で終わる
 */
#define ESP32P4_INTMTX_END	0xffffU

typedef struct {
	uint16	source;		/* 割込み源の番号（= 割込み番号） */
	uint16	line;		/* CLIC の線 */
} ESP32P4_INTMTX_ROUTE;

extern const ESP32P4_INTMTX_ROUTE	kernel_esp32p4_intmtx_tbl[];

/*
 *  ブートローダから渡った時点の core1 の状態（chip_initialize が記録する）
 *    bit0: クロックが有効，bit1: リセットが解除されていた
 */
extern uint32	esp32p4_core1_state_at_boot;

/*
 *  チップ依存の初期化と終了処理
 */
extern void	chip_initialize(void);
extern void	chip_terminate(void);

#endif /* TOPPERS_MACRO_ONLY */

/*
 *  プロセッサ依存モジュール（RISC-V RV32 + CLIC）
 */
#include "prc_config.h"

#endif /* TOPPERS_CHIP_CONFIG_H */
