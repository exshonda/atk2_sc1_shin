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
 *		RISC-V CLIC の共通定義（プロセッサ依存部）
 *
 *  RISC-V CLIC 仕様に共通のものだけを置く．チップによって違うもの
 *  （mintstatus の CSR 番号，しきい値がメモリマップドかどうか，
 *  割込みごとのレジスタの番地）はチップ依存部で定義する．
 */
#ifndef TOPPERS_RISCV_CLIC_H
#define TOPPERS_RISCV_CLIC_H

/*
 *  CSR 番号
 */
#define CSR_MTVT			0x307	/* 割込みベクタ表の基底（CLIC） */

/*
 *  mtvec の MODE（下位 2bit）．3 で CLIC モード
 *  CLIC モードで非ベクタ（SHV=0）の割込みと例外は，
 *  mtvec[31:6]（64 バイト境界）へ飛ぶ．
 */
#define MTVEC_MODE_CLIC		0x3

/*
 *  mcause（CLIC モード）
 *    [31]    割込みなら 1
 *    [29:28] mpp（mstatus.MPP の別名）
 *    [27]    mpie（mstatus.MPIE の別名）
 *    [23:16] mpil（割込み受付前の割込みレベル．mret で mil に戻る）
 *    [11:0]  割込み番号／例外コード
 */
#define MCAUSE_INTERRUPT	0x80000000U
#define MCAUSE_MPP_M		0x30000000U
#define MCAUSE_MPIE			0x08000000U
#define MCAUSE_MPIL_SHIFT	16
#define MCAUSE_MPIL_MASK	0x00ff0000U
#define MCAUSE_CODE_MASK	0x00000fffU

/*
 *  mstatus
 */
#define MSTATUS_MIE			0x00000008U
#define MSTATUS_MPIE		0x00000080U
#define MSTATUS_MPP_M		0x00001800U
#define MSTATUS_FS_INITIAL	0x00002000U

/*
 *  割込みレベルとしきい値（CLIC 仕様）
 *
 *  CLIC の割込みは，clicintctl の上位 nlbits がレベル，残りの下位ビットは
 *  1 で埋めて 8bit の値として比べられ，「その値 > しきい値」のとき受け付け
 *  られる．レベル l 以下を止めるしきい値は (l << (8 - nlbits)) | 下位を 1．
 *  下位を 0 にすると，レベル l の割込みが止まらない（doc/esp32p4_notes.md 1 章）．
 */
#define CLIC_LEVEL_TO_THRESH(nlbits, level) \
		((((level) << (8 - (nlbits))) | ((1 << (8 - (nlbits))) - 1)) & 0xff)

#ifndef TOPPERS_MACRO_ONLY

#include <stdint.h>

/*
 *  以下はカーネルを使わない立ち上げ用プログラム（clic_trap.S）のためのもの
 */

/*
 *  トラップの入口を mtvec / mtvt に設定する（clic_trap.S）
 */
extern void	clic_trap_init(void);

/*
 *  トラップの入口から呼ぶ関数（チップ依存部・ターゲット依存部が用意する）
 *
 *  clic_handle_interrupt は mstatus.MIE = 1（ネスト可）で呼ばれる．
 *  受け付けた割込みのレベル以下の割込みは，ハードウェア（mil）で
 *  マスクされている．
 */
extern void	clic_handle_interrupt(uint32_t intno);
extern void	riscv_handle_exception(uint32_t mcause, uint32_t mepc, uint32_t mtval);

#endif /* TOPPERS_MACRO_ONLY */
#endif /* TOPPERS_RISCV_CLIC_H */
