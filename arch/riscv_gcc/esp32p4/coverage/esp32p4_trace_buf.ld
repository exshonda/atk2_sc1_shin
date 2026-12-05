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
 *		トレースエンコーダの書き込み先の確保（ESP32-P4，カバレッジ計測用）
 *
 *  esp32p4_l2mem.ld の「後」に -T で読む（Makefile.cov）．
 *
 *  .stack の後ろから sram_high の終わり（L2 キャッシュの手前）までを
 *  トレースの書き込み先にする．NOLOAD なのでイメージには入らず，
 *  start.S のゼロ埋め（__bss_start〜__bss_end）の範囲にも入らない．
 *  CPU はこの範囲に触らない（エンコーダが AHB で直接書き，PC は
 *  OpenOCD のシステムバス経由で読む．どちらもキャッシュを通らない）．
 *
 *  エンコーダは TRACE_MEM_END_ADDR の 1 ワードにも書くので
 *  （doc/esp32p4_notes.md 6 章），END_ADDR には __trace_buf_end - 4 を
 *  設定する（utils/esp32p4/trace_ocd.py）．
 */
SECTIONS
{
	.trace_buf (NOLOAD) : ALIGN(0x1000)
	{
		__trace_buf_start = .;
		. = ORIGIN(sram_high) + LENGTH(sram_high);
		__trace_buf_end = .;
	} > sram_high :bss_ph
}

ASSERT(__trace_buf_start >= _kernel_stack_top, "trace buffer overlaps the stack")
ASSERT(__trace_buf_start >= __bss_end, "trace buffer overlaps .bss")
ASSERT(__trace_buf_end <= 0x4FFA0000, "trace buffer overlaps the L2 cache")
ASSERT(__trace_buf_end - __trace_buf_start >= 0x10000, "trace buffer is smaller than 64KB")
