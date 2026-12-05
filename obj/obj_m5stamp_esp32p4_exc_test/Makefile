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
#  CPU 例外の経路の試験（M5Stamp P4，フェーズ 7）のビルド
#
#  obj/obj_m5stamp_esp32p4/Makefile をそのまま読み，アプリケーションを
#  target/m5stamp_esp32p4_gcc/exc_test/ に差し替え，カバレッジの計測用に
#  計装する（arch/riscv_gcc/esp32p4/coverage/Makefile.cov）．
#  手順は target/m5stamp_esp32p4_gcc/exc_test/README.md．
#
#    make clean; make EXC_TEST=<場合>   ill32 | fetch | fetch_shutdown |
#                                       before_main | before_return
#
#  場合を変えたら make clean が要る（ENABLE_RETURN_MAIN がカーネル側の
#  コンパイルに効くため）．違う場合のビルドが残っていれば止める．
#

EXC_TEST ?= ill32
EXC_TEST_CASES = ill32 fetch fetch_shutdown before_main before_return
ifeq ($(filter $(EXC_TEST),$(EXC_TEST_CASES)),)
  $(error EXC_TEST must be one of: $(EXC_TEST_CASES))
endif
EXC_TEST_MACRO = EXC_TEST_$(shell echo $(EXC_TEST) | tr a-z A-Z)

# 前回のビルドの場合（clean で消える）
EXC_TEST_BUILD_FILE = exc_test_build.txt
ifeq ($(filter clean realclean,$(MAKECMDGOALS)),)
  EXC_TEST_PREV := $(strip $(shell cat $(EXC_TEST_BUILD_FILE) 2>/dev/null))
  ifneq ($(EXC_TEST_PREV),)
    ifneq ($(EXC_TEST_PREV),$(EXC_TEST))
      $(error this directory was built with EXC_TEST=$(EXC_TEST_PREV); run make clean first)
    endif
  endif
  $(shell echo $(EXC_TEST) > $(EXC_TEST_BUILD_FILE))
endif

CDEFS := $(CDEFS) -DEXC_TEST_CASE=$(EXC_TEST_MACRO)
ifeq ($(EXC_TEST),before_return)
  CDEFS := $(CDEFS) -DENABLE_RETURN_MAIN
endif

# アプリケーションの差し替え（元の Makefile の代入より優先させる．
# override した変数は元の Makefile の := による接頭辞の付加も受けないので，
# オブジェクトは $(OBJDIR)/ 付きで書く）
override APPLNAME = exc_test
override APPLDIR = $(SRCDIR)/target/m5stamp_esp32p4_gcc/exc_test
override CFGNAME = exc_test target_serial target_hw_counter
override APPL_ASMOBJS = $(OBJDIR)/exc_test_asm.o
# Rte_Type.h（include/Rte_Os_Type.h が読む）は sample のものを使う
INCLUDES := $(INCLUDES) -I../../sample

include ../obj_m5stamp_esp32p4/Makefile

include $(SRCDIR)/arch/riscv_gcc/esp32p4/coverage/Makefile.cov

CLEAN_FILES := $(CLEAN_FILES) $(EXC_TEST_BUILD_FILE)
