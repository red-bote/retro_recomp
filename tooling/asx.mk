# ASxxxx assembler/linker invocation (galaga SPEC.md D45). Included by
# tooling/machine.mk and by machine/galaga/c/Makefile (SPEC-cport.md C22, M1).
# The including Makefile includes local.mk first, so ASEZ80 / ASLINK from
# local.mk, environment or command line take precedence over the defaults.
#
# All asez80 / aslink invocations go through asx_obj / asx_ihx / asx_area.

ASEZ80  ?= /usr/local/bin/asez80
ASLINK  ?= /usr/local/bin/aslink

# Command-line form by major version, read from the assembler banner on first
# use. V05: output name is the first file argument, -b sets area bases. V06:
# output names by -o+<name> / -i+<name>, -a sets area bases (-b sets bank bases).
ASXV = $(eval ASXV := $(shell $(ASEZ80) 2>&1 | sed -n 's/^ASxxxx Assembler V0*\([0-9]*\)\..*/\1/p' | head -1))$(ASXV)
asx_check = $(if $(filter 5 6,$(ASXV)),,$(error ASxxxx version not recognized from $(ASEZ80) banner ('$(ASXV)'); supported: V05, V06 (SPEC.md D45)))
asx_obj = $(asx_check)$(if $(filter 6,$(ASXV)),-o+$(1),-o $(1))
asx_ihx = $(asx_check)$(if $(filter 6,$(ASXV)),-i+$(1),-i $(basename $(1)))
asx_area = $(if $(filter 6,$(ASXV)),-a,-b)
