# Galaga C port (SPEC-cport.md C15). All paths are resolved from this file's
# directory, so it works from anywhere: make -C machine/galaga/c ctest
#
#   make ctest [SET=galagao] [INPUTS=play] [FRAMES=n | SECS=n]
#        run the core with trace/<inputs>.inputs; write build/<set>/c/<inputs>.ram;
#        seed RAM from the MAME reference build/<set>/trace/<inputs>.ram frame 0
#        when present, then compare with tooling/cport/ramcmp.py
#   make cport                            build objects only (default)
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

CORE_SRCS := core/bus.c core/sched.c core/inputs.c core/ramdump.c core/z80flags.c core/z80.c
HDRS := core/machine.h core/z80flags.h core/z80.h $(GEN_H)
CORE_OBJS := $(patsubst core/%.c,$(OUT)/%.o,$(CORE_SRCS))
GEN_OBJ := $(OUT)/galaga_machine.o
TEST_OBJ := $(OUT)/ctest.o

.DELETE_ON_ERROR:
.PHONY: all cport ctest flagtest flagtest-c flagtest-diag flagtest-z80 clean
all: cport

cport: $(CORE_OBJS) $(GEN_OBJ)

$(OUT):
	mkdir -p $@

$(GEN_H) $(GEN_C): $(GEN_SRC) $(MACHINE_PY) $(HW_INC) | $(OUT)
	$(PYTHON) $(GEN_SRC) --set $(SET) --out-dir $(OUT)

$(GEN_OBJ): $(GEN_C) $(GEN_H)
	$(CC) $(CFLAGS) -c -o $@ $(GEN_C)

$(OUT)/%.o: core/%.c $(HDRS) | $(OUT)
	$(CC) $(CFLAGS) -c -o $@ $<

$(TEST_OBJ): test/ctest.c $(HDRS) | $(OUT)
	$(CC) $(CFLAGS) -c -o $@ $<

$(OUT)/ctest: $(CORE_OBJS) $(GEN_OBJ) $(TEST_OBJ)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

# Run the core seeded with the MAME reference dump when it exists (plumbing
# check: frame 0 must match; with no execution the first divergence is frame 1),
# then compare. Scaffold (C18): a ramcmp difference is reported, not failing.
INPUTS ?= play
REF := $(abspath $(MACHINE_DIR)/ref)/$(SET)
SEED := $(abspath $(MACHINE_DIR)/build)/$(SET)/trace/$(INPUTS).ram
OUTFILE ?= $(OUT)/$(INPUTS).ram
EVENTS := $(OUT)/$(INPUTS).ev
INPUTS_SRC := $(MACHINE_DIR)/trace/$(INPUTS).inputs

$(EVENTS): $(INPUTS_SRC) $(GEN_SRC) | $(OUT)
	$(PYTHON) $(GEN_SRC) --inputs $< --out $@

ctest: $(OUT)/ctest $(EVENTS)
	$(OUT)/ctest --set $(SET) --ref $(REF) --inputs $(EVENTS) \
	  $(if $(wildcard $(SEED)),--seed $(SEED)) \
	  $(if $(FRAMES),--frames $(FRAMES)) \
	  $(if $(SECS),--secs $(SECS)) \
	  --out $(OUTFILE)
	@if [ -f $(SEED) ]; then $(PYTHON) $(TOOLING)/cport/ramcmp.py $(SEED) $(OUTFILE) \
	  || echo "ctest: differs from the MAME reference (expected in the scaffold, C18)"; \
	  else echo "ctest: no MAME reference $(SEED) (make ramdump INPUTS=$(INPUTS) CHECK=1)"; fi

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
	rm -f $(OUT)/*.o $(OUT)/*.ev $(OUT)/ctest $(FT)/flagtest $(FT)/flagtest_c.txt $(FT)/flagtest_z80 $(FT)/flagtest_z80.raw $(OUT)/galaga_machine.c $(OUT)/galaga_machine.h
