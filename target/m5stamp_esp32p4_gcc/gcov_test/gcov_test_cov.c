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
 *		gcov 試験プログラム: 計装する側（カーネルなし）
 *
 *  このファイルだけを gcov で計装する．分岐・複合条件・ループ・
 *  呼ばれない関数・割込みから呼ばれる関数を持ち，呼ぶ回数は
 *  gcov_test_main.c（計装しない）が USB-Serial/JTAG のコマンドで決める．
 *  呼んだ回数は gcov_test_main.c 側でも数え（計装と無関係な数），
 *  gcov のレポートと突き合わせる．
 */
#include <stdint.h>
#include "gcov_test.h"

volatile uint32_t	cov_seconds;

/*
 *  複合条件: (a > 0 && b > 0) || c == 7
 *  条件カバレッジ（-fcondition-coverage）で a，b，c の各項を見る
 */
int
cov_classify(int a, int b, int c)
{
	if ((a > 0 && b > 0) || c == 7) {
		return(1);
	}
	return(0);
}

/*
 *  ループと分岐: 0〜n-1 のうち 3 の倍数の個数
 */
uint32_t
cov_loop(uint32_t n)
{
	uint32_t	i, count = 0U;

	for (i = 0U; i < n; i++) {
		if (i % 3U == 0U) {
			count++;
		}
	}
	return(count);
}

/*
 *  呼ばれない関数（レポートで 0 回になること）
 */
uint32_t
cov_never(uint32_t x)
{
	if (x > 100U) {
		return(x - 100U);
	}
	return(x);
}

/*
 *  1ms 周期の割込みから呼ぶ．1000 回に 1 回だけ分岐が真になる
 */
void
cov_tick(void)
{
	static uint32_t	ms;

	if (++ms == 1000U) {
		ms = 0U;
		cov_seconds++;
	}
}
