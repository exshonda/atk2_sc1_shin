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
 *		チップ依存部のアセンブリ言語用マクロ（ESP32-P4 rev v1.x 用）
 *
 *  プロセッサ依存部（arch/riscv_gcc/common/prc_support.S）が使う．
 *  インタフェースは arch/riscv_gcc/common/README.md「チップ依存部との境界」．
 */

/*
 *  CLIC のしきい値の設定
 *    rv: しきい値（8bit）．壊す
 *    rt: 作業用．壊す
 *
 *  ESP32-P4 v1.x のしきい値はメモリマップドの CLIC_INT_THRESH_REG
 *  （0x20800008）の [31:24]（mintthresh CSR は無い）．書いた直後には効かない
 *  ことがあるので読み戻す（doc/esp32p4_notes.md 1 章）．
 */
	.macro	chip_set_thresh rv, rt
	slli	\rv, \rv, 24
	li		\rt, 0x20800008
	sw		\rv, 0(\rt)
	lw		\rv, 0(\rt)
	.endm

/*
 *  CPU 例外の処理中の印を消す（例外処理のネストを許す）
 *    rt: 作業用．壊す．t6 と mepc / mcause も壊す（呼ぶ前に保存しておくこと）
 *
 *  ESP32-P4 の HP コアは，例外を受け付けると MEXSTATUS（CSR 0x7E1）の
 *  EXPT_VLD（bit5）を 1 にし，例外からの復帰の mret で 0 に戻す．
 *  EXPT_VLD = 1 のまま次の例外が起きると，CPU はロックアップして止まる
 *  （IDF の RESET_REASON_CPU_LOCKUP の説明「exception inside the exception
 *  handler」）．EXPT_VLD は csrc では消えなかった（実測 2026-12-06）．
 *  そこで，mepc を直後の命令にし，mcause を「例外，mpie = 0，mpp = M」
 *  にして mret する．MIE = 0 のまま，特権モードと mil も変えずに，例外の
 *  処理中でない状態になる（mpil は例外を受け付けたときの mil のまま）．
 *  doc/esp32p4_notes.md 11 章．
 */
	.macro	chip_exc_allow_nest rt
	csrr	\rt, mcause
	li		t6, ~(0x80000000 | 0x08000000)	/* 割込みビットと mpie を 0 */
	and		\rt, \rt, t6
	li		t6, 0x30000000					/* mpp = M */
	or		\rt, \rt, t6
	csrw	mcause, \rt
	li		\rt, 0x00000080					/* mstatus.MPIE = 0 */
	csrc	mstatus, \rt
	li		\rt, 0x00001800					/* mstatus.MPP = M */
	csrs	mstatus, \rt
	la		\rt, 9001f
	csrw	mepc, \rt
	mret
9001:
	.endm
