#
#  ESP32-P4 (M5Stamp P4) 立ち上げ用プログラムのビルド (カーネルなし)
#
#  make                 ELF (bringup) -> アプリイメージ (bringup.bin)
#                       -> フラッシュイメージ (bringup_flash.bin)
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
ESPTOOL ?= esptool
PORT ?= /dev/ttyACM0

OBJNAME = bringup
LDSCRIPT = $(CHIPDIR)/esp32p4_l2mem.ld
BOOTDIR = $(TARGETDIR)/boot

ARCHFLAGS = -march=rv32imafc_zicsr_zifencei -mabi=ilp32f -mcmodel=medany
CFLAGS = $(ARCHFLAGS) -Os -g -Wall -Wextra -ffunction-sections -fdata-sections \
         -fno-common -fno-asynchronous-unwind-tables -ffreestanding \
         -I$(CHIPDIR)/vendor/esp-idf/include
LDFLAGS = $(ARCHFLAGS) -nostdlib -nostartfiles -T $(LDSCRIPT) \
          -Wl,--gc-sections -Wl,--orphan-handling=warn -Wl,-Map,$(OBJNAME).map

# elf2image: チップリビジョン v1.x を受け付けるイメージにする
IMAGE_OPTS = --chip esp32p4 elf2image --flash-mode dio --flash-freq 80m \
             --flash-size 16MB --min-rev-full 100 --max-rev-full 199

OBJDIR = objs
OBJS = $(OBJDIR)/start.o $(OBJDIR)/esp32p4_app_desc.o $(OBJDIR)/bringup_main.o

vpath %.S $(PRCDIR)
vpath %.c $(CHIPDIR) $(TARGETDIR)/bringup

all: $(OBJNAME)_flash.bin

$(OBJDIR):
	mkdir -p $@

$(OBJDIR)/%.o: %.S | $(OBJDIR)
	$(CC) -c $(CFLAGS) -MD -MP -MF $(@:.o=.d) -o $@ $<

$(OBJDIR)/%.o: %.c | $(OBJDIR)
	$(CC) -c $(CFLAGS) -MD -MP -MF $(@:.o=.d) -o $@ $<

$(OBJNAME): $(OBJS) $(LDSCRIPT)
	$(CC) $(LDFLAGS) -o $@ $(OBJS)
	$(SIZE) $@
	$(OBJDUMP) -h $@ > $(OBJNAME).sections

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

flash: $(OBJNAME)_flash.bin
	$(ESPTOOL) --chip esp32p4 --port $(PORT) write-flash $(FLASH_IMAGE_OFFSET) $<

clean:
	rm -rf $(OBJDIR) $(OBJNAME) $(OBJNAME).bin $(OBJNAME)_flash.bin \
		$(OBJNAME).map $(OBJNAME).sections $(OBJNAME).image-info

.PHONY: all flash clean

-include $(OBJDIR)/*.d
