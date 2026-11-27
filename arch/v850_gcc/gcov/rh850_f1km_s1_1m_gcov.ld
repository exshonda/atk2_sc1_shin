/*
 *	RH850/F1KM-S1 (R7F701684) リンカスクリプト
 *
 *	rh850_f1k_1m.ld を雛形に RAM を 0xFEDE0000 からの 128KB とした．
 *	CC-RH 版 (target/rh850f1kms1_ccrh) の RAM 先頭 0xFEDE0000 に合わせている．
 *	ROM 1MB / RAM 128KB は推定 (品種の資料で未確認)．
 *
 *	gcov 版: .rodata に .gcov_info の表を置く (arch/v850_gcc/gcov/README.md)．
 */

MEMORY
{
	INTROM(raxi) : org = 0x00000000, len = 1M
	INTRAM(wax)  : org = 0xFEDE0000, len = 128k
};

PROVIDE(hardware_init_hook = 0);
PROVIDE(software_init_hook = 0);
PROVIDE(software_term_hook = 0);

OUTPUT_FORMAT("elf32-v850-rh850", "elf32-v850-rh850",
	      "elf32-v850-rh850")
OUTPUT_ARCH(v850-rh850)
STARTUP(start.o)
SECTIONS
{
	.text :	
	{
		__text = . ;
		__tp = . ;
		*(.reset.text)
		*(.text .text.*)
		_etext = . ;
	} > INTROM

	.call_table_data ALIGN (4) :
	{
	PROVIDE(__ctbp = .);
	*(.call_table_data)
	} > INTROM
	
	.call_table_text :
	{
	*(.call_table_text)
	} > INTROM
	
	. = ALIGN(4);
	.rodata : { *(.rodata .rodata.*) . = ALIGN(4); ___gcov_info_start = .; KEEP(*(.gcov_info)) ___gcov_info_end = .; } > INTROM

	_textend = .;

	. = ALIGN(4);
	__idata_start = . ;

	.data	:  AT(__idata_start) 
	{
		. = ALIGN(4);
		__data_start = . ;
		*(.data .data.*)
		. = ALIGN(4);
		_edata	=  . ;
	} > INTRAM

	__idata_end = __idata_start + SIZEOF(.data);
	
	.bss	   :
	{
	  . = ALIGN(4);
	  __bss_start = .;
	  *(.bss .bss.*)
	  *(COMMON)
	  . = ALIGN(4);
	  __bss_end = .;
	} > INTRAM
	
	.sdata ALIGN (4) :
	{
		PROVIDE (__gp = . + 0x8000);
		*(.sdata)
	} > INTRAM
	
	.tdata ALIGN (4) :
	{
		PROVIDE (__ep = .);
		*(.tbyte)
		*(.tcommon_byte)
		*(.tdata)
		*(.tbss)
		*(.tcommon)
	} > INTRAM
	
	.comment 0 : { *(.comment) }	
	.debug			0 : { *(.debug) }
	.line			0 : { *(.line) }
	.debug_srcinfo	0 : { *(.debug_srcinfo) }
	.debug_sfnames	0 : { *(.debug_sfnames) }
	.debug_aranges	0 : { *(.debug_aranges) }
	.debug_pubnames 0 : { *(.debug_pubnames) }	
}
/* provide a pointer for the stack */
 