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
 *		sil.h のプロセッサ依存部（RISC-V RV32 用）
 */
#ifndef TOPPERS_PRC_SIL_H
#define TOPPERS_PRC_SIL_H

#define SIL_ENDIAN_LITTLE

#ifndef TOPPERS_MACRO_ONLY

/*
 *  全割込み禁止（mstatus.MIE = 0）．戻り値は禁止する前の mstatus
 */
LOCAL_INLINE uint32
TOPPERS_disint(void)
{
	uint32	mstatus;

	Asm("csrrci %0, mstatus, 8" : "=r" (mstatus) :: "memory");
	return(mstatus);
}

/*
 *  mstatus.MIE を TOPPERS_disint() の前の値に戻す
 */
LOCAL_INLINE void
TOPPERS_set_mie(uint32 mstatus)
{
	if ((mstatus & 0x8U) != 0U) {
		Asm("csrsi mstatus, 8" ::: "memory");
	}
}

#define SIL_PRE_LOC		uint32 TOPPERS_mstatus
#define SIL_LOC_INT()	((void) (TOPPERS_mstatus = TOPPERS_disint()))
#define SIL_UNL_INT()	(TOPPERS_set_mie(TOPPERS_mstatus))

/*
 *  メモリ空間のアクセス
 */
LOCAL_INLINE uint8
sil_reb_mem(void *mem)
{
	return(*((volatile uint8 *) mem));
}

LOCAL_INLINE void
sil_wrb_mem(void *mem, uint8 data)
{
	*((volatile uint8 *) mem) = data;
}

LOCAL_INLINE uint16
sil_reh_mem(void *mem)
{
	return(*((volatile uint16 *) mem));
}

LOCAL_INLINE void
sil_wrh_mem(void *mem, uint16 data)
{
	*((volatile uint16 *) mem) = data;
}

LOCAL_INLINE uint32
sil_rew_mem(void *mem)
{
	return(*((volatile uint32 *) mem));
}

LOCAL_INLINE void
sil_wrw_mem(void *mem, uint32 data)
{
	*((volatile uint32 *) mem) = data;
}

#endif /* TOPPERS_MACRO_ONLY */

#endif /* TOPPERS_PRC_SIL_H */
