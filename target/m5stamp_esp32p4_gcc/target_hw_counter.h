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
 *		ハードウェアカウンタのターゲット依存定義（M5Stamp P4 用）
 *
 *  MAIN_HW_COUNTER: ESP32-P4 の SYSTIMER（XTAL 40MHz / 2.5 = 16MHz）の
 *  ユニット 0（52bit のフリーランカウンタ）とアラーム 0（ワンショット）．
 *  1 ティック = 1us（SYSTIMER の 16 カウント）．NUCLEO-H563ZI の
 *  MAIN_HW_COUNTER（1MHz）と同じ刻みで，sample1 のティック数の意味がそろう．
 *  カウンタ値は（起動からのティック数）の下位 32bit で，
 *  OsCounterMaxAllowedValue = 0x7fffffff（最大値の 2 倍 + 1 = 0xffffffff）．
 */
#ifndef TOPPERS_TARGET_HW_COUNTER_H
#define TOPPERS_TARGET_HW_COUNTER_H

/*
 *  アラームの割込み番号（割込み源 ETS_SYSTIMER_TARGET0_INTR_SOURCE．
 *  target_hw_counter.c で列挙型と一致することを確かめている）と割込み優先度
 */
#define HWC_INTNO		UINT_C(53)
#define HWC_INTPRI		UINT_C(1)

/*
 *  使う SYSTIMER のアラーム
 */
#define HWC_ALARM		0U

/*
 *  1 ティックあたりの SYSTIMER のカウント数（16MHz / 1MHz = 2^4）
 */
#ifndef HWC_TICK_SHIFT
#define HWC_TICK_SHIFT		4U
#endif /* HWC_TICK_SHIFT */

/*
 *  ティックの周波数とサンプルプログラム用の定義
 */
#define TIMER_CLOCK_HZ	((uint32) 1000000)
#define TICK_FOR_10MS	(TIMER_CLOCK_HZ / 100U)

#ifndef TOPPERS_MACRO_ONLY

extern void		init_hwcounter_MAIN_HW_COUNTER(TickType maxval, TimeType nspertick);
extern void		start_hwcounter_MAIN_HW_COUNTER(void);
extern void		stop_hwcounter_MAIN_HW_COUNTER(void);
extern void		set_hwcounter_MAIN_HW_COUNTER(TickType exprtick);
extern TickType	get_hwcounter_MAIN_HW_COUNTER(void);
extern void		cancel_hwcounter_MAIN_HW_COUNTER(void);
extern void		trigger_hwcounter_MAIN_HW_COUNTER(void);
extern void		int_clear_hwcounter_MAIN_HW_COUNTER(void);
extern void		int_cancel_hwcounter_MAIN_HW_COUNTER(void);
extern void		increment_hwcounter_MAIN_HW_COUNTER(void);

#endif /* TOPPERS_MACRO_ONLY */

#endif /* TOPPERS_TARGET_HW_COUNTER_H */
