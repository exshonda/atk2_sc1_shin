/*
 *	ESP32-P4 (チップリビジョン v1.x) リンカスクリプト
 *
 *	コードもデータもすべて L2MEM（内蔵 RAM）に置き，フラッシュからの
 *	直接実行（XIP）は使わない．ESP-IDF の 2nd stage bootloader が
 *	RAM のセグメントを実行アドレスへコピーしてから _start へ飛ぶ．
 *
 *	L2MEM の使い分け（rev < 3．ESP-IDF v5.5.4 の memory.ld.in /
 *	bootloader.ld / soc.h に基づく．doc/esp32p4_notes.md 参照）:
 *	  0x4FF00000 - 0x4FF2CBD0  ブートローダがコピーするセグメント
 *	                           (.text/.rodata/.data)．上端はブートローダ
 *	                           自身の iram_loader_seg の開始番地
 *	  0x4FF2CBD0 - 0x4FF40000  ブートローダ・ROM が使用中（使わない）
 *	  0x4FF40000 - 0x4FFA0000  起動後にアプリが使う領域 (.bss/スタック)
 *	  0x4FFA0000 - 0x4FFC0000  L2 キャッシュ (128KB, ブートローダの既定)
 *
 *	flash_pad0/1: ブートローダは「flash にマップするセグメントが
 *	2 本ちょうど」でないと assert で止まる (bootloader_utility.c)．
 *	esp_app_desc と詰め物だけを置く．アプリからは参照しない．
 */
OUTPUT_ARCH(riscv)
ENTRY(_start)

MEMORY
{
	flash_pad0 (R)		: org = 0x40000020, len = 0x10000 - 0x20
	flash_pad1 (R)		: org = 0x40010020, len = 0x10000 - 0x20
	sram_low (RWX)		: org = 0x4FF00000, len = 0x4FF2CBD0 - 0x4FF00000
	sram_high (RW)		: org = 0x4FF40000, len = 0x4FFA0000 - 0x4FF40000
}

/*
 *  ロード単位（プログラムヘッダ）．コード（RX）とデータ（RW）を分け，
 *  書き込みも実行もできるセグメントを作らない．
 */
PHDRS
{
	appdesc_ph	PT_LOAD FLAGS(4);	/* R */
	pad_ph		PT_LOAD FLAGS(4);	/* R */
	text_ph		PT_LOAD FLAGS(5);	/* R + X */
	data_ph		PT_LOAD FLAGS(6);	/* R + W */
	bss_ph		PT_LOAD FLAGS(6);	/* R + W (ファイルには無い) */
}

PROVIDE(hardware_init_hook = 0);
PROVIDE(software_init_hook = 0);

/* 初期スタック（タスク外で使うスタック）の大きさ */
PROVIDE(_kernel_stack_size = 0x2000);

SECTIONS
{
	/* セグメント #0: esp_app_desc（ブートローダが検査する） */
	.flash.appdesc :
	{
		KEEP(*(.flash.appdesc))
	} > flash_pad0 :appdesc_ph

	/* flash にマップされる 2 本目のセグメント */
	.flash.pad :
	{
		KEEP(*(.flash.pad))
	} > flash_pad1 :pad_ph

	.text :
	{
		_stext = .;
		/*
		 *  アセンブリで書いた部分（スタートアップと，プロセッサ依存部の
		 *  .text.prc_asm.*）を先頭にまとめる．トレースエンコーダで
		 *  アセンブリのカバレッジを取るとき，この範囲
		 *  [__asm_text_start, __asm_text_end) をアドレスのフィルタにする．
		 */
		__asm_text_start = .;
		KEEP(*(.text.start))
		*(.text.prc_asm .text.prc_asm.*)
		__asm_text_end = .;
		*(.text .text.*)
		_etext = .;
	} > sram_low :text_ph

	.rodata ALIGN(16) :
	{
		*(.rodata .rodata.*)
		*(.srodata .srodata.*)
	} > sram_low :text_ph

	.data ALIGN(16) :
	{
		__data_start = .;
		*(.data .data.*)
		__global_pointer$ = . + 0x800;
		*(.sdata .sdata.*)
		. = ALIGN(16);
		__data_end = .;
	} > sram_low :data_ph

	/* ここから下はロードされない（スタートアップでゼロ埋めする） */
	.bss (NOLOAD) : ALIGN(16)
	{
		__bss_start = .;
		*(.sbss .sbss.*)
		*(.bss .bss.*)
		*(COMMON)
		. = ALIGN(16);
		__bss_end = .;
	} > sram_high :bss_ph

	.stack (NOLOAD) : ALIGN(16)
	{
		_kernel_stack_bottom = .;
		. += _kernel_stack_size;
		_kernel_stack_top = .;
	} > sram_high :bss_ph

	/*
	 *  静的リンクなので動的再配置は無いはず．あればリンクを止める
	 *  （黙って捨てると必要な再配置を失う）．
	 */
	.rela.dyn :
	{
		*(.rela.*)
	} :NONE
	ASSERT(SIZEOF(.rela.dyn) == 0, "unexpected dynamic relocations")

	/* デバッグ情報（ロードされない） */
	.debug_info		0 : { *(.debug_info .gnu.linkonce.wi.*) }
	.debug_abbrev		0 : { *(.debug_abbrev) }
	.debug_line		0 : { *(.debug_line .debug_line.* .debug_line_end) }
	.debug_line_str		0 : { *(.debug_line_str) }
	.debug_str		0 : { *(.debug_str) }
	.debug_aranges		0 : { *(.debug_aranges) }
	.debug_ranges		0 : { *(.debug_ranges) }
	.debug_rnglists		0 : { *(.debug_rnglists) }
	.debug_loc		0 : { *(.debug_loc) }
	.debug_loclists		0 : { *(.debug_loclists) }
	.debug_frame		0 : { *(.debug_frame) }
	.debug_addr		0 : { *(.debug_addr) }
	.debug_str_offsets	0 : { *(.debug_str_offsets) }

	/DISCARD/ :
	{
		*(.note .note.*)
		*(.comment)
		*(.riscv.attributes)
	}
}
