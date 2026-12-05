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
 *		ESP32-P4 立ち上げ用プログラム（フェーズ 2: 割込みとタイマ）
 *
 *  カーネルを含まない．CLIC・割込みマトリクス・SYSTIMER の挙動を，
 *  実機（とエミュレータ）で確かめる．結果は USB-Serial/JTAG に出す．
 *
 *    T1  割込みマトリクスのマップ値と CLIC の線番号の関係
 *    T2  しきい値によるマスク（下位 5bit の扱い，同じレベルを通すか）
 *    T3  優先度の異なる 2 つの割込みのネスト
 *    T4  周期割込みの周期（1ms．1000 回ごとに 1 行出すので，
 *        ホスト側の受信時刻で 1 秒間隔になることを見る）
 *
 *  割込みの振り分け表を実行時に持つのは，この試験プログラムだけ．
 *  ATK2 では cfg が静的に生成する．
 */
#include <stdint.h>
#include "soc/interrupts.h"
#include "riscv_clic.h"
#include "esp32p4.h"

#define COUNTS_PER_MS	(ESP32P4_SYSTIMER_HZ / 1000U)

/*
 *  出力の補助
 */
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
put_hex(uint32_t v, int digits)
{
	static const char	hex[] = "0123456789abcdef";

	esp32p4_usj_puts("0x");
	while (digits-- > 0) {
		esp32p4_usj_putc(hex[(v >> (digits * 4)) & 0xfU]);
	}
}

static void
put_kv(const char *key, uint32_t v)
{
	esp32p4_usj_puts(key);
	put_dec(v);
}

/*
 *  割込みの許可・禁止（mstatus.MIE）
 */
static inline void
int_enable(void)
{
	__asm__ volatile ("csrsi mstatus, 8");
}

static inline void
int_disable(void)
{
	__asm__ volatile ("csrci mstatus, 8");
}

static inline uint32_t
read_mil(void)
{
	uint32_t	v;

	__asm__ volatile ("csrr %0, 0x346" : "=r"(v));	/* ESP32P4_CSR_MINTSTATUS */
	return(v >> 24);
}

/*
 *  SYSTIMER のカウンタを，割込みと競合しないように読む（タスク側用）
 */
static uint64_t
now(void)
{
	uint64_t	t;

	int_disable();
	t = esp32p4_systimer_get_count();
	int_enable();
	return(t);
}

static void
wait_ms(uint32_t ms)
{
	uint64_t	end = now() + (uint64_t) ms * COUNTS_PER_MS;

	while (now() < end) {
	}
}

/*
 *  割込みの記録
 */
#define NUM_LINES	48U

static volatile uint32_t	line_count[NUM_LINES];	/* 線ごとの受付回数 */
static volatile uint32_t	unexpected_line;		/* 範囲外の番号の回数 */

/* T3 用 */
static volatile uint32_t	low_line, high_line;	/* 0 なら未使用 */
static volatile uint32_t	low_active, high_active;
static volatile uint32_t	high_in_low;			/* 低の処理中に高が入った回数 */
static volatile uint32_t	low_in_high;			/* 高の処理中に低が入った回数（あってはならない） */
static volatile uint32_t	low_mil, high_mil;		/* ハンドラ内で読んだ mil */
static volatile uint32_t	high_min_per_low = 0xffffffffU;	/* 低 1 回の処理中に入った高の回数の最小 */
static volatile uint32_t	low_busy_ms;			/* 低のハンドラが居座る時間 */

/*
 *  割込みの処理（clic_trap.S から mstatus.MIE = 1 で呼ばれる）
 *
 *  SYSTIMER のアラーム 0 は low_line（または T1/T2/T4 の試験対象の線），
 *  アラーム 1 は high_line に向けてある．どの線で来てもアラームの要求を
 *  クリアする（T1 ではどの線に来るかが分からないため）．
 */
void
clic_handle_interrupt(uint32_t intno)
{
	if (intno >= NUM_LINES) {
		unexpected_line++;
		esp32p4_systimer_clear_int(0U);
		esp32p4_systimer_clear_int(1U);
		return;
	}
	line_count[intno]++;

	if (high_line != 0U && intno == high_line) {
		esp32p4_systimer_clear_int(1U);
		high_active = 1U;
		high_mil = read_mil();
		if (low_active != 0U) {
			high_in_low++;
		}
		high_active = 0U;
	}
	else if (low_line != 0U && intno == low_line) {
		uint32_t	before = line_count[high_line];
		uint64_t	end;
		uint32_t	n;

		esp32p4_systimer_clear_int(0U);
		if (high_active != 0U) {
			low_in_high++;
		}
		low_mil = read_mil();
		low_active = 1U;
		/* 高い方が割り込めるだけの時間，居座る（カウンタは高い方が読まないので競合しない） */
		end = esp32p4_systimer_get_count() + (uint64_t) low_busy_ms * COUNTS_PER_MS;
		while (esp32p4_systimer_get_count() < end) {
		}
		low_active = 0U;
		n = line_count[high_line] - before;
		if (n < high_min_per_low) {
			high_min_per_low = n;
		}
	}
	else {
		esp32p4_systimer_clear_int(0U);
		esp32p4_systimer_clear_int(1U);
	}
}

/*
 *  例外: 内容を出して止まる
 */
void
riscv_handle_exception(uint32_t mcause, uint32_t mepc, uint32_t mtval)
{
	esp32p4_usj_puts("\nEXCEPTION mcause=");
	put_hex(mcause, 8);
	esp32p4_usj_puts(" mepc=");
	put_hex(mepc, 8);
	esp32p4_usj_puts(" mtval=");
	put_hex(mtval, 8);
	esp32p4_usj_puts("\n");
	for (;;) {
	}
}

static void
clear_counts(void)
{
	uint32_t	i;

	for (i = 0U; i < NUM_LINES; i++) {
		line_count[i] = 0U;
	}
	unexpected_line = 0U;
}

/*
 *  T1: 割込みマトリクスのマップ値
 *
 *  外部割込みの線 16〜47 をすべてレベル 1 で許可し，SYSTIMER の
 *  アラーム 0 をマップ値 map_value に向けて，どの線に来るかを見る．
 *  戻り値は来た線（来なければ 0，複数なら 0xff）．
 */
static uint32_t
t1_probe(uint32_t map_value)
{
	uint32_t	line, got = 0U, lines = 0U;

	int_disable();
	clear_counts();
	for (line = ESP32P4_CLIC_EXT_LINE_MIN; line <= ESP32P4_CLIC_EXT_LINE_MAX; line++) {
		esp32p4_clic_config_line(line, 1U, 1);
	}
	esp32p4_intmtx_route(ETS_SYSTIMER_TARGET0_INTR_SOURCE, map_value);
	esp32p4_systimer_start_periodic(0U, COUNTS_PER_MS);
	int_enable();
	wait_ms(20U);
	int_disable();
	esp32p4_systimer_stop(0U);
	for (line = 0U; line < NUM_LINES; line++) {
		if (line_count[line] != 0U) {
			got = line;
			lines++;
		}
	}
	for (line = ESP32P4_CLIC_EXT_LINE_MIN; line <= ESP32P4_CLIC_EXT_LINE_MAX; line++) {
		esp32p4_clic_config_line(line, 0U, 0);
	}
	int_enable();

	esp32p4_usj_puts("T1 map=");
	put_dec(map_value);
	put_kv(" -> line=", (lines == 1U) ? got : 0U);
	put_kv(" lines=", lines);
	put_kv(" count=", (lines == 1U) ? line_count[got] : 0U);
	put_kv(" unexpected=", unexpected_line);
	esp32p4_usj_puts("\n");
	return((lines == 1U) ? got : ((lines == 0U) ? 0U : 0xffU));
}

/*
 *  T2: しきい値によるマスク
 *
 *  アラーム 0（1ms 周期）を線 line にレベル 2 で向け，しきい値を変えながら
 *  20ms の間に入った回数を数える．
 */
static void
t2_threshold(uint32_t line, uint32_t map_value)
{
	static const uint8_t	thresh[] = {
		0x1f,	/* レベル 0 */
		0x3f,	/* レベル 1 */
		0x40,	/* レベル 2，下位 5bit を埋めない */
		0x5f,	/* レベル 2 */
		0x60,	/* レベル 3，下位 5bit を埋めない */
		0x7f,	/* レベル 3 */
		0xff,	/* レベル 7 */
		0x1f,	/* 戻す */
	};
	uint32_t	i;

	int_disable();
	esp32p4_clic_config_line(line, 2U, 1);
	esp32p4_intmtx_route(ETS_SYSTIMER_TARGET0_INTR_SOURCE, map_value);
	esp32p4_systimer_start_periodic(0U, COUNTS_PER_MS);
	int_enable();

	for (i = 0U; i < sizeof(thresh); i++) {
		esp32p4_clic_set_threshold_raw(thresh[i]);
		clear_counts();
		wait_ms(20U);
		esp32p4_usj_puts("T2 level=2 thresh=");
		put_hex(thresh[i], 2);
		esp32p4_usj_puts(" readback=");
		put_hex(esp32p4_clic_get_threshold_raw(), 2);
		put_kv(" count=", line_count[line]);
		esp32p4_usj_puts("\n");
	}

	int_disable();
	esp32p4_systimer_stop(0U);
	esp32p4_clic_config_line(line, 0U, 0);
	int_enable();
}

/*
 *  T3: ネスト
 *
 *  低（レベル 1，10ms 周期，ハンドラが 3ms 居座る）と
 *  高（レベル 3，1ms 周期）を 200ms 動かす．
 *  引数は（低の線，そのマップ値，高の線，そのマップ値）．線を入れ替えて
 *  2 回呼び，線番号ではなくレベルで決まることを確かめる．
 */
static void
t3_nest(uint32_t la, uint32_t ma, uint32_t lb, uint32_t mb)
{
	int_disable();
	clear_counts();
	high_in_low = 0U;
	low_in_high = 0U;
	high_min_per_low = 0xffffffffU;
	low_busy_ms = 3U;
	low_line = la;
	high_line = lb;
	esp32p4_clic_config_line(la, 1U, 1);
	esp32p4_clic_config_line(lb, 3U, 1);
	esp32p4_intmtx_route(ETS_SYSTIMER_TARGET0_INTR_SOURCE, ma);
	esp32p4_intmtx_route(ETS_SYSTIMER_TARGET1_INTR_SOURCE, mb);
	esp32p4_systimer_start_periodic(0U, 10U * COUNTS_PER_MS);
	esp32p4_systimer_start_periodic(1U, COUNTS_PER_MS);
	int_enable();
	wait_ms(200U);
	int_disable();
	esp32p4_systimer_stop(0U);
	esp32p4_systimer_stop(1U);
	esp32p4_clic_config_line(la, 0U, 0);
	esp32p4_clic_config_line(lb, 0U, 0);
	int_enable();

	esp32p4_usj_puts("T3 low(line=");
	put_dec(la);
	put_kv(",level=1) count=", line_count[la]);
	esp32p4_usj_puts(" mil=");
	put_hex(low_mil, 2);
	put_kv(" | high(line=", lb);
	put_kv(",level=3) count=", line_count[lb]);
	esp32p4_usj_puts(" mil=");
	put_hex(high_mil, 2);
	put_kv(" | high_in_low=", high_in_low);
	put_kv(" min_high_per_low=", high_min_per_low);
	put_kv(" low_in_high=", low_in_high);
	esp32p4_usj_puts("\n");
	low_line = 0U;
	high_line = 0U;
}

int
main(void)
{
	uint32_t	l17, l1, map_a, map_b, line_a, line_b, last, ticks, i;
	uint64_t	t0, t1;
	int			host;

	host = esp32p4_usj_wait_host(1000U, 50000000U);
	esp32p4_usj_puts("\nphase2 start\n");
	esp32p4_usj_puts(host ? "usb host: seen\n" : "usb host: not seen (timeout)\n");

	clic_trap_init();
	esp32p4_clic_init();
	int_enable();

	/* SYSTIMER のカウンタが進むこと（アラームを使う前に） */
	esp32p4_systimer_start_periodic(0U, COUNTS_PER_MS);
	esp32p4_systimer_stop(0U);
	t0 = now();
	for (i = 0U; i < 1000000U; i++) {
		__asm__ volatile ("nop");
	}
	t1 = now();
	put_kv("T0 systimer delta over 1M nops = ", (uint32_t)(t1 - t0));
	esp32p4_usj_puts(" counts\n");

	/* T1 */
	l17 = t1_probe(17U);
	l1 = t1_probe(1U);
	if (l17 == 17U) {
		esp32p4_usj_puts("T1 result: map value = CLIC line number (absolute)\n");
		line_a = 17U; map_a = 17U; line_b = 18U; map_b = 18U;
	}
	else if (l1 == 17U) {
		esp32p4_usj_puts("T1 result: map value = external index (line - 16)\n");
		line_a = 17U; map_a = 1U; line_b = 18U; map_b = 2U;
	}
	else {
		esp32p4_usj_puts("T1 result: UNDETERMINED, stop\n");
		for (;;) {
		}
	}
	(void) t1_probe(6U);	/* IDF が「切り離し先」に使う番号 */

	/* T2 */
	t2_threshold(line_a, map_a);

	/* T3: 線番号の小さい方が低レベル，次に逆 */
	t3_nest(line_a, map_a, line_b, map_b);
	t3_nest(line_b, map_b, line_a, map_a);

	/* T4: 1ms 周期，1000 回ごとに出力 */
	int_disable();
	clear_counts();
	esp32p4_clic_config_line(line_a, 1U, 1);
	esp32p4_intmtx_route(ETS_SYSTIMER_TARGET0_INTR_SOURCE, map_a);
	esp32p4_systimer_start_periodic(0U, COUNTS_PER_MS);
	t0 = esp32p4_systimer_get_count();
	int_enable();
	last = 0U;
	for (;;) {
		ticks = line_count[line_a];
		if (ticks - last >= 1000U) {
			last += 1000U;
			t1 = now();
			put_kv("T4 ticks=", last);
			put_kv(" systimer_ms=", (uint32_t)((t1 - t0) / COUNTS_PER_MS));
			esp32p4_usj_puts("\n");
		}
	}
	return 0;
}
