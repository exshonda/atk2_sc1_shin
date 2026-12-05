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
 *		ESP32-P4 トレースエンコーダの実験プログラム（カーネルなし）
 *
 *  HP コア 0 のトレースエンコーダ（TRACE0）を動かし，出力をバッファに
 *  書かせて USB-Serial/JTAG に 16 進で出す．PC 側は
 *  utils/esp32p4/trace_host.py でコマンドを送り，ダンプを受け取る．
 *
 *  コマンド（1 行，数値は 16 進）:
 *    r                       クロック・リセット・トレースのレジスタを読む
 *    t test a0 a1 cfg trig resync size fill
 *                            トレースを ON にして試験関数を 1 回実行し，
 *                            OFF にしてバッファをダンプする
 *        test  1: tt_loop(a0, a1)   2: tt_indirect(a0)
 *              3: 割込み（a1 カウント後に SYSTIMER のワンショット）を
 *                 tt_spin(&flag, a0) で待つ
 *              4: tt_storm(a0)
 *              5: tt_storm_mem(a0, キャッシュを通らない L2MEM)
 *        cfg     TRACE_CONFIG_REG に書く値（STALL_ENA, FULL_ADDRESS など）
 *        trig    TRACE_TRIGGER_REG の MEM_LOOP(bit2) / RESTART_ENA(bit3)
 *        resync  TRACE_RESYNC_PROLONGED_REG に書く値
 *        size    バッファの大きさ（バイト．最大 TRACE_BUF_MAX）
 *        fill    バッファを先に埋めておく値（1 バイト）
 *    f ctrl match comp p s   フィルタのレジスタを設定する（以後の t に効く）
 *
 *  バッファは L2MEM の 0x4FF80000 から（.bss・スタックより上．
 *  trace_buf.ld で重ならないことを検査する）．エンコーダは AHB で
 *  L2MEM に直接書くので，CPU は L1 キャッシュを通らない別名
 *  （+0x40000000）でだけバッファに触る．キャッシュ経由で触ると，
 *  古い内容を読んだり，書き戻しでトレースを壊したりしうる．
 */
#include <stdint.h>
#include "soc/soc.h"
#include "soc/trace_reg.h"
#include "soc/hp_sys_clkrst_reg.h"
#include "soc/usb_serial_jtag_reg.h"
#include "soc/interrupts.h"
#include "riscv_clic.h"
#include "esp32p4.h"

#define TRACE_BUF_ADDR		0x4FF80000U
#define TRACE_BUF_MAX		0x10000U
#define TRACE_GUARD			256U		/* 末尾の外側も出して，はみ出しを見る */
#define SCRATCH_ADDR		(TRACE_BUF_ADDR + TRACE_BUF_MAX + TRACE_GUARD)	/* 試験 5 が書く */
#define NONCACHE_OFFSET		0x40000000U	/* IDF SOC_NON_CACHEABLE_OFFSET */

#define TRACE_TRIG_ON		0x1U
#define TRACE_TRIG_OFF		0x2U

#define TEST_LINE			17U			/* 割込み試験に使う CLIC の線 */

extern uint32_t	tt_loop(uint32_t n, uint32_t mask);
extern uint32_t	tt_indirect(uint32_t sel);
extern uint32_t	tt_spin(volatile uint32_t *flag, uint32_t limit);
extern void		tt_storm(uint32_t n);
extern void		tt_storm_mem(uint32_t n, volatile uint32_t *p);

/*
 *  USB-Serial/JTAG の入出力（このプログラム用．出力はまとめて送る）
 */
#define USJ_WAIT_LIMIT		2000000U

static void
usj_write(const char *s, uint32_t len)
{
	uint32_t	i = 0U, n, w;

	while (i < len) {
		for (w = 0U; (REG_READ(USB_SERIAL_JTAG_EP1_CONF_REG)
						& USB_SERIAL_JTAG_SERIAL_IN_EP_DATA_FREE) == 0U; w++) {
			if (w >= USJ_WAIT_LIMIT) {
				return;		/* ホストが読んでいない．捨てる（CRC で分かる） */
			}
		}
		for (n = 0U; n < 64U && i < len
				&& (REG_READ(USB_SERIAL_JTAG_EP1_CONF_REG)
					& USB_SERIAL_JTAG_SERIAL_IN_EP_DATA_FREE) != 0U; n++, i++) {
			REG_WRITE(USB_SERIAL_JTAG_EP1_REG, (uint32_t)(uint8_t) s[i]);
		}
		REG_WRITE(USB_SERIAL_JTAG_EP1_CONF_REG, USB_SERIAL_JTAG_WR_DONE);
	}
}

static void
out(const char *s)
{
	uint32_t	n = 0U;

	while (s[n] != '\0') {
		n++;
	}
	usj_write(s, n);
}

static char *
fmt_hex(char *p, uint32_t v, int digits)
{
	static const char	hex[] = "0123456789abcdef";

	while (digits-- > 0) {
		*p++ = hex[(v >> (digits * 4)) & 0xfU];
	}
	return(p);
}

static void
out_kv(const char *key, uint32_t v)
{
	char	buf[11];
	char	*p = buf;

	out(" ");
	out(key);
	*p++ = '=';
	*p++ = '0';
	*p++ = 'x';
	p = fmt_hex(p, v, 8);
	usj_write(buf, (uint32_t)(p - buf));
}

static int
usj_getc(void)
{
	while ((REG_READ(USB_SERIAL_JTAG_EP1_CONF_REG)
				& USB_SERIAL_JTAG_SERIAL_OUT_EP_DATA_AVAIL) == 0U) {
	}
	return((int)(REG_READ(USB_SERIAL_JTAG_EP1_REG) & 0xffU));
}

/*
 *  CSR
 */
#define read_csr(csr) ({ uint32_t __v; \
		__asm__ volatile ("csrr %0, " #csr : "=r"(__v)); __v; })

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

/*
 *  CRC-32（zlib と同じ）
 */
static uint32_t
crc32_update(uint32_t crc, const volatile uint8_t *p, uint32_t len)
{
	uint32_t	i;
	int			k;

	crc = ~crc;
	for (i = 0U; i < len; i++) {
		crc ^= p[i];
		for (k = 0; k < 8; k++) {
			crc = (crc >> 1) ^ (0xEDB88320U & (0U - (crc & 1U)));
		}
	}
	return(~crc);
}

/*
 *  メモリのダンプ（キャッシュを通らない別名から読む）
 *
 *    D <offset> <32 バイト分の 16 進>
 *    S <len> <crc32>
 */
static void
dump(uint32_t addr, uint32_t len)
{
	const volatile uint8_t	*p = (const volatile uint8_t *)(addr + NONCACHE_OFFSET);
	char		line[80];
	char		*q;
	uint32_t	off, i, n;

	out("DUMP");
	out_kv("addr", addr);
	out_kv("len", len);
	out("\n");
	for (off = 0U; off < len; off += 32U) {
		n = (len - off < 32U) ? (len - off) : 32U;
		q = line;
		*q++ = 'D';
		*q++ = ' ';
		q = fmt_hex(q, off, 8);
		*q++ = ' ';
		for (i = 0U; i < n; i++) {
			q = fmt_hex(q, p[off + i], 2);
		}
		*q++ = '\n';
		usj_write(line, (uint32_t)(q - line));
	}
	out("S");
	out_kv("len", len);
	out_kv("crc", crc32_update(0U, p, len));
	out("\n");
}

/*
 *  レジスタの表示
 */
static void
show_trace_regs(const char *tag)
{
	static const uint32_t	offs[] = {
		0x00, 0x04, 0x08, 0x0c, 0x10, 0x14, 0x18, 0x1c, 0x20, 0x24, 0x28,
		0x2c, 0x30, 0x34, 0x38, 0x3c, 0x40, 0x44, 0x3fc
	};
	char		buf[8];
	uint32_t	i;

	out(tag);
	for (i = 0U; i < sizeof(offs) / sizeof(offs[0]); i++) {
		char	*p = buf;

		*p++ = 'r';
		p = fmt_hex(p, offs[i], 3);
		*p = '\0';
		out_kv(buf, REG_READ(REG_TRACE_BASE(0) + offs[i]));
	}
	out("\n");
}

static void
show_clk(const char *tag)
{
	out(tag);
	out_kv("soc_clk_ctrl0", REG_READ(HP_SYS_CLKRST_SOC_CLK_CTRL0_REG));
	out_kv("clk_force_on_ctrl0", REG_READ(HP_SYS_CLKRST_CLK_FORCE_ON_CTRL0_REG));
	out_kv("hp_rst_en0", REG_READ(HP_SYS_CLKRST_HP_RST_EN0_REG));
	out("\n");
}

static void
trace_clock_enable(void)
{
	REG_SET_BIT(HP_SYS_CLKRST_SOC_CLK_CTRL0_REG,
				HP_SYS_CLKRST_REG_TRACE_CPU_CLK_EN | HP_SYS_CLKRST_REG_TRACE_SYS_CLK_EN);
	REG_CLR_BIT(HP_SYS_CLKRST_HP_RST_EN0_REG, HP_SYS_CLKRST_REG_RST_EN_CORETRACE0);
}

static void
cmd_probe(void)
{
	uint32_t	rb_start, rb_end;

	show_clk("CLK before");
	show_trace_regs("TRACE before");
	trace_clock_enable();
	show_clk("CLK after");
	show_trace_regs("TRACE after");
	REG_WRITE(TRACE_MEM_START_ADDR_REG(0), 0x4FF80000U);
	REG_WRITE(TRACE_MEM_END_ADDR_REG(0), 0x4FF80100U);
	rb_start = REG_READ(TRACE_MEM_START_ADDR_REG(0));
	rb_end = REG_READ(TRACE_MEM_END_ADDR_REG(0));
	REG_WRITE(TRACE_MEM_ADDR_UPDATE_REG(0), TRACE_MEM_CURRENT_ADDR_UPDATE);
	out("RW");
	out_kv("start", rb_start);
	out_kv("end", rb_end);
	out_kv("cur", REG_READ(TRACE_MEM_CURRENT_ADDR_REG(0)));
	REG_WRITE(TRACE_MEM_START_ADDR_REG(0), 0x12345678U);
	out_kv("start2", REG_READ(TRACE_MEM_START_ADDR_REG(0)));
	REG_WRITE(TRACE_MEM_START_ADDR_REG(0), 0U);
	REG_WRITE(TRACE_MEM_END_ADDR_REG(0), 0xffffffffU);
	out("\n");
	out("CSR");
	out_kv("marchid", read_csr(marchid));
	out_kv("mimpid", read_csr(mimpid));
	out_kv("misa", read_csr(misa));
	out_kv("mcycle", read_csr(mcycle));
	out_kv("minstret", read_csr(minstret));
	out_kv("minstret2", read_csr(minstret));
	out("\n");
}

/*
 *  フィルタの設定（f コマンド）
 */
static uint32_t	filt[5];

static void
apply_filter(void)
{
	REG_WRITE(TRACE_FILTER_MATCH_CONTROL_REG(0), filt[1]);
	REG_WRITE(TRACE_FILTER_COMPARATOR_CONTROL_REG(0), filt[2]);
	REG_WRITE(TRACE_FILTER_P_COMPARATOR_MATCH_REG(0), filt[3]);
	REG_WRITE(TRACE_FILTER_S_COMPARATOR_MATCH_REG(0), filt[4]);
	REG_WRITE(TRACE_FILTER_CONTROL_REG(0), filt[0]);
}

/*
 *  割込み試験
 */
static volatile uint32_t	irq_flag;
static volatile uint32_t	irq_count;

void
clic_handle_interrupt(uint32_t intno)
{
	irq_count++;
	if (intno == TEST_LINE) {
		esp32p4_systimer_stop(0U);
		irq_flag = 1U;
	}
}

void
riscv_handle_exception(uint32_t mcause, uint32_t mepc, uint32_t mtval)
{
	out("\nEXCEPTION");
	out_kv("mcause", mcause);
	out_kv("mepc", mepc);
	out_kv("mtval", mtval);
	out("\n");
	for (;;) {
	}
}

/*
 *  トレース 1 回
 */
static void
cmd_trace(const uint32_t *a, int n)
{
	uint32_t	test = (n > 0) ? a[0] : 1U;
	uint32_t	a0 = (n > 1) ? a[1] : 10U;
	uint32_t	a1 = (n > 2) ? a[2] : 0U;
	uint32_t	cfg = (n > 3) ? a[3] : 0U;
	uint32_t	trig = ((n > 4) ? a[4] : 0U) & (TRACE_MEM_LOOP | TRACE_RESTART_ENA);
	uint32_t	resync = (n > 5) ? a[5] : 0x80U;
	uint32_t	size = (n > 6) ? a[6] : 0x1000U;
	uint32_t	fill = ((n > 7) ? a[7] : 0U) & 0xffU;
	volatile uint32_t	*buf = (volatile uint32_t *)(TRACE_BUF_ADDR + NONCACHE_OFFSET);
	uint32_t	i, ret = 0U, cyc0, cyc1, ins0, ins1, cur, fifo, raw, wait;
	uint32_t	fill4 = fill * 0x01010101U;

	if (size > TRACE_BUF_MAX || size < 64U || (size & 3U) != 0U) {
		out("ERR size\n");
		return;
	}
	for (i = 0U; i < (size + TRACE_GUARD) / 4U; i++) {
		buf[i] = fill4;
	}
	__asm__ volatile ("fence" ::: "memory");

	trace_clock_enable();
	REG_WRITE(TRACE_TRIGGER_REG(0), TRACE_TRIG_OFF);	/* 自動再開も止める */
	REG_WRITE(TRACE_MEM_START_ADDR_REG(0), TRACE_BUF_ADDR);
	REG_WRITE(TRACE_MEM_END_ADDR_REG(0), TRACE_BUF_ADDR + size);
	REG_WRITE(TRACE_MEM_ADDR_UPDATE_REG(0), TRACE_MEM_CURRENT_ADDR_UPDATE);
	REG_WRITE(TRACE_CONFIG_REG(0), cfg);
	REG_WRITE(TRACE_RESYNC_PROLONGED_REG(0), resync);
	apply_filter();
	REG_WRITE(TRACE_INTR_ENA_REG(0), TRACE_FIFO_OVERFLOW_INTR_ENA | TRACE_MEM_FULL_INTR_ENA);
	REG_WRITE(TRACE_INTR_CLR_REG(0), TRACE_FIFO_OVERFLOW_INTR_CLR | TRACE_MEM_FULL_INTR_CLR);
	REG_WRITE(TRACE_TRIGGER_REG(0), trig);

	out("CFG");
	out_kv("test", test);
	out_kv("a0", a0);
	out_kv("a1", a1);
	out_kv("cfg", REG_READ(TRACE_CONFIG_REG(0)));
	out_kv("trig", REG_READ(TRACE_TRIGGER_REG(0)));
	out_kv("resync", REG_READ(TRACE_RESYNC_PROLONGED_REG(0)));
	out_kv("start", REG_READ(TRACE_MEM_START_ADDR_REG(0)));
	out_kv("end", REG_READ(TRACE_MEM_END_ADDR_REG(0)));
	out_kv("cur", REG_READ(TRACE_MEM_CURRENT_ADDR_REG(0)));
	out_kv("fifo", REG_READ(TRACE_FIFO_STATUS_REG(0)));
	out_kv("filter", REG_READ(TRACE_FILTER_CONTROL_REG(0)));
	out("\n");

	irq_flag = 0U;
	irq_count = 0U;
	if (test == 3U) {
		esp32p4_clic_config_line(TEST_LINE, 1U, 1);
		esp32p4_intmtx_route(ETS_SYSTIMER_TARGET0_INTR_SOURCE, TEST_LINE);
	}
	int_disable();
	cyc0 = read_csr(mcycle);
	ins0 = read_csr(minstret);
	REG_WRITE(TRACE_TRIGGER_REG(0), trig | TRACE_TRIG_ON);
	switch (test) {
	case 1U:
		ret = tt_loop(a0, a1);
		break;
	case 2U:
		ret = tt_indirect(a0);
		break;
	case 3U:
		esp32p4_systimer_set_oneshot(0U, esp32p4_systimer_get_count() + a1);
		int_enable();
		ret = tt_spin(&irq_flag, a0);
		int_disable();
		break;
	case 4U:
		tt_storm(a0);
		break;
	case 5U:
		tt_storm_mem(a0, (volatile uint32_t *)(SCRATCH_ADDR + NONCACHE_OFFSET));
		break;
	default:
		break;
	}
	REG_WRITE(TRACE_TRIGGER_REG(0), (trig & TRACE_MEM_LOOP) | TRACE_TRIG_OFF);
	ins1 = read_csr(minstret);
	cyc1 = read_csr(mcycle);
	for (wait = 0U; wait < 1000000U
			&& (REG_READ(TRACE_FIFO_STATUS_REG(0)) & TRACE_FIFO_EMPTY) == 0U; wait++) {
	}
	cur = REG_READ(TRACE_MEM_CURRENT_ADDR_REG(0));
	fifo = REG_READ(TRACE_FIFO_STATUS_REG(0));
	raw = REG_READ(TRACE_INTR_RAW_REG(0));
	if (test == 3U) {
		esp32p4_systimer_stop(0U);
		esp32p4_clic_config_line(TEST_LINE, 0U, 0);
	}
	int_enable();

	out("RUN");
	out_kv("ret", ret);
	out_kv("cycles", cyc1 - cyc0);
	out_kv("instret", ins1 - ins0);
	out_kv("cur", cur);
	out_kv("used", cur - TRACE_BUF_ADDR);
	out_kv("fifo", fifo);
	out_kv("raw", raw);
	out_kv("wait", wait);
	out_kv("irq_count", irq_count);
	out_kv("irq_flag", irq_flag);
	out("\n");
	dump(TRACE_BUF_ADDR, size + TRACE_GUARD);
}

/*
 *  コマンド行の解析
 */
static int
parse_hex_args(const char *s, uint32_t *a, int max)
{
	int		n = 0, in = 0;
	uint32_t	v = 0U;

	for (;; s++) {
		char	c = *s;
		int		d = -1;

		if (c >= '0' && c <= '9') {
			d = c - '0';
		}
		else if (c >= 'a' && c <= 'f') {
			d = c - 'a' + 10;
		}
		else if (c >= 'A' && c <= 'F') {
			d = c - 'A' + 10;
		}
		if (d >= 0) {
			v = (v << 4) | (uint32_t) d;
			in = 1;
		}
		else {
			if (in && n < max) {
				a[n++] = v;
			}
			v = 0U;
			in = 0;
			if (c == '\0') {
				break;
			}
		}
	}
	return(n);
}

int
main(void)
{
	char		line[128];
	uint32_t	len, a[10];
	int			c, n, i;

	(void) esp32p4_usj_wait_host(1000U, 50000000U);
	clic_trap_init();
	esp32p4_clic_init();
	int_enable();
	out("\ntrace-exp ready\n");

	for (;;) {
		len = 0U;
		for (;;) {
			c = usj_getc();
			if (c == '\r' || c == '\n') {
				break;
			}
			if (len < sizeof(line) - 1U) {
				line[len++] = (char) c;
			}
		}
		line[len] = '\0';
		if (len == 0U) {
			continue;
		}
		switch (line[0]) {
		case 'r':
			cmd_probe();
			break;
		case 't':
			n = parse_hex_args(&line[1], a, 10);
			cmd_trace(a, n);
			break;
		case 'f':
			n = parse_hex_args(&line[1], a, 5);
			for (i = 0; i < 5; i++) {
				filt[i] = (i < n) ? a[i] : 0U;
			}
			out("FILTER set\n");
			break;
		default:
			out("ERR command\n");
			break;
		}
		out("END\n");
	}
	return 0;
}
