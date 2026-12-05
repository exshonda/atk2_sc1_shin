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
 *		RISC-V CLIC のトラップの入口と出口（プロセッサ依存部）
 *
 *  CLIC モード（mtvec.MODE = 3）で，非ベクタ（SHV = 0）の割込みと例外を
 *  この 1 か所で受ける．
 *
 *  割込みのネスト:
 *    ハードウェアは割込みを受け付けると，mil をその割込みのレベルにし，
 *    受付前の mil を mcause.mpil に，mstatus.MIE を mpie に退避して MIE を 0 にする．
 *    ここでは mepc と mcause を保存してから MIE を 1 に戻すので，
 *    受け付けた割込みより高いレベルの割込みだけがネストする．
 *    出口で mcause を書き戻してから mret するので，mil と MIE が元に戻る．
 *
 *  保存するのは呼び出し側保存のレジスタ（整数 16 本，浮動小数点 20 本と fcsr）と
 *  mepc，mcause．呼び出された側保存のレジスタは C の関数が保存する．
 *  スタックは割り込まれた側のものをそのまま使う．
 */
#define TOPPERS_MACRO_ONLY
#include "riscv_clic.h"

#define FRAME_SIZE	160

	.section .text.clic_trap, "ax"
	.balign	64			/* CLIC モードの mtvec は 64 バイト境界 */
	.globl	clic_trap_entry
	.type	clic_trap_entry, @function
clic_trap_entry:
	addi	sp, sp, -FRAME_SIZE
	sw		ra,   0(sp)
	sw		t0,   4(sp)
	sw		t1,   8(sp)
	sw		t2,  12(sp)
	sw		a0,  16(sp)
	sw		a1,  20(sp)
	sw		a2,  24(sp)
	sw		a3,  28(sp)
	sw		a4,  32(sp)
	sw		a5,  36(sp)
	sw		a6,  40(sp)
	sw		a7,  44(sp)
	sw		t3,  48(sp)
	sw		t4,  52(sp)
	sw		t5,  56(sp)
	sw		t6,  60(sp)
	csrr	t0, mepc
	sw		t0,  64(sp)
	csrr	t1, mcause
	sw		t1,  68(sp)
	fsw		ft0,  72(sp)
	fsw		ft1,  76(sp)
	fsw		ft2,  80(sp)
	fsw		ft3,  84(sp)
	fsw		ft4,  88(sp)
	fsw		ft5,  92(sp)
	fsw		ft6,  96(sp)
	fsw		ft7, 100(sp)
	fsw		fa0, 104(sp)
	fsw		fa1, 108(sp)
	fsw		fa2, 112(sp)
	fsw		fa3, 116(sp)
	fsw		fa4, 120(sp)
	fsw		fa5, 124(sp)
	fsw		fa6, 128(sp)
	fsw		fa7, 132(sp)
	fsw		ft8, 136(sp)
	fsw		ft9, 140(sp)
	fsw		ft10, 144(sp)
	fsw		ft11, 148(sp)
	frcsr	t2
	sw		t2, 152(sp)

	bgez	t1, 1f					/* mcause[31] = 0 なら例外 */

	/* 割込み: 割込み番号を引数に，ネストを許して処理関数を呼ぶ */
	li		t2, MCAUSE_CODE_MASK
	and		a0, t1, t2
	csrsi	mstatus, MSTATUS_MIE
	call	clic_handle_interrupt
	csrci	mstatus, MSTATUS_MIE
	j		2f

1:	/* 例外 */
	mv		a0, t1
	csrr	a1, mepc
	csrr	a2, mtval
	call	riscv_handle_exception

2:	/* 出口: mepc, mcause（mpil, mpie を含む）を戻して mret */
	lw		t0,  64(sp)
	csrw	mepc, t0
	lw		t1,  68(sp)
	csrw	mcause, t1
	lw		t2, 152(sp)
	fscsr	t2
	flw		ft0,  72(sp)
	flw		ft1,  76(sp)
	flw		ft2,  80(sp)
	flw		ft3,  84(sp)
	flw		ft4,  88(sp)
	flw		ft5,  92(sp)
	flw		ft6,  96(sp)
	flw		ft7, 100(sp)
	flw		fa0, 104(sp)
	flw		fa1, 108(sp)
	flw		fa2, 112(sp)
	flw		fa3, 116(sp)
	flw		fa4, 120(sp)
	flw		fa5, 124(sp)
	flw		fa6, 128(sp)
	flw		fa7, 132(sp)
	flw		ft8, 136(sp)
	flw		ft9, 140(sp)
	flw		ft10, 144(sp)
	flw		ft11, 148(sp)
	lw		ra,   0(sp)
	lw		t0,   4(sp)
	lw		t1,   8(sp)
	lw		t2,  12(sp)
	lw		a0,  16(sp)
	lw		a1,  20(sp)
	lw		a2,  24(sp)
	lw		a3,  28(sp)
	lw		a4,  32(sp)
	lw		a5,  36(sp)
	lw		a6,  40(sp)
	lw		a7,  44(sp)
	lw		t3,  48(sp)
	lw		t4,  52(sp)
	lw		t5,  56(sp)
	lw		t6,  60(sp)
	addi	sp, sp, FRAME_SIZE
	mret
	.size	clic_trap_entry, . - clic_trap_entry

/*
 *  トラップの入口を設定する
 *  mtvt にも同じ番地を入れておく（SHV = 1 の割込みを使わないので参照されない）
 */
	.section .text.clic_trap_init, "ax"
	.globl	clic_trap_init
	.type	clic_trap_init, @function
clic_trap_init:
	la		t0, clic_trap_entry
	csrw	CSR_MTVT, t0
	ori		t0, t0, MTVEC_MODE_CLIC
	csrw	mtvec, t0
	ret
	.size	clic_trap_init, . - clic_trap_init
