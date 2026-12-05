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
 *		ハードウェアカウンタ（M5Stamp P4 用．ESP32-P4 の SYSTIMER）
 *
 *  SYSTIMER のユニット 0 は 16MHz で進む 52bit のフリーランカウンタ．
 *  起動時（init）の値を基準にして，(現在値 - 基準) / 16 をティック
 *  （1us）とし，その下位 32bit をカウンタ値とする（maxval2 = 0xffffffff）．
 *  満了の設定は，アラーム 0 をワンショットで，満了ティックの先頭の
 *  SYSTIMER の値に合わせる．
 *
 *  ESP32-P4 の SYSTIMER は，過ぎた時刻をアラームに設定するとすぐに割込みが
 *  立つ（doc/esp32p4_notes.md 9 章．実測）．trigger はこれを使う．
 *
 *  SYSTIMER の値の読み出し（UNIT_OP で取り込んでから読む）は共有の状態を
 *  使うので，全割込み禁止で行う．
 */
#include "kernel_impl.h"
#include "soc/interrupts.h"
#include "target_hw_counter.h"

_Static_assert(HWC_INTNO == ETS_SYSTIMER_TARGET0_INTR_SOURCE + HWC_ALARM, "HWC_INTNO");

/*
 *  ティック 0 にあたる SYSTIMER の値
 */
static uint64	hwc_base;

/*
 *  SYSTIMER の現在値（全割込み禁止で読む）
 */
static uint64
hwc_now(void)
{
	uint64	now;
	SIL_PRE_LOC;

	SIL_LOC_INT();
	now = esp32p4_systimer_get_count();
	SIL_UNL_INT();
	return(now);
}

/*
 *  基準からのティック数（64bit）
 */
static uint64
hwc_ticks(uint64 now)
{
	return((now - hwc_base) >> HWC_TICK_SHIFT);
}

void
init_hwcounter_MAIN_HW_COUNTER(TickType maxval, TimeType nspertick)
{
	(void) nspertick;
	ASSERT(maxval == 0xffffffffU);	/* maxval2 が渡る */
	esp32p4_systimer_stop(HWC_ALARM);
	hwc_base = hwc_now();
}

void
start_hwcounter_MAIN_HW_COUNTER(void)
{
	/* フリーランカウンタは常に動いている */
}

void
stop_hwcounter_MAIN_HW_COUNTER(void)
{
	esp32p4_systimer_stop(HWC_ALARM);
}

/*
 *  満了時刻の設定
 *  exprtick が現在より前（現在から maxval を超えて先）なら，すぐに
 *  割込みを立てる．カーネルも設定後に現在値を読み，過ぎていれば
 *  trigger を呼ぶ．
 */
void
set_hwcounter_MAIN_HW_COUNTER(TickType exprtick)
{
	uint64	now = hwc_now();
	uint64	cur = hwc_ticks(now);
	uint32	diff = (uint32) exprtick - (uint32) cur;
	uint64	target;

	if (diff > 0x7fffffffU) {
		target = now;
	}
	else {
		target = hwc_base + ((cur + diff) << HWC_TICK_SHIFT);
	}
	esp32p4_systimer_set_oneshot(HWC_ALARM, target);
}

TickType
get_hwcounter_MAIN_HW_COUNTER(void)
{
	return((TickType) hwc_ticks(hwc_now()));
}

void
cancel_hwcounter_MAIN_HW_COUNTER(void)
{
	esp32p4_systimer_stop(HWC_ALARM);
}

void
trigger_hwcounter_MAIN_HW_COUNTER(void)
{
	esp32p4_systimer_set_oneshot(HWC_ALARM, hwc_now());
}

void
int_clear_hwcounter_MAIN_HW_COUNTER(void)
{
	esp32p4_systimer_clear_int(HWC_ALARM);
}

void
int_cancel_hwcounter_MAIN_HW_COUNTER(void)
{
	esp32p4_systimer_clear_int(HWC_ALARM);
}

void
increment_hwcounter_MAIN_HW_COUNTER(void)
{
	/* 未サポート */
}
