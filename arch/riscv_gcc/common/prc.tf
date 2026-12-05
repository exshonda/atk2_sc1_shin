$
$  TOPPERS ATK2
$      Toyohashi Open Platform for Embedded Real-Time Systems
$      Automotive Kernel Version 2
$
$  Copyright (C) 2026 by Center for Embedded Computing Systems
$              Graduate School of Information Science, Nagoya Univ., JAPAN
$
$  上記著作権者は，以下の(1)～(4)の条件を満たす場合に限り，本ソフトウェ
$  ア（本ソフトウェアを改変したものを含む．以下同じ）を使用・複製・改
$  変・再配布（以下，利用と呼ぶ）することを無償で許諾する．
$  (1) 本ソフトウェアをソースコードの形で利用する場合には，上記の著作
$      権表示，この利用条件および下記の無保証規定が，そのままの形でソー
$      スコード中に含まれていること．
$  (2) 本ソフトウェアを，ライブラリ形式など，他のソフトウェア開発に使
$      用できる形で再配布する場合には，再配布に伴うドキュメント（利用
$      者マニュアルなど）に，上記の著作権表示，この利用条件および下記
$      の無保証規定を掲載すること．
$  (3) 本ソフトウェアを，機器に組み込むなど，他のソフトウェア開発に使
$      用できない形で再配布する場合には，次のいずれかの条件を満たすこ
$      と．
$    (a) 再配布に伴うドキュメント（利用者マニュアルなど）に，上記の著
$        作権表示，この利用条件および下記の無保証規定を掲載すること．
$    (b) 再配布の形態を，別に定める方法によって，TOPPERSプロジェクトに
$        報告すること．
$  (4) 本ソフトウェアの利用により直接的または間接的に生じるいかなる損
$      害からも，上記著作権者およびTOPPERSプロジェクトを免責すること．
$      また，本ソフトウェアのユーザまたはエンドユーザからのいかなる理
$      由に基づく請求からも，上記著作権者およびTOPPERSプロジェクトを
$      免責すること．
$
$  本ソフトウェアは，AUTOSAR（AUTomotive Open System ARchitecture）仕
$  様に基づいている．上記の許諾は，AUTOSARの知的財産権を許諾するもので
$  はない．AUTOSARは，AUTOSAR仕様に基づいたソフトウェアを商用目的で利
$  用する者に対して，AUTOSARパートナーになることを求めている．
$
$  本ソフトウェアは，無保証で提供されているものである．上記著作権者お
$  よびTOPPERSプロジェクトは，本ソフトウェアに関して，特定の使用目的
$  に対する適合性も含めて，いかなる保証も行わない．また，本ソフトウェ
$  アの利用により直接的または間接的に生じたいかなる損害に関しても，そ
$  の責任を負わない．
$

$
$  パス2のプロセッサ依存テンプレート（RISC-V RV32 + CLIC 用）
$
$  チップ依存テンプレート（chip.tf）が，このファイルより前に次を用意する
$  （arch/riscv_gcc/common/README.md「チップ依存部との境界」）:
$    INTNO_VALID, INTNO_CONTROLLABLE, INTNO_CREISR2_VALID, TNUM_INTPRI
$    TMIN_CLIC_LINE, TMAX_CLIC_LINE  カーネルが使う CLIC の線の範囲
$    INT.CLICLINE[intno]             ISR の割込み番号に割り当てた CLIC の線
$    CLIC.INTNO[line]                その逆（線に割り当てた割込み番号）
$  また，関数 CHIP_GEN_OS_LCFG が定義されていれば，Os_Lcfg.c の末尾で呼ぶ
$  （チップ固有の表の生成．ESP32-P4 では割込みマトリクスの接続表）．
$

$INCLUDE "kernel/kernel.tf"$

$FOREACH intno INTNO_VALID$
	$FOREACH isrid ISR.ID_LIST$
		$IF intno == ISR.INTNO[isrid]$
			$INT.ISRID[intno] = isrid$
		$END$
	$END$
$END$

$FILE "Os_Lcfg.c"$
$NL$
/*$NL$
$SPC$*  Interrupt tables for the RISC-V CLIC processor layer$NL$
$SPC$*/$NL$
$NL$

$
$  OS 割込み禁止のしきい値: C2ISR の最高レベル（-MIN_PRI_ISR2）以下を止める
$
const uint32 kernel_isr2_lock_thresh = LEVEL_TO_THRESH($-MIN_PRI_ISR2$U);$NL$
$NL$

$
$  割込み番号から CLIC の線への変換表（0 は割当て無し）
$
const uint8 kernel_clic_line_tbl[TNUM_INT] = {$NL$
$JOINEACH intno INTNO_VALID ",\n"$
	$IF LENGTH(INT.CLICLINE[intno])$
		$TAB$$INT.CLICLINE[intno]$U$TAB$$FORMAT("/* intno %d */", intno)$
	$ELSE$
		$TAB$0U
	$END$
$END$
$NL$};$NL$
$NL$

$
$  CLIC の線ごとの割込みハンドラ
$  C2ISR は kernel.tf が生成する kernel_inthdr_<intno>，C1ISR は C1ISRMain<名前>
$
const FunctionRefType kernel_isr_tbl[TNUM_CLIC_LINE] = {$NL$
$JOINEACH line RANGE(TMIN_CLIC_LINE, TMAX_CLIC_LINE) ",\n"$
	$intno = CLIC.INTNO[line]$
	$IF LENGTH(intno) && LENGTH(INT.ISRID[intno])$
		$TAB$(FunctionRefType) &$ISR.INT_ENTRY[INT.ISRID[intno]]$
	$ELSE$
		$TAB$(FunctionRefType) &kernel_default_int_handler
	$END$
	$TAB$$FORMAT("/* line %d */", line)$
$END$
$NL$};$NL$
$NL$

$
$  CLIC の線ごとの ISRCB（C1ISR と未登録は NULL）
$
ISRCB * const kernel_isr_p_isrcb_tbl[TNUM_CLIC_LINE] = {$NL$
$JOINEACH line RANGE(TMIN_CLIC_LINE, TMAX_CLIC_LINE) ",\n"$
	$intno = CLIC.INTNO[line]$
	$IF LENGTH(intno) && LENGTH(INT.ISRID[intno]) && EQ(ISR.CATEGORY[INT.ISRID[intno]], "CATEGORY_2")$
		$TAB$&(kernel_isrcb_table[$ISR.ID[INT.ISRID[intno]]$])
	$ELSE$
		$TAB$NULL
	$END$
	$TAB$$FORMAT("/* line %d */", line)$
$END$
$NL$};$NL$
$NL$

$IF ISFUNCTION("CHIP_GEN_OS_LCFG")$
	$CHIP_GEN_OS_LCFG()$
$END$
