/* Z80 interpreter (SPEC-cport.md 4.8, C25-C28).
 *
 * Interim execution for CPUs without generated code and differential reference
 * for cgen.py output. Reference behavior: MAME 0.242 (C20). Flags from
 * z80flags.h (validated by the flag test, 4.7); exact R (C27); WZ tracked
 * (C28); cycle accounting as MAME's execute_run (cycle tables before the
 * instruction body, taken branch / repeat extras at the branch point; interrupt
 * acknowledge IM 0/1 13 T, IM 2 19 T, NMI 11 T, no R increment), so the
 * scheduler (sched.c) sees the same elapsed cycles at every bus access.
 *
 * Registers are 8-bit fields (IX / IY as halves) so generated code and the
 * helpers address them directly; 16-bit pairs through the Z80_* macros.
 */
#ifndef GALAGA_CORE_Z80_H
#define GALAGA_CORE_Z80_H

#include <stdint.h>

#define Z80_FALLBACK_PCS 8

typedef struct {
    uint8_t (*read)(void *user, uint16_t addr);            /* memory read (opcode fetch too) */
    void (*write)(void *user, uint16_t addr, uint8_t val);
    uint8_t (*in)(void *user, uint16_t port);
    void (*out)(void *user, uint16_t port, uint8_t val);
    void *user;
} Z80Bus;

typedef struct {
    uint8_t a, f, b, c, d, e, h, l;
    uint8_t a2, f2, b2, c2, d2, e2, h2, l2;    /* alternate set */
    uint8_t ixh, ixl, iyh, iyl;
    uint16_t sp, pc, wz;
    uint16_t prvpc;                            /* start of the last instruction */
    uint8_t i, r;                              /* r: bit 7 kept, bits 0-6 count M1 cycles */
    uint8_t iff1, iff2, im;
    uint8_t halted;
    uint8_t after_ei;                          /* EI: no interrupt before the next instruction */
    uint8_t irq;                               /* INT line level (1 = asserted) */
    uint8_t nmi_state;                         /* NMI line level */
    uint8_t nmi_pending;                       /* NMI rising edge latched */
    uint8_t irq_vector;                        /* data bus on acknowledge (0xFF: open bus) */
    int icount;                                /* cycles left in the current run (MAME m_icount) */
    uint32_t fallbacks;                        /* generated code: instructions run on the interpreter (C39) */
    uint8_t n_fallback_pc;
    uint16_t fallback_pc[Z80_FALLBACK_PCS];    /* first distinct fallback PCs */
    const uint16_t *lift_idx;                  /* lifted routine per entry PC (lift.c, C45); NULL: none */
    const Z80Bus *bus;
} Z80;

#define Z80_BC(z) ((uint16_t)((z)->b << 8 | (z)->c))
#define Z80_DE(z) ((uint16_t)((z)->d << 8 | (z)->e))
#define Z80_HL(z) ((uint16_t)((z)->h << 8 | (z)->l))
#define Z80_AF(z) ((uint16_t)((z)->a << 8 | (z)->f))
#define Z80_IX(z) ((uint16_t)((z)->ixh << 8 | (z)->ixl))
#define Z80_IY(z) ((uint16_t)((z)->iyh << 8 | (z)->iyl))

void z80_init_tables(void);                /* once; also initializes z80flags */
void z80_power_on(Z80 *z);                 /* device_start: all registers 0; keeps `bus` */
void z80_reset(Z80 *z);                    /* device_reset (reset line released) */
void z80_set_irq_line(Z80 *z, int state);  /* execute_set_input(IRQ0) */
void z80_set_nmi_line(Z80 *z, int state);  /* execute_set_input(NMI): edge */
void z80_execute(Z80 *z);                  /* execute_run: until icount <= 0 */
int z80_step(Z80 *z);                      /* one instruction (with any interrupt acknowledge); T-states */

#endif
