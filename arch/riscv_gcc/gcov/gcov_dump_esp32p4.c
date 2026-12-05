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
 *		gcov 計測データを USB-Serial/JTAG へ 16 進ダンプする（ESP32-P4）
 *
 *  -fprofile-info-section で .gcov_info セクションに集められた gcov_info を
 *  libgcov の __gcov_info_to_gcda() で .gcda 形式のバイト列にし，
 *  USB-Serial/JTAG の EP1 にポーリングで流す．カーネルに依存しない
 *  （ATK2 からも，カーネル無しの試験プログラムからも呼べる）．
 *
 *  出力形式（RH850 版 arch/v850_gcc/gcov/gcov_dump.c と同じ．
 *  utils/gcov/gcov_extract.py で .gcda に戻す）:
 *    #GCOV-BEGIN
 *    #F <gcda ファイル名>
 *    <16 進 (1 行 32 バイト)>...
 *    #E <バイト数(16進)> <バイト総和(16進)>
 *    ...
 *    #GCOV-END <ファイル数(16進)>
 *
 *  - 本ファイルは計装しないこと（ダンプ中に計測値が変わらないように）．
 *  - ダンプの間は mstatus.MIE を 0 にする（呼び出し前の状態に戻して返る）．
 *  - 送信は 64 バイトの FIFO が埋まるか改行ごとに WR_DONE で送り出す
 *    （esp32p4_usj_putc() は 1 文字ごとに送り出すので遅い）．
 *  - PC 側がポートを開いていないと FIFO が空かない．待つ回数に上限を置き，
 *    超えた文字は捨てて gcov_dump_dropped に数える（gcov_extract.py が
 *    長さと総和の照合で検出する）．
 */
#include <stddef.h>
#include <stdint.h>
#include <gcov.h>
#include "soc/soc.h"
#include "soc/usb_serial_jtag_reg.h"

extern const struct gcov_info *const __gcov_info_start[];
extern const struct gcov_info *const __gcov_info_end[];

extern void	gcov_dump(void);

#define USJ_WAIT_LIMIT		2000000U

uint32_t	gcov_dump_dropped;		/* 送れずに捨てた文字数 */

static uint32_t	fifo_count;
static uint32_t	dump_len;
static uint32_t	dump_sum;
static uint32_t	dump_col;

static void
usj_flush(void)
{
	if (fifo_count != 0U) {
		REG_WRITE(USB_SERIAL_JTAG_EP1_CONF_REG, USB_SERIAL_JTAG_WR_DONE);
		fifo_count = 0U;
	}
}

static void
usj_put(char c)
{
	uint32_t	n;

	if ((REG_READ(USB_SERIAL_JTAG_EP1_CONF_REG)
					& USB_SERIAL_JTAG_SERIAL_IN_EP_DATA_FREE) == 0U) {
		usj_flush();
	}
	for (n = 0U; (REG_READ(USB_SERIAL_JTAG_EP1_CONF_REG)
					& USB_SERIAL_JTAG_SERIAL_IN_EP_DATA_FREE) == 0U; n++) {
		if (n >= USJ_WAIT_LIMIT) {
			gcov_dump_dropped++;
			return;
		}
	}
	REG_WRITE(USB_SERIAL_JTAG_EP1_REG, (uint32_t)(uint8_t) c);
	fifo_count++;
}

static void
put_str(const char *s)
{
	while (*s != '\0') {
		if (*s == '\n') {
			usj_put('\r');
			usj_put('\n');
			usj_flush();
		}
		else {
			usj_put(*s);
		}
		s++;
	}
}

static void
put_hex(uint32_t v, uint32_t digits)
{
	static const char	hex[] = "0123456789abcdef";

	while (digits > 0U) {
		digits--;
		usj_put(hex[(v >> (digits * 4U)) & 0x0fU]);
	}
}

static void
cb_filename(const char *name, void *arg)
{
	(void) arg;
	put_str("#F ");
	put_str(name);
	put_str("\n");
	dump_len = 0U;
	dump_sum = 0U;
	dump_col = 0U;
}

static void
cb_dump(const void *data, unsigned int n, void *arg)
{
	const uint8_t	*p = (const uint8_t *) data;

	(void) arg;
	while (n > 0U) {
		put_hex(*p, 2U);
		dump_sum += *p;
		dump_len++;
		p++;
		n--;
		if (++dump_col == 32U) {
			put_str("\n");
			dump_col = 0U;
		}
	}
}

/* 値プロファイル (topn) 用．--coverage だけなら呼ばれない想定 */
static uint8_t	pool[1024] __attribute__((aligned(8)));
static uint32_t	pool_used;

static void *
cb_alloc(unsigned int n, void *arg)
{
	void	*p;

	(void) arg;
	n = (n + 7U) & ~7U;
	if (pool_used + n > sizeof(pool)) {
		put_str("#W alloc overflow\n");
		return((void *) 0);
	}
	p = &pool[pool_used];
	pool_used += n;
	return(p);
}

void
gcov_dump(void)
{
	const struct gcov_info *const	*info;
	uint32_t	count = 0U;
	uint32_t	mstatus;

	__asm__ volatile ("csrrci %0, mstatus, 8" : "=r"(mstatus) :: "memory");
	put_str("\n#GCOV-BEGIN\n");
	for (info = __gcov_info_start; info < __gcov_info_end; info++) {
		pool_used = 0U;
		__gcov_info_to_gcda(*info, cb_filename, cb_dump, cb_alloc, (void *) 0);
		if (dump_col != 0U) {
			put_str("\n");
		}
		put_str("#E ");
		put_hex(dump_len, 8U);
		put_str(" ");
		put_hex(dump_sum, 8U);
		put_str("\n");
		count++;
	}
	put_str("#GCOV-END ");
	put_hex(count, 8U);
	put_str("\n");
	if ((mstatus & 0x8U) != 0U) {
		__asm__ volatile ("csrsi mstatus, 8" ::: "memory");
	}
}

/*
 *  __gcov_info_to_gcda()（libgcov.a の _gcov_info_to_gcda.o）が参照する
 *  strlen()．-nostdlib でリンクする場合のため弱い定義で与える
 *  （strlen() の強い定義が他にあればそちらが使われる）．
 */
__attribute__((weak)) size_t
strlen(const char *s)
{
	const char	*p = s;

	while (*p != '\0') {
		p++;
	}
	return((size_t)(p - s));
}

/*
 *  libgcov が参照する abort() のベアメタル版（ライブラリの abort() は
 *  システムコールを引き込むので，ここで定義して止める）．
 */
void
abort(void)
{
	put_str("\n#GCOV-ABORT\n");
	for (;;) {
	}
}
