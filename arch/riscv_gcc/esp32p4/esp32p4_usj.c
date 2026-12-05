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
 *		ESP32-P4 内蔵 USB-Serial/JTAG への文字出力（ポーリング）
 *
 *  ブートローダがコンソールとして使った後の状態をそのまま使う（初期化しない）．
 *  1 文字ずつ EP1 に書き，WR_DONE で送り出す（FMP3 の chip_serial.c と同じ方式）．
 *
 *  PC 側がポートを開いていないと送信 FIFO が空かない．待ち続けると
 *  システムが止まるので，空きを待つ回数に上限を置き，超えたら捨てる．
 */
#include <stdint.h>
#include "soc/soc.h"
#include "soc/usb_serial_jtag_reg.h"
#include "esp32p4.h"

/*
 *  FIFO の空きを待つ回数の上限
 *  （一度あふれたら，次に空くまで待たずに捨て続ける）
 */
#define USJ_WAIT_LIMIT		200000U

static int	usj_stalled;

void
esp32p4_usj_putc(char c)
{
	uint32_t	n;

	for (n = 0U; (REG_READ(USB_SERIAL_JTAG_EP1_CONF_REG)
						& USB_SERIAL_JTAG_SERIAL_IN_EP_DATA_FREE) == 0U; n++) {
		if (usj_stalled || n >= USJ_WAIT_LIMIT) {
			usj_stalled = 1;
			return;
		}
	}
	usj_stalled = 0;
	REG_WRITE(USB_SERIAL_JTAG_EP1_REG, (uint32_t)(uint8_t) c);
	REG_WRITE(USB_SERIAL_JTAG_EP1_CONF_REG, USB_SERIAL_JTAG_WR_DONE);
}

/*
 *  USB ホストが通信を始めるのを待つ
 *
 *  チップのリセット直後は USB が再接続（再列挙）の途中で，その間に書いた
 *  文字はホストに届かず失われる．ホストは接続中 1ms ごとに SOF を送り，
 *  SOF_FRAME_INDEX（11bit）が進むので，それが frames 回ぶん進むまで待つ．
 *  spin_limit 回読んでも進まなければあきらめる（ホストが居ない・
 *  エミュレータ等）．待てたら true を返す．
 */
int
esp32p4_usj_wait_host(uint32_t frames, uint32_t spin_limit)
{
	uint32_t	prev, cur, advanced = 0U, n;

	prev = REG_GET_FIELD(USB_SERIAL_JTAG_FRAM_NUM_REG, USB_SERIAL_JTAG_SOF_FRAME_INDEX);
	for (n = 0U; n < spin_limit; n++) {
		cur = REG_GET_FIELD(USB_SERIAL_JTAG_FRAM_NUM_REG, USB_SERIAL_JTAG_SOF_FRAME_INDEX);
		if (cur != prev) {
			advanced += (cur - prev) & USB_SERIAL_JTAG_SOF_FRAME_INDEX_V;
			prev = cur;
			if (advanced >= frames) {
				return 1;
			}
		}
	}
	return 0;
}

void
esp32p4_usj_puts(const char *s)
{
	while (*s != '\0') {
		if (*s == '\n') {
			esp32p4_usj_putc('\r');
		}
		esp32p4_usj_putc(*s);
		s++;
	}
}
