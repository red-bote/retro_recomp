# Galaga Z80 disassembly build. See SPEC.md section 5; shared rules in
# ../../tooling/machine.mk (dkong SPEC.md K5).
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

PRIMARY   := galagao
SECONDARY := galaga
COND      := REVB
CPUS      := cpu0 cpu1 cpu2
GFXINC    := src/inc/gfx.inc

include ../../tooling/machine.mk
