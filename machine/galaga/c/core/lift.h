/* Lifted routines: structured C per routine with exact machine state (stage A),
 * run speculatively with an undo log (SPEC-cport.md 4.12, C44-C46).
 *
 * A lifted routine `void l_<label>(Z80 *z)` is entered with PC at its label
 * (after the call / rst / interrupt entry) and ends by executing its own
 * `ret` (L_RET), or by a tail jump to another lifted routine. Its effect equals
 * the generated code from the same entry up to that ret: registers incl. F
 * bits 3 / 5, R, WZ, SP, PC, icount and memory writes in order.
 *
 * Conventions in lifted code (`z` is the Z80):
 *   L_STEP(c, m1)   charge c cycles and m1 M1 fetches (R) for the basic block
 *                   that follows; in a run on the machine, icount <= 0 aborts
 *   L_RD(a) / L_WR(a, v) / L_RD16 / L_WR16 / L_PUSH / L_POP   memory and stack
 *   L_EX(c)         taken extra cycles of a conditional branch
 *   L_CALL(fn, ret) call / rst: push ret, run fn (the call's cycles belong to
 *                   the caller's L_STEP)
 *   L_TAIL(fn)      jp / jr to another lifted routine
 *   L_RET(at)       ret at address `at`: PRVPC, PC popped, WZ = PC
 *   L_LDIR(at)      ldir at address `at` (cycles and R per iteration)
 * Entry: any jump to the entry PC runs the routine from there to its ret at
 * call depth 0 (also a loop back to the entry, e.g. djnz rst18_fill).
 *
 * Machine run (lift_run, from the generated code at an entry PC): RAM / WSG
 * writes logged; abort on icount <= 0 after an L_STEP (the routine would not
 * finish within the timeslice), on any device access other than RAM, ROM, DSW
 * reads and WSG writes, on a write to a live return address of a nested call
 * (not a push), and on undo-log overflow; abort restores memory and
 * the Z80 and the generated code runs instead (C45). Write hooks (ctest
 * --watch) are replayed in order on completion.
 *
 * Test run (ltest, lift_set_test_mode): memory through the Z80 bus, no aborts.
 */
#ifndef GALAGA_CORE_LIFT_H
#define GALAGA_CORE_LIFT_H

#include "z80core.h"

typedef void (*LiftFn)(Z80 *z);

enum { LIFT_ABORT_SLICE, LIFT_ABORT_DEVICE, LIFT_ABORT_OTHER, LIFT_NABORT };

typedef struct {
    int cpu;
    uint16_t pc;                    /* entry address (cpuN_labels.h) */
    LiftFn fn;
    const char *name;
} LiftEntry;

/* Registry: c/lift/lift_table.c */
extern const LiftEntry galaga_lift[];
extern const unsigned galaga_nlift;

/* Counters per registry entry (machine runs) */
typedef struct {
    unsigned long done, aborted[LIFT_NABORT];
} LiftCount;
extern LiftCount galaga_lift_count[];

/* Called by the generated code through z80_lift_try (z80core.h) */
int lift_run(Z80 *z);
void lift_set_test_mode(int on);

/* Primitives used by the macros */
void lift_step_abort(Z80 *z);
uint8_t lift_rd(Z80 *z, uint16_t a);
void lift_wr(Z80 *z, uint16_t a, uint8_t v);
void lift_ldir(Z80 *z, uint16_t addr);
void lift_abort_other(Z80 *z);
extern int lift_test_mode;

static inline void lift_step(Z80 *z, int c, int m1)
{
    z80_r_add(z, m1);
    Z80_CC(z, c);
    if (z->icount <= 0 && !lift_test_mode)
        lift_step_abort(z);
}

static inline uint16_t lift_rd16(Z80 *z, uint16_t a)
{
    uint8_t lo = lift_rd(z, a);
    return (uint16_t)(lo | lift_rd(z, (uint16_t)(a + 1)) << 8);
}

static inline void lift_wr16(Z80 *z, uint16_t a, uint16_t v)
{
    lift_wr(z, a, (uint8_t)v);
    lift_wr(z, (uint16_t)(a + 1), (uint8_t)(v >> 8));
}

void lift_push(Z80 *z, uint16_t v);

static inline uint16_t lift_pop(Z80 *z)
{
    uint16_t v = lift_rd16(z, z->sp);
    z->sp = (uint16_t)(z->sp + 2);
    return v;
}

#define L_STEP(c, m1) lift_step(z, (c), (m1))
#define L_EX(c) Z80_CC(z, (c))          /* taken extra of a conditional branch: checked by the next L_STEP */
#define L_RD(a) lift_rd(z, (uint16_t)(a))
#define L_WR(a, v) lift_wr(z, (uint16_t)(a), (uint8_t)(v))
#define L_RD16(a) lift_rd16(z, (uint16_t)(a))
#define L_WR16(a, v) lift_wr16(z, (uint16_t)(a), (uint16_t)(v))
#define L_PUSH(v) lift_push(z, (uint16_t)(v))
#define L_POP() lift_pop(z)
/* call / rst: push the return address, run the lifted callee to its ret.
 * WZ is not tracked between instructions: every lifted routine ends with a
 * ret (WZ = PC); a routine that reads WZ (bit n,(hl)) sets it locally. */
#define L_CALL(fn, ret) do { lift_push(z, (uint16_t)(ret)); fn(z); } while (0)
#define L_TAIL(fn) fn(z)
/* ret at instruction address `at` (PRVPC) */
#define L_RET(at) do { z->prvpc = (uint16_t)(at); z->pc = lift_pop(z); z->wz = z->pc; } while (0)
#define L_LDIR(at) lift_ldir(z, (uint16_t)(at))

#define L_HL Z80_HL(z)
#define L_DE Z80_DE(z)
#define L_BC Z80_BC(z)
#define L_SETHL(v) Z80_SET16(z->h, z->l, (v))
#define L_SETDE(v) Z80_SET16(z->d, z->e, (v))
#define L_SETBC(v) Z80_SET16(z->b, z->c, (v))
#define L_EXDEHL() do { uint8_t t_ = z->d; z->d = z->h; z->h = t_; t_ = z->e; z->e = z->l; z->l = t_; } while (0)
#define L_ZF (z->f & Z80_ZF)
#define L_CF (z->f & Z80_CF)

/* Machine wiring: per-CPU entry index from the registry (lift.c) */
struct Machine;
void lift_attach(struct Machine *m);
void lift_detach(struct Machine *m, int cpu);   /* ctest --nolift */

#endif
