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
 */
#include "kernel_impl.h"
#include "soc/interrupts.h"
#include "soc/interrupt_core0_reg.h"
#include "soc/hp_sys_clkrst_reg.h"
#include "soc/lp_system_reg.h"

/*
 *  割込み番号の範囲が割込み源の列挙型と合っていること
 */
_Static_assert(ETS_MAX_INTR_SOURCE == TNUM_INT, "TNUM_INT must equal ETS_MAX_INTR_SOURCE");
_Static_assert(ETS_ASSIST_DEBUG_INTR_SOURCE + 1 == ESP32P4_V1_TNUM_INTMTX, "last v1.x source");
_Static_assert(CLIC_LEVEL_TO_THRESH(TBITW_CLIC_LEVEL, 2) == 0x5f, "threshold formula");

/*
 *  ブートローダから渡った時点の core1 の状態
 */
uint32	esp32p4_core1_state_at_boot;

/*
 *  core1 を止める
 *
 *  ESP-IDF の single core mode（esp_system/port/cpu_start.c）と同じく，
 *  クロックを止めてリセットを保持する．さらに，LP_AON にあって
 *  リセットをまたいで残る core1 の起動番地を 0 にする（core1 を後で
 *  解放したときに前回の番地へ飛ばないように．doc/esp32p4_notes.md 5 章）．
 *  実測では，ブートローダから渡った時点で core1 は既にクロック停止・
 *  リセット保持だった（同 9 章）．状態は記録だけしておく．
 */
static void
esp32p4_core1_stop(void)
{
	uint32	state = 0U;

	if (REG_GET_BIT(HP_SYS_CLKRST_SOC_CLK_CTRL0_REG, HP_SYS_CLKRST_REG_CORE1_CPU_CLK_EN) != 0U) {
		state |= 0x1U;
	}
	if (REG_GET_BIT(HP_SYS_CLKRST_HP_RST_EN0_REG, HP_SYS_CLKRST_REG_RST_EN_CORE1_GLOBAL) == 0U) {
		state |= 0x2U;
	}
	esp32p4_core1_state_at_boot = state;

	REG_CLR_BIT(HP_SYS_CLKRST_SOC_CLK_CTRL0_REG, HP_SYS_CLKRST_REG_CORE1_CPU_CLK_EN);
	REG_SET_BIT(HP_SYS_CLKRST_HP_RST_EN0_REG, HP_SYS_CLKRST_REG_RST_EN_CORE1_GLOBAL);
	REG_WRITE(LP_SYSTEM_REG_BOOT_ADDR_HP_CORE1_REG, 0U);
}

/*
 *  チップ依存の初期化
 *  全割込み禁止状態で，prc_initialize() より前に呼ぶ
 */
void
chip_initialize(void)
{
	const ESP32P4_INTMTX_ROUTE	*p_route;
	uint32						i;

	esp32p4_core1_stop();

	/*
	 *  CLIC: レベルのビット数を設定し，すべての線を禁止する
	 *  （内部の線 0〜15 も，ブートローダや ROM が残した設定を消す）
	 */
	REG_SET_FIELD(CLIC_INT_CONFIG_REG, CLIC_INT_CONFIG_MNLBITS, TBITW_CLIC_LEVEL);
	for (i = 0U; i <= TMAX_CLIC_LINE; i++) {
		chip_clic_line_config(i, 0U);
	}

	/*
	 *  割込みマトリクス: すべての割込み源を切り離してから，cfg が生成した
	 *  接続表どおりにつなぐ
	 */
	for (i = 0U; i < ESP32P4_V1_TNUM_INTMTX; i++) {
		REG_WRITE(DR_REG_INTERRUPT_CORE0_BASE + 4U * i, ESP32P4_INTMTX_DISCONNECT);
	}
	for (p_route = kernel_esp32p4_intmtx_tbl;
		 p_route->source != ESP32P4_INTMTX_END; p_route++) {
		REG_WRITE(DR_REG_INTERRUPT_CORE0_BASE + 4U * p_route->source, p_route->line);
	}
}

/*
 *  チップ依存の終了処理
 */
void
chip_terminate(void)
{
	uint32	i;

	for (i = 0U; i <= TMAX_CLIC_LINE; i++) {
		chip_clic_line_disable(i);
	}
}
