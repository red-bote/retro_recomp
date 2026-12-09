# Galaga Z80 disassembly build. See SPEC.md section 5.
#
#   make [SET=galagao|galaga]  assemble src/shared (REVB=0|1), link per CPU, split, build gfx/PROM
#                        chips from gfx/, verify SHA1 of all
#   make FIXSUM=1        recompute checksum adjust bytes (SPEC.md D34); strict SHA1 verify
#   make CUSTOM=1        customization build (SPEC.md D50): FIXSUM=1, SHA1 differences vs
#                        ref/ reported per chip, not failing; bad checksum or missing chip fails
#                        (a FIXSUM / CUSTOM change rebuilds the chips via $(ROMOUT)/.mode)
#   make gen [ADDR=1|BYTES=1]  regenerate src/shared (address / opcode comments only on request): port hints galagao -> galaga, generate both
#                        sets into build/gen/, merge with .if REVB (SPEC.md D25-D27);
#                        BYTES=1 adds opcode bytes to instruction comments
#   make coverage        code/data/unknown byte report
#   make refs            extract reference ROMs from $(ROMDIR) into ref/
#   make selftest        decoder vs. asez80 encoding test
#   make analyze CPU=cpu0 [ARGS=...]  P2 analysis report / listing
#   make mame            run MAME on the built ROMs
#   make trace WATCH=<topic> | tracecov   MAME runtime tracing (tooling/mame/SPEC-trace.md)
#   make gfxextract [FORCE=1]  one-time: gfx ROMs/PROMs -> assets/ sheets + tables
#   make gfx             build + verify gfx/PROM chips only
#   make gfxinc          regenerate src/inc/gfx.inc from assets/*.txt names
#   make gfxlint         sheet/metadata checks (tooling/gfx/SPEC.md)
#   make gfxsheet        rewrite sheet palettes/color sets from assets/*.txt

# Per-machine paths (ROMDIR, MAME, ASEZ80, ASLINK): optional, git-ignored
# ../../local.mk (template ../../local.mk.example). Environment and command
# line values take precedence when local.mk uses ?=.
-include ../../local.mk

SET     ?= galagao
ROMDIR  ?= $(HOME)/roms
ASEZ80  ?= /usr/local/bin/asez80
ASLINK  ?= /usr/local/bin/aslink
MAME    ?= mame
# Lowest MAME version verified with trace.lua (Lua API) and the sets; older
# versions fail mamecheck; newer ones not in MAME_VERIFIED pass with an untested
# warning (SPEC.md D44; CLAUDE.md Known environments)
MAME_MIN ?= 0.242
MAME_VERIFIED ?= 0.242 0.285
PYTHON  ?= python3 -I
TOOLS   ?= ../../tooling/z80
GFXTOOLS ?= ../../tooling/gfx
MAMETOOLS ?= ../../tooling/mame

# Tools load ./machine.py via MACHINE_DIR; ROMDIR read by machine.py;
# ASEZ80 read by selftest_dis.py.
export MACHINE_DIR := $(CURDIR)
export ROMDIR
export ASEZ80

# ASxxxx command-line form by major version (SPEC.md D45), read from the
# assembler banner on first use. V05: output name is the first file argument,
# -b sets area bases. V06: output names by -o+<name> / -i+<name>, -a sets area
# bases (-b sets bank bases).
ASXV = $(eval ASXV := $(shell $(ASEZ80) 2>&1 | sed -n 's/^ASxxxx Assembler V0*\([0-9]*\)\..*/\1/p' | head -1))$(ASXV)
asx_check = $(if $(filter 5 6,$(ASXV)),,$(error ASxxxx version not recognized from $(ASEZ80) banner ('$(ASXV)'); supported: V05, V06 (SPEC.md D45)))
asx_obj = $(asx_check)$(if $(filter 6,$(ASXV)),-o+$(1),-o $(1))
asx_ihx = $(asx_check)$(if $(filter 6,$(ASXV)),-i+$(1),-i $(basename $(1)))
asx_area = $(if $(filter 6,$(ASXV)),-a,-b)

CPUS    := cpu0 cpu1 cpu2
# Shared conditional source (SPEC.md D26); REVB selects the set.
SRC     := src/shared
REVB_galagao := 0
REVB_galaga  := 1
REVB    ?= $(REVB_$(SET))
GEN     := build/gen
# make gen ADDR=1: address comments; BYTES=1: address + opcode bytes (SPEC.md D32; not committed)
GENOPT  := $(if $(BYTES),--bytes,$(if $(ADDR),--addr))
BLD     := build/$(SET)
ROMOUT  := $(BLD)/roms
INC     := $(sort $(wildcard src/inc/*.inc) src/inc/gfx.inc)

# Customization build (SPEC.md D50): CUSTOM=1 implies FIXSUM=1 and report-mode verify.
FIXSUM  := $(if $(CUSTOM),1,$(FIXSUM))
VERIFYOPT := $(if $(CUSTOM),--report)
MODE    := FIXSUM=$(FIXSUM) CUSTOM=$(CUSTOM)

ROMTOOL := $(PYTHON) $(TOOLS)/romtool.py
XREFTOOL := $(PYTHON) $(TOOLS)/xref.py
GFXTOOL := $(PYTHON) $(GFXTOOLS)/gfxtool.py
GFXSRC  := $(wildcard assets/*.png assets/*.txt) machine.py $(wildcard $(GFXTOOLS)/*.py)

.PHONY: all verify roms gen coverage refs selftest analyze ramrefs stage mamecheck mameverify mame clean gfxextract gfx gfxinc gfxlint gfxsheet trace tracecov ramdump
# asez80 writes a .rel even when it reports errors; never keep it.
.DELETE_ON_ERROR:
.DEFAULT_GOAL := verify

# Per-CPU rules: objects from src/shared/<cpu>/*.s (assembled with REVB per SET), one aslink run per CPU.
define CPU_RULES
$(1)_SRCS := $$(wildcard $(SRC)/$(1)/*.s)
$(1)_OBJS := $$(patsubst $(SRC)/$(1)/%.s,$(BLD)/$(1)/%.rel,$$($(1)_SRCS))
# Cross-CPU symbols (SPEC.md D48): CPUs listed in machine.py XREF get xref.rel
# (c<N>_* == address from cpu<N>'s linked listings), linked after the modules.
$(1)_XDEPS := $$(shell $(XREFTOOL) deps $(1))
$(1)_XREL := $$(if $$($(1)_XDEPS),$(BLD)/$(1)/xref.rel)

# .include paths resolve against the assembler's working directory, so
# assemble from the source directory (src/shared/<cpu>, 3 levels deep). The
# output path is relative ("../../../build/...") because ASxxxx rejects long
# file specs ("filspc to long").
$(BLD)/$(1)/%.rel: $(SRC)/$(1)/%.s $(INC)
	@mkdir -p $$(@D)
	cd $$(<D) && $(ASEZ80) -i "REVB=$(REVB)" -l -s -c -p -w $$(call asx_obj,../../../$$(basename $$@)) $$(<F)

# Link order follows machine.py chip order (area placement is by -b / -a, not
# order). -u: listings with linked (absolute) addresses as
# build/<set>/<cpu>/*.rst (SPEC.md D32). Map file: <cpu>.map (V05), first
# module name .map (V06).
# Intel HEX: aslink may name it <cpu>.i86 (V05); the newest <cpu>.i* is moved to
# <cpu>.ihx after every link (an existing .ihx must not hide a new link, D49).
$(BLD)/$(1)/xref.s: $$($(1)_OBJS) $$(foreach d,$$($(1)_XDEPS),$(BLD)/$$(d)/$$(d).ihx)
	$(XREFTOOL) gen $(BLD) $(1) $$@ $$($(1)_OBJS)

$(BLD)/$(1)/xref.rel: $(BLD)/$(1)/xref.s
	cd $$(@D) && $(ASEZ80) -l -w $$(call asx_obj,xref) xref.s

$(BLD)/$(1)/$(1).ihx: $$($(1)_OBJS) $$($(1)_XREL)
	$(ASLINK) $$(call asx_ihx,$$@) -m -u -w $$(shell $(ROMTOOL) linkargs $(SET) $(1) $$(asx_area)) \
		$$(foreach m,$$(shell $(ROMTOOL) modules $(SET) $(1)),$(BLD)/$(1)/$$(m).rel) $$($(1)_XREL)
	@f=$$$$(ls -t $(BLD)/$(1)/$(1).i* | head -1); [ "$$$$f" = "$$@" ] || mv -f "$$$$f" $$@

$(ROMOUT)/.$(1).stamp: $(BLD)/$(1)/$(1).ihx $(ROMOUT)/.mode
	@mkdir -p $(ROMOUT)
	$(ROMTOOL) split $(SET) $(1) $$< $(ROMOUT)
	$(if $(FIXSUM),$(ROMTOOL) fixsum $(SET) $(ROMOUT) $(1))
	@touch $$@
endef
$(foreach c,$(CPUS),$(eval $(call CPU_RULES,$(c))))

roms: $(foreach c,$(CPUS),$(ROMOUT)/.$(c).stamp)

# Build mode file (SPEC.md D50): rewritten only when FIXSUM / CUSTOM change, so
# the chip stamps that depend on it rebuild on a mode switch.
$(ROMOUT)/.mode: FORCE
	@mkdir -p $(@D)
	@[ "$$(cat $@ 2>/dev/null)" = "$(MODE)" ] || echo "$(MODE)" > $@
.PHONY: FORCE
FORCE:

# Graphics and color PROM chips from assets/ (SPEC.md D20; tooling/gfx/SPEC.md).
$(ROMOUT)/.gfx.stamp: $(GFXSRC) $(ROMOUT)/.mode
	@mkdir -p $(ROMOUT)
	$(GFXTOOL) build $(SET) $(ROMOUT)
	@touch $@

verify: roms $(ROMOUT)/.gfx.stamp | ref/$(SET)
	$(ROMTOOL) verify $(SET) $(ROMOUT) $(VERIFYOPT)
	$(GFXTOOL) verify $(SET) $(ROMOUT) $(VERIFYOPT)

gfx: $(ROMOUT)/.gfx.stamp
	$(GFXTOOL) verify $(SET) $(ROMOUT) $(VERIFYOPT)

# Graphics symbols (tooling/gfx/SPEC.md X10); modules depend on $(INC).
src/inc/gfx.inc: $(wildcard assets/*.txt)
	$(GFXTOOL) inc

gfxinc: src/inc/gfx.inc

gfxlint:
	$(GFXTOOL) lint

gfxsheet:
	$(GFXTOOL) sheet

all: verify

ref/%:
	$(ROMTOOL) extract $*

refs:
	$(ROMTOOL) extract galagao
	$(ROMTOOL) extract galaga

gen: src/inc/gfx.inc | ref/galagao ref/galaga
	rm -rf $(GEN)				# module files may be renamed (SPEC.md D51)
	$(PYTHON) $(TOOLS)/porthints.py galagao galaga
	$(PYTHON) $(TOOLS)/gen.py galagao --out $(GEN)/galagao $(GENOPT)
	$(PYTHON) $(TOOLS)/gen.py galaga --labelmap galagao --out $(GEN)/galaga $(GENOPT)
	rm -rf src/shared.new
	$(PYTHON) $(TOOLS)/merge.py galagao galaga $(GEN)/galagao $(GEN)/galaga src/shared.new REVB
	rm -rf src/shared && mv src/shared.new src/shared

coverage: | ref/$(SET)
	$(PYTHON) $(TOOLS)/gen.py $(SET) --coverage

selftest:
	$(PYTHON) $(TOOLS)/selftest_dis.py

# make analyze CPU=cpu0 [ARGS="--list 0x1700 0x1720"]
CPU ?= cpu0
analyze: | ref/$(SET)
	$(PYTHON) $(TOOLS)/analyze.py $(SET) $(CPU) $(ARGS)

# make ramrefs RANGE="0x9200 0x92ff"   raw RAM references in src/shared (SPEC.md D41)
ramrefs:
	$(PYTHON) $(TOOLS)/ramrefs.py $(RANGE) --page

# MAME staging dir: built program and gfx/PROM chips + remaining files copied
# from the set and parent zips. ROMDIR is not on the rompath, so MAME cannot
# fall back to the original ROMs for built chips.
STAGE := $(BLD)/mame

stage: verify
	$(ROMTOOL) stage $(SET) $(ROMOUT) $(STAGE) $(shell $(GFXTOOL) chips $(SET))

# MAME binary check (SPEC.md D44): runnable, version >= MAME_MIN; warning if
# not in MAME_VERIFIED. Package
# or source build (CLAUDE.md Fresh environment); path by MAME (local.mk).
mamecheck:
	@v=$$($(MAME) -version 2>/dev/null | cut -d' ' -f1); \
	if [ -z "$$v" ]; then echo "MAME binary not found or not runnable: $(MAME); set MAME (environment, make MAME=<path>, or local.mk)" >&2; exit 1; fi; \
	c=$$(echo "$$v $(MAME_MIN)" | awk '{split($$1,a,"."); split($$2,b,"."); x=a[1]*1000+a[2]; y=b[1]*1000+b[2]; print (x<y)?"old":(x>y)?"new":"eq"}'); \
	if [ "$$c" = old ]; then echo "MAME $$v at $(MAME); $(MAME_MIN) or newer required (package if the distribution ships it, else source build: CLAUDE.md Fresh environment)" >&2; exit 1; fi; \
	case " $(MAME_VERIFIED) " in *" $$v "*) ;; *) echo "warning: MAME $$v at $(MAME) untested; verified: $(MAME_VERIFIED) (check trace logs are non-empty)" >&2;; esac

mameverify: stage mamecheck
	$(MAME) $(SET) -rompath $(STAGE) -verifyroms

mame: stage mamecheck
	$(MAME) $(SET) -rompath $(STAGE) -window -skip_gameinfo

# Runtime tracing (tooling/mame/SPEC-trace.md): headless MAME + trace.lua.
#   make trace WATCH=<topic> [SECS=n] [INP=file] [INPUTS=name]   trace/<topic>.watch -> build/<set>/trace/<topic>.log
#                                                  INPUTS: scripted inputs trace/<name>.inputs
#   make tracecov [SECS=n] [INP=file]              executed/read ROM vs. gen.py classification
SECS ?= 60
TRACEOPT = --secs $(SECS) --mame $(MAME) $(if $(INP),--inp $(INP)) $(if $(INPUTS),--inputs trace/$(INPUTS).inputs)
trace: stage mamecheck
	$(PYTHON) $(MAMETOOLS)/trace.py watch $(SET) trace/$(WATCH).watch $(TRACEOPT)

tracecov: stage mamecheck
	$(PYTHON) $(MAMETOOLS)/trace.py cov $(SET) $(TRACEOPT)

# C port reference: per-frame RAM snapshots (SPEC-cport.md C6; tooling/mame/SPEC-trace.md T12);
# CHECK=1: two MAME runs must give identical dumps (SPEC-cport.md CO1)
ramdump: stage mamecheck
	$(PYTHON) $(MAMETOOLS)/trace.py ramdump $(SET) $(TRACEOPT) $(if $(CHECK),--check)

# One-time extraction (tooling/gfx/SPEC.md X12): refuses to overwrite assets/
# unless FORCE=1.
gfxextract:
	$(PYTHON) $(GFXTOOLS)/gfxtool.py extract $(SET) $(if $(FORCE),--force)

clean:
	rm -rf build
