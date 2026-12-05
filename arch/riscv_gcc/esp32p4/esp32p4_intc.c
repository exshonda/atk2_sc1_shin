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
 *		ESP32-P4 (rev v1.x) の割込みコントローラとシステムタイマ（チップ依存部）
 *
 *  - CLIC: 割込みごとの設定（レベル，許可）と，しきい値
 *  - 割込みマトリクス: 周辺の割込み源 → CLIC の線
 *  - SYSTIMER: 64bit カウンタ（16MHz）と周期アラーム
 *
 *  確認の根拠と実機での確認結果は doc/esp32p4_notes.md の 1〜3 章．
 */
#include <stdint.h>
#include "soc/soc.h"
#include "soc/clic_reg.h"
#include "soc/interrupt_core0_reg.h"
#include "soc/systimer_reg.h"
#include "esp32p4.h"

/*
 *  CLIC の初期化
 *
 *  レベルに使うビット数（mnlbits）を 3 にし，外部割込みの線をすべて
 *  禁止・レベル 0 にする．しきい値は「すべて通す」にする．
 */
void
esp32p4_clic_init(void)
{
	uint32_t	line;

	REG_SET_FIELD(CLIC_INT_CONFIG_REG, CLIC_INT_CONFIG_MNLBITS, ESP32P4_CLIC_NLBITS);
	for (line = ESP32P4_CLIC_EXT_LINE_MIN; line <= ESP32P4_CLIC_EXT_LINE_MAX; line++) {
		esp32p4_clic_config_line(line, 0U, 0);
	}
	esp32p4_clic_set_threshold_raw(ESP32P4_CLIC_LEVEL_TO_BYTE(0U));
}

/*
 *  CLIC の線の設定（レベルトリガ，非ベクタ，M モード）
 *
 *  level は 0〜7．clicintctl には level を上位 3bit に置き，
 *  下位 5bit を 1 で埋めた値を書く．
 */
void
esp32p4_clic_config_line(uint32_t line, uint32_t level, int enable)
{
	REG_WRITE(CLIC_INT_CTRL_REG(line),
			  (ESP32P4_CLIC_LEVEL_TO_BYTE(level) << CLIC_INT_CTL_S)
			  | (CLIC_INT_ATTR_MODE_V << CLIC_INT_ATTR_MODE_S)	/* M モード */
			  | (enable ? CLIC_INT_IE : 0U));
}

/*
 *  しきい値の設定（8bit の生の値）
 *
 *  割込みは「clicintctl の値 > しきい値」のときだけ通る（実機で確認）．
 *  レベル l 以下をマスクするには ESP32P4_CLIC_LEVEL_TO_BYTE(l) を渡す．
 *  下位 5bit を埋めない値（l << 5）では，レベル l の割込みが通ってしまう．
 *
 *  v1.x ではしきい値がメモリマップドのレジスタにあり，書いた直後の
 *  数命令には効かないとされる（未検証）．読み戻してから戻る．
 */
void
esp32p4_clic_set_threshold_raw(uint32_t thresh)
{
	REG_WRITE(CLIC_INT_THRESH_REG, (thresh & CLIC_CPU_INT_THRESH_V) << CLIC_CPU_INT_THRESH_S);
	(void) REG_READ(CLIC_INT_THRESH_REG);
}

uint32_t
esp32p4_clic_get_threshold_raw(void)
{
	return((REG_READ(CLIC_INT_THRESH_REG) >> CLIC_CPU_INT_THRESH_S) & CLIC_CPU_INT_THRESH_V);
}

/*
 *  割込みマトリクス: 周辺の割込み源 source（soc/interrupts.h の番号）を，
 *  CLIC の線 line へ向ける（core0）．
 *
 *  マップレジスタには CLIC の線番号（外部割込みは 16〜47）をそのまま書く
 *  （実機で確認．16 を引いた番号ではない）．
 *  切り離すには，許可していない線へ向ける．
 */
void
esp32p4_intmtx_route(uint32_t source, uint32_t line)
{
	REG_WRITE(DR_REG_INTERRUPT_CORE0_BASE + 4U * source, line);
}

/*
 *  SYSTIMER: カウンタ（ユニット 0）の現在値を読む
 *
 *  値の取り込みを指示し，有効になるのを待ってから上位・下位を読む．
 *  取り込みは共有の状態なので，割込みと競合しないよう呼び出し側で
 *  排他すること．
 */
uint64_t
esp32p4_systimer_get_count(void)
{
	uint32_t	hi, lo;

	REG_WRITE(SYSTIMER_UNIT0_OP_REG, SYSTIMER_TIMER_UNIT0_UPDATE);
	while ((REG_READ(SYSTIMER_UNIT0_OP_REG) & SYSTIMER_TIMER_UNIT0_VALUE_VALID) == 0U) {
	}
	hi = REG_READ(SYSTIMER_UNIT0_VALUE_HI_REG);
	lo = REG_READ(SYSTIMER_UNIT0_VALUE_LO_REG);
	return(((uint64_t) hi << 32) | lo);
}

/*
 *  SYSTIMER: アラーム alarm（0〜2）を，period カウント周期の
 *  周期アラームとして動かし，割込みを許可する（カウンタはユニット 0）．
 *  最初の割込みは period カウント後．
 */
void
esp32p4_systimer_start_periodic(uint32_t alarm, uint32_t period)
{
	uint32_t	conf_reg = SYSTIMER_TARGET0_CONF_REG + 4U * alarm;
	uint32_t	load_reg = SYSTIMER_COMP0_LOAD_REG + 4U * alarm;
	uint32_t	work_en = SYSTIMER_TARGET0_WORK_EN >> alarm;

	REG_SET_BIT(SYSTIMER_CONF_REG, SYSTIMER_CLK_EN | SYSTIMER_TIMER_UNIT0_WORK_EN);
	REG_CLR_BIT(SYSTIMER_CONF_REG, work_en);
	/*
	 *  周期モードは，いったん外して反映してから入れ直す．
	 *  周期モードのまま設定を書き直すと，再開後に 1 回しか割込みが
	 *  入らない（実機で確認．doc/esp32p4_notes.md 3 章）．
	 */
	REG_WRITE(conf_reg, 0U);
	REG_WRITE(load_reg, 1U);
	REG_WRITE(conf_reg, (period & SYSTIMER_TARGET0_PERIOD_V) | SYSTIMER_TARGET0_PERIOD_MODE);
	REG_WRITE(load_reg, 1U);
	REG_WRITE(SYSTIMER_INT_CLR_REG, 1U << alarm);
	REG_SET_BIT(SYSTIMER_INT_ENA_REG, 1U << alarm);
	REG_SET_BIT(SYSTIMER_CONF_REG, work_en);
}

/*
 *  SYSTIMER: アラーム alarm を，カウンタが target になったときに 1 回だけ
 *  割込みを出すワンショットとして設定し，割込みを許可する
 */
void
esp32p4_systimer_set_oneshot(uint32_t alarm, uint64_t target)
{
	uint32_t	work_en = SYSTIMER_TARGET0_WORK_EN >> alarm;

	REG_SET_BIT(SYSTIMER_CONF_REG, SYSTIMER_CLK_EN | SYSTIMER_TIMER_UNIT0_WORK_EN);
	REG_CLR_BIT(SYSTIMER_CONF_REG, work_en);
	REG_WRITE(SYSTIMER_TARGET0_CONF_REG + 4U * alarm, 0U);
	REG_WRITE(SYSTIMER_TARGET0_HI_REG + 8U * alarm, (uint32_t)(target >> 32));
	REG_WRITE(SYSTIMER_TARGET0_LO_REG + 8U * alarm, (uint32_t) target);
	REG_WRITE(SYSTIMER_COMP0_LOAD_REG + 4U * alarm, 1U);
	REG_SET_BIT(SYSTIMER_INT_ENA_REG, 1U << alarm);
	REG_SET_BIT(SYSTIMER_CONF_REG, work_en);
}

void
esp32p4_systimer_stop(uint32_t alarm)
{
	REG_CLR_BIT(SYSTIMER_CONF_REG, SYSTIMER_TARGET0_WORK_EN >> alarm);
	REG_CLR_BIT(SYSTIMER_INT_ENA_REG, 1U << alarm);
	REG_WRITE(SYSTIMER_INT_CLR_REG, 1U << alarm);
}

/*
 *  SYSTIMER: アラームの割込み要求をクリアする（割込みハンドラから呼ぶ）
 */
void
esp32p4_systimer_clear_int(uint32_t alarm)
{
	REG_WRITE(SYSTIMER_INT_CLR_REG, 1U << alarm);
}
