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
 *  CPU 例外の経路の試験（M5Stamp P4，フェーズ 7）
 *
 *  プロセッサ依存部（arch/riscv_gcc/common/prc_support.S）の CPU 例外の
 *  処理のうち，AKTSP では通らない次の経路を通す．場合は make の
 *  EXC_TEST=<名前> でビルド時に選ぶ（1 回の実行で 1 つ）．手順と判定は
 *  target/m5stamp_esp32p4_gcc/exc_test/README.md．
 *
 *  ill32           32 ビット命令の例外の後，次の命令（+4）から再開する
 *  fetch           命令の取り出しの例外（NULL の関数ポインタの呼出し）．
 *                  フックが PRO_IGNORE を返すと exc_fatal から
 *                  E_OS_PROTECTION_FATAL でシャットダウンする
 *  fetch_shutdown  同じ例外でフックが PRO_SHUTDOWN を返す（対照．
 *                  exc_fatal を通らずに E_OS_PROTECTION_EXCEPTION で
 *                  シャットダウンする）
 *  before_main     main の中，StartOS の前の例外
 *  before_return   ENABLE_RETURN_MAIN で main に戻った後，2 回目の
 *                  StartOS の前の例外（exc_before_start）
 *
 *  出力はすべて "exc_test: " で始まる 1 行（判定は exc_test_check.py）．
 */

#include "Os.h"
#include "t_syslog.h"
#include "t_stdlib.h"
#include "sysmod/syslog.h"
#include "exc_test.h"

#ifndef EXC_TEST_CASE
#error "EXC_TEST_CASE is not defined (make EXC_TEST=...)"
#endif /* EXC_TEST_CASE */

#if (EXC_TEST_CASE == EXC_TEST_BEFORE_RETURN) && !defined(ENABLE_RETURN_MAIN)
#error "before_return needs ENABLE_RETURN_MAIN"
#endif

/*
 *  プロセッサ依存部が例外の入口で保存する値（prc_config.c）
 */
extern uint32	kernel_prc_exc_mcause;
extern uint32	kernel_prc_exc_mepc;
extern uint32	kernel_prc_exc_mtval;

/*
 *  命令の取り出しの例外を起こす番地（NULL の関数ポインタ）．
 *  定数のまま呼ぶとコンパイラがトラップ命令に置き換えうるので volatile にする
 */
static void (*volatile exc_test_fetch_target)(void) = (void (*)(void)) 0;

static uint32	hook_count;		/* プロテクションフックの回数 */
static uint32	boot_count;		/* main の回数（.bss: リセットでだけ 0 に戻る） */

/*
 *  32 ビット命令の例外の後の再開を 1 つ確かめる
 */
static void
probe(const char8 *name, uint32 (*func)(void), const uint8 *insn)
{
	uint32	before, ret, hooks;

	before = hook_count;
	ret = func();
	hooks = hook_count - before;
	syslog(LOG_EMERG, "exc_test: probe %s ret=%d hooks=%d mepc_ok=%d",
		   name, (sint32) ret, (sint32) hooks,
		   (kernel_prc_exc_mepc == (uint32) insn) ? 1 : 0);
	syslog(LOG_EMERG, "exc_test: probe %s mcause=0x%x mtval=0x%x",
		   name, kernel_prc_exc_mcause, kernel_prc_exc_mtval);
}

/*
 *  ユーザメイン関数
 */
sint32
main(void)
{
	boot_count++;
	syslog(LOG_EMERG, "exc_test: main boot=%d case=%d", (sint32) boot_count, EXC_TEST_CASE);

#if EXC_TEST_CASE == EXC_TEST_BEFORE_MAIN
	syslog(LOG_EMERG, "exc_test: raise before StartOS");
	(void) exc_test_probe_c16();
	syslog(LOG_EMERG, "exc_test: returned from the exception before StartOS");
#endif /* EXC_TEST_CASE == EXC_TEST_BEFORE_MAIN */

#if EXC_TEST_CASE == EXC_TEST_BEFORE_RETURN
	if (boot_count >= 2U) {
		syslog(LOG_EMERG, "exc_test: raise before StartOS");
		(void) exc_test_probe_c16();
		syslog(LOG_EMERG, "exc_test: returned from the exception before StartOS");
		while (1) {
		}
	}
#endif /* EXC_TEST_CASE == EXC_TEST_BEFORE_RETURN */

	StartOS(AppMode1);

	while (1) {
	}
}

/*
 *  メインタスク
 */
TASK(MainTask)
{
	syslog(LOG_EMERG, "exc_test: MainTask");

#if EXC_TEST_CASE == EXC_TEST_ILL32
	probe("c16", &exc_test_probe_c16, exc_test_insn_c16);
	probe("csr0", &exc_test_probe_csr0, exc_test_insn_csr0);
	probe("cycle", &exc_test_probe_cycle, exc_test_insn_cycle);
	probe("ecall", &exc_test_probe_ecall, exc_test_insn_ecall);
	syslog(LOG_EMERG, "exc_test: hooks total=%d", (sint32) hook_count);
#endif /* EXC_TEST_CASE == EXC_TEST_ILL32 */

#if (EXC_TEST_CASE == EXC_TEST_FETCH) || (EXC_TEST_CASE == EXC_TEST_FETCH_SHUTDOWN)
	syslog(LOG_EMERG, "exc_test: call 0x%x", (uint32) exc_test_fetch_target);
	exc_test_fetch_target();
	syslog(LOG_EMERG, "exc_test: returned from the fetch exception");
#endif /* EXC_TEST_FETCH || EXC_TEST_FETCH_SHUTDOWN */

	syslog(LOG_EMERG, "exc_test: ShutdownOS");
	ShutdownOS(E_OK);
}

/*
 *  スタートアップフック
 */
void
StartupHook(void)
{
	syslog_initialize();
	syslog_msk_log(LOG_UPTO(LOG_INFO));
	syslog(LOG_EMERG, "exc_test: StartupHook");
}

/*
 *  シャットダウンフック
 */
void
ShutdownHook(StatusType Error)
{
	syslog(LOG_EMERG, "exc_test: ShutdownHook ercd=%d hooks=%d", (sint32) Error, (sint32) hook_count);
}

/*
 *  プロテクションフック
 */
ProtectionReturnType
ProtectionHook(StatusType FatalError)
{
	ProtectionReturnType	pret = PRO_IGNORE;

	hook_count++;
	syslog(LOG_EMERG, "exc_test: ProtectionHook ercd=%d mcause=0x%x mepc=0x%x mtval=0x%x",
		   (sint32) FatalError, kernel_prc_exc_mcause, kernel_prc_exc_mepc, kernel_prc_exc_mtval);
#if EXC_TEST_CASE == EXC_TEST_FETCH_SHUTDOWN
	pret = PRO_SHUTDOWN;
#endif /* EXC_TEST_CASE == EXC_TEST_FETCH_SHUTDOWN */
	return(pret);
}
