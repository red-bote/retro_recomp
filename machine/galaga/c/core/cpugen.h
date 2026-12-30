/* Generated-code table (SPEC-cport.md 4.10 C41): one entry per CPU, defined
 * in build/<set>/c/gen/gen_cpus.c by tooling/z80/cgen.py. An entry with
 * execute == 0 has no generated code; the CPU runs on the interpreter. */
#ifndef GALAGA_CORE_CPUGEN_H
#define GALAGA_CORE_CPUGEN_H

#include "z80.h"

typedef struct {
    void (*execute)(Z80 *z);        /* execute_run contract (C38) */
    int (*exec_insn)(Z80 *z);       /* one instruction at PC; 0: not a head */
    const uint16_t *heads;          /* instruction heads (cgtest, C40) */
    unsigned nheads;
} CpuGen;

extern const CpuGen galaga_cpugen[3];   /* GALAGA_NCPU */

#endif
