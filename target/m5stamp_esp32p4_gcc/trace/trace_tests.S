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
 *		トレースエンコーダの試験用の関数（実行経路が分かっているもの）
 *
 *  経路を確かめるために，分岐先には大域ラベルを付ける（デコード結果と
 *  ELF のシンボルで突き合わせる）．tt_loop と tt_indirect は，区間の
 *  始めと終わりで minstret を読み，その差（区間で完了した命令数）を返す．
 *  デコード結果の命令数と比べるため．
 */
#define CSR_MINSTRET	0xb02

	.section .text.tt, "ax"

/*
 *  uint32_t tt_loop(uint32_t n, uint32_t mask)
 *
 *  i = 0..n-1 について (i & mask) が 0 なら tt_loop_even，
 *  そうでなければ tt_loop_odd を通る．mask = 0 なら tt_loop_odd は通らない．
 *  戻り値: tt_loop_m0 の csrr から tt_loop_m1 の csrr までの minstret の差
 */
	.balign	4
	.globl	tt_loop
	.type	tt_loop, @function
tt_loop:
	.globl	tt_loop_m0
tt_loop_m0:
	csrr	a5, CSR_MINSTRET
	li		t0, 0
	li		t2, 0
	.globl	tt_loop_head
tt_loop_head:
	bgeu	t0, a0, tt_loop_m1
	and		t1, t0, a1
	bnez	t1, tt_loop_odd
	.globl	tt_loop_even
tt_loop_even:
	addi	t2, t2, 1
	j		tt_loop_next
	.globl	tt_loop_odd
tt_loop_odd:
	addi	t2, t2, 3
	.globl	tt_loop_next
tt_loop_next:
	addi	t0, t0, 1
	j		tt_loop_head
	.globl	tt_loop_m1
tt_loop_m1:
	csrr	a4, CSR_MINSTRET
	sub		a0, a4, a5
	ret
	.size	tt_loop, . - tt_loop

/*
 *  uint32_t tt_indirect(uint32_t sel)
 *
 *  sel = 0 なら tt_fa，それ以外なら tt_fb を jalr で呼ぶ（ELF だけからは
 *  飛び先が分からない分岐．トレースに飛び先のアドレスが載るはず）．
 */
	.balign	4
	.globl	tt_indirect
	.type	tt_indirect, @function
tt_indirect:
	addi	sp, sp, -16
	sw		ra, 12(sp)
	sw		s1, 8(sp)
	.globl	tt_ind_m0
tt_ind_m0:
	csrr	s1, CSR_MINSTRET
	la		t0, tt_fa
	beqz	a0, 1f
	la		t0, tt_fb
1:	jalr	t0
	.globl	tt_ind_m1
tt_ind_m1:
	csrr	a4, CSR_MINSTRET
	sub		a0, a4, s1
	lw		s1, 8(sp)
	lw		ra, 12(sp)
	addi	sp, sp, 16
	ret
	.size	tt_indirect, . - tt_indirect

	.balign	4
	.globl	tt_fa
	.type	tt_fa, @function
tt_fa:
	li		a1, 1
	addi	a1, a1, 1
	ret
	.size	tt_fa, . - tt_fa

	.balign	4
	.globl	tt_fb
	.type	tt_fb, @function
tt_fb:
	li		a1, 2
	addi	a1, a1, 2
	addi	a1, a1, 2
	ret
	.size	tt_fb, . - tt_fb

/*
 *  uint32_t tt_spin(volatile uint32_t *flag, uint32_t limit)
 *
 *  *flag が 0 でなくなるか limit 回まわるまで回る（割込みを待つ）．
 *  戻り値: 回った回数
 */
	.balign	4
	.globl	tt_spin
	.type	tt_spin, @function
tt_spin:
	li		t1, 0
	.globl	tt_spin_head
tt_spin_head:
	lw		t0, 0(a0)
	bnez	t0, tt_spin_out
	addi	t1, t1, 1
	bltu	t1, a1, tt_spin_head
	.globl	tt_spin_out
tt_spin_out:
	mv		a0, t1
	ret
	.size	tt_spin, . - tt_spin

/*
 *  void tt_storm(uint32_t n)
 *
 *  jalr による呼び出しと ret を n 回繰り返す（アドレスを載せたパケットが
 *  命令 3〜4 個ごとに出る．FIFO があふれる条件を作るため）．
 */
	.balign	4
	.globl	tt_storm
	.type	tt_storm, @function
tt_storm:
	mv		t2, ra
	la		t0, tt_storm_leaf
	.globl	tt_storm_head
tt_storm_head:
	beqz	a0, 2f
	jalr	t0
	addi	a0, a0, -1
	j		tt_storm_head
2:	mv		ra, t2
	ret
	.size	tt_storm, . - tt_storm

	.balign	4
	.globl	tt_storm_leaf
	.type	tt_storm_leaf, @function
tt_storm_leaf:
	ret
	.size	tt_storm_leaf, . - tt_storm_leaf

/*
 *  void tt_storm_mem(uint32_t n, volatile uint32_t *p)
 *
 *  tt_storm と同じだが，呼ばれる側が p に書いて読む（p はキャッシュを
 *  通らない L2MEM を指す．トレースの書き込みと L2MEM を取り合わせて，
 *  FIFO があふれる条件を作るため）．
 */
	.balign	4
	.globl	tt_storm_mem
	.type	tt_storm_mem, @function
tt_storm_mem:
	mv		t2, ra
	la		t0, tt_storm_mem_leaf
	.globl	tt_storm_mem_head
tt_storm_mem_head:
	beqz	a0, 2f
	jalr	t0
	addi	a0, a0, -1
	j		tt_storm_mem_head
2:	mv		ra, t2
	ret
	.size	tt_storm_mem, . - tt_storm_mem

	.balign	4
	.globl	tt_storm_mem_leaf
	.type	tt_storm_mem_leaf, @function
tt_storm_mem_leaf:
	sw		a0, 0(a1)
	sw		a0, 4(a1)
	lw		t1, 8(a1)
	ret
	.size	tt_storm_mem_leaf, . - tt_storm_mem_leaf
