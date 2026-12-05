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
 *		ESP32-P4 立ち上げ用プログラム（フェーズ 1: 最小起動）
 *
 *  カーネルを含まない．スタートアップ（gp/sp，.bss）・RWDT の停止・
 *  USB-Serial/JTAG への文字出力を確かめる．
 *
 *  "hello" を出したあと無限ループし，生きていることが外から分かるように
 *  一定回数ごとに "alive N" を出す．RWDT を止め損なっていれば，
 *  約 10 秒でリセットされて ROM のバナーが再び出る．
 */
#include <stdint.h>
#include "esp32p4.h"

/*
 *  "alive" を出す間隔（ループの回数）
 */
#define ALIVE_INTERVAL		20000000U

/*
 *  .bss がゼロ埋めされていることの確認用
 */
static uint32_t	bss_check[4];

/*
 *  .data の初期値がロードされていることの確認用（ブートローダが
 *  .data のセグメントを実行アドレスへコピーする．スタートアップはコピーしない）
 */
static volatile uint32_t	data_check[2] = { 0x12345678U, 0x9abcdef0U };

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

int
main(void)
{
	volatile uint32_t	spin;
	uint32_t			alive = 0U;
	int					host;

	/*
	 *  USB の再接続が終わるのを待ってから出す（約 1 秒ぶんの SOF．
	 *  ホストが居なければ上限で抜ける）
	 */
	host = esp32p4_usj_wait_host(1000U, 50000000U);

	esp32p4_usj_puts("\nhello\n");
	esp32p4_usj_puts(host ? "usb host: seen\n" : "usb host: not seen (timeout)\n");
	esp32p4_usj_puts((bss_check[0] | bss_check[1] | bss_check[2] | bss_check[3]) == 0U
						? "bss: zero\n" : "bss: NOT zero\n");
	esp32p4_usj_puts((data_check[0] == 0x12345678U && data_check[1] == 0x9abcdef0U)
						? "data: initialized\n" : "data: NOT initialized\n");

	for (;;) {
		for (spin = 0U; spin < ALIVE_INTERVAL; spin++) {
		}
		esp32p4_usj_puts("alive ");
		put_dec(++alive);
		esp32p4_usj_puts("\n");
	}
	return 0;
}
