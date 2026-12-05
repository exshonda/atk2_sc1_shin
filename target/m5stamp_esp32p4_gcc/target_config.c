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
 *		ターゲット依存モジュール（M5Stamp P4 用）
 */
#include "kernel_impl.h"
#include "target_serial.h"
#include "target_sysmod.h"
#include "soc/interrupts.h"
#include "soc/usb_serial_jtag_reg.h"
#ifdef ENABLE_RETURN_MAIN
#include "interrupt.h"
#endif /* ENABLE_RETURN_MAIN */

_Static_assert(INTNO_SIO == ETS_USB_SERIAL_JTAG_INTR_SOURCE, "INTNO_SIO");

/*
 *  ハードウェアの初期化
 *  USB ホストの再接続を待ってから出力する（リセット直後の約 1 秒は
 *  USB が再接続中で，出力が失われる）．待つのはリセット後の最初の
 *  StartOS だけにする（ENABLE_RETURN_MAIN で main に戻って StartOS を
 *  繰り返すときは USB は切れていない．usj_host_waited は .bss なので
 *  リセットでだけ 0 に戻る）
 */
static boolean	usj_host_waited;

void
target_hardware_initialize(void)
{
	if (!usj_host_waited) {
		(void) esp32p4_usj_wait_host(USJ_WAIT_FRAMES, USJ_WAIT_SPIN_LIMIT);
		usj_host_waited = TRUE;
	}
	prc_hardware_initialize();
}

/*
 *  ターゲット依存の初期化（StartOS から全割込み禁止状態で呼ばれる）
 */
void
target_initialize(void)
{
	target_hardware_initialize();
	chip_initialize();
	prc_initialize();

	/* ブートローダから渡った時点の core1 の状態（止めたこと）を知らせる */
	target_fput_str((esp32p4_core1_state_at_boot == 0U)
					? "core1: held in reset at boot (kept stopped)"
					: "core1: was running at boot, stopped");
}

/*
 *  ターゲット依存の終了処理
 *
 *  カバレッジ計測用のビルド（arch/riscv_gcc/esp32p4/coverage/Makefile.cov
 *  で COV_DUMP_AT_EXIT=true）では，終了時に gcov の計測値を
 *  USB-Serial/JTAG に出す（OpenOCD で読めないときの保険）．
 */
#ifdef TOPPERS_COV_DUMP_AT_EXIT
extern void	gcov_dump(void);
#endif /* TOPPERS_COV_DUMP_AT_EXIT */

void
target_exit(void)
{
#ifndef ENABLE_RETURN_MAIN
	target_fput_str("Kernel Exit...");
#else /* ENABLE_RETURN_MAIN */
	target_fput_str("Kernel Shutdown...");
#endif /* ENABLE_RETURN_MAIN */
	chip_terminate();
	prc_terminate();

#ifdef ENABLE_RETURN_MAIN
	/*
	 *  AKTSP の強制マージ用: カーネルの状態を起動前に戻し，main から
	 *  やり直す（次のテストの StartOS）．StartOS は kerflg が FALSE で
	 *  ないと受け付けない．プロセッサ依存部の状態（例外のネスト回数，
	 *  OS 割込み禁止のネスト回数，割込み優先度マスク）は prc_initialize が
	 *  初期化する．return_main は割込みの処理中から呼ばれても mil を 0 に
	 *  戻してから main を呼ぶ（prc_support.S）
	 */
	kerflg = FALSE;
	sus_all_cnt = 0U;
	sus_os_cnt = 0U;
	return_main();
#endif /* ENABLE_RETURN_MAIN */

#ifdef TOPPERS_COV_DUMP_AT_EXIT
	/* ENABLE_RETURN_MAIN では上で main へ戻るので，ここには来ない */
	gcov_dump();		/* この後は計装したコードを通らない */
#endif /* TOPPERS_COV_DUMP_AT_EXIT */
	while (1) {
	}
}

/*
 *  文字列の出力（ポーリング．末尾に改行を付ける）
 */
void
target_fput_str(const char8 *c)
{
	while (*c != '\0') {
		target_fput_log(*c);
		c++;
	}
	target_fput_log('\n');
}

/*
 *  システムログの低レベル出力のための文字出力（ポーリング）
 */
void
target_fput_log(char8 c)
{
	if (c == '\n') {
		esp32p4_usj_putc('\r');
	}
	esp32p4_usj_putc(c);
}

/*
 *  特定の割込み要求ラインの有効/無効を制御可能かを調べる処理
 */
boolean
target_is_int_controllable(InterruptNumberType intno)
{
	return(VALID_INTNO(intno) ? TRUE : FALSE);
}

/*
 *  シリアル（USB-Serial/JTAG）の受信
 *
 *  OUT エンドポイント（ホストからチップへ）にパケットが届くと割込み
 *  （SERIAL_OUT_RECV_PKT）が立つ．受信 FIFO を空になるまで読み，1 文字ずつ
 *  sysmod/serial.c に渡す（serial.c は最後の 1 文字を保持する）．
 */
extern void	RxSerialInt(uint8 character);

void
InitHwSerial(void)
{
	REG_WRITE(USB_SERIAL_JTAG_INT_CLR_REG, USB_SERIAL_JTAG_SERIAL_OUT_RECV_PKT_INT_CLR);
	REG_SET_BIT(USB_SERIAL_JTAG_INT_ENA_REG, USB_SERIAL_JTAG_SERIAL_OUT_RECV_PKT_INT_ENA);
}

void
TermHwSerial(void)
{
	REG_CLR_BIT(USB_SERIAL_JTAG_INT_ENA_REG, USB_SERIAL_JTAG_SERIAL_OUT_RECV_PKT_INT_ENA);
	REG_WRITE(USB_SERIAL_JTAG_INT_CLR_REG, USB_SERIAL_JTAG_SERIAL_OUT_RECV_PKT_INT_CLR);
}

ISR(RxHwSerialInt)
{
	uint8	c;

	/* 先にクリアする（読んでいる間に届いたパケットで立ち直る） */
	REG_WRITE(USB_SERIAL_JTAG_INT_CLR_REG, USB_SERIAL_JTAG_SERIAL_OUT_RECV_PKT_INT_CLR);
	while ((REG_READ(USB_SERIAL_JTAG_EP1_CONF_REG)
			& USB_SERIAL_JTAG_SERIAL_OUT_EP_DATA_AVAIL) != 0U) {
		c = (uint8) REG_GET_FIELD(USB_SERIAL_JTAG_EP1_REG, USB_SERIAL_JTAG_RDWR_BYTE);
		RxSerialInt(c);
	}
}
