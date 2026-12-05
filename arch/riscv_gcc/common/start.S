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
 *		スタートアップモジュール（RISC-V RV32 用，プロセッサ依存部）
 *
 *  チップ固有の処理は書かない．チップ・ターゲット依存の初期化は，
 *  弱シンボルの hardware_init_hook / software_init_hook で差し込む．
 *
 *  前提（チップ依存部のリンカスクリプトが満たすこと）:
 *  - .text/.rodata/.data はローダ（ESP32-P4 では 2nd stage bootloader）
 *    が実行アドレスへ直接ロード済みで，.data の初期値コピーは不要．
 *  - __bss_start / __bss_end, _kernel_stack_top（初期スタックの上端），
 *    __global_pointer$ を定義する．
 */

#define TOPPERS_MACRO_ONLY
#include "riscv_clic.h"
#include "prc_rename.h"		/* trap_entry は kernel_trap_entry */

	.section .text.start, "ax"
	.globl	_start
	.type	_start, @function
_start:
	/* 割込みを禁止する（ローダから渡った状態に依存しない） */
	csrci	mstatus, 0x8			/* mstatus.MIE = 0 */

	/* gp, sp の設定 */
	.option	push
	.option	norelax
	la		gp, __global_pointer$
	.option	pop
	la		sp, _kernel_stack_top

	/* FPU を有効にする（mstatus.FS = Initial）．-mabi=ilp32f の前提 */
	li		t0, (1 << 13)
	csrs	mstatus, t0

	/* ハードウェア依存の初期化（ウォッチドッグの停止など） */
	la		t0, hardware_init_hook
	beqz	t0, 1f
	jalr	t0
1:
	/* .bss のゼロ埋め */
	la		a0, __bss_start
	la		a1, __bss_end
	j		3f
2:
	sw		zero, 0(a0)
	addi	a0, a0, 4
3:
	bltu	a0, a1, 2b

	/*
	 *  トラップの入口をカーネルのものにする（prc_initialize と同じ設定）．
	 *  ここで設定しないと，StartOS の中の prc_initialize までの例外
	 *  （main の中の例外など）は，ローダが残した mtvec（ESP32-P4 では ROM の
	 *  処理）へ行く．カーネルの入口は kerflg が FALSE なら exc_before_start
	 *  で止まる（doc/porting.txt「カーネル起動前に発生したCPU例外」）．
	 *  .bss（kerflg）のゼロ埋めの後に行う．この時点で mstatus.MIE = 0 なので
	 *  割込みは来ない．trap_entry を持たない立ち上げ用プログラム
	 *  （bringup など．弱シンボルで 0 になる）では設定しない．
	 */
	la		t0, trap_entry
	beqz	t0, 5f
	csrw	CSR_MTVT, t0
	ori		t0, t0, MTVEC_MODE_CLIC
	csrw	mtvec, t0
5:
	/* ソフトウェア依存の初期化 */
	la		t0, software_init_hook
	beqz	t0, 4f
	jalr	t0
4:
	call	main
6:
	j		6b
	.size	_start, . - _start

	.weak	hardware_init_hook
	.weak	software_init_hook
	.weak	trap_entry
