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
 *
 *  このインクルードファイルは，chip_config.h（または，そこからインク
 *  ルードされるファイル）のみからインクルードされる．
 *
 *  割込み優先度とマスクの考え方:
 *    ATK2 の割込み優先度 p（1〜TNUM_INTPRI，大きいほど高い）を，そのまま
 *    CLIC の割込みレベル p にする．割込み優先度マスクの内部表現は「止める
 *    レベルの上限」（0 なら何も止めない）で，CLIC のしきい値
 *    CLIC_LEVEL_TO_THRESH(TBITW_CLIC_LEVEL, レベル) に書く．
 *    OS 割込み禁止は，C2ISR の最高レベル以下を止めるしきい値
 *    （isr2_lock_thresh，cfg が生成）を書くことで実現する．
 *    全割込み禁止は mstatus.MIE = 0．
 *    割込み処理中の自分以下のレベルは，CLIC の mil がハードウェアで止める．
 *
 *  チップ依存部（chip_config.h）が，このファイルより前に用意するもの
 *  （arch/riscv_gcc/common/README.md「チップ依存部との境界」）:
 *    TMIN_INTNO / TMAX_INTNO / TNUM_INT   割込み番号の範囲
 *    TBITW_CLIC_LEVEL                     CLIC のレベルのビット数（nlbits）
 *    TMIN_CLIC_LINE / TNUM_CLIC_LINE      カーネルが使う CLIC の線の範囲
 *    chip_clic_set_thresh(thresh)         しきい値（8bit）を書く．戻ったときには効いていること
 *    chip_clic_line_config(line, level)   線の割込みレベルを設定する（禁止状態にする）
 *    chip_clic_line_enable(line)          線の割込みを許可する
 *    chip_clic_line_disable(line)         線の割込みを禁止する
 *  アセンブリ言語からは chip_asm.inc の chip_set_thresh マクロを使う．
 */
#ifndef TOPPERS_PRC_CONFIG_H
#define TOPPERS_PRC_CONFIG_H

#include "riscv_clic.h"
#include "prc_sil.h"

/*
 *  エラーチェック方法の指定
 */
#define CHECK_STKSZ_ALIGN	8		/* スタックサイズのアライン単位 */
#define CHECK_FUNC_ALIGN	2		/* 関数のアライン単位（C 拡張） */
#define CHECK_FUNC_NONNULL			/* 関数の非 NULL チェック */
#define CHECK_STACK_ALIGN	8		/* スタック領域のアライン単位 */
#define CHECK_STACK_NONNULL			/* スタック領域の非 NULL チェック */

/*
 *  エラーフック・シャットダウンフックの呼出し（スタックを切り替える）
 */
#define call_errorhook(ercd, svcid) \
		stack_change_and_call_func_2((void *) &internal_call_errorhook, (ercd), (svcid))
#define call_shutdownhook(ercd) \
		stack_change_and_call_func_1((void *) &internal_call_shtdwnhk, ((uint32) (ercd)))

/*
 *  割込み番号の範囲の判定
 */
#if TMIN_INTNO == 0
#define VALID_INTNO(intno)	((intno) <= (InterruptNumberType) (TMAX_INTNO))
#else /* TMIN_INTNO == 0 */
#define VALID_INTNO(intno)	(((InterruptNumberType) (TMIN_INTNO) <= (intno)) \
								&& ((intno) <= (InterruptNumberType) (TMAX_INTNO)))
#endif /* TMIN_INTNO == 0 */

/*
 *  割込みレベルからしきい値への変換
 */
#define LEVEL_TO_THRESH(level)	CLIC_LEVEL_TO_THRESH(TBITW_CLIC_LEVEL, (level))

/*
 *  スタックの 16 バイト境界への切り下げ（prc_kernel.h 参照）
 */
#define RISCV_STACK_ALIGN		16U

#ifndef TOPPERS_MACRO_ONLY

/*
 *  非タスクコンテキスト用のスタックポインタの初期値
 *  （16 バイト境界への切り下げは，使う側（prc_support.S）で行う）
 */
#define TOPPERS_OSTKPT(stk, stksz)	((StackType *) ((sint8 *) (stk) + (stksz)))

#include "prc_insn.h"

/*
 *  例外（割込み/CPU 例外）のネスト回数
 *  0 ならタスクコンテキスト．起動時と，アイドル処理中は 1
 */
extern uint32				except_nest_cnt;

/*
 *  x_nested_lock_os_int() のネスト回数
 */
extern volatile uint8		nested_lock_os_int_cnt;

/*
 *  （モデル上の）割込み優先度マスクの内部表現（止めるレベルの上限）
 */
extern volatile uint8		current_iintpri;

/*
 *  OS 割込み禁止のしきい値（cfg が生成）
 */
extern const uint32			isr2_lock_thresh;

/*
 *  割込み番号から CLIC の線番号への変換表（cfg が生成．0 は線の割当て無し）
 */
extern const uint8			clic_line_tbl[];

/*
 *  CLIC の線ごとの割込みハンドラ isr_tbl[] と ISRCB へのポインタ
 *  isr_p_isrcb_tbl[]（C1ISR と未登録は NULL）も cfg が生成する．
 *  参照するのは prc_support.S だけなので，ここでは宣言しない
 *  （このファイルの時点では ISRCB が定義されていない）．
 */

/*
 *  割込み優先度の内部表現と外部表現の変換
 *  外部表現は -1〜-TNUM_INTPRI（TIPM_ENAALL = 0），内部表現は CLIC のレベル
 */
#define INT_IPM(ipm)	((uint8) (-(ipm)))
#define EXT_IPM(iipm)	(-((PriorityType) (iipm)))

/*
 *  全割込み禁止状態への移行と解除
 */
LOCAL_INLINE void
x_lock_all_int(void)
{
	clear_mie();
}

LOCAL_INLINE void
x_unlock_all_int(void)
{
	set_mie();
}

/*
 *  OS 割込み禁止
 *  ISR1 から呼ばれることはない
 */
LOCAL_INLINE void
x_nested_lock_os_int(void)
{
	if (nested_lock_os_int_cnt == 0U) {
		chip_clic_set_thresh(isr2_lock_thresh);
	}
	nested_lock_os_int_cnt++;
	RISCV_MEMORY_CHANGED
}

/*
 *  OS 割込み禁止の解除
 *  一番外側で，（モデル上の）割込み優先度マスクに応じたしきい値に戻す
 */
LOCAL_INLINE void
x_nested_unlock_os_int(void)
{
	RISCV_MEMORY_CHANGED
	ASSERT(nested_lock_os_int_cnt > 0U);
	nested_lock_os_int_cnt--;
	if (nested_lock_os_int_cnt == 0U) {
		chip_clic_set_thresh(LEVEL_TO_THRESH((uint32) current_iintpri));
	}
}

/*
 *  （モデル上の）割込み優先度マスクの設定と参照
 *  OS 割込み禁止状態で呼ばれる．しきい値への反映は，OS 割込み禁止の
 *  解除（x_nested_unlock_os_int）で行う．
 */
LOCAL_INLINE void
x_set_ipm(PriorityType intpri)
{
	ASSERT(nested_lock_os_int_cnt > 0U);
	current_iintpri = INT_IPM(intpri);
}

LOCAL_INLINE PriorityType
x_get_ipm(void)
{
	ASSERT(nested_lock_os_int_cnt > 0U);
	return(EXT_IPM(current_iintpri));
}

/*
 *  割込み要求ラインの禁止と許可
 */
LOCAL_INLINE boolean
x_disable_int(InterruptNumberType intno)
{
	uint32	line;

	if (!VALID_INTNO(intno)) {
		return(FALSE);
	}
	line = clic_line_tbl[intno - TMIN_INTNO];
	if (line == 0U) {
		return(FALSE);
	}
	chip_clic_line_disable(line);
	return(TRUE);
}

LOCAL_INLINE boolean
x_enable_int(InterruptNumberType intno)
{
	uint32	line;

	if (!VALID_INTNO(intno)) {
		return(FALSE);
	}
	line = clic_line_tbl[intno - TMIN_INTNO];
	if (line == 0U) {
		return(FALSE);
	}
	chip_clic_line_enable(line);
	return(TRUE);
}

/*
 *  割込み要求ラインの属性の設定
 */
extern void	x_config_int(InterruptNumberType intno, AttributeType intatr, PriorityType intpri);

/*
 *  割込みハンドラの入口と出口で必要な割込みコントローラの操作
 *  CLIC の線はレベル検出で，要求は周辺回路側でクリアする．何もしない．
 */
LOCAL_INLINE void
i_begin_int(InterruptNumberType intno)
{
	(void) intno;
}

LOCAL_INLINE void
i_end_int(InterruptNumberType intno)
{
	(void) intno;
}

/*
 *  未定義の割込みが入った場合の処理
 */
extern void	default_int_handler(void);

/*
 *  プロセッサ依存の初期化と終了処理
 */
extern void	prc_hardware_initialize(void);
extern void	prc_initialize(void);
extern void	prc_terminate(void);

/*
 *  最高優先順位タスクへのディスパッチ（prc_support.S）
 *  タスクコンテキスト・OS 割込み禁止状態で呼ぶ
 */
extern void	dispatch(void);

/*
 *  ディスパッチャの動作開始（prc_support.S）
 *  全割込み禁止状態で呼ぶ
 */
extern void	start_dispatch(void) NoReturn;

/*
 *  現在のコンテキストを捨ててディスパッチ（prc_support.S）
 *  OS 割込み禁止状態で呼ぶ
 */
extern void	exit_and_dispatch(void) NoReturn;

/*
 *  タスクコンテキストブロック
 */
typedef struct task_context_block {
	void			*sp;		/* スタックポインタ */
	FunctionRefType	pc;			/* 実行再開番地 */
} TSKCTXB;

/*
 *  タスクコンテキストの初期化
 *  スタックポインタは 16 バイト境界に切り下げる
 */
extern void	start_r(void);

#define activate_context(p_tcb) do {										\
		(p_tcb)->tskctxb.sp = (void *) (((uintptr) ((p_tcb)->p_tinib->stk)	\
										+ (p_tcb)->p_tinib->stksz)			\
										& ~((uintptr) RISCV_STACK_ALIGN - 1U)); \
		(p_tcb)->tskctxb.pc = (FunctionRefType) start_r;					\
} while (0)

/*
 *  フック呼出しのためのスタックの切り替え（prc_support.S）
 */
extern void	stack_change_and_call_func_1(void *func, uint32 arg1);
extern void	stack_change_and_call_func_2(void *func, uint8 arg1, uint8 arg2);

#ifdef ENABLE_RETURN_MAIN
/*
 *  main からやり直す（prc_support.S．AKTSP の強制マージ用）
 *  割込みの処理中から呼んでもよい（mil を 0 に戻してから main を呼ぶ）
 */
extern void	return_main(void) NoReturn;
#endif /* ENABLE_RETURN_MAIN */

/*
 *  CPU 例外の情報（prc_support.S が例外の入口で記録する．デバッグ用）
 */
extern uint32	prc_exc_mcause;
extern uint32	prc_exc_mepc;
extern uint32	prc_exc_mtval;

#endif /* TOPPERS_MACRO_ONLY */

#endif /* TOPPERS_PRC_CONFIG_H */
