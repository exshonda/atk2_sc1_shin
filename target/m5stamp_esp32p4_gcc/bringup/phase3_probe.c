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
 *		フェーズ 3 の事前確認（カーネルなし）
 *
 *  カーネルを載せる前に，設計の前提になるハードウェアの挙動を確かめる．
 *  結果は doc/esp32p4_notes.md に記録する．
 *
 *  C0: ブートローダから渡った時点の core1 の状態と，止める手順の効果
 *  C1: ブートローダから渡った時点の CPU クロック
 *  E1: SYSTIMER のアラームに過去の時刻を設定したとき割込みが立つか
 *  E2: mstatus.MIE = 0 のまま wfi が割込みで起きるか．しきい値と
 *      割込み許可（IE）が wfi の起床に効くか
 *  E3: 割込み処理の中で mcause.mpil = 0 にして mret すると mil が 0 に
 *      戻るか（割込みの出口からディスパッチャへ抜ける方式の前提）
 */
#include <stdint.h>
#include "soc/soc.h"
#include "soc/interrupts.h"
#include "soc/systimer_reg.h"
#include "soc/clic_reg.h"
#include "soc/hp_sys_clkrst_reg.h"
#include "soc/lp_clkrst_reg.h"
#include "soc/hp_system_reg.h"
#include "soc/lp_system_reg.h"
#include "soc/pmu_reg.h"
#include "soc/assist_debug_reg.h"
#include "riscv_clic.h"
#include "esp32p4.h"

#define COUNTS_PER_MS	(ESP32P4_SYSTIMER_HZ / 1000U)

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
put_hex(uint32_t v)
{
	static const char	hex[] = "0123456789abcdef";
	int		digits = 8;

	esp32p4_usj_puts("0x");
	while (digits-- > 0) {
		esp32p4_usj_putc(hex[(v >> (digits * 4)) & 0xfU]);
	}
}

static void
put_kd(const char *key, uint32_t v)
{
	esp32p4_usj_puts(key);
	put_dec(v);
}

static void
put_kx(const char *key, uint32_t v)
{
	esp32p4_usj_puts(key);
	put_hex(v);
}

static inline uint32_t
read_mil(void)
{
	uint32_t	v;

	__asm__ volatile ("csrr %0, 0x346" : "=r"(v));	/* ESP32P4_CSR_MINTSTATUS */
	return(v >> 24);
}

static inline uint32_t
read_mcycle(void)
{
	uint32_t	v;

	__asm__ volatile ("csrr %0, mcycle" : "=r"(v));
	return(v);
}

static uint64_t
now(void)
{
	return(esp32p4_systimer_get_count());
}

static void
wait_counts(uint64_t n)
{
	uint64_t	end = now() + n;

	while (now() < end) {
	}
}

/*
 *  割込みの記録（clic_trap.S から呼ばれる）
 */
static volatile uint32_t	irq_count[48];
static volatile uint32_t	e3_mode;		/* 1 なら E3 の試験中 */
static volatile uint32_t	e3_mil_in_handler;
extern void e3_escape(void);			/* 下のアセンブリ */

void
clic_handle_interrupt(uint32_t intno)
{
	if (intno < 48U) {
		irq_count[intno]++;
	}
	esp32p4_systimer_clear_int(0U);
	esp32p4_systimer_clear_int(1U);
	if (e3_mode != 0U) {
		e3_mode = 0U;
		e3_mil_in_handler = read_mil();
		e3_escape();				/* 戻らない */
	}
}

void
riscv_handle_exception(uint32_t mcause, uint32_t mepc, uint32_t mtval)
{
	put_kx("\nEXCEPTION mcause=", mcause);
	put_kx(" mepc=", mepc);
	put_kx(" mtval=", mtval);
	esp32p4_usj_puts("\n");
	for (;;) {
	}
}

/*
 *  E3 用: 割込み処理の途中から，mcause.mpil = 0，mpie = 0，MPP = M にして
 *  mret で e3_landing へ抜ける．割込み処理のスタックフレームは捨てる
 *  （e3_landing はスタックを e3_saved_sp に戻してから C に戻る）．
 */
uint32_t	e3_saved_sp;
uint32_t	e3_saved_ra;
volatile uint32_t	e3_mil_after;
volatile uint32_t	e3_mie_after;

__asm__(
	"	.section .text.e3, \"ax\"\n"
	"	.globl	e3_escape\n"
	"e3_escape:\n"
	"	csrci	mstatus, 8\n"			/* MIE = 0 */
	"	csrr	t0, mcause\n"
	"	li		t1, 0xf700ffff\n"		/* mpil[23:16] = 0, mpie[27] = 0 */
	"	and		t0, t0, t1\n"
	"	li		t1, 0x30000000\n"		/* mpp[29:28] = M */
	"	or		t0, t0, t1\n"
	"	csrw	mcause, t0\n"
	"	li		t0, 0x1800\n"			/* mstatus.MPP = M（mcause の別名だが念のため） */
	"	csrs	mstatus, t0\n"
	"	la		t0, e3_landing\n"
	"	csrw	mepc, t0\n"
	"	mret\n"
	"e3_landing:\n"
	"	csrr	t0, 0x346\n"
	"	srli	t0, t0, 24\n"
	"	la		t1, e3_mil_after\n"
	"	sw		t0, 0(t1)\n"
	"	csrr	t0, mstatus\n"
	"	andi	t0, t0, 8\n"
	"	la		t1, e3_mie_after\n"
	"	sw		t0, 0(t1)\n"
	"	la		t0, e3_saved_sp\n"
	"	lw		sp, 0(t0)\n"
	"	la		t0, e3_saved_ra\n"
	"	lw		ra, 0(t0)\n"
	"	ret\n"
	"	.globl	e3_run\n"
	"e3_run:\n"							/* void e3_run(void): 割込みを待って e3_landing から戻る */
	"	la		t0, e3_saved_sp\n"
	"	sw		sp, 0(t0)\n"
	"	la		t0, e3_saved_ra\n"
	"	sw		ra, 0(t0)\n"
	"	csrsi	mstatus, 8\n"
	"1:	j		1b\n"
);
extern void e3_run(void);

/*
 *  C0: core1
 */
static void
sample_core1_pc(const char *tag)
{
	uint32_t	i, pc[4];

	REG_WRITE(ASSIST_DEBUG_CORE_1_RCD_EN_REG,
			  ASSIST_DEBUG_CORE_1_RCD_RECORDEN | ASSIST_DEBUG_CORE_1_RCD_PDEBUGEN);
	for (i = 0U; i < 4U; i++) {
		wait_counts(COUNTS_PER_MS);
		pc[i] = REG_READ(ASSIST_DEBUG_CORE_1_RCD_PDEBUGPC_REG);
	}
	esp32p4_usj_puts(tag);
	for (i = 0U; i < 4U; i++) {
		put_kx(" ", pc[i]);
	}
	esp32p4_usj_puts("\n");
}

/*
 *  PC の記録が働くことの確認用（自分自身 = core0 の PC は変わるはず）
 */
static void
sample_core0_pc(void)
{
	uint32_t	i, pc[4];

	REG_WRITE(ASSIST_DEBUG_CORE_0_RCD_EN_REG,
			  ASSIST_DEBUG_CORE_0_RCD_RECORDEN | ASSIST_DEBUG_CORE_0_RCD_PDEBUGEN);
	for (i = 0U; i < 4U; i++) {
		wait_counts(COUNTS_PER_MS + i * 7U);
		pc[i] = REG_READ(ASSIST_DEBUG_CORE_0_RCD_PDEBUGPC_REG);
	}
	esp32p4_usj_puts("C0 core0 pc (control):  ");
	for (i = 0U; i < 4U; i++) {
		put_kx(" ", pc[i]);
	}
	esp32p4_usj_puts("\n");
}

static void
show_core1(const char *tag)
{
	esp32p4_usj_puts(tag);
	put_kd(" clk_en=", REG_GET_BIT(HP_SYS_CLKRST_SOC_CLK_CTRL0_REG, HP_SYS_CLKRST_REG_CORE1_CPU_CLK_EN) ? 1U : 0U);
	put_kd(" rst_en=", REG_GET_BIT(HP_SYS_CLKRST_HP_RST_EN0_REG, HP_SYS_CLKRST_REG_RST_EN_CORE1_GLOBAL) ? 1U : 0U);
	put_kx(" stall_code=", REG_GET_FIELD(PMU_CPU_SW_STALL_REG, PMU_HPCORE1_SW_STALL_CODE));
	put_kd(" stalled_st=", REG_GET_BIT(HP_SYSTEM_CPU_CORESTALLED_ST_REG, HP_SYSTEM_REG_CORE1_CORESTALLED_ST) ? 1U : 0U);
	put_kx(" boot_addr=", REG_READ(LP_SYSTEM_REG_BOOT_ADDR_HP_CORE1_REG));
	esp32p4_usj_puts("\n");
}

static void
c0_core1(void)
{
	show_core1("C0 before:");
	sample_core0_pc();
	sample_core1_pc("C0 core1 pc (1ms apart):");
	/* ESP-IDF の single core mode と同じ: クロックを止めてリセットを保持 */
	REG_CLR_BIT(HP_SYS_CLKRST_SOC_CLK_CTRL0_REG, HP_SYS_CLKRST_REG_CORE1_CPU_CLK_EN);
	REG_SET_BIT(HP_SYS_CLKRST_HP_RST_EN0_REG, HP_SYS_CLKRST_REG_RST_EN_CORE1_GLOBAL);
	REG_WRITE(LP_SYSTEM_REG_BOOT_ADDR_HP_CORE1_REG, 0U);
	show_core1("C0 after: ");
	sample_core1_pc("C0 core1 pc after stop:  ");
}

/*
 *  C1: CPU クロック
 */
static void
c1_clock(void)
{
	uint64_t	t0, t1;
	uint32_t	c0, c1, root, div;

	root = REG_GET_FIELD(LP_CLKRST_HP_CLK_CTRL_REG, LP_CLKRST_HP_ROOT_CLK_SRC_SEL);
	div = REG_GET_FIELD(HP_SYS_CLKRST_ROOT_CLK_CTRL0_REG, HP_SYS_CLKRST_REG_CPU_CLK_DIV_NUM);
	t0 = now();
	c0 = read_mcycle();
	wait_counts(100U * COUNTS_PER_MS);
	c1 = read_mcycle();
	t1 = now();
	put_kd("C1 root_clk_src=", root);
	put_kd(" cpu_clk_div_num=", div);
	put_kd(" mcycle_delta=", c1 - c0);
	put_kd(" systimer_delta=", (uint32_t)(t1 - t0));
	/* MHz = mcycle / (systimer / 16) */
	put_kd(" cpu_khz=", (uint32_t)(((uint64_t)(c1 - c0) * 16000U) / (uint32_t)(t1 - t0)));
	esp32p4_usj_puts("\n");
}

/*
 *  E1: 過去の時刻のアラーム
 *  割込みは使わず，SYSTIMER の INT_RAW を見る．
 */
static void
e1_case(const char *tag, int64_t offset)
{
	uint64_t	target;
	uint32_t	raw_now, raw_later;

	esp32p4_systimer_stop(0U);
	REG_CLR_BIT(SYSTIMER_INT_ENA_REG, 1U);
	REG_WRITE(SYSTIMER_INT_CLR_REG, 1U);
	target = (uint64_t)((int64_t) now() + offset);
	esp32p4_systimer_set_oneshot(0U, target);
	raw_now = REG_READ(SYSTIMER_INT_RAW_REG) & 1U;
	wait_counts(2U * COUNTS_PER_MS);
	raw_later = REG_READ(SYSTIMER_INT_RAW_REG) & 1U;
	esp32p4_usj_puts("E1 ");
	esp32p4_usj_puts(tag);
	put_kd(" raw_immediately=", raw_now);
	put_kd(" raw_after_2ms=", raw_later);
	esp32p4_usj_puts("\n");
	esp32p4_systimer_stop(0U);
}

/*
 *  E2: MIE = 0 での wfi
 *  アラーム 0 を線 17（レベル 1），アラーム 1 を線 18（レベル 2）に向ける．
 *  アラーム 0 は 5ms 後，アラーム 1 は 30ms 後．
 */
static void
e2_case(const char *tag, uint32_t ie17, uint32_t thresh)
{
	uint64_t	t0, t1;
	uint32_t	c17, c18;

	__asm__ volatile ("csrci mstatus, 8");
	irq_count[17] = irq_count[18] = 0U;
	esp32p4_clic_config_line(17U, 1U, (int) ie17);
	esp32p4_clic_config_line(18U, 2U, 1);
	esp32p4_intmtx_route(ETS_SYSTIMER_TARGET0_INTR_SOURCE, 17U);
	esp32p4_intmtx_route(ETS_SYSTIMER_TARGET1_INTR_SOURCE, 18U);
	esp32p4_clic_set_threshold_raw(thresh);
	t0 = now();
	esp32p4_systimer_set_oneshot(0U, t0 + 5U * COUNTS_PER_MS);
	esp32p4_systimer_set_oneshot(1U, t0 + 30U * COUNTS_PER_MS);
	__asm__ volatile ("wfi");
	t1 = now();
	c17 = irq_count[17];
	c18 = irq_count[18];
	__asm__ volatile ("csrsi mstatus, 8");	/* ここで保留中の割込みを受け付ける */
	wait_counts(40U * COUNTS_PER_MS);
	__asm__ volatile ("csrci mstatus, 8");
	esp32p4_usj_puts("E2 ");
	esp32p4_usj_puts(tag);
	put_kd(" woke_after_us=", (uint32_t)((t1 - t0) / 16U));
	put_kd(" handled_before_MIE=", c17 + c18);
	put_kd(" line17=", irq_count[17]);
	put_kd(" line18=", irq_count[18]);
	esp32p4_usj_puts("\n");
	esp32p4_systimer_stop(0U);
	esp32p4_systimer_stop(1U);
	esp32p4_clic_config_line(17U, 0U, 0);
	esp32p4_clic_config_line(18U, 0U, 0);
	esp32p4_clic_set_threshold_raw(ESP32P4_CLIC_LEVEL_TO_BYTE(0U));
	__asm__ volatile ("csrsi mstatus, 8");
}

/*
 *  E3: 割込みの中から mpil = 0 で mret したあとの mil
 *  線 17 をレベル 3 にして，ハンドラの中から e3_escape で抜ける．
 *  抜けた先で mil と MIE を読み，さらに線 18（レベル 1）の割込みが
 *  受け付けられるか（mil が 0 に戻っていれば受け付けられる）を見る．
 */
static void
e3_mil(void)
{
	uint64_t	t0;

	__asm__ volatile ("csrci mstatus, 8");
	irq_count[17] = irq_count[18] = 0U;
	esp32p4_clic_config_line(17U, 3U, 1);
	esp32p4_clic_config_line(18U, 1U, 1);
	esp32p4_intmtx_route(ETS_SYSTIMER_TARGET0_INTR_SOURCE, 17U);
	esp32p4_intmtx_route(ETS_SYSTIMER_TARGET1_INTR_SOURCE, 18U);
	esp32p4_clic_set_threshold_raw(ESP32P4_CLIC_LEVEL_TO_BYTE(0U));
	e3_mode = 1U;
	esp32p4_systimer_set_oneshot(0U, now() + COUNTS_PER_MS);
	e3_run();		/* MIE = 1 で待ち，e3_landing（MIE = 0）から戻る */
	put_kd("E3 mil_in_handler=", e3_mil_in_handler);
	put_kd(" mil_after_mret=", e3_mil_after);
	put_kd(" MIE_after_mret=", e3_mie_after ? 1U : 0U);
	/* レベル 1 の割込みが通るか */
	t0 = now();
	esp32p4_systimer_set_oneshot(1U, t0 + COUNTS_PER_MS);
	__asm__ volatile ("csrsi mstatus, 8");
	wait_counts(5U * COUNTS_PER_MS);
	__asm__ volatile ("csrci mstatus, 8");
	put_kd(" level1_irq_after=", irq_count[18]);
	esp32p4_usj_puts("\n");
	esp32p4_systimer_stop(0U);
	esp32p4_systimer_stop(1U);
	esp32p4_clic_config_line(17U, 0U, 0);
	esp32p4_clic_config_line(18U, 0U, 0);
	__asm__ volatile ("csrsi mstatus, 8");
}

int
main(void)
{
	int		host;

	/* core1 はできるだけ早く観測する（USB の待ちの前） */
	host = esp32p4_usj_wait_host(1000U, 50000000U);
	esp32p4_usj_puts("\nphase3 probe start\n");
	esp32p4_usj_puts(host ? "usb host: seen\n" : "usb host: not seen (timeout)\n");

	clic_trap_init();
	esp32p4_clic_init();

	c0_core1();
	c1_clock();

	e1_case("target=now-1ms ", -(int64_t) COUNTS_PER_MS);
	e1_case("target=now     ", 0);
	e1_case("target=now+1ms ", (int64_t) COUNTS_PER_MS);
	e1_case("target=now+10ms", 10 * (int64_t) COUNTS_PER_MS);

	__asm__ volatile ("csrsi mstatus, 8");
	e2_case("IE17=1 thresh=0x1f", 1U, 0x1fU);
	e2_case("IE17=0 thresh=0x1f", 0U, 0x1fU);
	e2_case("IE17=1 thresh=0x3f", 1U, 0x3fU);

	e3_mil();
	e3_mil();

	esp32p4_usj_puts("phase3 probe done\n");
	for (;;) {
	}
	return 0;
}
