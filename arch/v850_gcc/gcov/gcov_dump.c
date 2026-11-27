/*
 *  gcov 計測データを UART へ 16 進ダンプする (ベアメタル方式)
 *
 *  -fprofile-info-section で .gcov_info セクションに集められた
 *  gcov_info を __gcov_info_to_gcda() で .gcda 形式のバイト列にし，
 *  uart_putc() (ポーリング送信) でそのまま流す．
 *
 *  出力形式:
 *    #GCOV-BEGIN
 *    #F <gcda ファイル名>
 *    <16 進 (1 行 32 バイト)>...
 *    #E <バイト数(16進)> <バイト総和(16進)>
 *    ...
 *    #GCOV-END <ファイル数(16進)>
 *
 *  本ファイルは計装しない (APPL_CFLAGS でビルド) ので，ダンプ中に
 *  計測値が変化しない．送信も本ファイル内のインライン uart_putc で行う．
 */
#include "Os.h"
#include "target_serial.h"
#include "uart_rlin.h"
#include <gcov.h>

extern const struct gcov_info *const __gcov_info_start[];
extern const struct gcov_info *const __gcov_info_end[];

static uint32 dump_len;
static uint32 dump_sum;
static uint32 dump_col;

static void
put_str(const char8 *s)
{
	while (*s != '\0') {
		if (*s == '\n') {
			uart_putc('\r');
		}
		uart_putc(*s);
		s++;
	}
}

static void
put_hex(uint32 v, uint32 digits)
{
	static const char8 hex[] = "0123456789abcdef";

	while (digits > 0U) {
		digits--;
		uart_putc(hex[(v >> (digits * 4U)) & 0x0fU]);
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
	const uint8 *p = (const uint8 *) data;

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
static uint8 pool[1024];
static uint32 pool_used;

static void *
cb_alloc(unsigned int n, void *arg)
{
	void *p;

	(void) arg;
	n = (n + 3U) & ~3U;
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
	const struct gcov_info *const *info;
	uint32 count = 0U;

	SuspendAllInterrupts();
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
	ResumeAllInterrupts();
}

/*
 *  libgcov が参照する abort() のベアメタル版．
 *  newlib の abort() は _exit/sbrk を引き込み，本カーネルのリンカ
 *  スクリプトでは解決できないため，ここで定義して停止させる．
 */
void
abort(void)
{
	put_str("\n#GCOV-ABORT\n");
	while (1) {
	}
}
