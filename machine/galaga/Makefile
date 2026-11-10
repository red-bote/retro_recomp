# Galaga Z80 disassembly build. See SPEC.md section 5.
#
#   make [SET=galagao]   assemble, link per CPU, split to chips, build gfx/PROM
#                        chips from gfx/, verify SHA1 of all
#   make gen [BYTES=1]   regenerate src/$(SET) from ROM + hints (P1-P2 only);
#                        BYTES=1 adds opcode bytes to instruction comments
#   make coverage        code/data/unknown byte report
#   make refs            extract reference ROMs from $(ROMDIR) into ref/
#   make selftest        decoder vs. asez80 encoding test
#   make analyze CPU=cpu0 [ARGS=...]  P2 analysis report / listing
#   make mame            run MAME on the built ROMs
#   make gfxextract [FORCE=1]  one-time: gfx ROMs/PROMs -> gfx/ sheets + tables
#   make gfx             build + verify gfx/PROM chips only
#   make gfxinc          regenerate src/inc/gfx.inc from gfx/*.txt names
#   make gfxlint         sheet/metadata checks (tooling/gfx/SPEC.md)
#   make gfxsheet        rewrite sheet palettes/color sets from gfx/*.txt

SET     ?= galagao
ROMDIR  ?= $(HOME)/roms
ASEZ80  ?= /usr/local/bin/asez80
ASLINK  ?= /usr/local/bin/aslink
MAME    ?= mame
PYTHON  ?= python3 -I
TOOLS   ?= ../../tooling/z80
GFXTOOLS ?= ../../tooling/gfx

# Tools load ./machine.py via MACHINE_DIR; ROMDIR read by machine.py.
export MACHINE_DIR := $(CURDIR)
export ROMDIR

CPUS    := cpu0 cpu1 cpu2
SRC     := src/$(SET)
BLD     := build/$(SET)
ROMOUT  := $(BLD)/roms
INC     := $(sort $(wildcard src/inc/*.inc) src/inc/gfx.inc)

ROMTOOL := $(PYTHON) $(TOOLS)/romtool.py
GFXTOOL := $(PYTHON) $(GFXTOOLS)/gfxtool.py
GFXSRC  := $(wildcard gfx/*.png gfx/*.txt) machine.py $(wildcard $(GFXTOOLS)/*.py)

.PHONY: all verify roms gen coverage refs selftest analyze stage mameverify mame clean gfxextract gfx gfxinc gfxlint gfxsheet
# asez80 writes a .rel even when it reports errors; never keep it.
.DELETE_ON_ERROR:
.DEFAULT_GOAL := verify

# Per-CPU rules: objects from src/$(SET)/<cpu>/*.s, one aslink run per CPU.
define CPU_RULES
$(1)_SRCS := $$(wildcard $(SRC)/$(1)/*.s)
$(1)_OBJS := $$(patsubst $(SRC)/$(1)/%.s,$(BLD)/$(1)/%.rel,$$($(1)_SRCS))

# .include paths resolve against the assembler's working directory, so
# assemble from the source directory (src/<set>/<cpu>, 3 levels deep). The
# output path is relative ("../../../build/...") because ASxxxx rejects long
# file specs ("filspc to long").
$(BLD)/$(1)/%.rel: $(SRC)/$(1)/%.s $(INC)
	@mkdir -p $$(@D)
	cd $$(<D) && $(ASEZ80) -l -o -s -c -p -w ../../../$$(basename $$@) $$(<F)

# Link order follows machine.py chip order (area placement is by -b, not order).
$(BLD)/$(1)/$(1).ihx: $$($(1)_OBJS)
	$(ASLINK) -i -m -w $$(shell $(ROMTOOL) linkargs $(SET) $(1)) $$(basename $$@) \
		$$(foreach m,$$(shell $(ROMTOOL) modules $(SET) $(1)),$(BLD)/$(1)/$$(m).rel)
	@test -f $$@ || { f=$$$$(ls $(BLD)/$(1)/$(1).i* | head -1); mv $$$$f $$@; }

$(ROMOUT)/.$(1).stamp: $(BLD)/$(1)/$(1).ihx
	@mkdir -p $(ROMOUT)
	$(ROMTOOL) split $(SET) $(1) $$< $(ROMOUT)
	@touch $$@
endef
$(foreach c,$(CPUS),$(eval $(call CPU_RULES,$(c))))

roms: $(foreach c,$(CPUS),$(ROMOUT)/.$(c).stamp)

# Graphics and color PROM chips from gfx/ (SPEC.md D20; tooling/gfx/SPEC.md).
$(ROMOUT)/.gfx.stamp: $(GFXSRC)
	@mkdir -p $(ROMOUT)
	$(GFXTOOL) build $(SET) $(ROMOUT)
	@touch $@

verify: roms $(ROMOUT)/.gfx.stamp | ref/$(SET)
	$(ROMTOOL) verify $(SET) $(ROMOUT)
	$(GFXTOOL) verify $(SET) $(ROMOUT)

gfx: $(ROMOUT)/.gfx.stamp
	$(GFXTOOL) verify $(SET) $(ROMOUT)

# Graphics symbols (tooling/gfx/SPEC.md X10); modules depend on $(INC).
src/inc/gfx.inc: $(wildcard gfx/*.txt)
	$(GFXTOOL) inc

gfxinc: src/inc/gfx.inc

gfxlint:
	$(GFXTOOL) lint

gfxsheet:
	$(GFXTOOL) sheet

all: verify

ref/$(SET):
	$(ROMTOOL) extract $(SET)

refs:
	$(ROMTOOL) extract galagao
	$(ROMTOOL) extract galaga

gen: src/inc/gfx.inc | ref/$(SET)
	$(PYTHON) $(TOOLS)/gen.py $(SET) $(if $(BYTES),--bytes)

coverage: | ref/$(SET)
	$(PYTHON) $(TOOLS)/gen.py $(SET) --coverage

selftest:
	$(PYTHON) $(TOOLS)/selftest_dis.py

# make analyze CPU=cpu0 [ARGS="--list 0x1700 0x1720"]
CPU ?= cpu0
analyze: | ref/$(SET)
	$(PYTHON) $(TOOLS)/analyze.py $(SET) $(CPU) $(ARGS)

# MAME staging dir: built program and gfx/PROM chips + remaining files copied
# from the set and parent zips. ROMDIR is not on the rompath, so MAME cannot
# fall back to the original ROMs for built chips.
STAGE := $(BLD)/mame

stage: verify
	$(ROMTOOL) stage $(SET) $(ROMOUT) $(STAGE) $(shell $(GFXTOOL) chips $(SET))

mameverify: stage
	$(MAME) $(SET) -rompath $(STAGE) -verifyroms

mame: stage
	$(MAME) $(SET) -rompath $(STAGE) -window -skip_gameinfo

# One-time extraction (tooling/gfx/SPEC.md X12): refuses to overwrite gfx/
# unless FORCE=1.
gfxextract:
	$(PYTHON) $(GFXTOOLS)/gfxtool.py extract $(SET) $(if $(FORCE),--force)

clean:
	rm -rf build
