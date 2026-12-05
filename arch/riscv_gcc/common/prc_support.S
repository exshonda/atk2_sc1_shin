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
 *		プロセッサ依存モジュール アセンブリ言語部（RISC-V RV32 + CLIC 用）
 *
 *  ATK2 の V850 依存部（arch/v850_gcc/prc_support.S）と同じ構成をとる．
 *    - 割込みと例外は，CLIC モード・非ベクタ（SHV = 0）の 1 か所の入口
 *      （trap_entry）で受ける．
 *    - タスクに割り込んだときは非タスクコンテキスト用スタック（ostkpt）に
 *      切り替える．割込みのネストは except_nest_cnt で数える．
 *    - 割込みの出口でディスパッチが必要なときは，割り込まれたタスクの
 *      スタックに呼出し先保存レジスタを積み，mcause.mpil = 0 にして mret で
 *      dispatcher へ抜ける（mil を 0 に戻すため．doc/esp32p4_notes.md 8 章）．
 *      タスクを再開するときは ret_int_r で残りを戻して mret する．
 *    - アイドル処理は，非タスクコンテキスト用スタックの上で，
 *      except_nest_cnt = 1 のまま wfi で割込みを待つ．
 *
 *  状態の約束:
 *    タスク実行中      mil = 0，MIE = 1（全割込み禁止中を除く），
 *                      しきい値 = LEVEL_TO_THRESH(current_iintpri)
 *                      （OS 割込み禁止中は isr2_lock_thresh）
 *    ディスパッチャ    OS 割込み禁止（nested_lock_os_int_cnt = 1，
 *                      しきい値 = isr2_lock_thresh），MIE = 1，mil = 0
 *
 *  チップ固有の操作は chip_asm.inc の chip_set_thresh マクロだけを使う．
 */
#define TOPPERS_MACRO_ONLY
#define UINT_C(val)		(val)
#define ULONG_C(val)	(val)
#define CAST(type, val)	(val)
#include "kernel_impl.h"
#include "offset.h"
#include "chip_asm.inc"

/*
 *  トラップフレーム（割り込まれたスタックに積む．呼出し側保存のレジスタ）
 */
#define TF_RA		0
#define TF_T0		4
#define TF_T1		8
#define TF_T2		12
#define TF_A0		16
#define TF_A1		20
#define TF_A2		24
#define TF_A3		28
#define TF_A4		32
#define TF_A5		36
#define TF_A6		40
#define TF_A7		44
#define TF_T3		48
#define TF_T4		52
#define TF_T5		56
#define TF_T6		60
#define TF_MEPC		64
#define TF_MCAUSE	68
#define TF_F		72		/* ft0-ft7, fa0-fa7, ft8-ft11 の 20 本 */
#define TF_FCSR		152
#define TF_SIZE		160

/*
 *  ディスパッチ用フレーム（呼出し先保存のレジスタ）
 */
#define DF_RA		0
#define DF_S		4		/* s0-s11 の 12 本 */
#define DF_FS		52		/* fs0-fs11 の 12 本 */
#define DF_SIZE		112

#define LEVEL_SHIFT	(8 - TBITW_CLIC_LEVEL)
#define LEVEL_FILL	((1 << LEVEL_SHIFT) - 1)

	.macro	save_caller_regs
	addi	sp, sp, -TF_SIZE
	sw		ra, TF_RA(sp)
	sw		t0, TF_T0(sp)
	sw		t1, TF_T1(sp)
	sw		t2, TF_T2(sp)
	sw		a0, TF_A0(sp)
	sw		a1, TF_A1(sp)
	sw		a2, TF_A2(sp)
	sw		a3, TF_A3(sp)
	sw		a4, TF_A4(sp)
	sw		a5, TF_A5(sp)
	sw		a6, TF_A6(sp)
	sw		a7, TF_A7(sp)
	sw		t3, TF_T3(sp)
	sw		t4, TF_T4(sp)
	sw		t5, TF_T5(sp)
	sw		t6, TF_T6(sp)
	fsw		ft0, TF_F+0(sp)
	fsw		ft1, TF_F+4(sp)
	fsw		ft2, TF_F+8(sp)
	fsw		ft3, TF_F+12(sp)
	fsw		ft4, TF_F+16(sp)
	fsw		ft5, TF_F+20(sp)
	fsw		ft6, TF_F+24(sp)
	fsw		ft7, TF_F+28(sp)
	fsw		fa0, TF_F+32(sp)
	fsw		fa1, TF_F+36(sp)
	fsw		fa2, TF_F+40(sp)
	fsw		fa3, TF_F+44(sp)
	fsw		fa4, TF_F+48(sp)
	fsw		fa5, TF_F+52(sp)
	fsw		fa6, TF_F+56(sp)
	fsw		fa7, TF_F+60(sp)
	fsw		ft8, TF_F+64(sp)
	fsw		ft9, TF_F+68(sp)
	fsw		ft10, TF_F+72(sp)
	fsw		ft11, TF_F+76(sp)
	frcsr	t0
	sw		t0, TF_FCSR(sp)
	csrr	t0, mepc
	sw		t0, TF_MEPC(sp)
	csrr	t1, mcause
	sw		t1, TF_MCAUSE(sp)
	.endm

	/*
	 *  トラップフレームを戻して mret する．mstatus.MIE = 0 で使うこと
	 *  （mepc / mcause を書いてから mret までに割り込まれないように）
	 *  mcause には割り込まれたときの mpil / mpie / mpp が入っているので，
	 *  mret で mil と MIE と特権モードが元に戻る．
	 */
	.macro	restore_caller_regs_and_mret
	lw		t0, TF_MEPC(sp)
	csrw	mepc, t0
	lw		t0, TF_MCAUSE(sp)
	csrw	mcause, t0
	lw		t0, TF_FCSR(sp)
	fscsr	t0
	flw		ft0, TF_F+0(sp)
	flw		ft1, TF_F+4(sp)
	flw		ft2, TF_F+8(sp)
	flw		ft3, TF_F+12(sp)
	flw		ft4, TF_F+16(sp)
	flw		ft5, TF_F+20(sp)
	flw		ft6, TF_F+24(sp)
	flw		ft7, TF_F+28(sp)
	flw		fa0, TF_F+32(sp)
	flw		fa1, TF_F+36(sp)
	flw		fa2, TF_F+40(sp)
	flw		fa3, TF_F+44(sp)
	flw		fa4, TF_F+48(sp)
	flw		fa5, TF_F+52(sp)
	flw		fa6, TF_F+56(sp)
	flw		fa7, TF_F+60(sp)
	flw		ft8, TF_F+64(sp)
	flw		ft9, TF_F+68(sp)
	flw		ft10, TF_F+72(sp)
	flw		ft11, TF_F+76(sp)
	lw		ra, TF_RA(sp)
	lw		t0, TF_T0(sp)
	lw		t1, TF_T1(sp)
	lw		t2, TF_T2(sp)
	lw		a0, TF_A0(sp)
	lw		a1, TF_A1(sp)
	lw		a2, TF_A2(sp)
	lw		a3, TF_A3(sp)
	lw		a4, TF_A4(sp)
	lw		a5, TF_A5(sp)
	lw		a6, TF_A6(sp)
	lw		a7, TF_A7(sp)
	lw		t3, TF_T3(sp)
	lw		t4, TF_T4(sp)
	lw		t5, TF_T5(sp)
	lw		t6, TF_T6(sp)
	addi	sp, sp, TF_SIZE
	mret
	.endm

	.macro	save_callee_regs
	addi	sp, sp, -DF_SIZE
	sw		ra, DF_RA(sp)
	sw		s0, DF_S+0(sp)
	sw		s1, DF_S+4(sp)
	sw		s2, DF_S+8(sp)
	sw		s3, DF_S+12(sp)
	sw		s4, DF_S+16(sp)
	sw		s5, DF_S+20(sp)
	sw		s6, DF_S+24(sp)
	sw		s7, DF_S+28(sp)
	sw		s8, DF_S+32(sp)
	sw		s9, DF_S+36(sp)
	sw		s10, DF_S+40(sp)
	sw		s11, DF_S+44(sp)
	fsw		fs0, DF_FS+0(sp)
	fsw		fs1, DF_FS+4(sp)
	fsw		fs2, DF_FS+8(sp)
	fsw		fs3, DF_FS+12(sp)
	fsw		fs4, DF_FS+16(sp)
	fsw		fs5, DF_FS+20(sp)
	fsw		fs6, DF_FS+24(sp)
	fsw		fs7, DF_FS+28(sp)
	fsw		fs8, DF_FS+32(sp)
	fsw		fs9, DF_FS+36(sp)
	fsw		fs10, DF_FS+40(sp)
	fsw		fs11, DF_FS+44(sp)
	.endm

	.macro	restore_callee_regs
	lw		ra, DF_RA(sp)
	lw		s0, DF_S+0(sp)
	lw		s1, DF_S+4(sp)
	lw		s2, DF_S+8(sp)
	lw		s3, DF_S+12(sp)
	lw		s4, DF_S+16(sp)
	lw		s5, DF_S+20(sp)
	lw		s6, DF_S+24(sp)
	lw		s7, DF_S+28(sp)
	lw		s8, DF_S+32(sp)
	lw		s9, DF_S+36(sp)
	lw		s10, DF_S+40(sp)
	lw		s11, DF_S+44(sp)
	flw		fs0, DF_FS+0(sp)
	flw		fs1, DF_FS+4(sp)
	flw		fs2, DF_FS+8(sp)
	flw		fs3, DF_FS+12(sp)
	flw		fs4, DF_FS+16(sp)
	flw		fs5, DF_FS+20(sp)
	flw		fs6, DF_FS+24(sp)
	flw		fs7, DF_FS+28(sp)
	flw		fs8, DF_FS+32(sp)
	flw		fs9, DF_FS+36(sp)
	flw		fs10, DF_FS+40(sp)
	flw		fs11, DF_FS+44(sp)
	addi	sp, sp, DF_SIZE
	.endm

	/*
	 *  OS 割込み禁止（一番外側）: しきい値 = isr2_lock_thresh，
	 *  nested_lock_os_int_cnt = 1．r1, r2 を壊す
	 */
	.macro	outer_lock_os_int r1, r2
	la		\r1, isr2_lock_thresh
	lw		\r1, 0(\r1)
	chip_set_thresh \r1, \r2
	la		\r1, nested_lock_os_int_cnt
	li		\r2, 1
	sb		\r2, 0(\r1)
	.endm

	/*
	 *  OS 割込み禁止の解除（一番外側）: nested_lock_os_int_cnt = 0，
	 *  しきい値 = LEVEL_TO_THRESH(current_iintpri)．r1, r2 を壊す
	 */
	.macro	outer_unlock_os_int r1, r2
	la		\r1, nested_lock_os_int_cnt
	sb		zero, 0(\r1)
	la		\r1, current_iintpri
	lbu		\r1, 0(\r1)
	slli	\r1, \r1, LEVEL_SHIFT
	ori		\r1, \r1, LEVEL_FILL
	chip_set_thresh \r1, \r2
	.endm

	/*
	 *  非タスクコンテキスト用スタックの初期値（16 バイト境界に切り下げ）
	 */
	.macro	load_ostkpt rd
	la		\rd, ostkpt
	lw		\rd, 0(\rd)
	andi	\rd, \rd, -16
	.endm

/*
 *  トラップの入口（mtvec が指す．CLIC モードでは 64 バイト境界）
 *
 *  割込みでも例外でも，ハードウェアは mstatus.MIE = 0 にしてここへ来る．
 *  割込みのときは mil が受け付けた割込みのレベルになっている．
 */
	.section .text.prc_asm.trap_entry, "ax"
	.balign	64
	.globl	trap_entry
	.type	trap_entry, @function
trap_entry:
	save_caller_regs					/* t1 = mcause */
	bgez	t1, exc_entry				/* mcause[31] = 0 なら例外 */

	/*
	 *  割込み
	 *  a0 = CLIC の線番号，a2 = ISRCB（C1ISR と未登録は NULL），
	 *  a3 = 割込みハンドラ
	 */
	li		t2, MCAUSE_CODE_MASK
	and		a0, t1, t2
	addi	a1, a0, -TMIN_CLIC_LINE
	li		t2, TNUM_CLIC_LINE
	bltu	a1, t2, int_entry_1
	/* カーネルが使わない線（来ないはず）: 未登録の割込みとして扱う */
	li		a2, 0
	la		a3, default_int_handler
	j		int_entry_2
int_entry_1:
	slli	a1, a1, 2
	la		t2, isr_p_isrcb_tbl
	add		t2, t2, a1
	lw		a2, 0(t2)
	la		t2, isr_tbl
	add		t2, t2, a1
	lw		a3, 0(t2)
int_entry_2:
	/*
	 *  例外のネスト回数を増やす．タスクに割り込んだのなら，
	 *  非タスクコンテキスト用スタックに切り替える
	 */
	la		t2, except_nest_cnt
	lw		t3, 0(t2)
	addi	t4, t3, 1
	sw		t4, 0(t2)
	bnez	t3, int_entry_nested

#ifdef CFG_USE_STACKMONITORING
	/*
	 *  タスクスタックのオーバフローチェック（スタックポインタとマジックナンバー）
	 *  C2ISR のときだけ行う．C1ISR はディスパッチャの途中（p_runtsk が
	 *  切り替わる途中）にも入るので，p_runtsk を当てにできない．
	 */
	beqz	a2, int_entry_switch
	la		t5, p_runtsk
	lw		t5, 0(t5)
	lw		t5, TCB_p_tinib(t5)
	lw		t5, TINIB_stk(t5)
	bleu	sp, t5, stack_monitoring_error_isr
	lw		t6, 0(t5)
	li		t2, STACK_MAGIC_NUMBER
	bne		t6, t2, stack_monitoring_error_isr
int_entry_switch:
#endif /* CFG_USE_STACKMONITORING */

	mv		t5, sp
	load_ostkpt sp
	addi	sp, sp, -16
	sw		t5, 0(sp)					/* タスクのスタックポインタ */
	j		int_entry_3

int_entry_nested:
#ifdef CFG_USE_STACKMONITORING
	/*
	 *  非タスクコンテキスト用スタックのオーバフローチェック（C2ISR のみ）
	 *  スタックポインタが ostk + その ISR の残量チェック用サイズ以下ならエラー
	 */
	beqz	a2, int_entry_3
	lw		t5, ISRCB_p_intinib(a2)
	lw		t5, INTINIB_remain_stksz(t5)
	la		t6, ostk
	lw		t6, 0(t6)
	add		t5, t5, t6
	bleu	sp, t5, stack_monitoring_error_isr
	lw		t6, 0(t6)
	li		t2, STACK_MAGIC_NUMBER
	bne		t6, t2, stack_monitoring_error_isr
#endif /* CFG_USE_STACKMONITORING */

int_entry_3:
	beqz	a2, c1isr_entry

	/*
	 *  C2ISR
	 *  callevel_stat，p_runisr，current_iintpri を保存して設定する
	 */
	addi	sp, sp, -16
	la		t2, callevel_stat
	lhu		t3, 0(t2)
	sw		t3, 0(sp)
	ori		t3, t3, TCL_ISR2
	sh		t3, 0(t2)
	la		t2, p_runisr
	lw		t3, 0(t2)
	sw		t3, 4(sp)
	sw		a2, 0(t2)
	la		t2, current_iintpri
	lbu		t3, 0(t2)
	sw		t3, 8(sp)
	lw		t4, ISRCB_p_intinib(a2)
	lw		t4, INTINIB_intpri(t4)		/* -レベル */
	neg		t4, t4
	sb		t4, 0(t2)

	/*
	 *  受け付けた割込みより高いレベルのネストを許して ISR を呼ぶ
	 */
	csrsi	mstatus, MSTATUS_MIE
	jalr	a3
#ifdef CFG_USE_STACKMONITORING
	/*
	 *  ISR から戻ったときの非タスクコンテキスト用スタックのオーバフロー
	 *  チェック．スタックポインタは戻っているので，マジックナンバーだけ
	 *  見る（V850 依存部の end_int_handler と同じ）．これが無いと，ISR の
	 *  中でマジックナンバーを壊して戻るオーバフローを検出できなかった
	 *  （AKTSP の stack_monitoring_NM_4 で検出．doc/esp32p4_notes.md 11 章）
	 */
	la		t5, ostk
	lw		t5, 0(t5)
	lw		t6, 0(t5)
	li		t2, STACK_MAGIC_NUMBER
	bne		t6, t2, stack_monitoring_error_isr
#endif /* CFG_USE_STACKMONITORING */
	call	exit_isr2					/* C2ISR の不正終了のチェック */
	csrci	mstatus, MSTATUS_MIE

	la		t2, current_iintpri
	lw		t3, 8(sp)
	sb		t3, 0(t2)
	la		t2, p_runisr
	lw		t3, 4(sp)
	sw		t3, 0(t2)
	la		t2, callevel_stat
	lw		t3, 0(sp)
	sh		t3, 0(t2)
	addi	sp, sp, 16

	/*
	 *  例外のネスト回数を減らす．ネストしていればそのまま戻る
	 */
	la		t2, except_nest_cnt
	lw		t3, 0(t2)
	addi	t3, t3, -1
	sw		t3, 0(t2)
	bnez	t3, ret_int_1

	/*
	 *  タスクへ戻る．タスクのスタックに戻し，ディスパッチが必要か調べる
	 */
	lw		sp, 0(sp)
	la		t2, p_runtsk
	lw		t3, 0(t2)
	la		t2, p_schedtsk
	lw		t4, 0(t2)
	beq		t3, t4, ret_int_1

	/*
	 *  割込みの出口でのディスパッチ
	 *  OS 割込み禁止にし，呼出し先保存のレジスタを積んで，再開番地を
	 *  ret_int_r にする．mcause.mpil = 0，mpie = 1，mpp = M にして mret で
	 *  dispatcher へ抜ける（mil = 0，MIE = 1 になる）．
	 */
	outer_lock_os_int t0, t1
	save_callee_regs
	la		t0, p_runtsk
	lw		t0, 0(t0)
	sw		sp, TCB_sp(t0)
	la		t1, ret_int_r
	sw		t1, TCB_pc(t0)
	csrr	t0, mcause
	li		t1, ~MCAUSE_MPIL_MASK
	and		t0, t0, t1
	li		t1, MCAUSE_MPIE | MCAUSE_MPP_M
	or		t0, t0, t1
	csrw	mcause, t0
	li		t0, MSTATUS_MPIE | MSTATUS_MPP_M
	csrs	mstatus, t0
	la		t0, dispatcher
	csrw	mepc, t0
	mret

	/*
	 *  割込みの出口でディスパッチしたタスクの再開
	 *  ディスパッチャから OS 割込み禁止・MIE = 1 で来る
	 */
ret_int_r:
	restore_callee_regs
	csrci	mstatus, MSTATUS_MIE
	/* fall through */

	/*
	 *  割り込まれた処理へ戻る（MIE = 0 で来る）
	 *  しきい値を，割り込まれた時点の（モデル上の）割込み優先度マスクに戻す
	 */
ret_int_1:
	outer_unlock_os_int t0, t1
	restore_caller_regs_and_mret

	/*
	 *  C1ISR（と未登録の割込み）
	 *  カーネルの状態には触れない．ディスパッチもしない．
	 */
c1isr_entry:
	csrsi	mstatus, MSTATUS_MIE
	jalr	a3
	csrci	mstatus, MSTATUS_MIE
	la		t2, except_nest_cnt
	lw		t3, 0(t2)
	addi	t3, t3, -1
	sw		t3, 0(t2)
	bnez	t3, 1f
	lw		sp, 0(sp)
1:
	restore_caller_regs_and_mret

/*
 *  CPU 例外（t1 = mcause，MIE = 0）
 *
 *  OS 割込み禁止にしてプロテクションフック（E_OS_PROTECTION_EXCEPTION）を
 *  呼ぶ．フックが PRO_IGNORE で戻ったら，例外を起こした命令の次から再開する．
 *  OS 割込み禁止はネストを数えて行うので，OS 割込み禁止中や C1ISR の中で
 *  起きた例外でも，戻ったときに元の状態になる．
 */
exc_entry:
	la		t2, prc_exc_mcause
	sw		t1, 0(t2)
	csrr	t3, mepc
	la		t2, prc_exc_mepc
	sw		t3, 0(t2)
	csrr	t3, mtval
	la		t2, prc_exc_mtval
	sw		t3, 0(t2)

	/*
	 *  例外のネストを許す（チップ依存．ESP32-P4 は例外の処理中の印
	 *  MEXSTATUS.EXPT_VLD を消さないと，フックの中の例外でロックアップする）．
	 *  mepc / mcause / mtval は保存した（t1 = mcause は残る）
	 */
	chip_exc_allow_nest t2

	/* カーネルの起動前の例外は無限ループ */
	la		t2, kerflg
	lbu		t2, 0(t2)
	beqz	t2, exc_before_start

	/* OS 割込み禁止（ネストを数える） */
	la		t2, nested_lock_os_int_cnt
	lbu		t3, 0(t2)
	addi	t3, t3, 1
	sb		t3, 0(t2)
	li		t4, 1
	bne		t3, t4, exc_entry_1
	la		t3, isr2_lock_thresh
	lw		t3, 0(t3)
	chip_set_thresh t3, t4
exc_entry_1:
	/* 例外のネスト回数を増やし，タスクからならスタックを切り替える */
	la		t2, except_nest_cnt
	lw		t3, 0(t2)
	addi	t4, t3, 1
	sw		t4, 0(t2)
	mv		t5, sp
	bnez	t3, exc_entry_2
	load_ostkpt sp
exc_entry_2:
	addi	sp, sp, -16
	sw		t5, 0(sp)					/* 元のスタックポインタ（ネスト時も同じ形にする） */
	/* 例外が起きたときに割込みが許可されていたなら許可する */
	li		t2, MCAUSE_MPIE
	and		t2, t1, t2
	beqz	t2, exc_entry_3
	csrsi	mstatus, MSTATUS_MIE
exc_entry_3:
	li		a0, E_OS_PROTECTION_EXCEPTION
	call	call_protectionhk_main
	csrci	mstatus, MSTATUS_MIE

	/* 例外のネスト回数を減らし，元のスタックに戻す */
	la		t2, except_nest_cnt
	lw		t3, 0(t2)
	addi	t3, t3, -1
	sw		t3, 0(t2)
	lw		sp, 0(sp)

	/* OS 割込み禁止の解除（ネストを数える） */
	la		t2, nested_lock_os_int_cnt
	lbu		t3, 0(t2)
	addi	t3, t3, -1
	sb		t3, 0(t2)
	bnez	t3, exc_entry_4
	la		t3, current_iintpri
	lbu		t3, 0(t3)
	slli	t3, t3, LEVEL_SHIFT
	ori		t3, t3, LEVEL_FILL
	chip_set_thresh t3, t4
exc_entry_4:
	/*
	 *  例外を起こした命令の次から再開する．命令の取り出しで起きた例外
	 *  （例外コード 0, 1, 12）は，戻ると同じ例外を繰り返すので OS を終了する
	 */
	lw		t1, TF_MCAUSE(sp)
	li		t2, MCAUSE_CODE_MASK
	and		t1, t1, t2
	li		t2, 1
	bleu	t1, t2, exc_fatal
	li		t2, 12
	beq		t1, t2, exc_fatal
	lw		t0, TF_MEPC(sp)
	lhu		t1, 0(t0)
	andi	t1, t1, 3
	li		t2, 3
	addi	t0, t0, 2					/* 16bit 命令 */
	bne		t1, t2, exc_entry_5
	addi	t0, t0, 2					/* 32bit 命令 */
exc_entry_5:
	sw		t0, TF_MEPC(sp)
	restore_caller_regs_and_mret

exc_fatal:
	outer_lock_os_int t0, t1
	li		a0, E_OS_PROTECTION_FATAL
	call	internal_shutdownos
exc_before_start:
	j		exc_before_start

#ifdef CFG_USE_STACKMONITORING
/*
 *  スタックオーバフローを見つけたとき
 *  これ以上スタックを壊さないよう，非タスクコンテキスト用スタックの
 *  初期値からプロテクションフック（E_OS_STACKFAULT）を呼ぶ．戻らない．
 */
stack_monitoring_error_isr:
	outer_lock_os_int t0, t1
stack_monitoring_error:
	la		t2, except_nest_cnt
	lw		t3, 0(t2)
	addi	t3, t3, 1
	sw		t3, 0(t2)
	load_ostkpt sp
	li		a0, E_OS_STACKFAULT
	call	call_protectionhk_main
1:
	j		1b
#endif /* CFG_USE_STACKMONITORING */
	.size	trap_entry, . - trap_entry

/*
 *  タスクディスパッチ
 *  タスクコンテキスト・OS 割込み禁止状態・（モデル上の）割込み優先度
 *  マスク全解除状態で呼ばれる
 */
	.section .text.prc_asm.dispatch, "ax"
	.balign	4
	.globl	dispatch
	.type	dispatch, @function
dispatch:
	save_callee_regs
	la		t0, p_runtsk
	lw		t0, 0(t0)
	sw		sp, TCB_sp(t0)
	la		t1, dispatch_r
	sw		t1, TCB_pc(t0)
#ifdef CFG_USE_STACKMONITORING
	lw		t1, TCB_p_tinib(t0)
	lw		t1, TINIB_stk(t1)
	bleu	sp, t1, stack_monitoring_error
	lw		t1, 0(t1)
	li		t2, STACK_MAGIC_NUMBER
	bne		t1, t2, stack_monitoring_error
#endif /* CFG_USE_STACKMONITORING */
	j		dispatcher

dispatch_r:
	restore_callee_regs
	ret
	.size	dispatch, . - dispatch

/*
 *  ディスパッチャの動作開始
 *  カーネル起動時に，全割込み禁止状態で呼ばれる
 */
	.globl	start_dispatch
	.type	start_dispatch, @function
start_dispatch:
	outer_lock_os_int t0, t1
	csrsi	mstatus, MSTATUS_MIE
	j		dispatcher_0
	.size	start_dispatch, . - start_dispatch

/*
 *  現在のコンテキストを捨ててディスパッチ
 *  OS 割込み禁止状態で呼ばれる
 */
	.globl	exit_and_dispatch
	.type	exit_and_dispatch, @function
exit_and_dispatch:
#ifdef CFG_USE_STACKMONITORING
	la		t0, p_runtsk
	lw		t0, 0(t0)
	lw		t1, TCB_p_tinib(t0)
	lw		t1, TINIB_stk(t1)
	bleu	sp, t1, stack_monitoring_error
	lw		t1, 0(t1)
	li		t2, STACK_MAGIC_NUMBER
	bne		t1, t2, stack_monitoring_error
#endif /* CFG_USE_STACKMONITORING */
	/* fall through */

/*
 *  ディスパッチャ本体
 *  OS 割込み禁止状態・MIE = 1・mil = 0 で来る．実行再開番地へもこの状態で分岐する
 */
dispatcher:
#ifdef CFG_USE_POSTTASKHOOK
	la		a0, call_posttaskhook
	call	stack_change_and_call_func_1
#endif /* CFG_USE_POSTTASKHOOK */

dispatcher_0:
	/*
	 *  DisableAllInterrupts を発行したままの場合は解除する
	 */
	la		t0, callevel_stat
	lhu		t1, 0(t0)
	li		t2, TSYS_DISALLINT
	and		t3, t1, t2
	beqz	t3, dispatcher_1
	not		t2, t2
	and		t1, t1, t2
	sh		t1, 0(t0)
	csrsi	mstatus, MSTATUS_MIE

dispatcher_1:
	la		t0, p_schedtsk
	lw		t1, 0(t0)
	la		t0, p_runtsk
	sw		t1, 0(t0)
	beqz	t1, dispatcher_3
	lw		sp, TCB_sp(t1)
	la		t0, except_nest_cnt
	sw		zero, 0(t0)
#ifdef CFG_USE_PRETASKHOOK
	la		a0, call_pretaskhook
	call	stack_change_and_call_func_1
#endif /* CFG_USE_PRETASKHOOK */

dispatcher_2:
	la		t0, p_runtsk
	lw		t0, 0(t0)
	lw		t1, TCB_pc(t0)
	jr		t1

	/*
	 *  アイドル処理
	 *
	 *  非タスクコンテキスト（except_nest_cnt = 1，非タスクコンテキスト用
	 *  スタック）に切り替えてから割込みを待つ．割込み処理の中でタスクが
	 *  起動されても，例外のネスト回数が 1 なので割込みの出口ではディス
	 *  パッチせず，ここへ戻ってから dispatcher_1 で切り替える．
	 *
	 *  割込みの許可と待ちを不可分にするため，MIE = 0 で OS 割込み禁止を
	 *  解除し，wfi で待つ．wfi は MIE = 0 でも，許可されしきい値を超える
	 *  割込みで起きる（doc/esp32p4_notes.md 8 章）．MIE = 1 にした時点で
	 *  割込みを受け付ける．
	 *
	 *  割込み待ちの間 p_runtsk は NULL（GetTaskID のため）．
	 */
dispatcher_3:
	/*
	 *  例外のネスト回数を先に 1 にしてからスタックを切り替える．逆の順に
	 *  すると，その間に入った C1ISR が非タスクコンテキスト用スタックの
	 *  上端にトラップフレームを積み，さらに同じ場所へ切り替えて壊す．
	 */
	la		t0, except_nest_cnt
	li		t1, 1
	sw		t1, 0(t0)
	load_ostkpt sp
	csrci	mstatus, MSTATUS_MIE
	outer_unlock_os_int t0, t1
	wfi
	csrsi	mstatus, MSTATUS_MIE
	outer_lock_os_int t0, t1
	j		dispatcher_1
	.size	exit_and_dispatch, . - exit_and_dispatch

/*
 *  タスクの起動
 *  ディスパッチャから OS 割込み禁止状態で来る
 */
	.globl	start_r
	.type	start_r, @function
start_r:
	/*
	 *  OS 割込み禁止を解除する前に，現在優先度を実行優先度にする
	 *  （内部リソースの獲得）
	 */
	la		t0, p_runtsk
	lw		t0, 0(t0)
	lw		t1, TCB_p_tinib(t0)
	lw		t2, TINIB_exepri(t1)
	sw		t2, TCB_curpri(t0)
	outer_unlock_os_int t3, t4
	/* タスクが return したら exit_task へ */
	la		ra, exit_task
	lw		t2, TINIB_task(t1)
	jr		t2
	.size	start_r, . - start_r

/*
 *  フック呼出しのためのスタックの切り替え
 *    void stack_change_and_call_func_1(void *func, uint32 arg1)
 *    void stack_change_and_call_func_2(void *func, uint8 arg1, uint8 arg2)
 *  タスクコンテキストから呼ばれたときは非タスクコンテキスト用スタックに
 *  切り替える（例外のネスト回数を増やす）
 */
	.globl	stack_change_and_call_func_1
	.globl	stack_change_and_call_func_2
	.type	stack_change_and_call_func_1, @function
	.type	stack_change_and_call_func_2, @function
stack_change_and_call_func_1:
stack_change_and_call_func_2:
	addi	sp, sp, -16
	sw		ra, 12(sp)
	sw		s0, 8(sp)
	mv		s0, sp
	la		t0, except_nest_cnt
	lw		t1, 0(t0)
	addi	t2, t1, 1
	sw		t2, 0(t0)
	bnez	t1, 1f
	load_ostkpt sp
1:
	mv		t3, a0
	mv		a0, a1
	mv		a1, a2
	jalr	t3
	la		t0, except_nest_cnt
	lw		t1, 0(t0)
	addi	t1, t1, -1
	sw		t1, 0(t0)
	mv		sp, s0
	lw		s0, 8(sp)
	lw		ra, 12(sp)
	addi	sp, sp, 16
	ret
	.size	stack_change_and_call_func_1, . - stack_change_and_call_func_1

#ifdef ENABLE_RETURN_MAIN
/*
 *  main からやり直す（AKTSP の強制マージ用．target_exit から呼ぶ）
 *
 *  シャットダウンは割込みの処理中（mil = その割込みのレベル）からも
 *  起こるので，そのまま main を呼ぶと，次の StartOS の後もそのレベル
 *  以下の割込みが止まったままになる．割込みの出口でのディスパッチと
 *  同じく，mcause.mpil = 0，mpie = 0，mpp = M にして mret で抜け，
 *  mil を 0，MIE = 0 にしてから，初期スタックで main を呼ぶ
 *  （doc/esp32p4_notes.md 8 章 E3）．
 *  CPU 例外の処理中（mcause の割込みビットが 0）からのシャットダウンでは，
 *  ESP32-P4 は mret で mil を mcause.mpil に戻さなかった（C1ISR の中の
 *  例外の後，次のテストの割込みが入らなかった．11 章）．割込みビットを
 *  1 にして，割込みからの復帰として mret する．その mret では例外の処理中の
 *  印（ESP32-P4 の MEXSTATUS.EXPT_VLD）が消えず，次の例外でロックアップした
 *  ので，先に chip_exc_allow_nest で消す．
 */
	.section .text.prc_asm.return_main, "ax"
	.balign	4
	.globl	return_main
	.type	return_main, @function
return_main:
	csrci	mstatus, MSTATUS_MIE
	chip_exc_allow_nest t0
	csrr	t0, mcause
	li		t1, ~(MCAUSE_MPIL_MASK | MCAUSE_MPIE)
	and		t0, t0, t1
	li		t1, MCAUSE_MPP_M | MCAUSE_INTERRUPT
	or		t0, t0, t1
	csrw	mcause, t0
	li		t0, MSTATUS_MPIE
	csrc	mstatus, t0
	li		t0, MSTATUS_MPP_M
	csrs	mstatus, t0
	la		t0, return_main_1
	csrw	mepc, t0
	mret
return_main_1:
	la		sp, _kernel_stack_top
	call	main
1:
	j		1b
	.size	return_main, . - return_main
#endif /* ENABLE_RETURN_MAIN */
