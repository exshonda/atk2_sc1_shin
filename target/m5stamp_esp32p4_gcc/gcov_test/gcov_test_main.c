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
 *		gcov 試験プログラム: 計装しない側（カーネルなし）
 *
 *  USB-Serial/JTAG から 1 文字ずつコマンドを受け，計装した関数
 *  （gcov_test_cov.c）を指定の回数だけ呼ぶ．このファイルは計装しない
 *  ので，コマンド待ちの間に計測値は変わらない（1ms 周期の割込みから
 *  呼ぶ cov_tick() を除く．t で止められる）．
 *
 *  コマンド（数字を前に置くと回数 N．省略時は 1）:
 *    Na   cov_classify() を N 回呼ぶ（引数は 4 通りを順に回す）
 *    Nb   cov_loop(N) を 1 回呼ぶ
 *    Nc   cov_switch(N) を 1 回呼ぶ（gcov_test_cov2.c．N % 5 で分岐）
 *    t    1ms 周期の割込みから cov_tick() を呼ぶか否かを切り替える
 *    T    割込みの回数と SYSTIMER の値を出す
 *    G    gcov_dump() で .gcda を 16 進で出し，割込み禁止のまま R を待つ
 *         （その間にデバッガで同じ瞬間のカウンタを読める）
 *    S    これまでに呼んだ回数を出す
 *  応答はすべて英語．1 行の応答の後に "> " を出す．
 */
#include <stdint.h>
#include "soc/interrupts.h"
#include "soc/soc.h"
#include "soc/usb_serial_jtag_reg.h"
#include "riscv_clic.h"
#include "esp32p4.h"
#include "gcov_test.h"

#define COUNTS_PER_MS	(ESP32P4_SYSTIMER_HZ / 1000U)
#define TICK_LINE		17U		/* SYSTIMER アラーム 0 を受ける CLIC の線 */

/* 計装と無関係に数える回数（gcov のレポートと突き合わせる） */
static uint32_t	n_classify, n_classify_true, n_loop_calls, n_loop_iter;
static uint32_t	n_switch[5];
static volatile uint32_t	ticks;			/* 割込みの回数 */
static volatile uint32_t	n_cov_tick;		/* cov_tick() を呼んだ回数 */
static volatile int			tick_hook = 1;

static void
put_dec(uint32_t v)
{
	char	buf[11];
	int		i = 10;

	buf[i] = '\0';
	do {
		buf[--i] = (char)('0' + v % 10U);
		v /= 10U;
	} while (v != 0U);
	esp32p4_usj_puts(&buf[i]);
}

static void
put_kv(const char *key, uint32_t v)
{
	esp32p4_usj_puts(key);
	put_dec(v);
}

static void
put_hex32(uint32_t v)
{
	static const char	hex[] = "0123456789abcdef";
	int		d;

	esp32p4_usj_puts("0x");
	for (d = 7; d >= 0; d--) {
		esp32p4_usj_putc(hex[(v >> (d * 4)) & 0xfU]);
	}
}

static inline void
int_enable(void)
{
	__asm__ volatile ("csrsi mstatus, 8" ::: "memory");
}

static inline void
int_disable(void)
{
	__asm__ volatile ("csrci mstatus, 8" ::: "memory");
}

/*
 *  USB-Serial/JTAG から 1 文字読む（無ければ -1）
 */
static int
usj_getc(void)
{
	if ((REG_READ(USB_SERIAL_JTAG_EP1_CONF_REG)
					& USB_SERIAL_JTAG_SERIAL_OUT_EP_DATA_AVAIL) == 0U) {
		return(-1);
	}
	return((int)(REG_READ(USB_SERIAL_JTAG_EP1_REG) & 0xffU));
}

void
clic_handle_interrupt(uint32_t intno)
{
	esp32p4_systimer_clear_int(0U);
	if (intno == TICK_LINE) {
		ticks++;
		if (tick_hook) {
			n_cov_tick++;
			cov_tick();
		}
	}
}

void
riscv_handle_exception(uint32_t mcause, uint32_t mepc, uint32_t mtval)
{
	esp32p4_usj_puts("\nEXCEPTION mcause=");
	put_hex32(mcause);
	esp32p4_usj_puts(" mepc=");
	put_hex32(mepc);
	esp32p4_usj_puts(" mtval=");
	put_hex32(mtval);
	esp32p4_usj_puts("\n");
	for (;;) {
	}
}

static void
print_status(void)
{
	put_kv("S classify=", n_classify);
	put_kv(" classify_true=", n_classify_true);
	put_kv(" loop_calls=", n_loop_calls);
	put_kv(" loop_iter=", n_loop_iter);
	put_kv(" switch=", n_switch[0]);
	put_kv("/", n_switch[1]);
	put_kv("/", n_switch[2]);
	put_kv("/", n_switch[3]);
	put_kv("/", n_switch[4]);
	put_kv(" cov_tick=", n_cov_tick);
	put_kv(" cov_seconds=", cov_seconds);
	put_kv(" ticks=", ticks);
	esp32p4_usj_puts(tick_hook ? " tick_hook=on\n" : " tick_hook=off\n");
}

static void
print_time(void)
{
	uint64_t	t;
	uint32_t	k;

	int_disable();
	t = esp32p4_systimer_get_count();
	k = ticks;
	int_enable();
	put_kv("T ticks=", k);
	put_kv(" systimer_ms=", (uint32_t)(t / COUNTS_PER_MS));
	esp32p4_usj_puts("\n");
}

static void
do_classify(uint32_t n)
{
	static const int	args[4][3] = {
		{ 1, 1, 0 },	/* a && b が真 */
		{ 1, 0, 0 },	/* b で偽 */
		{ 0, 1, 7 },	/* a で偽，c で真 */
		{ 0, 0, 0 },	/* すべて偽 */
	};
	uint32_t	i, k;

	for (i = 0U; i < n; i++) {
		k = n_classify % 4U;
		if (cov_classify(args[k][0], args[k][1], args[k][2]) != 0) {
			n_classify_true++;
		}
		n_classify++;
	}
	put_kv("OK a n=", n);
	put_kv(" classify=", n_classify);
	esp32p4_usj_puts("\n");
}

static void
do_loop(uint32_t n)
{
	uint32_t	r;

	r = cov_loop(n);
	n_loop_calls++;
	n_loop_iter += n;
	put_kv("OK b n=", n);
	put_kv(" result=", r);
	esp32p4_usj_puts("\n");
}

static void
do_switch(uint32_t n)
{
	uint32_t	r;

	r = cov_switch(n);
	n_switch[n % 5U]++;
	put_kv("OK c n=", n);
	put_kv(" result=", r);
	esp32p4_usj_puts("\n");
}

#ifndef GCOV_TEST_NO_DUMP
/*
 *  ダンプして，割込み禁止のまま R を待つ
 */
static void
do_dump_and_hold(void)
{
	int		c;

	int_disable();
	gcov_dump_dropped = 0U;
	gcov_dump();
	print_status();
	put_kv("#HOLD dropped=", gcov_dump_dropped);
	esp32p4_usj_puts(" (send R to resume)\n");
	do {
		c = usj_getc();
	} while (c != 'R');
	int_enable();
	esp32p4_usj_puts("#RESUMED\n");
}
#endif /* GCOV_TEST_NO_DUMP */

int
main(void)
{
	int			c;
	uint32_t	n = 0U;
	int			have_n = 0;

	(void) esp32p4_usj_wait_host(1000U, 50000000U);
	esp32p4_usj_puts("\ngcov_test start\n");

	clic_trap_init();
	esp32p4_clic_init();
	esp32p4_clic_config_line(TICK_LINE, 1U, 1);
	esp32p4_intmtx_route(ETS_SYSTIMER_TARGET0_INTR_SOURCE, TICK_LINE);
	esp32p4_systimer_start_periodic(0U, COUNTS_PER_MS);
	int_enable();

	esp32p4_usj_puts("> ");
	for (;;) {
		c = usj_getc();
		if (c < 0) {
			continue;
		}
		if (c >= '0' && c <= '9') {
			n = n * 10U + (uint32_t)(c - '0');
			have_n = 1;
			continue;
		}
		if (!have_n) {
			n = 1U;
		}
		switch (c) {
		case 'a':
			do_classify(n);
			break;
		case 'b':
			do_loop(n);
			break;
		case 'c':
			do_switch(n);
			break;
		case 't':
			tick_hook = !tick_hook;
			esp32p4_usj_puts(tick_hook ? "OK tick_hook=on\n" : "OK tick_hook=off\n");
			break;
		case 'T':
			print_time();
			break;
		case 'S':
			print_status();
			break;
#ifndef GCOV_TEST_NO_DUMP
		case 'G':
			do_dump_and_hold();
			break;
#endif /* GCOV_TEST_NO_DUMP */
		case '\r':
		case '\n':
		case ' ':
			have_n = 0;
			n = 0U;
			continue;
		default:
			esp32p4_usj_puts("ERR unknown command\n");
			break;
		}
		have_n = 0;
		n = 0U;
		esp32p4_usj_puts("> ");
	}
	return(0);
}
