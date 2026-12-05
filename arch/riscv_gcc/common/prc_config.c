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
 *		プロセッサ依存モジュール（RISC-V RV32 + CLIC 用）
 */
#include "kernel_impl.h"

/*
 *  例外（割込み/CPU 例外）のネスト回数
 */
uint32			except_nest_cnt;

/*
 *  x_nested_lock_os_int() のネスト回数
 */
volatile uint8	nested_lock_os_int_cnt;

/*
 *  （モデル上の）割込み優先度マスクの内部表現
 */
volatile uint8	current_iintpri;

/*
 *  CPU 例外の情報（デバッグ用）
 */
uint32			prc_exc_mcause;
uint32			prc_exc_mepc;
uint32			prc_exc_mtval;

/*
 *  トラップの入口（prc_support.S）
 */
extern void		trap_entry(void);

/*
 *  プロセッサ依存のハードウェアの初期化
 */
void
prc_hardware_initialize(void)
{
}

/*
 *  プロセッサ依存の初期化
 *  全割込み禁止状態で呼ばれる
 */
void
prc_initialize(void)
{
	uint32	vec = (uint32) &trap_entry;

	/*
	 *  カーネル起動時は非タスクコンテキストとして動作させるため 1 にする
	 */
	except_nest_cnt = 1U;
	nested_lock_os_int_cnt = 0U;
	current_iintpri = INT_IPM(0);
	chip_clic_set_thresh(LEVEL_TO_THRESH(0U));

	/*
	 *  トラップの入口（CLIC モード，非ベクタ）
	 *  mtvt は SHV = 1 の割込みを使わないので参照されないが，同じ番地にしておく
	 */
	Asm("csrw 0x307, %0" :: "r" (vec));
	Asm("csrw mtvec, %0" :: "r" (vec | MTVEC_MODE_CLIC));
}

/*
 *  プロセッサ依存の終了処理
 */
void
prc_terminate(void)
{
	clear_mie();
}

/*
 *  割込み要求ラインの属性の設定
 *  intpri は -1〜-TNUM_INTPRI．CLIC のレベル -intpri にする．
 */
void
x_config_int(InterruptNumberType intno, AttributeType intatr, PriorityType intpri)
{
	uint32	line;

	ASSERT(VALID_INTNO(intno));
	line = clic_line_tbl[intno - TMIN_INTNO];
	ASSERT(line != 0U);

	/* いったん禁止してからレベルを設定する */
	chip_clic_line_config(line, (uint32) INT_IPM(intpri));
	if ((intatr & ENABLE) != 0U) {
		chip_clic_line_enable(line);
	}
}

#ifndef OMIT_DEFAULT_INT_HANDLER

/*
 *  未定義の割込みが入った場合の処理
 */
void
default_int_handler(void)
{
	target_fput_str("Unregistered Interrupt occurs.");
	ASSERT(0);
}

#endif /* OMIT_DEFAULT_INT_HANDLER */
