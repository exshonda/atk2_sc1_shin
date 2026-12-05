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
 *		ESP32-P4 チップ依存の初期化
 *
 *  hardware_init_hook はスタートアップ（arch/riscv_gcc/common/start.S）から
 *  .bss のゼロ埋めより前に呼ばれる．.bss の変数を使わないこと．
 */
#include <stdint.h>
#include "soc/soc.h"
#include "soc/lp_wdt_reg.h"
#include "esp32p4.h"

/*
 *  RTC ウォッチドッグ（RWDT，LP_WDT）の停止
 *
 *  2nd stage bootloader は，CONFIG_BOOTLOADER_WDT_ENABLE=y（既定）のとき
 *  RWDT を 9000ms で有効にしたままアプリへ渡す（doc/esp32p4_notes.md 4 章）．
 *  手順は ESP-IDF v5.5.4 の hal/esp32p4/include/hal/lpwdt_ll.h と同じ:
 *  書き込み保護を外す → 給餌 → 停止（flashboot 保護も外す）→ 保護を戻す．
 *
 *  スーパー WDT（SWD）はブートローダが自動給餌にして渡すので触らない．
 */
void
esp32p4_rwdt_disable(void)
{
	REG_WRITE(LP_WDT_WPROTECT_REG, ESP32P4_LP_WDT_WKEY_VALUE);
	REG_WRITE(LP_WDT_FEED_REG, LP_WDT_FEED);
	REG_CLR_BIT(LP_WDT_CONFIG0_REG, LP_WDT_WDT_EN | LP_WDT_WDT_FLASHBOOT_MOD_EN);
	REG_WRITE(LP_WDT_WPROTECT_REG, 0U);
}

/*
 *  チップの初期化（スタートアップから .bss のゼロ埋め前に呼ばれる）
 *
 *  ESP32P4_KEEP_RWDT を定義すると RWDT を止めない（RWDT がリセットの
 *  原因であることを確かめる対照実験用）．
 */
void
hardware_init_hook(void)
{
#ifndef ESP32P4_KEEP_RWDT
	esp32p4_rwdt_disable();
#endif /* ESP32P4_KEEP_RWDT */
}
