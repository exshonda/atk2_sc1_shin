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
 *  CPU 例外の経路の試験（M5Stamp P4，フェーズ 7）のヘッダ
 */
#ifndef TOPPERS_EXC_TEST_H
#define TOPPERS_EXC_TEST_H

#include "target_test.h"

/*
 *  試験の場合（make EXC_TEST=<名前> で EXC_TEST_CASE に入る）
 */
#define EXC_TEST_ILL32			1	/* 32 ビット命令の例外から次の命令へ戻る */
#define EXC_TEST_FETCH			2	/* 命令の取り出しの例外．フックは PRO_IGNORE */
#define EXC_TEST_FETCH_SHUTDOWN	3	/* 同上．フックは PRO_SHUTDOWN（対照） */
#define EXC_TEST_BEFORE_MAIN	4	/* main の中（StartOS の前）の例外 */
#define EXC_TEST_BEFORE_RETURN	5	/* ENABLE_RETURN_MAIN で main へ戻った後，次の StartOS の前の例外 */

#ifndef TOPPERS_MACRO_ONLY

/*
 *  例外を起こす命令を 1 つ実行して戻る（exc_test_asm.S）
 *
 *  戻り値: bit0 = 例外を起こした命令の後の命令を実行した，
 *          bit1 = 例外を起こした命令の途中（2 バイト目）から再開した印
 *                （cycle の場合だけ検出できる．exc_test_asm.S）
 */
extern uint32	exc_test_probe_c16(void);		/* c.unimp（16 ビット） */
extern uint32	exc_test_probe_csr0(void);		/* csrrw x0, 0x000, x0（32 ビット．上位 16 ビットが 0） */
extern uint32	exc_test_probe_cycle(void);		/* csrrw x0, cycle, x0（32 ビットの unimp） */
extern uint32	exc_test_probe_ecall(void);		/* ecall（32 ビット．上位 16 ビットが 0） */

/* 例外を起こす命令の番地 */
extern const uint8	exc_test_insn_c16[];
extern const uint8	exc_test_insn_csr0[];
extern const uint8	exc_test_insn_cycle[];
extern const uint8	exc_test_insn_ecall[];

extern TASK(MainTask);

#endif /* TOPPERS_MACRO_ONLY */
#endif /* TOPPERS_EXC_TEST_H */
