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
$  パス2のチップ依存テンプレート（ESP32-P4 rev v1.x 用）
$
$  target.tf から，プロセッサ依存テンプレート（prc.tf）より前に取り込む．
$
$  割込み番号（OsIsrInterruptNumber）は割込みマトリクスの割込み源の番号
$  （soc/interrupts.h の ETS_*_INTR_SOURCE）．ISR に使われた割込み源に，
$  割込み番号の小さい順に CLIC の外部割込みの線 16, 17, ... を割り当てる．
$  割り当ては cfg が静的に決め，割込みマトリクスの接続表
$  （kernel_esp32p4_intmtx_tbl）として Os_Lcfg.c に出力する．
$

$
$  有効な割込み番号（割込み源 0〜127）
$
$  rev v1.x の割込みマトリクスにマップのレジスタがあるのは割込み源 0〜127
$  （0x500D6000〜0x500D61FC）．128〜135 は v3.x の割込み源で，v1.x ではその番地に
$  状態レジスタとクロックゲートのレジスタがある（doc/esp32p4_notes.md 11 章）
$INTNO_VALID = RANGE(0, 127)$
$INTNO_CONTROLLABLE = INTNO_VALID$
$INTNO_CREISR2_VALID = INTNO_VALID$

$
$  割込み優先度の段数（CLIC のレベル 1〜7）
$
$TNUM_INTPRI = 7$

$
$  カーネルが使う CLIC の線
$
$TMIN_CLIC_LINE = 16$
$TMAX_CLIC_LINE = 47$

$
$  CLIC の線の割り当て
$  INT.CLICLINE[intno] = 線，CLIC.INTNO[line] = 割込み番号
$
$line = TMIN_CLIC_LINE$
$FOREACH intno INTNO_VALID$
	$used = 0$
	$FOREACH isrid ISR.ID_LIST$
		$IF ISR.INTNO[isrid] == intno$
			$used = 1$
		$END$
	$END$
	$IF used$
		$IF line > TMAX_CLIC_LINE$
			$ERROR$$FORMAT("too many interrupt sources for CLIC lines %1%-%2% (intno %3%)", TMIN_CLIC_LINE, TMAX_CLIC_LINE, intno)$$END$
		$ELSE$
			$INT.CLICLINE[intno] = line$
			$CLIC.INTNO[line] = intno$
			$line = line + 1$
		$END$
	$END$
$END$

$
$  チップ固有の表の出力（prc.tf が Os_Lcfg.c の末尾で呼ぶ）
$  割込みマトリクスの接続表: {割込み源, CLIC の線}．終わりは ESP32P4_INTMTX_END
$
$FUNCTION CHIP_GEN_OS_LCFG$
	/*$NL$
	$SPC$*  ESP32-P4 interrupt matrix routing (source -> CLIC line)$NL$
	$SPC$*/$NL$
	const ESP32P4_INTMTX_ROUTE kernel_esp32p4_intmtx_tbl[] = {$NL$
	$FOREACH line RANGE(TMIN_CLIC_LINE, TMAX_CLIC_LINE)$
		$IF LENGTH(CLIC.INTNO[line])$
			$TAB${ $CLIC.INTNO[line]$U, $line$U },$NL$
		$END$
	$END$
	$TAB${ ESP32P4_INTMTX_END, 0U }$NL$
	};$NL$
	$NL$
$END$
