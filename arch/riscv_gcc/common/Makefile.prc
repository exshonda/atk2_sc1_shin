#
#  TOPPERS ATK2
#      Toyohashi Open Platform for Embedded Real-Time Systems
#      Automotive Kernel Version 2
#
#  Copyright (C) 2026 by Center for Embedded Computing Systems
#              Graduate School of Information Science, Nagoya Univ., JAPAN
#
#  上記著作権者は，以下の(1)～(4)の条件を満たす場合に限り，本ソフトウェ
#  ア（本ソフトウェアを改変したものを含む．以下同じ）を使用・複製・改
#  変・再配布（以下，利用と呼ぶ）することを無償で許諾する．
#  (1) 本ソフトウェアをソースコードの形で利用する場合には，上記の著作
#      権表示，この利用条件および下記の無保証規定が，そのままの形でソー
#      スコード中に含まれていること．
#  (2) 本ソフトウェアを，ライブラリ形式など，他のソフトウェア開発に使
#      用できる形で再配布する場合には，再配布に伴うドキュメント（利用
#      者マニュアルなど）に，上記の著作権表示，この利用条件および下記
#      の無保証規定を掲載すること．
#  (3) 本ソフトウェアを，機器に組み込むなど，他のソフトウェア開発に使
#      用できない形で再配布する場合には，次のいずれかの条件を満たすこ
#      と．
#    (a) 再配布に伴うドキュメント（利用者マニュアルなど）に，上記の著
#        作権表示，この利用条件および下記の無保証規定を掲載すること．
#    (b) 再配布の形態を，別に定める方法によって，TOPPERSプロジェクトに
#        報告すること．
#  (4) 本ソフトウェアの利用により直接的または間接的に生じるいかなる損
#      害からも，上記著作権者およびTOPPERSプロジェクトを免責すること．
#      また，本ソフトウェアのユーザまたはエンドユーザからのいかなる理
#      由に基づく請求からも，上記著作権者およびTOPPERSプロジェクトを
#      免責すること．
#
#  本ソフトウェアは，AUTOSAR（AUTomotive Open System ARchitecture）仕
#  様に基づいている．上記の許諾は，AUTOSARの知的財産権を許諾するもので
#  はない．AUTOSARは，AUTOSAR仕様に基づいたソフトウェアを商用目的で利
#  用する者に対して，AUTOSARパートナーになることを求めている．
#
#  本ソフトウェアは，無保証で提供されているものである．上記著作権者お
#  よびTOPPERSプロジェクトは，本ソフトウェアに関して，特定の使用目的
#  に対する適合性も含めて，いかなる保証も行わない．また，本ソフトウェ
#  アの利用により直接的または間接的に生じたいかなる損害に関しても，そ
#  の責任を負わない．
#

#
#  Makefile のプロセッサ依存部（RISC-V RV32 + CLIC 用）
#
#  ISA と ABI（-march / -mabi）はコアによって違うので，チップ依存部
#  （Makefile.chip）で COPTS / LDFLAGS に足す．
#

#
#  プロセッサ名，開発環境名の定義
#
PRC  = riscv
TOOL = gcc

#
#  プロセッサ依存部ディレクトリ名の定義
#
PRCDIR = $(SRCDIR)/arch/$(PRC)_$(TOOL)/common

#
#  コンパイルオプション
#
INCLUDES := $(INCLUDES) -I$(PRCDIR) -I$(SRCDIR)/arch/$(TOOL)
COPTS    := $(COPTS) -fno-common -ffunction-sections -fdata-sections \
            -fno-asynchronous-unwind-tables -ffreestanding
LDFLAGS  := -nostdlib -nostartfiles $(LDFLAGS) -Wl,--gc-sections
#
#  pass3 の kernel_check.tf は kernel_ostk（非タスクコンテキスト用スタックの
#  先頭番地）を PEEK する．prc_support.S が kernel_ostk を参照するのは
#  スタックモニタリングが有効なときだけなので，無効だと --gc-sections で
#  消え，pass3 が "non-value is referred" で止まっていた（AKTSP の
#  modistarc で検出）．未使用でも残す．
#
LDFLAGS  := $(LDFLAGS) -Wl,--undefined=kernel_ostk
LIBS     := $(LIBS) -lgcc

#
#  カーネルに関する定義
#
KERNEL_DIR     := $(KERNEL_DIR) $(PRCDIR)
KERNEL_ASMOBJS := $(KERNEL_ASMOBJS) prc_support.o
KERNEL_COBJS   := $(KERNEL_COBJS) prc_config.o

#
#  GNU 開発環境のターゲットアーキテクチャの定義（チップ依存部で上書きできる）
#
GCC_TARGET ?= riscv32-unknown-elf

#
#  スタートアップモジュール
#  リンクの先頭に置く（.text.start をリンカスクリプトで先頭にしている）．
#  cfg1_out のリンクにも使う（main は prc_cfg1_out.h のスタブ）．
#
START_OBJS = $(OBJDIR)/start.o

$(START_OBJS): $(OBJDIR)/%.o: %.S | $(OBJDIR)
	$(CC) -c -o $@ -MD -MP -MF $(DEPDIR)/$*.d $(CFLAGS) $(KERNEL_CFLAGS) $<

#
#  依存関係の定義
#
cfg1_out.c: $(PRCDIR)/prc_def.csv
Os_Lcfg.timestamp: $(PRCDIR)/prc.tf
offset.h: $(PRCDIR)/prc_offset.tf

#
#  コンフィギュレータ関係の変数の定義
#
CFG_TABS := $(CFG_TABS) --cfg1-def-table $(PRCDIR)/prc_def.csv
