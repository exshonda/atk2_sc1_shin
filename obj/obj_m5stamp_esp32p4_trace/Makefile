#
#  ESP32-P4 (M5Stamp P4) トレースエンコーダの実験プログラムのビルド (カーネルなし)
#  (obj_m5stamp_esp32p4_bringup の Makefile を元にした)
#
#  make                 ELF (trace) -> アプリイメージ (trace.bin)
#                       -> フラッシュイメージ (trace_flash.bin)
#  make flash PORT=...  フラッシュイメージを書き込む
#
#  ツール:
#    riscv32-esp-elf GCC   TOOLCHAIN_BIN で場所を指す (既定は ~/.espressif)
#    esptool (pip)         ESPTOOL で指す (既定: esptool)
#
SRCDIR = ../..
TARGET = m5stamp_esp32p4_gcc
TARGETDIR = $(SRCDIR)/target/$(TARGET)
CHIPDIR = $(SRCDIR)/arch/riscv_gcc/esp32p4
PRCDIR = $(SRCDIR)/arch/riscv_gcc/common

TOOLCHAIN_BIN ?= $(HOME)/.espressif/tools/riscv32-esp-elf/esp-14.2.0_20260121/riscv32-esp-elf/bin
CROSS = $(TOOLCHAIN_BIN)/riscv32-esp-elf-
CC = $(CROSS)gcc
OBJDUMP = $(CROSS)objdump
SIZE = $(CROSS)size
ESPTOOL ?= $(HOME)/.espressif/python_env/idf6.1_py3.12_env/bin/python -m esptool
PORT ?= /dev/ttyACM0

OBJNAME = trace
LDSCRIPT = $(CHIPDIR)/esp32p4_l2mem.ld
BOOTDIR = $(TARGETDIR)/boot

ARCHFLAGS = -march=rv32imafc_zicsr_zifencei -mabi=ilp32f -mcmodel=medany
CFLAGS = $(ARCHFLAGS) -Os -g -Wall -Wextra -ffunction-sections -fdata-sections \
         -fno-common -fno-asynchronous-unwind-tables -ffreestanding \
         -I$(PRCDIR) -I$(CHIPDIR) -I$(CHIPDIR)/vendor/esp-idf/include $(BRINGUP_CDEFS)
# trace_buf.ld はバッファと .bss・スタックが重ならないことの検査だけ
TRACE_LDCHECK = $(TARGETDIR)/trace/trace_buf.ld
LDFLAGS = $(ARCHFLAGS) -nostdlib -nostartfiles -T $(LDSCRIPT) $(TRACE_LDCHECK) \
          -Wl,--gc-sections -Wl,--orphan-handling=warn -Wl,-Map,$(OBJNAME).map

# elf2image: チップリビジョン v1.x を受け付けるイメージにする
IMAGE_OPTS = --chip esp32p4 elf2image --flash-mode dio --flash-freq 80m \
             --flash-size 16MB --min-rev-full 100 --max-rev-full 199

OBJDIR = objs
OBJS = $(OBJDIR)/start.o $(OBJDIR)/clic_trap.o $(OBJDIR)/esp32p4_app_desc.o \
       $(OBJDIR)/esp32p4_init.o $(OBJDIR)/esp32p4_usj.o $(OBJDIR)/esp32p4_intc.o \
       $(OBJDIR)/trace_main.o $(OBJDIR)/trace_tests.o

vpath %.S $(PRCDIR) $(TARGETDIR)/trace
vpath %.c $(CHIPDIR) $(TARGETDIR)/trace

all: $(OBJNAME)_flash.bin

$(OBJDIR):
	mkdir -p $@

$(OBJDIR)/%.o: %.S | $(OBJDIR)
	$(CC) -c $(CFLAGS) -MD -MP -MF $(@:.o=.d) -o $@ $<

$(OBJDIR)/%.o: %.c | $(OBJDIR)
	$(CC) -c $(CFLAGS) -MD -MP -MF $(@:.o=.d) -o $@ $<

$(OBJNAME): $(OBJS) $(LDSCRIPT) $(TRACE_LDCHECK)
	$(CC) $(LDFLAGS) -o $@ $(OBJS) -lgcc
	$(SIZE) $@
	$(OBJDUMP) -h $@ > $(OBJNAME).sections
	$(OBJDUMP) -d $@ > $(OBJNAME).dis

# アプリイメージ (factory パーティション 0x10000 に置く)
$(OBJNAME).bin: $(OBJNAME)
	$(ESPTOOL) $(IMAGE_OPTS) -o $@ $<
	$(ESPTOOL) image-info $@ > $(OBJNAME).image-info

# フラッシュイメージ: bootloader 0x2000, partition table 0x8000, app 0x10000
# (イメージはフラッシュの 0x2000 番地から始まる．書き込みも 0x2000 から)
FLASH_IMAGE_OFFSET = 0x2000
$(OBJNAME)_flash.bin: $(OBJNAME).bin $(BOOTDIR)/bootloader.bin $(BOOTDIR)/partition-table.bin
	$(ESPTOOL) --chip esp32p4 merge-bin -o $@ --flash-mode dio --flash-freq 80m \
		--flash-size 16MB --target-offset $(FLASH_IMAGE_OFFSET) \
		0x2000 $(BOOTDIR)/bootloader.bin \
		0x8000 $(BOOTDIR)/partition-table.bin \
		0x10000 $(OBJNAME).bin

# esp-emulator 用: フラッシュ全体 (0 番地から 16MB) のイメージ
# v1.x 用のイメージは rev0 の ROM ELF と v1.x の eFuse で動かす
# コンソールは USB-Serial/JTAG (--console usb-jtag．auto だとアプリが
# EP1 に直接書いた出力が表示されない)
# (esp-emulator docs/guides/CLI.md "ESP32-P4 images built for rev 0.x / 1.x silicon")
ESP_EMU ?= $(HOME)/tools/esp-emulator/bin-v1.4.0/esp-emu
ESP_EMU_ROM ?= $(HOME)/.espressif/tools/esp-rom-elfs/20241011/esp32p4_rev0_rom.elf
# esp-emulator リポジトリの tools/make-efuse.py (v1.4.0)
ESP_EMU_MAKE_EFUSE ?= $(HOME)/tools/esp-emulator/tools/make-efuse.py
ESP_EMU_CHIP_REV ?= 1.3
EMU_TIMEOUT ?= 30s

$(OBJNAME)_emu.bin: $(OBJNAME).bin $(BOOTDIR)/bootloader.bin $(BOOTDIR)/partition-table.bin
	$(ESPTOOL) --chip esp32p4 merge-bin -o $@ --flash-mode dio --flash-freq 80m \
		--flash-size 16MB --pad-to-size 16MB \
		0x2000 $(BOOTDIR)/bootloader.bin \
		0x8000 $(BOOTDIR)/partition-table.bin \
		0x10000 $(OBJNAME).bin

emu-image: $(OBJNAME)_emu.bin

# eFuse (チップリビジョン) は毎回作り直す．エミュレータは終了時に eFuse の
# 状態をこのファイルへ書き戻すので，前回の状態を持ち越さないため．
emu: $(OBJNAME)_emu.bin
	python3 -I $(ESP_EMU_MAKE_EFUSE) --chip esp32p4 --chip-rev $(ESP_EMU_CHIP_REV) -o emu.efuse
	$(ESP_EMU) --chip esp32p4 --firmware $< --rom $(ESP_EMU_ROM) \
		--efuse emu.efuse --console usb-jtag --timeout $(EMU_TIMEOUT)

flash: $(OBJNAME)_flash.bin
	$(ESPTOOL) --chip esp32p4 --port $(PORT) write-flash $(FLASH_IMAGE_OFFSET) $<

clean:
	rm -rf $(OBJDIR) $(OBJNAME) $(OBJNAME).bin $(OBJNAME)_flash.bin \
		$(OBJNAME).map $(OBJNAME).sections $(OBJNAME).dis $(OBJNAME).image-info \
		$(OBJNAME)_emu.bin emu.efuse

.PHONY: all flash emu emu-image clean

-include $(OBJDIR)/*.d
