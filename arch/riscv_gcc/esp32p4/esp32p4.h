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
 *		ESP32-P4 のチップ依存定義
 *
 *  レジスタの番地とビットは vendor/esp-idf/include/soc/ の定義を使う．
 *  ここには，それらに無い値（IDF の HAL 層にしか無いもの）だけを置く．
 */
#ifndef TOPPERS_ESP32P4_H
#define TOPPERS_ESP32P4_H

/*
 *  LP_WDT（RWDT）・スーパー WDT の書き込み保護を外す鍵
 *  （ESP-IDF v5.5.4 hal/esp32p4/include/hal/lpwdt_ll.h:28,30）
 */
#define ESP32P4_LP_WDT_WKEY_VALUE		0x50D83AA1U

/*
 *  CLIC（rev v1.x）
 *
 *  レベルは 3bit（0〜7）．clicintctl としきい値は 8bit で，レベルを
 *  上位 3bit に置き，下位 5bit を 1 で埋める．
 *  外部割込みの線は 16〜47．
 */
#define ESP32P4_CLIC_NLBITS				3U
#define ESP32P4_CLIC_LEVEL_TO_BYTE(l)	((((l) & 0x7U) << 5) | 0x1fU)
#define ESP32P4_CLIC_BYTE_TO_LEVEL(b)	(((b) >> 5) & 0x7U)
#define ESP32P4_CLIC_EXT_LINE_MIN		16U
#define ESP32P4_CLIC_EXT_LINE_MAX		47U

/*
 *  mintstatus の CSR 番号（rev v1.x は標準の 0xFB1 ではない）．mil は [31:24]
 */
#define ESP32P4_CSR_MINTSTATUS			0x346

/*
 *  SYSTIMER のカウンタの周波数（XTAL 40MHz の 2.5 分周）
 */
#define ESP32P4_SYSTIMER_HZ				16000000U

#ifndef TOPPERS_MACRO_ONLY

#include <stdint.h>

extern void	esp32p4_rwdt_disable(void);
extern void	esp32p4_usj_putc(char c);
extern void	esp32p4_usj_puts(const char *s);
extern int	esp32p4_usj_wait_host(uint32_t frames, uint32_t spin_limit);

extern void		esp32p4_clic_init(void);
extern void		esp32p4_clic_config_line(uint32_t line, uint32_t level, int enable);
extern void		esp32p4_clic_set_threshold_raw(uint32_t thresh);
extern uint32_t	esp32p4_clic_get_threshold_raw(void);
extern void		esp32p4_intmtx_route(uint32_t source, uint32_t line);
extern uint64_t	esp32p4_systimer_get_count(void);
extern void		esp32p4_systimer_start_periodic(uint32_t alarm, uint32_t period);
extern void		esp32p4_systimer_set_oneshot(uint32_t alarm, uint64_t target);
extern void		esp32p4_systimer_stop(uint32_t alarm);
extern void		esp32p4_systimer_clear_int(uint32_t alarm);

#endif /* TOPPERS_MACRO_ONLY */
#endif /* TOPPERS_ESP32P4_H */
