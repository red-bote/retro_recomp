# Galaga C port (SPEC-cport.md C15). All paths are resolved from this file's
# directory, so it works from anywhere: make -C machine/galaga/c ctest
#
#   make ctest [SET=galagao] [INPUTS=play] [FRAMES=n | SECS=n]
#        run the core with trace/<inputs>.inputs; write build/<set>/c/<inputs>.ram;
#        seed RAM from the MAME reference build/<set>/trace/<inputs>.ram frame 0
#        when present, then compare with tooling/cport/ramcmp.py
#   make cport                            build objects only (default)
#   make clean

MACHINE_DIR := $(abspath ..)
# Per-machine paths (repository root local.mk, C15)
-include $(MACHINE_DIR)/../../local.mk
export MACHINE_DIR
SET ?= galagao
OUT := $(abspath $(MACHINE_DIR)/build)/$(SET)/c
TOOLING := $(abspath $(MACHINE_DIR)/../../tooling)

PYTHON ?= python3 -I
CC ?= cc
CFLAGS ?= -std=c99 -O2 -DNDEBUG -Wall -Wextra -Icore -I$(OUT)
LDFLAGS ?=

GEN_H := $(OUT)/galaga_machine.h
GEN_C := $(OUT)/galaga_machine.c
GEN_SRC := $(TOOLING)/cport/machine_c.py
MACHINE_PY := $(MACHINE_DIR)/machine.py
HW_INC := $(MACHINE_DIR)/src/inc/hw.inc

CORE_SRCS := core/bus.c core/sched.c core/inputs.c core/ramdump.c
HDRS := core/machine.h $(GEN_H)
CORE_OBJS := $(patsubst core/%.c,$(OUT)/%.o,$(CORE_SRCS))
GEN_OBJ := $(OUT)/galaga_machine.o
TEST_OBJ := $(OUT)/ctest.o

.DELETE_ON_ERROR:
.PHONY: all cport ctest clean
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

clean:
	rm -f $(OUT)/*.o $(OUT)/*.ev $(OUT)/ctest $(OUT)/galaga_machine.c $(OUT)/galaga_machine.h
