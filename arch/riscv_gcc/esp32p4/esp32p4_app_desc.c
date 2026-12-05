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
 *		ESP-IDF 2nd stage bootloader 向けアプリ記述子（ESP32-P4 用）
 *
 *  2nd stage bootloader は，アプリイメージのセグメント #0 の先頭に
 *  esp_app_desc_t 相当の 256 バイトがあることを要求する（magic と
 *  efuse ブロック版の範囲を検査する．esp_image_format.c）．
 *  セクション名を .flash.appdesc にすると，esptool elf2image がこの
 *  セグメントを先頭に置く．
 *
 *  ATK2 はコードもデータも L2MEM に置き，フラッシュからは実行しない．
 *  このセグメント（と esp32p4_flash_pad）は，ブートローダの
 *  「flash にマップするセグメントは 2 本ちょうど」という検査
 *  （bootloader_utility.c の assert(rom_index == 2)）を満たすためだけ
 *  にある．アプリからは参照しない．
 *
 *  構造体の配置は ESP-IDF v5.5.4 の esp_app_desc_t（256 バイト）に合わせる．
 */
#include <stdint.h>

#define ESP32P4_APP_DESC_MAGIC	0xABCD5432U

typedef struct {
	uint32_t	magic_word;
	uint32_t	secure_version;
	uint32_t	reserv1[2];
	char		version[32];
	char		project_name[32];
	char		time[16];
	char		date[16];
	char		idf_ver[32];
	uint8_t		app_elf_sha256[32];
	uint16_t	min_efuse_blk_rev_full;	/* major * 100 + minor */
	uint16_t	max_efuse_blk_rev_full;
	uint8_t		mmu_page_size;			/* log2 */
	uint8_t		reserv3[3];
	uint32_t	reserv2[18];
} ESP32P4_APP_DESC;

_Static_assert(sizeof(ESP32P4_APP_DESC) == 256, "esp_app_desc_t must be 256 bytes");

/*
 *  日時は埋め込まない（同じソースから同じイメージを作るため）．
 *  efuse ブロック版の範囲は IDF v5.5.4 の既定（0〜199）に合わせる．
 */
__attribute__((section(".flash.appdesc"), used, aligned(16)))
const ESP32P4_APP_DESC esp32p4_app_desc = {
	.magic_word				= ESP32P4_APP_DESC_MAGIC,
	.version				= "1.4.2",
	.project_name			= "TOPPERS/ATK2-SC1",
	.min_efuse_blk_rev_full	= 0,
	.max_efuse_blk_rev_full	= 199,
	.mmu_page_size			= 16,	/* 64KB */
};

/*
 *  flash にマップされる 2 本目のセグメント（中身に意味はない）
 */
__attribute__((section(".flash.pad"), used, aligned(16)))
const uint32_t esp32p4_flash_pad[4] = { 0U, 0U, 0U, 0U };
