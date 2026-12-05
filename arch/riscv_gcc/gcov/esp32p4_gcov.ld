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
 *		gcov 用の追加リンカスクリプト（ESP32-P4，esp32p4_l2mem.ld に足す）
 *
 *  -fprofile-info-section が出す .gcov_info（gcov_info へのポインタ表）を
 *  .rodata の直後に集め，前後に __gcov_info_start / __gcov_info_end を置く．
 *  元のスクリプトは書き換えない（INSERT で差し込む）．
 *
 *  リンク時は「このスクリプトを先に」渡す（GNU ld は INSERT を含む
 *  スクリプトが後だと「.rodata not found for insert」で止まる）:
 *      -T esp32p4_gcov.ld -T esp32p4_l2mem.ld
 *
 *  - リージョン（> sram_low）は書かない．このスクリプトを先に読む
 *    ので，書くと「memory region not declared」と「redeclaration」の
 *    警告が出る（配置は正しかった）．代わりにセグメント（:text_ph）を
 *    明示し，置かれた場所を ASSERT で確かめる．ld はリージョンの無い
 *    出力セクションを属性の合う最初の MEMORY 領域に置くことがあり，
 *    元のスクリプトの意図と違う所に置かれうるため．
 *  - 両シンボルは PROVIDE にしない（参照が無いと定義されず，
 *    gcov_from_mem.py が表を見つけられない）．
 *  - gcov_info 本体（.data..LPBX0）・関数ごとの gcov_fn_info
 *    （.data.__gcov_.*）は元のスクリプトの .data に，カウンタ
 *    （.bss.__gcov0.* 等）は .bss（sram_high）に入る．
 */
SECTIONS
{
	.gcov_info ALIGN(4) :
	{
		__gcov_info_start = .;
		KEEP(*(.gcov_info))
		__gcov_info_end = .;
	} :text_ph
}
INSERT AFTER .rodata;

/* .rodata の直後（.data より前，同じ sram_low）に置かれたこと */
ASSERT(ADDR(.gcov_info) >= ADDR(.rodata) + SIZEOF(.rodata)
       && ADDR(.gcov_info) + SIZEOF(.gcov_info) <= ADDR(.data),
       "esp32p4_gcov.ld: .gcov_info is not placed between .rodata and .data")
