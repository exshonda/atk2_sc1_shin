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
 *  CPU 例外の経路の試験（M5Stamp P4，フェーズ 7）: 例外を起こす命令
 *
 *  どの関数も，例外を起こす命令を 1 つ実行し，カーネルがその次の命令から
 *  再開したら bit0 を立てて戻る．s0 を作業領域 exc_test_scratch に向けてから
 *  実行するので，csrrw x0, cycle, x0（0xc0001073）の途中（上位 16 ビット
 *  0xc000 = c.sw s0, 0(s0)）から再開すると exc_test_scratch が書き換わり，
 *  bit1 が立つ．上位 16 ビットが 0 の 32 ビット命令（csr0，ecall）の途中から
 *  再開すると c.unimp になり，例外がもう 1 回起きる（フックの回数で分かる）．
 */
	.option	norvc

	.section .bss.exc_test_scratch, "aw", @nobits
	.balign	4
exc_test_scratch:
	.space	4

	.macro	probe name, insn_directive, insn
	.section .text.exc_test_probe_\name, "ax"
	.balign	4
	.globl	exc_test_probe_\name
	.type	exc_test_probe_\name, @function
exc_test_probe_\name:
	addi	sp, sp, -16
	sw		s0, 0(sp)
	la		s0, exc_test_scratch
	sw		zero, 0(s0)
	li		a0, 0
	.globl	exc_test_insn_\name
exc_test_insn_\name:
	\insn_directive	\insn
	li		a0, 1
	lw		t0, 0(s0)
	beqz	t0, 1f
	ori		a0, a0, 2
1:
	lw		s0, 0(sp)
	addi	sp, sp, 16
	ret
	.size	exc_test_probe_\name, . - exc_test_probe_\name
	.endm

	probe	c16, .2byte, 0x0000			/* c.unimp */
	probe	csr0, .4byte, 0x00001073	/* csrrw x0, 0x000, x0 */
	probe	cycle, .4byte, 0xc0001073	/* csrrw x0, cycle, x0 */
	probe	ecall, .4byte, 0x00000073	/* ecall */
