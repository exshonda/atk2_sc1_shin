#
#  ESP32-P4 (M5Stamp P4) gcov 試験プログラムのビルド (カーネルなし)
#
#  make                      計装あり (gcov_test_cov.c だけを計装し，
#                            USB-Serial/JTAG ダンプ gcov_dump() をリンク)
#  make GCOV=false           計装なし (サイズ比較用．make clean してから)
#  make GCOV_FLAGS='--coverage -fprofile-info-section -fcondition-coverage'
#                            条件カバレッジも取る (make clean してから)
#  make flash PORT=...       書き込む
#  make range                カウンタ領域を表示
#  make report               objs/*.gcda から gcov のレポートを作る
#
#  計装の仕組みは arch/riscv_gcc/gcov/Makefile.gcov を ATK2 と共用する．
#  手順と確認結果は arch/riscv_gcc/gcov/README.md．
#
SRCDIR = ../..
TARGET = m5stamp_esp32p4_gcc
TARGETDIR = $(SRCDIR)/target/$(TARGET)
CHIPDIR = $(SRCDIR)/arch/riscv_gcc/esp32p4
PRCDIR = $(SRCDIR)/arch/riscv_gcc/common
TESTDIR = $(TARGETDIR)/gcov_test

TOOLCHAIN_BIN ?= $(HOME)/.espressif/tools/riscv32-esp-elf/esp-14.2.0_20260121/riscv32-esp-elf/bin
CROSS = $(TOOLCHAIN_BIN)/riscv32-esp-elf-
CC = $(CROSS)gcc
OBJDUMP = $(CROSS)objdump
SIZE = $(CROSS)size
GCOV_TOOL = $(CROSS)gcov
ESPTOOL ?= $(HOME)/.espressif/python_env/idf6.1_py3.12_env/bin/python -m esptool
PYTHON ?= python3
PORT ?= /dev/ttyACM0

OBJNAME = gcov_test
OBJFILE = $(OBJNAME)
LDSCRIPT = $(CHIPDIR)/esp32p4_l2mem.ld
BOOTDIR = $(TARGETDIR)/boot
OBJDIR = objs
DEPDIR = $(OBJDIR)

ARCHFLAGS = -march=rv32imafc_zicsr_zifencei -mabi=ilp32f -mcmodel=medany
OPTFLAGS ?= -Os
CFLAGS = $(ARCHFLAGS) $(OPTFLAGS) -g -Wall -Wextra -ffunction-sections -fdata-sections \
         -fno-common -fno-asynchronous-unwind-tables -ffreestanding \
         -I$(PRCDIR) -I$(CHIPDIR) -I$(CHIPDIR)/vendor/esp-idf/include -I$(TESTDIR) $(TEST_CDEFS)
LDFLAGS = $(ARCHFLAGS) -nostdlib -nostartfiles -T $(LDSCRIPT) \
          -Wl,--gc-sections -Wl,--orphan-handling=warn -Wl,-Map,$(OBJNAME).map
LIBS = -lgcc

IMAGE_OPTS = --chip esp32p4 elf2image --flash-mode dio --flash-freq 80m \
             --flash-size 16MB --min-rev-full 100 --max-rev-full 199

# 計装しないオブジェクト
BASE_OBJS = $(OBJDIR)/start.o $(OBJDIR)/clic_trap.o $(OBJDIR)/esp32p4_app_desc.o \
            $(OBJDIR)/esp32p4_init.o $(OBJDIR)/esp32p4_usj.o $(OBJDIR)/esp32p4_intc.o \
            $(OBJDIR)/gcov_test_main.o
# 計装するオブジェクト (Makefile.gcov の既定 GCOV_OBJS に合わせた名前)
KERNEL_ALL_COBJS = $(OBJDIR)/gcov_test_cov.o $(OBJDIR)/gcov_test_cov2.o
KERNEL_CFLAGS =
APPL_COBJS =
APPL_CFLAGS =

vpath %.S $(PRCDIR)
vpath %.c $(CHIPDIR) $(TESTDIR)

all: $(OBJNAME)_flash.bin

$(OBJDIR):
	mkdir -p $@

$(OBJDIR)/%.o: %.S | $(OBJDIR)
	$(CC) -c $(CFLAGS) -MD -MP -MF $(@:.o=.d) -o $@ $<

$(OBJDIR)/%.o: %.c | $(OBJDIR)
	$(CC) -c $(CFLAGS) $(KERNEL_CFLAGS) -MD -MP -MF $(@:.o=.d) -o $@ $<

$(OBJFILE): $(BASE_OBJS) $(KERNEL_ALL_COBJS) $(LDSCRIPT)
	$(CC) $(LDFLAGS) -o $@ $(BASE_OBJS) $(KERNEL_ALL_COBJS) $(APPL_COBJS) $(LIBS)
	$(SIZE) -A $@ > $(OBJNAME).size
	$(SIZE) $@
	$(OBJDUMP) -h $@ > $(OBJNAME).sections

$(OBJNAME).bin: $(OBJFILE)
	$(ESPTOOL) $(IMAGE_OPTS) -o $@ $<
	$(ESPTOOL) image-info $@ > $(OBJNAME).image-info

FLASH_IMAGE_OFFSET = 0x2000
$(OBJNAME)_flash.bin: $(OBJNAME).bin $(BOOTDIR)/bootloader.bin $(BOOTDIR)/partition-table.bin
	$(ESPTOOL) --chip esp32p4 merge-bin -o $@ --flash-mode dio --flash-freq 80m \
		--flash-size 16MB --target-offset $(FLASH_IMAGE_OFFSET) \
		0x2000 $(BOOTDIR)/bootloader.bin \
		0x8000 $(BOOTDIR)/partition-table.bin \
		0x10000 $(OBJNAME).bin

flash: $(OBJNAME)_flash.bin
	$(ESPTOOL) --chip esp32p4 --port $(PORT) write-flash $(FLASH_IMAGE_OFFSET) $<

range: $(OBJFILE)
	$(PYTHON) $(SRCDIR)/utils/gcov/gcov_from_mem.py --elf $(OBJFILE) --range

# 条件カバレッジ (-g) は -fcondition-coverage でビルドしたときだけ意味がある
report:
	mkdir -p gcov_out
	$(GCOV_TOOL) -b -c -f -g -o $(OBJDIR) $(OBJDIR)/*.gcno > gcov_out/summary.txt
	mv *.gcov gcov_out/
	@echo "gcov_out/summary.txt"

clean:
	rm -rf $(OBJDIR) $(OBJFILE) $(OBJNAME).bin $(OBJNAME)_flash.bin \
		$(OBJNAME).map $(OBJNAME).sections $(OBJNAME).image-info $(OBJNAME).size gcov_out

.PHONY: all flash range report clean

GCOV ?= true
ifeq ($(GCOV),true)
GCOV_UART_DUMP ?= true
GCOV_DUMP_ORDER = $(OBJDIR)
include $(SRCDIR)/arch/riscv_gcc/gcov/Makefile.gcov
else
TEST_CDEFS += -DGCOV_TEST_NO_DUMP
endif

-include $(OBJDIR)/*.d
