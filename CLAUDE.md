# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## What this is

TOPPERS/ATK2 (AUTOSAR Kernel Version 2, SC1) ported from the original Nios2 distribution to **five targets**:

- **STMicroelectronics NUCLEO-H563ZI** (STM32H563ZI, Cortex-M33) — original ARM port; built with arm-none-eabi-gcc.
- **Renesas EK-RA6M5** (R7FA6M5BH, Cortex-M33) — second port; built with ATfE clang 21.1.1 + Renesas FSP 6.4.0.
- **HSB RH850F1K** (R7F701581, RH850 G3KH) — brought over from the ATK2-SC1 1.4.2 RH850 port (`../atk2_sc1_f1k`) with sources unchanged; built with Renesas CC-RH V2.08.00 under **Cygwin** make.
- **RH850/F1KM-S1** (R7F701684, RH850 G3KH) — derived from the F1K target (clock tree, RLIN32 log output, TAUB hardware counter); same CC-RH + Cygwin toolchain. Verified running on hardware.
- **M5Stamp P4** (ESP32-P4 rev v1.3, HP core0, RISC-V RV32IMAFC + CLIC, single core) — built with riscv32-esp-elf GCC 14.2 (`~/.espressif`), all code in L2MEM behind the ESP-IDF v5.5.4 2nd stage bootloader (binary in `target/m5stamp_esp32p4_gcc/boot/`); no ESP-IDF code linked. sample1 verified on hardware (Linux host, `/dev/ttyACM0`).

The Nios2 target has been **removed** from this tree. The dispatcher and ARM port were modeled on TOPPERS/ASP3.

User-facing documentation (Japanese) is in:

- [README.md](README.md) — repository top-level
- [arch/arm_m_gcc/common/README.md](arch/arm_m_gcc/common/README.md) — ARM-M PRC layer (shared)
- [arch/arm_m_gcc/stm32h5xx_stm32cube/README.md](arch/arm_m_gcc/stm32h5xx_stm32cube/README.md) — STM32H5 chip layer
- [arch/arm_m_llvm/ra_fsp/README.md](arch/arm_m_llvm/ra_fsp/README.md) — RA + FSP chip layer
- [target/nucleo_h563zi_gcc/README.md](target/nucleo_h563zi_gcc/README.md) — NUCLEO-H563ZI board
- [target/ek_ra6m5_llvm/README.md](target/ek_ra6m5_llvm/README.md) — EK-RA6M5 board
- [target/hsbrh850f1k_ccrh/README.md](target/hsbrh850f1k_ccrh/README.md) — HSB RH850F1K board (CC-RH)
- [target/rh850f1kms1_ccrh/README.md](target/rh850f1kms1_ccrh/README.md) — RH850/F1KM-S1 (CC-RH)
- [target/rh850f1kms1_gcc/README.md](target/rh850f1kms1_gcc/README.md) — RH850/F1KM-S1 (GCC; boots on hardware and gcov counters read back via CS+ MCP, UART not checked yet)
- [arch/v850_gcc/gcov/README.md](arch/v850_gcc/gcov/README.md) — gcov coverage on RH850 with GCC 16.2 (toolchain build, instrumentation, counter readout via debugger or UART)
- [arch/riscv_gcc/common/README.md](arch/riscv_gcc/common/README.md) — RISC-V/CLIC PRC layer and its interface to the chip layer
- [arch/riscv_gcc/esp32p4/README.md](arch/riscv_gcc/esp32p4/README.md) — ESP32-P4 chip layer (INTNO = interrupt-matrix source, CLIC lines assigned statically by cfg)
- [target/m5stamp_esp32p4_gcc/README.md](target/m5stamp_esp32p4_gcc/README.md) — M5Stamp P4 board
- [doc/esp32p4_notes.md](doc/esp32p4_notes.md) — ESP32-P4 hardware facts confirmed on hardware (CLIC threshold rule, wfi/mret behaviour, core1, SYSTIMER, trace encoder, OpenOCD, gcov)
- [arch/riscv_gcc/esp32p4/coverage/README.md](arch/riscv_gcc/esp32p4/coverage/README.md) — ATK2 coverage on ESP32-P4: C via gcov, assembly via the trace encoder driven from OpenOCD; merging runs/builds
- [cfg/cfg_py/README.md](cfg/cfg_py/README.md) — cfg Python port

Read those before guessing. Source-level docs in `doc/` describe the original ATK2 SC1 kernel.

## Toolchain paths (Windows / MSYS2 bash)

`make` and ATfE clang are **not on the default `PATH`** in this environment.
Locations (all use forward-slash MSYS-style for bash):

| Tool | Path | Used for |
|---|---|---|
| GNU Make 4.4 | `/c/Renesas/RA/e2studio_v2025-12_fsp_v6.4.0/eclipse/plugins/com.renesas.ide.exttools.gnumake.win32.x86_64_4.3.1.v20240909-0854/mk/make.exe` | Both targets |
| `arm-none-eabi-gcc` 13.x | `/c/SW/ST/STM32CubeCLT_1.18.0/GNU-tools-for-STM32/bin/` (already on `PATH`) | NUCLEO-H563ZI |
| ATfE 21.1.1 (`clang.exe`) | `/c/Renesas/RA/e2studio_v2025-12_fsp_v6.4.0/toolchains/llvm_arm/ATfE-21.1.1-Windows-x86_64/bin/` | EK-RA6M5 |
| `rascc.exe` (FSP generator) | `/c/Renesas/RA/sc_v2025-12_fsp_v6.4.0/eclipse/rascc.exe` | EK-RA6M5 (one-shot, post-clone) |
| J-Link CLI | `/c/Program Files/SEGGER/JLink_V920/JLink.exe` (already on `PATH`) | EK-RA6M5 flashing |
| Renesas CC-RH V2.08.00 | `/c/Program Files (x86)/Renesas Electronics/CS+/CC/CC-RH/V2.08.00/bin/` | HSB RH850F1K / RH850F1KM-S1 (`ccrh`, `rlink`) |
| Cygwin bash/make/nm | `/c/cygwin64/bin/` | Both RH850 targets — they build under **Cygwin**, not MSYS2 |

One-liner to set up the shell for an EK-RA6M5 build (assumes you've
already run `rascc --generate target/ek_ra6m5_llvm/fsp/configuration.xml`
once after clone — see "開発項目 / EK-RA6M5 ポート" below):

```sh
MAKE='/c/Renesas/RA/e2studio_v2025-12_fsp_v6.4.0/eclipse/plugins/com.renesas.ide.exttools.gnumake.win32.x86_64_4.3.1.v20240909-0854/mk/make.exe'
export PATH="/c/Renesas/RA/e2studio_v2025-12_fsp_v6.4.0/toolchains/llvm_arm/ATfE-21.1.1-Windows-x86_64/bin:$PATH"
cd obj/obj_ek_ra6m5 && "$MAKE" -j4
```

NUCLEO-H563ZI build needs only `MAKE` exported (`arm-none-eabi-gcc` is
already on `PATH` from `STM32CubeCLT`):

```sh
MAKE='/c/Renesas/RA/e2studio_v2025-12_fsp_v6.4.0/eclipse/plugins/com.renesas.ide.exttools.gnumake.win32.x86_64_4.3.1.v20240909-0854/mk/make.exe'
cd obj/obj_nucleo_h563zi && "$MAKE" -j4
```

The RH850 targets build from a **Cygwin** shell (its make, nm and coreutils
are the ones the Makefile expects):

```sh
C:/cygwin64/bin/bash.exe -lc 'export PATH="/cygdrive/c/Program Files (x86)/Renesas Electronics/CS+/CC/CC-RH/V2.08.00/bin:$PATH"; cd /cygdrive/c/.../atk2_sc1_shin/obj/obj_hsbrh850f1k_ccrh && make -j4'
```

## Common commands

All builds happen from the per-target build directory, **not** the repo root.

```sh
cd obj/obj_nucleo_h563zi
make -j4                  # default: USE_PY_CFG=1 (Python cfg)
make USE_PY_CFG=0 -j4     # use C++ cfg/cfg/cfg.exe (NOT shipped — see README §3)
make PYTHON=python3 -j4   # override Python interpreter
make clean
make flash                # OpenOCD program via STLink (requires openocd in PATH)
make debug                # arm-none-eabi-gdb against localhost:3333
```

Outputs land in the build directory: `atk2-sc1` (ELF), `atk2-sc1.srec`, `atk2-sc1.dump`, `atk2-sc1.map`, plus generator artifacts (`Os_Lcfg.c/h`, `Os_Cfg.h`, `cfg1_out.c`, `offset.h`).

For the two RH850 targets the equivalent is `cd obj/obj_hsbrh850f1k_ccrh && make -j4` (or `obj/obj_rh850f1kms1_ccrh`) (Cygwin shell, CC-RH on `PATH`); it produces `atk2-sc1.elf`, `atk2-sc1.srec`, `atk2-sc1.map` and additionally `Os_Lcfg_asm.asm` / `asm_config.inc`. There is no `make flash` / `make debug` for it.

`configure.py` regenerates `sample/Makefile` and template app files from `sample/` templates — it is rarely run for this target since `obj/obj_nucleo_h563zi/Makefile` is committed.

### cfg_py tests

```sh
pip install pytest
cd cfg/cfg_py
pytest -v                         # all
pytest -v tests/test_lexer.py     # single file
pytest -v -k integration_kernel   # by name
```

Integration tests under `cfg/cfg_py/tests/` run the actual pass1/pass2/pass3 against fixture ARXML and compare outputs to the C++ baseline; they are the canonical regression check for the Python port.

## High-level build pipeline (non-obvious)

The Makefile orchestrates the ATK2 generator (`cfg`) in three passes interleaved with C compilation. **`Os_Lcfg.timestamp` is the central pivot** — almost every `.o` has an order-only dependency on it.

1. **pass1**: `cfg --pass 1` reads `*.arxml` + `kernel_def.csv` → `cfg1_out.c`.
2. `cfg1_out.c` is compiled and linked (with `--no-gc-sections` so MAGIC_* symbols survive) into a host-checking ELF `cfg1_out`. `nm` and `objcopy` produce `cfg1_out.syms` and `cfg1_out.srec`.
3. **pass2**: `cfg --pass 2 -T target.tf` reads the srec/syms back and emits `Os_Lcfg.c`, `Os_Lcfg.h`, `Os_Cfg.h`, `cfg2_out.tf`. Touches `Os_Lcfg.timestamp` on success.
4. All application/sysmod/kernel `.o` files compile (they include the freshly generated headers).
5. Final link → `atk2-sc1` ELF. Then **pass3**: `cfg --pass 3 -T target_check.tf` validates the linked image against `target_check.tf` / `prc_check.tf` / `kernel_check.tf` using the final srec+syms.

If you change build rules, preserve the order-only deps in `obj/obj_nucleo_h563zi/Makefile` around line 377: `$(APPL_OBJS) $(SYSMOD_OBJS) $(CFG_OBJS) $(KERNEL_LIB_OBJS) $(KERNEL_AUX_COBJS): | Os_Lcfg.timestamp $(OBJDIR)`. `cfg1_out.o` and `start.o` (`HIDDEN_OBJS`) are deliberately excluded — adding them creates a cycle.

`USE_PY_CFG=1` (default) substitutes `python cfg/cfg_py/cfg.py` for `cfg/cfg/cfg`. The Python port reproduces all three passes and is byte-equivalent to the C++ output (`atk2-sc1.dump` matches). The C++ binary is **not** in the repo — `USE_PY_CFG=0` requires downloading [cfg-mingw-static-1_9_6.zip](https://www.toppers.jp/download.cgi/cfg-mingw-static-1_9_6.zip) and placing `cfg.exe` at `cfg/cfg/cfg.exe`.

## Python port (cfg_py)

`cfg/cfg_py/` is a stdlib-only Python port of the C++ generator (`cfg_1.9.4`). Module roles:

- `cfg.py` — CLI entry point + pass dispatch.
- `atk2_xml.py` — ARXML parser (uses `xml.etree.ElementTree`, no XSD validation; semantic checks live here: `validate_type`, `validate_multiplicity`, ref resolution).
- `atk2_pass1.py` / `atk2_pass2.py` / `atk2_pass3.py` — the three pass implementations.
- `atk2_bind.py` — binds the XML object tree into the .tf evaluation context (the `macro_processor` equivalent).
- `tf_lexer.py` / `tf_parser.py` / `tf_ast.py` / `tf_eval.py` / `tf_value.py` / `tf_builtin.py` / `tf_engine.py` — full implementation of the TOPPERS `.tf` template language.
- `gen_file.py` — cmp-then-mv file writer (matches C++ `cmp_mv` semantics so unchanged outputs do not bump mtimes).
- `srecord.py` — Motorola S-record reader for pass3.
- `pass1.py` / `pass2.py` — legacy ASP3 (.cfg/.trb) handling; **not used** by ATK2 builds.

XSD files (`AUTOSAR_4-0-3_STRICT.xsd`, `xml.xsd`) that shipped with the C++ build are intentionally absent — see [cfg/cfg_py/README.md](cfg/cfg_py/README.md) for the full rationale.

## Architecture layering

The kernel is layered (innermost → outermost). PRC sources live exclusively in `arch/arm_m_gcc/common/` and are reused by both targets — the LLVM target picks them up via vpath instead of duplicating:

| Layer | NUCLEO-H563ZI (gcc) | EK-RA6M5 (llvm) | HSB RH850F1K (ccrh) | M5Stamp P4 (gcc) |
|---|---|---|---|---|
| Generic SC1 kernel | `kernel/` (unmodified TOPPERS/ATK2 SC1 1.4.2) | (same) | (same) | (same) |
| System modules | `sysmod/` (banner, syslog, serial) + `library/` | (same) | (same) | (same) |
| Processor (CPU) sources | `arch/arm_m_gcc/common/` | (same; vpath from `arch/arm_m_llvm/common/Makefile.prc`) | `arch/v850_ccrh/` (asm, `prc_tool.c`) over `arch/v850_gcc/` (C sources) | `arch/riscv_gcc/common/` (RV32 + CLIC; no chip-specific code) |
| Processor (CPU) toolchain glue | `arch/arm_m_gcc/common/Makefile.prc` | `arch/arm_m_llvm/common/Makefile.prc` | `arch/v850_ccrh/Makefile.prc` | `arch/riscv_gcc/common/Makefile.prc` (ISA/ABI flags come from `Makefile.chip`) |
| AUTOSAR Compiler abstraction | `arch/gcc/{Compiler.h,Compiler_Cfg.h}` | `arch/llvm/{Compiler.h,Compiler_Cfg.h}` (#includes the gcc one) | `arch/ccrh/` (own `Compiler.h`, `stdint.h`, `tool_cfg1_out.h`) | `arch/gcc/` (same as NUCLEO) |
| Chip | `arch/arm_m_gcc/stm32h5xx_stm32cube/` (HAL Driver bundled) | `arch/arm_m_llvm/ra_fsp/` (FSP **not** bundled — `rascc --generate` post-clone) | (no separate chip layer; `rh850_f1k.c/h` lives in `arch/v850_gcc/`) | `arch/riscv_gcc/esp32p4/` (CLIC threshold/lines, interrupt matrix, SYSTIMER, RWDT, USB-Serial/JTAG, L2MEM linker script; IDF register headers in `vendor/`) |
| Target (board) | `target/nucleo_h563zi_gcc/` (USART3, TIM2/TIM5 HW counter, STM32CubeIDE project) | `target/ek_ra6m5_llvm/` (SCI7, GPT320/GPT321 HW counter, e² studio debug-only project) | `target/hsbrh850f1k_ccrh/` over `target/hsbrh850f1k_gcc/` (RLIN3 port 1, TAUJ0/TAUJ1 HW counter @16 MHz) | `target/m5stamp_esp32p4_gcc/` (USB-Serial/JTAG console, SYSTIMER HW counter @1 MHz tick, bootloader binaries) |
| Build directory | `obj/obj_nucleo_h563zi/` | `obj/obj_ek_ra6m5/` | `obj/obj_hsbrh850f1k_ccrh/` | `obj/obj_m5stamp_esp32p4/` (`make flash`, `make emu`) |
| Application | `sample/sample1.c` (+ `*.arxml`) | (same) | (same) | (same) |

The RH850 target uses a **two-layer overlay**: `*_ccrh` directories hold only
the CC-RH-specific files and the `*_gcc` directories supply everything else.
Include paths and `vpath` list the `_ccrh` directory first, so a file present
in both wins from `_ccrh`. Do not "clean up" by merging them.

Each layer contributes `Makefile.{prc,chip,target}`, a `.tf` template (pass2 emit), a `_check.tf` (pass3 verify), a `_def.csv` (pass1 token table), `_rename.h` / `_unrename.h`, and a `_cfg1_out.h` stub used when linking the pass1 host-side checker.

**Per-chip definitions** (live in chip layer, **not** in PRC layer):

- C macros `TMIN_INTNO` / `TMAX_INTNO` / `TNUM_INT` / `TBITW_IPRI` are defined in each `chip_config.h` (STM32H5: 16/147/132/4; RA6M5: 16/111/96/4).
- `.tf` template variables `INTNO_VALID` / `INTNO_CONTROLLABLE` / `TNUM_INTPRI` / `INTNO_CREISR2_VALID` are defined in each `chip.tf`, included from `target.tf` **before** `prc.tf`.

The dispatcher (in `arch/arm_m_gcc/common/prc_support.S` + `prc_config.{c,h}`) follows ASP3's design:
- Task-context dispatch goes through `do_dispatch` (saves r4-r11/LR/PSP into TCB) → `dispatcher_0` → either `svc #0` for EXC_RETURN-tagged resumption or `dispatcher_1` for fresh/normal Thread-mode resume.
- Interrupt-exit dispatch is deferred to **PendSV at priority 0xFF** (tail-chain after all ISRs).
- `BASEPRI` is the OS interrupt mask (`tmin_basepri = 0x10`); `PRIMASK` is full-mask. ARMv6-M is unsupported (no BASEPRI). TrustZone Secure mode is not supported.

FPU support is selected by `FPU_USAGE` in `Makefile.target`: `FPU_LAZYSTACKING` (recommended/default) / `FPU_NO_LAZYSTACKING` / `FPU_NO_PRESERV` / unset (soft float). `FPCCR_INIT` is selected accordingly in `arm_m.h`.

## ARXML and the configuration model

The application's static OS configuration (tasks, alarms, counters, ISRs, resources) lives in `*.arxml` files under `sample/` and the per-target directory:

- H5: `target/nucleo_h563zi_gcc/target_serial.arxml`, `target_hw_counter.arxml`
- RA6M5: `target/ek_ra6m5_llvm/target_serial.arxml`, `target_hw_counter.arxml`

The `CFGNAME` make variable is the space-separated list of arxml basenames (without extension) consumed by `cfg`. To add a new ISR or resource, edit the relevant arxml and rebuild — the generator regenerates `Os_Lcfg.c/h` and `Os_Cfg.h` from those.

**INTNO numbering**: ATK2 INTNO is the **ARM Cortex-M exception number**, i.e. `IRQn + 16`. NVIC slot 0 → INTNO 16, slot 1 → INTNO 17, etc.

- **STM32H5**: each NVIC slot is hard-wired to a specific peripheral (USART3 = IRQ60 → INTNO 76).
- **RA6M5**: each NVIC slot is **dynamically routable** via the ICU.IELSR register. Smart Configurator decides which RA event (e.g. `SCI7_RXI`, `GPT0_OVERFLOW`) sits in which slot, then writes that mapping to `ra_gen/vector_data.c`'s `g_interrupt_event_link_select[]` array. `target_irq_data.c` (target layer) extracts that array and `target_initialize()` copies it into `R_ICU->IELSR[]` at boot. **The arxml's INTNO must match the slot index Smart Configurator assigned, not a fixed peripheral number.**

`utils/abrex/abrex.py` (Python port of `abrex.rb`) converts a YAML description (`sample1.yaml`) into the equivalent ARXML — useful for hand-authoring. Requires PyYAML.

## Common pitfalls

### Both targets

- **`Os_Lcfg.timestamp` is the central pivot** — almost every `.o` has an order-only dependency on it (see "High-level build pipeline" above). Adding `cfg1_out.o` or `start.o` to that dependency list creates a cycle.
- **`kernel/kernel_rename.{h,def}` and `kernel_unrename.h` must keep the `TOPPERS_LABEL_ASM` section** (underscore-prefixed aliases) and the `p_runisr` / `sus_os_cnt` / `sus_all_cnt` entries. A regenerated copy that dropped them broke the RH850 link (`_kernel_p_runisr` undefined from `prc_support`).
- **PendSV must be priority 0xFF** for tail-chain interrupt-exit dispatch. Other ISRs must be ≥ `tmin_basepri` (0x10).
- **TrustZone (TZEN/Secure state)**: every target must define exactly one of `TOPPERS_TZ_NS` / `TOPPERS_TZ_S` in `Makefile.target`'s `CDEFS`. `arm_m.h` `#error`s if neither or both are set. Different boards land on different sides:
  - H5 (TZEN=0): `TOPPERS_TZ_NS` → `EXC_RETURN = 0xFFFFFFBC`
  - RA6M5 (FSP "Flat Non-TrustZone Project", but Full Secure at runtime): `TOPPERS_TZ_S` → `EXC_RETURN = 0xFFFFFFFD`

### RH850/F1KM-S1 (ccrh)

Everything under "HSB RH850F1K (ccrh)" below applies here too (same toolchain, same PRC layer). What is specific to this target:

- **Single-layer target directory.** Unlike F1K there is no `*_gcc` sibling: `target/rh850f1kms1_ccrh/` holds everything, and `Makefile.target` does not define `TARGETDIR_GCC`.
- **Chip layer lives in `arch/v850_gcc/`** as `rh850_f1km.{c,h}` + `taub_hw_counter.c`, alongside the F1K files. They are selected by `KERNEL_COBJS` in `Makefile.target`, not by directory.
- **TAUB, not TAUJ, and TAUB is 16-bit.** `TAUBCDR` / `TAUBCNT` take 16-bit accesses (`sil_wrh_mem` / `sil_reh_mem`) and `TAUBTS` / `TAUBTT` are 16-bit too (TAUJ used 32-bit / 8-bit). Because the counter is 16-bit, `OsCounterMaxAllowedValue` is 32000 (51.2 ms at the 625 kHz tick) — any runtime tick/cycle value must stay under it, which is why `target_test.h`'s `COUNTER_MIN_CYCLE` is ~50 ms here and ~1 s elsewhere.
- **F1KM protection registers differ from F1K**: `CLMA3` (not `CLMA2`) and only `PPCMD0/8/9/10/11`. `PNO_*` is renumbered 0–13 with `PNO_NUM` = 14, so `write_protected_reg()`'s tables are F1KM-specific.
- **PLL1 (`PLL1E/PLL1S/PLL1C`), not PLL.** Main OSC 20 MHz → PLL1 120 MHz; RLIN and TAUB run from PPLLCLK2 (40 MHz), so `CKSC_ILIN*` is at 0xfff8a300/0380 (F1K: 0xfff8a400/a800) and `CKSC_IPERI2S_*` is new.
- **`CKSC_IPERI2S` (0xfff8a300/0380) is one clock domain shared by RLIN3n and TAUB0/TAUB1.** Set it once; do **not** add a separate TAUB step. The 0xfff8a280 pair that appears in some F1KM sources is unused and a protected write to it fails with `UC_PROTREGERROR` (this was the original bug here). `CKSC_ILIN*` are kept as aliases of 0xfff8a300/0380.
- **`make OMIT_OPTIMIZATION=1` builds with `-Onothing`** for source-level stepping (the default is optimized, as elsewhere). `cfg1_out.c` is compiled optimized either way, because ccrh ignores `#pragma inline` without optimization and the emitted out-of-line inline functions then reference kernel symbols that the standalone `cfg1_out.elf` link cannot resolve.

### HSB RH850F1K (ccrh)

- **Build from Cygwin (or Linux), not MSYS2** — the Makefile relies on Cygwin's `make`, `nm`, `cmp` and coreutils. With the Linux release of CC-RH on `PATH` the same Makefile builds natively on Linux; `arch/v850_ccrh/Makefile.prc` locates `rhs4n.lib` from `which ccrh` (`CCRH_ROOT`, converted with `cygpath -w` on Cygwin) and passes its absolute, double-quoted path to `-library=`, so `HLNK_DIR` is not needed on either OS; pass `CCRH_ROOT=` if `ccrh` is not on `PATH`. rlink resolves relative `-library=` paths only against cwd/`HLNK_DIR`, and Linux rlink does not treat `\` as a separator. Objects use the `.obj` extension, assembly sources are `.asm`, and linking/archiving both go through `rlink` (`-output=`, `-form=stype`, `-form=library=u`); there is no `objcopy`/`objdump` step.
- **`ccrh` takes `-ofile`, not `-o file`** (no space). `-MF=`/`-MT=` take an `=`.
- **Do not use `ccrh -MMD` for dependency files.** It writes Windows absolute paths with backslashes (and CP932 bytes for non-ASCII path components, where a Shift_JIS trail byte can be `0x5C`), which Cygwin make cannot resolve. `utils/makedep.py` generates the `.d` files instead, keeping the relative paths the Makefile passed; it also understands the assembler's `$include (file)` syntax, so `prc_support.asm` correctly depends on `offset.h` and `asm_config.inc`.
- **pass2 emits two extra files** beyond the ARM targets: `Os_Lcfg_asm.asm` (the EIINTTBL interrupt vector table, from `arch/v850_ccrh/prc.tf`) and `asm_config.inc` (assembler `.set` definitions, from `target/hsbrh850f1k_ccrh/target_asm.tf`). Both are listed in `CFG2_OUT`.
- **`prc_support.asm` needs `offset.h`** (pass3 output), hence `$(KERNEL_ASMOBJS): | $(OFFSET_H)`.
- **CC-RH prefixes C symbols with `_`.** `cfg_py`'s `read_symbol_file()` registers an unprefixed alias for each `_`-prefixed symbol so `TNUM_INT` etc. resolve in pass2.
- With an expired CC-RH V2 evaluation licence the compiler warns (`W0511187`/`W0511151`/`W0561017`) and silently downgrades `-Ospeed` to `-Odefault`. The build still completes.
- CS+ project generation (`arch/ccrh/configure/`) and `configure.py` are **not** supported for this target; flashing/execution is out of scope.

### NUCLEO-H563ZI (gcc)

- Microsoft Store Python doesn't work from STM32CubeIDE — see [target/nucleo_h563zi_gcc/README.md §9](target/nucleo_h563zi_gcc/README.md).
- VTOR programming order: `prc_initialize()` writes ATK2's `kernel_vector_table` to VTOR after FSP/CMSIS `SystemInit()` — never reorder.

### EK-RA6M5 (llvm + FSP)

- **FSP source is not in the repo**. Run `rascc --generate target/ek_ra6m5_llvm/fsp/configuration.xml` once after clone. `configuration.xml` is the source-of-truth; `ra/`, `ra_cfg/`, `ra_gen/` are gitignored regenerable output. Smart Configurator (e² studio GUI or standalone) is required to re-edit `configuration.xml`.
- **`vector_data.c` is intentionally excluded** from `KERNEL_COBJS` in `Makefile.target`. FSP-generated `vector_data.c` ships both `g_vector_table[]` (collides with ATK2's vector table) and `g_interrupt_event_link_select[]` (mandatory). Solution: `target_irq_data.c` re-extracts just the IELSR array.
- **Option Setting Memory** (OFS0 / OFS1 / OSIS) is placed by the linker script (`r7fa6m5bh.ld`) into `.option_setting_*` sections from `bsp_linker.c` (FSP).
- **OFS1.TZEN=0 but Secure mode at runtime**: device boots into Secure state even though TrustZone is "disabled" at the option-byte level. `EXC_RETURN` must reflect this (`TOPPERS_TZ_S` → ES=1, S=1 = `0xFFFFFFFD`). `EXC_RETURN=0xFFFFFFBD` (ES=1 but S=0) raises SFSR.INVTRAN HardFault.
- **ATfE clang + lld doubles the Thumb bit** in static initializers like `(uint32)func + 1` (the linker auto-sets LSB=1 on R_ARM_ABS32 against a Thumb function symbol). The build's Makefile post-processes `Os_Lcfg.c` with a `sed -i` to strip the `+ 1`. Don't change `prc.tf` to drop the `+ 1` — H5 (gcc) needs it.
- **ICU IELSR.IR must be cleared** in each ISR after handling, otherwise the interrupt re-enters in a tight loop. Wrappers in `target_config.c` and `target_hw_counter.c` call `R_BSP_IrqStatusClear()` accordingly.

## 開発項目
- ESP32-P4（M5Stamp P4，rev v1.3）へ移植する **(フェーズ 6 完了: AKTSP の SC1 全テスト群を実機とエミュレータで実行し，実機で全体のカバレッジを取った)**
  - プロセッサ依存部 `arch/riscv_gcc/common/`（RISC-V + CLIC．チップ固有の処理を書かない），チップ依存部 `arch/riscv_gcc/esp32p4/`，ターゲット依存部 `target/m5stamp_esp32p4_gcc/`，build ディレクトリ `obj/obj_m5stamp_esp32p4/`
  - ESP-IDF に依存しない（使うのはブートローダのバイナリと `vendor/` のレジスタ定義だけ．vendor は `utils/esp32p4/import_esp32p4.py` で取り込み，手で編集しない）．すべて L2MEM（XIP なし）
  - 割込み番号は割込みマトリクスの割込み源の番号．CLIC の線は cfg（`chip.tf`）が静的に割り当て，接続表を生成する．優先度 p = CLIC のレベル p，OS 割込み禁止はしきい値 `(l << 5) | 0x1f`（下位を 1 で埋めないと同じレベルが止まらない）
  - 割込みの出口でのディスパッチは `mcause.mpil = 0` にして `mret` でディスパッチャへ抜ける（mil を戻すため）
  - MAIN_HW_COUNTER は SYSTIMER（1 ティック 1us）．CPU クロックはブートローダの 90MHz のまま．core1 は起動時に止め直す
  - cfg_py は `.tf` の `$ERROR$` で終了コード 1 を返す（以前は 0 を返し，pass2/pass3 の検査が失敗してもビルドが通っていた．全ターゲットに効く修正）．`obj/obj_m5stamp_esp32p4/Makefile` の `CFG_CHECK_ERR`（cfg の標準エラーに `error:` が出たら失敗）は二重の守りとして残してある
  - 実機のログ: `/dev/ttyACM0`（USB-Serial/JTAG）．開く前に `fuser` で他の読み手がいないことを確かめる．リセット直後の約 1 秒は USB の再接続で出力が失われる
  - **AKTSP（フェーズ 4）**: テストスイートは `../aktsp_shin` の `library/target/m5stamp_esp32p4_gcc/`（`run_suite.sh all` で実機，`--emu` でエミュレータ．手順・判定・結果はその README）．11,248 件中 11,246 件 PASS（実機・エミュレータとも同じ）．FAIL は additional_test の ShutdownOS_E_002_0005（ShutdownHook 中の ShutdownOS．AKTSP 側でも手書きテスト扱い）だけ，ActivateTask_modistarc_0003 は 1 件で L2MEM のロード領域（約 179KB）に入らず実行不可
  - AKTSP で見つけて直した移植の不具合: 割込みの許可・禁止で保留を消していた，C2ISR から戻ったときのスタックのマジックナンバー検査が無かった，スタックモニタリング無効で `kernel_ostk` が消えて pass3 が止まる，例外の処理中の例外でロックアップ（`MEXSTATUS.EXPT_VLD`），例外の処理中からの `mret` で mil が戻らない（ほかに潜在バグ 1 件: v1.x に無い割込み源のマップの番地への書き込み）．AKTSP の強制マージのため `ENABLE_RETURN_MAIN` に対応（`doc/esp32p4_notes.md` 11 章）
  - 詳細は [`doc/esp32p4_notes.md`](doc/esp32p4_notes.md)，[`target/m5stamp_esp32p4_gcc/README.md`](target/m5stamp_esp32p4_gcc/README.md)
  - **フェーズ 5（実機カバレッジ）完了**: C は gcov（`-O2`，行・分岐・条件），アセンブリ（`start.S`，`prc_support.S`）はトレースエンコーダで命令カバレッジ．`obj/obj_m5stamp_esp32p4_cov/`，`arch/riscv_gcc/esp32p4/coverage/`（`Makefile.cov` を build ディレクトリの Makefile 末尾で include），`utils/esp32p4/{trace_ocd,cov_run}.py`，`utils/coverage/cov_report.py`（複数の実行・ビルドを足し合わせる）．トレースの操作・読み出しも gcov の読み出しも OpenOCD から行い，ターゲット側のコードは要らない
    - チップ依存部のリンカスクリプトは `.text.start` と `.text.prc_asm.*`（`prc_support.S` の節）を `.text` の先頭にまとめ `__asm_text_start/end` で囲む．トレースのフィルタの範囲
    - OpenOCD は既定の 2 コアの設定で使う（`ESP_ONLYCPU=1` の下でトレースが詰まった．復旧は RWDT によるチップ全体のリセット `trace_ocd.py chip-reset`）．OpenOCD は examine で core1 のリセットを解除するので，OpenOCD でリセットした起動では `core1: was running at boot` になる
    - 範囲外から戻ってすぐ範囲外へ出る 1 命令の call はトレースに出ない（`cov_report.py` が推定で数える）．詳細は [`arch/riscv_gcc/esp32p4/coverage/README.md`](arch/riscv_gcc/esp32p4/coverage/README.md) と notes 14 章
  - **フェーズ 6（AKTSP 全体のカバレッジ）完了**: AKTSP の SC1 全テスト群を計装して実機 2 台で実行（281 ブロック，全部トレース・gcov とも欠けなし）．合否は計装なしと全件一致．C 行 96.6%・分岐 92.7%・条件 89.7%・関数 102/106，アセンブリ命令 97.0%（sample1 だけでは 68.5%・52.6%・52.9%・96/127，85.8%）
    - AKTSP 側は `run_suite.sh` の `COVERAGE=1 COV_OPENOCD=HOST:PORT`（`run_test.py --coverage`）．計装でロード領域に入らないテストは `Makefile.cov` の `COV_SPLIT=1|2`（計装する翻訳単位を半分ずつ）で 2 回流す
    - 実行ごとの検証は `arch/riscv_gcc/esp32p4/coverage/cov_check.py`（トレースと gcov で同じ出来事を数えて比べる）．これで，`cov_report.py` の call の推定が割込み・例外をはさむと二重に数える不具合が見つかり直した（影の戻り番地スタック）
    - OpenOCD の `reset halt` の後に `_start` で止まらないことが 1 回あった（原因未確認．`cov_session.py` の `arm()` がやり直す）．未実行の分類は notes 15 章．レポート一式はリポジトリ外の `../atk2_p4_coverage_aktsp/`
  - **フェーズ 7（CPU 例外の残りの経路）完了**: 32 ビット命令の例外は AKTSP の `CPU_EXC_INSN32=1`（cpu_exception の 2 群）と試験プログラム `target/m5stamp_esp32p4_gcc/exc_test/`（`exc_test_run.py`．命令の取り出しの例外，StartOS 前の例外も）で通し，アセンブリの未実行は 25 → 9 命令（残りは A と C）
    - StartOS 前の CPU 例外が ROM の入口へ行っていた（`mtvec` の設定が `prc_initialize` だけだった）．`start.S` が `main` の前に `kernel_trap_entry` を設定するよう直した（`trap_entry` は `prc_rename.h` で付け替わるので include が要る）
    - 戻らない経路は `cov_run.py --peek` で止めた時点の pc とカーネルの変数を読んで判定する．エミュレータは `csrrw x0, 0x000, x0` で例外にならない（実機はなる．AKTSP の 32 ビット版は `csrrw x0, cycle, x0` を使う）
    - 未実行の分岐 57・条件 81 を 1 件ずつ A/B/C に分類（`cov_report.py` の `summary.json` の `uncovered_branches` / `uncovered_conditions`．`doc/esp32p4_notes.md` 16 章）
- RH850 で GCC (v850-elf 16.2) による gcov カバレッジ取得 **(HSB RH850F1K で実機確認済み; F1KM-S1 は実機で 3 分動かしてカウンタ読出しまで確認，UART 経由の回数照合は未実施)**
  - CC-RH には計装オプションが無く，CS+ のカバレッジはシミュレータ専用のため GCC でビルドして測る
  - ツール一式は `arch/v850_gcc/gcov/` (`Makefile.gcov` を build ディレクトリの Makefile 末尾で include)
  - build ディレクトリ: `obj/obj_hsbrh850f1k_gcc{,_cov}/`, `obj/obj_rh850f1kms1_gcc{,_cov}/`
  - F1KM-S1 の GCC 版ターゲット `target/rh850f1kms1_gcc/` は CC-RH 版から CC-RH 固有部を外して作った (2026-11-30 実機で起動確認; 確認はデバッガのみで UART のバナーは未確認)
  - F1KM-S1 の gcov 版を約 182 秒動かすと 10ms 周期のカウンタ通知が 18,214 回で経過時間と合う．行カバレッジは `.c` 16 ファイルで 443 / 1,465 行 (UART 入力なし)
  - CS+ の MCP 経由で操作するとき: run を 10 分ほど続けると MCP との通信が切れ (2 回再現，原因未確認)，E2 をつなぎ直すまで `connect_target` が `CSPLUS_API_ERROR` になる．計測は 3 分程度に区切る．ブレーク番号は接続・書込みで振り直されるので，`list_breakpoints` の直後に `remove_breakpoint` する
  - 詳細は [`arch/v850_gcc/gcov/README.md`](arch/v850_gcc/gcov/README.md)
- RH850/F1KM-S1 (R7F701684) 対応を入れる **(CC-RH 版は実機で動作確認済み)**
  - HSB RH850F1K 依存部をベースに，クロック・RLIN32・TAUB を差し替え
  - `target/rh850f1kms1_ccrh/` (単層) + `arch/v850_gcc/{rh850_f1km.*,taub_hw_counter.c}`
  - ビルドディレクトリは `obj/obj_rh850f1kms1_ccrh/`
  - 詳細は [`target/rh850f1kms1_ccrh/README.md`](target/rh850f1kms1_ccrh/README.md)
- HSB RH850F1K (R7F701581) を Cygwin 上の make でビルド可能にする **(完了)**
  - 依存部ファイルは `../atk2_sc1_f1k` からソース無変更で持ち込む
  - CS+ でのビルド，`configure.py` 対応，書き込み・実行は対象外
  - 詳細は [`target/hsbrh850f1k_ccrh/README.md`](target/hsbrh850f1k_ccrh/README.md)
- EK-RA6M5 向けの依存部を開発する  **(Phase 1〜5 完了; Phase 6 ドキュメント整備中)**
  - コア依存部（./arch/arm_m_gcc/common）は変更せずにそのまま使用する
  - Renesas の FSP ドライバを使ってよい
    - **FSP ソースはリポジトリに同梱しない**．`configuration.xml` のみコミットし，clone 後にユーザが `rascc.exe --generate` で `target/<TARGET>/fsp/ra/` `target/<TARGET>/fsp/ra_cfg/` `target/<TARGET>/fsp/ra_gen/` を生成する．手順は [`arch/arm_m_llvm/ra_fsp/docs/fsp_setup.md`](arch/arm_m_llvm/ra_fsp/docs/fsp_setup.md) 参照．
  - chip 層 `arch/arm_m_llvm/ra_fsp/` は **Cortex-M33 + 96-slot ICU** を持つ RA を対象．動作確認は RA6M5 のみだが，RA4M2/M3, RA4E1/E2, RA6M4, RA6T2 への流用は配線変更のみで可と推定 (未確認)．**RA8 (128-slot) と RA2 (Cortex-M23) は対象外**．`MCU_GROUP` (`ra6m5`/`ra6m4`/`ra4m2` 等) は `Makefile.target` で指定．

### EK-RA6M5 ポート: 重要な構成情報

- **コンパイラ**: **ARM LLVM (Arm Toolchain for Embedded; ATfE) 21.1.1**．Renesas e² studio v2025-12 に同梱．`C:/Renesas/RA/e2studio_v2025-12_fsp_v6.4.0/toolchains/llvm_arm/ATfE-21.1.1-Windows-x86_64/bin/clang.exe`．`--target=arm-none-eabi` で ARM ELF を生成．
- **プロセッサ依存部**: `arch/arm_m_llvm/common/` (LLVM 用 Makefile.prc のみ)．**ソース本体 (`start.S`, `prc_config.{c,h}`, `prc_support.S` 等) は `arch/arm_m_gcc/common/` を vpath 経由で再利用** (`arch/arm_m_gcc/common/` は変更しない方針を維持)．
- **AUTOSAR Compiler 抽象**: `arch/llvm/` (`Compiler.h`, `Compiler_Cfg.h`) — clang 用ブリッジ層．`arch/gcc/` の同名ファイルを `#include` で取り込む．clang は `__inline__` `__asm__ volatile` `__attribute__((__noreturn__))` 等 GCC 互換属性を受け入れるためそのまま動く．LLVM 固有の差異が必要になったら本層で override．
- **チップ依存部**: `arch/arm_m_llvm/ra_fsp/` (Cortex-M33 + 96-slot ICU + FSP 6.4.0; FSP 同梱しない)．`MCU_GROUP` 変数で個別チップに対応 (例: `ra6m5`, `ra6m4`, `ra4m2`, `ra6t2`)．
- **ターゲット依存部**: `target/ek_ra6m5_llvm/` (EK-RA6M5 ボード固有)
- **ビルドディレクトリ**: `obj/obj_ek_ra6m5/`
- **FSP**: バージョン 6.4.0 (Renesas Smart Configurator sc_v2025-12)．`C:/Renesas/RA/sc_v2025-12_fsp_v6.4.0/eclipse/rascc.exe`．
- **シリアル (ログ出力)**: **SCI7 経由 Arduino D0/D1**．EK-RA6M5 の J24 ヘッダ Pin 0 (RX = P614 = RXD7) / Pin 1 (TX = P613 = TXD7)．115200 bps, 8N1．外付け USB-Serial 変換アダプタを J24 に接続して使う想定．J-Link OB VCOM (SCI9) は使用しない．
- **HW カウンタ**: GPT320 (Free Run, PCLKD/4 = 25 MHz tick) + GPT321 (One-Shot Alarm)．**`TIMER_CLOCK_HZ = 25 MHz`** (H5 の 1 MHz tick と異なる)．
- **EXC_RETURN**: `0xFFFFFFFD` (Full Secure: ES=1, S=1)．`Makefile.target` で `-DTOPPERS_TZ_S` を指定．OFS1.TZEN=0 (TrustZone 無効化) でも実行時は Secure state なので `S=1` が必須．
- **clone 後の必須作業**: `rascc --generate target/ek_ra6m5_llvm/fsp/configuration.xml` を実行すること．生成物 `ra/` `ra_cfg/` `ra_gen/` は `.gitignore` で除外．手順詳細は [`arch/arm_m_llvm/ra_fsp/docs/fsp_setup.md`](arch/arm_m_llvm/ra_fsp/docs/fsp_setup.md)．
- **デバッグ**: e² studio v2025-12 の `target/ek_ra6m5_llvm/e2studio/sample_debug/` プロジェクトを `Existing Projects into Workspace` で取込むと J-Link 経由でデバッグできる (ビルドは make で済ませた前提；e² studio はデバッグ目的のみ)．詳細は [`target/ek_ra6m5_llvm/README.md` §9](target/ek_ra6m5_llvm/README.md)．
- **段階的実装計画**: [`arch/arm_m_llvm/ra_fsp/claude/phase1.md`](arch/arm_m_llvm/ra_fsp/claude/phase1.md)〜[`phase6.md`](arch/arm_m_llvm/ra_fsp/claude/phase6.md) 参照．Phase 1〜6 完了 (Phase 4-7 安定性試験は 10 分短縮版で実機 PASS)．