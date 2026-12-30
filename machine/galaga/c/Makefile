# Galaga C port (SPEC-cport.md C15). All paths are resolved from this file's
# directory, so it works from anywhere: make -C machine/galaga/c ctest
#
#   make ctest [SET=galagao] [INPUTS=play] [FRAMES=n | SECS=n]
#        run the core from power-on (all CPUs interpreted, 51xx / 54xx MCUs, 4.9)
#        with trace/<inputs>.inputs; write build/<set>/c/<inputs>.ram; compare
#        with the MAME reference build/<set>/trace/<inputs>.ram (tooling/cport/
#        ramcmp.py); a difference fails (C35)
#   make cport                            build objects only (default); GEN_CPUS (default cpu0 cpu1 cpu2):
#                                         CPUs with generated code (tooling/z80/cgen.py, 4.10)
#   make cgtest [CPU=cpuN] [CG_TRIALS=n]  generated code vs. interpreter per instruction (C40);
#                                         default: every CPU in GEN_CPUS
#   make ctest ... INTERP="cpu2"          force the interpreter for listed CPUs (C41)
#   make ltest [LT_TRIALS=n] [LT_NAME=label]  lifted routines vs. generated code per routine
#                                         from random states (4.12 C46)
#   make ctest ... NOLIFT=1               lifted routines off (generated code only)
#   make flagtest [FT_SECS=n]             Z80 flag test (SPEC-cport.md 4.7, C21-C24): generate,
#        assemble, stage with CPU0 chips replaced, MAME watch run, digest check;
#        C digests from flagtest-c; output build/<set>/c/flagtest/
#   make flagtest-c [FT_TEST=name]        C side only: digests per test (FT_TEST: one test, every case)
#   make flagtest-diag FT_TEST=name       MAME diagnosis build of one test: every case compared
#        with the C listing, first differing case reported; output build/<set>/c/flagtest/diag/
#   make flagtest-z80                     flag test ROM on the interpreter (core/z80.c, 4.8 C26):
#        digests compared with the MAME run of `make flagtest` (same program)
#   make clean

MACHINE_DIR := $(abspath ..)
# Per-machine paths (repository root local.mk, C15)
-include $(MACHINE_DIR)/../../local.mk
export MACHINE_DIR
SET ?= galagao
OUT := $(abspath $(MACHINE_DIR)/build)/$(SET)/c
TOOLING := $(abspath $(MACHINE_DIR)/../../tooling)
# ASEZ80 / ASLINK and asx_obj / asx_ihx (M1; after local.mk)
include $(TOOLING)/asx.mk
MAME ?= mame

PYTHON ?= python3 -I
CC ?= cc
CFLAGS ?= -std=c99 -O2 -DNDEBUG -Wall -Wextra -Icore -I$(OUT)
LDFLAGS ?=

GEN_H := $(OUT)/galaga_machine.h
GEN_C := $(OUT)/galaga_machine.c
GEN_SRC := $(TOOLING)/cport/machine_c.py
MACHINE_PY := $(MACHINE_DIR)/machine.py
HW_INC := $(MACHINE_DIR)/src/inc/hw.inc
RAM_INC := $(MACHINE_DIR)/src/inc/ram.inc

CORE_SRCS := core/bus.c core/galaga.c core/sched.c core/inputs.c core/ramdump.c core/z80flags.c core/z80.c core/mb88.c core/lift.c
HDRS := core/machine.h core/attotime.h core/sched.h core/mb88.h core/z80flags.h core/z80.h core/z80core.h core/cpugen.h core/lift.h $(GEN_H)
CORE_OBJS := $(patsubst core/%.c,$(OUT)/%.o,$(CORE_SRCS))
GEN_OBJ := $(OUT)/galaga_machine.o
TEST_OBJ := $(OUT)/ctest.o

# Generated register-level C per CPU (4.10, C36-C41): tooling/z80/cgen.py on the
# gen.py model, into build/<set>/c/gen/ (ROM-derived, not committed, C37).
# GEN_CPUS empty: all CPUs on the interpreter.
GEN_CPUS ?= cpu0 cpu1 cpu2
GDIR := $(OUT)/gen
CGEN := $(TOOLING)/z80/cgen.py
CGEN_DEPS := $(CGEN) $(TOOLING)/z80/gen.py $(TOOLING)/z80/z80dis.py core/z80.c $(MACHINE_PY) \
  $(wildcard $(MACHINE_DIR)/hints/$(SET)/*.hints) $(wildcard $(MACHINE_DIR)/src/inc/*.inc)
CODE_OBJ := $(OUT)/gen_all.o
# Lifted routines (4.12): c/lift/<cpu>/<module>.c in one unit with the
# registry; ROM label headers <cpu>_labels.h from cgen.py.
LIFT_OBJ := $(OUT)/lift_all.o
# GEN_CPUS stamp (C43): rewritten only when the value changes, so a changed CPU
# list regenerates the code and an unchanged one keeps it.
GEN_STAMP := $(GDIR)/cpus.txt
ifeq ($(filter clean,$(MAKECMDGOALS)),)
$(shell mkdir -p $(GDIR) && { test "$$(cat $(GEN_STAMP) 2>/dev/null)" = "$(strip $(GEN_CPUS))" || echo "$(strip $(GEN_CPUS))" > $(GEN_STAMP); })
endif

.DELETE_ON_ERROR:
comma := ,
empty :=
space := $(empty) $(empty)
.PHONY: all cport ctest cgtest ltest flagtest flagtest-c flagtest-diag flagtest-z80 clean
all: cport

cport: $(CORE_OBJS) $(GEN_OBJ) $(CODE_OBJ) $(LIFT_OBJ)

$(OUT):
	mkdir -p $@

# Conditional-assembly symbol of the set (C8, C47): COND / PRIMARY from the
# machine Makefile; 0 for PRIMARY, 1 for the other set.
MACH_COND := $(shell sed -n 's/^COND *:= *//p' $(MACHINE_DIR)/Makefile)
MACH_PRIMARY := $(shell sed -n 's/^PRIMARY *:= *//p' $(MACHINE_DIR)/Makefile)
COND_VAL := $(if $(filter $(MACH_PRIMARY),$(SET)),0,1)

$(GEN_H) $(GEN_C): $(GEN_SRC) $(MACHINE_PY) $(HW_INC) $(RAM_INC) | $(OUT)
	$(PYTHON) $(GEN_SRC) --set $(SET) --out-dir $(OUT) --cond $(MACH_COND)=$(COND_VAL)

$(GEN_OBJ): $(GEN_C) $(GEN_H)
	$(CC) $(CFLAGS) -c -o $@ $(GEN_C)

$(GDIR)/gen_all.c: $(CGEN_DEPS) $(GEN_STAMP) | $(OUT)
	cd $(MACHINE_DIR) && $(PYTHON) $(CGEN) $(SET) --cpus "$(subst $(space),$(comma),$(strip $(GEN_CPUS)))" \
	  --z80c $(abspath core/z80.c) --out $(GDIR)

$(CODE_OBJ): $(GDIR)/gen_all.c $(wildcard $(GDIR)/*.c) $(HDRS)
	$(CC) $(CFLAGS) -I$(GDIR) -c -o $@ $<

$(LIFT_OBJ): lift/lift_all.c $(wildcard lift/*/*.c) $(GDIR)/gen_all.c $(HDRS)
	$(CC) $(CFLAGS) -I$(GDIR) -c -o $@ $<

$(OUT)/%.o: core/%.c $(HDRS) | $(OUT)
	$(CC) $(CFLAGS) -c -o $@ $<

$(TEST_OBJ): test/ctest.c $(HDRS) | $(OUT)
	$(CC) $(CFLAGS) -c -o $@ $<

$(OUT)/ctest: $(CORE_OBJS) $(GEN_OBJ) $(CODE_OBJ) $(LIFT_OBJ) $(TEST_OBJ)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

# Per-instruction differential test, generated code vs. interpreter (C40 (1))
CPU ?=
CG_TRIALS ?= 256
$(OUT)/cgtest.o: test/cgtest.c $(HDRS) | $(OUT)
	$(CC) $(CFLAGS) -c -o $@ $<

$(OUT)/cgtest: $(CORE_OBJS) $(GEN_OBJ) $(CODE_OBJ) $(LIFT_OBJ) $(OUT)/cgtest.o
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

# Routine-level differential test, lifted routines vs. generated code (4.12 C46)
LT_TRIALS ?= 20000
LT_NAME ?=
$(OUT)/ltest.o: test/ltest.c $(HDRS) | $(OUT)
	$(CC) $(CFLAGS) -c -o $@ $<

$(OUT)/ltest: $(CORE_OBJS) $(GEN_OBJ) $(CODE_OBJ) $(LIFT_OBJ) $(OUT)/ltest.o
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

ltest: $(OUT)/ltest
	$(OUT)/ltest --set $(SET) --ref $(REF) --trials $(LT_TRIALS) $(if $(LT_NAME),--name $(LT_NAME))

cgtest: $(OUT)/cgtest
	@set -e; for c in $(patsubst cpu%,%,$(or $(CPU),$(GEN_CPUS))); do \
	  $(OUT)/cgtest --set $(SET) --ref $(REF) --cpu $$c --trials $(CG_TRIALS); done

# Run the core from power-on and compare with the MAME reference (C35: a
# difference fails). Custom-chip MCU programs from $(ROMDIR) (C34).
INPUTS ?= play
REF := $(abspath $(MACHINE_DIR)/ref)/$(SET)
SEED := $(abspath $(MACHINE_DIR)/build)/$(SET)/trace/$(INPUTS).ram
DEVROMS := $(OUT)/devrom

$(DEVROMS)/51xx.bin $(DEVROMS)/54xx.bin: $(TOOLING)/cport/devrom.py | $(OUT)
	$(if $(ROMDIR),ROMDIR=$(ROMDIR)) $(PYTHON) $(TOOLING)/cport/devrom.py --set $(SET) --out-dir $(DEVROMS)
OUTFILE ?= $(OUT)/$(INPUTS).ram
# INPUTS=attract: no input script (trace.py ramdump without --inputs writes
# attract.ram; reference: make ramdump INPUTS= CHECK=1).
EVENTS := $(if $(filter attract,$(INPUTS)),,$(OUT)/$(INPUTS).ev)
# Reference frame count: record = 4-byte frame number + 0x2000 RAM bytes (T12)
RAMREC := 8196
INPUTS_SRC := $(MACHINE_DIR)/trace/$(INPUTS).inputs

$(EVENTS): $(INPUTS_SRC) $(GEN_SRC) | $(OUT)
	$(PYTHON) $(GEN_SRC) --inputs $< --out $@

ctest: $(OUT)/ctest $(EVENTS) $(DEVROMS)/51xx.bin $(DEVROMS)/54xx.bin
	@test -f $(SEED) || { echo "ctest: no MAME reference $(SEED) (make ramdump INPUTS=$(if $(EVENTS),$(INPUTS)) CHECK=1)"; exit 2; }
	$(OUT)/ctest --set $(SET) --ref $(REF) --devroms $(DEVROMS) $(if $(EVENTS),--inputs $(EVENTS)) \
	  $(if $(FRAMES),--frames $(FRAMES)) \
	  $(if $(SECS),--secs $(SECS)) \
	  $(foreach c,$(INTERP),--interp $(patsubst cpu%,%,$(c))) \
	  $(if $(NOLIFT),--nolift) \
	  $(if $(or $(FRAMES),$(SECS)),,--frames $$(( $$(stat -c %s $(SEED)) / $(RAMREC) ))) \
	  --out $(OUTFILE)
	$(PYTHON) $(TOOLING)/cport/ramcmp.py $(SEED) $(OUTFILE)

# Z80 flag test (4.7). Stage C22: a copy of the `make stage` dir of $(SET) with
# the CPU0 chips overwritten by the test ROM (romtool split; unused bytes 0xFF).
FT := $(OUT)/flagtest
FT_GEN := $(TOOLING)/cport/flagtest.py
FT_SECS ?= 2400
BASE_STAGE := $(abspath $(MACHINE_DIR)/build)/$(SET)/mame

$(FT)/flagtest.s $(FT)/flagtest.watch $(FT)/flagtest_cases.h: $(FT_GEN) $(HW_INC)
	$(PYTHON) $(FT_GEN) gen --out-dir $(FT)

# Assemble and link <dir>/flagtest.s; stage a copy of $(BASE_STAGE) with the
# CPU0 chips replaced; MAME watch run into <dir> (shared by flagtest and
# flagtest-diag).
define ft_asm
	cd $(1) && $(ASEZ80) -l -s -w $(call asx_obj,flagtest) flagtest.s
	cd $(1) && $(ASLINK) $(call asx_ihx,flagtest.ihx) -m -u -w flagtest.rel
	@f=$$(ls -t $(1)/flagtest.i* | head -1); [ "$$f" = "$(1)/flagtest.ihx" ] || mv -f "$$f" $(1)/flagtest.ihx
endef
define ft_run
	$(MAKE) -C $(MACHINE_DIR) stage SET=$(SET)
	mkdir -p $(1)/mame && cp -r $(BASE_STAGE)/. $(1)/mame/
	$(PYTHON) $(TOOLING)/z80/romtool.py split $(SET) cpu0 $(1)/flagtest.ihx $(1)/chips
	cp $(1)/chips/* $(1)/mame/$(SET)/
	$(PYTHON) $(TOOLING)/mame/trace.py watch $(SET) $(1)/flagtest.watch --secs $(FT_SECS) \
	  --mame $(MAME) --stage $(1)/mame --outdir $(1)
endef

$(FT)/flagtest.ihx: $(FT)/flagtest.s
	$(call ft_asm,$(FT))

# C side (C21): same table, helpers from core/z80flags.h
$(FT)/flagtest: test/flagtest.c $(FT)/flagtest_cases.h core/z80flags.h $(OUT)/z80flags.o
	$(CC) $(CFLAGS) -I$(FT) -o $@ test/flagtest.c $(OUT)/z80flags.o $(LDFLAGS)

$(FT)/flagtest_c.txt: $(FT)/flagtest
	$< > $@

flagtest-c: $(FT)/flagtest
	$< $(FT_TEST)

flagtest: $(FT)/flagtest.ihx $(FT)/flagtest.watch $(FT)/flagtest_c.txt
	$(call ft_run,$(FT))
	$(PYTHON) $(FT_GEN) check $(FT)/flagtest.raw $(FT)/flagtest_c.txt

# Interpreter on the same test ROM (4.8, C26 (1)); needs the MAME raw log of
# the current table (make flagtest)
$(FT)/flagtest_z80: test/flagtest_z80.c core/z80.h core/z80flags.h $(OUT)/z80.o $(OUT)/z80flags.o
	$(CC) $(CFLAGS) -o $@ test/flagtest_z80.c $(OUT)/z80.o $(OUT)/z80flags.o $(LDFLAGS)

flagtest-z80: $(FT)/flagtest_z80 $(FT)/flagtest.ihx $(FT)/flagtest.watch
	@test $(FT)/flagtest.raw -nt $(FT)/flagtest.ihx || { echo "flagtest-z80: MAME log older than the test ROM: make flagtest"; exit 2; }
	$(FT)/flagtest_z80 $(FT)/flagtest.ihx $(FT)/flagtest.watch $(FT)/flagtest_z80.raw $(FT_SECS)
	$(PYTHON) $(FT_GEN) checkraw $(FT)/flagtest.raw $(FT)/flagtest_z80.raw

# Diagnosis build (4.7, C23): always regenerated (FT_TEST selects the test)
FTD := $(FT)/diag
flagtest-diag: $(FT)/flagtest
	@test -n "$(FT_TEST)" || { echo "flagtest-diag: FT_TEST=<name> required"; exit 2; }
	$(PYTHON) $(FT_GEN) gen --out-dir $(FTD) --diag $(FT_TEST)
	$(call ft_asm,$(FTD))
	$(call ft_run,$(FTD))
	$(FT)/flagtest $(FT_TEST) > $(FTD)/$(FT_TEST).txt
	$(PYTHON) $(FT_GEN) checkdiag $(FTD)/flagtest.raw $(FTD)/$(FT_TEST).txt $(FT_TEST)

clean:
	rm -rf $(GDIR)
	rm -f $(OUT)/*.o $(OUT)/*.ev $(OUT)/ctest $(OUT)/cgtest $(FT)/flagtest $(FT)/flagtest_c.txt $(FT)/flagtest_z80 $(FT)/flagtest_z80.raw $(OUT)/galaga_machine.c $(OUT)/galaga_machine.h
