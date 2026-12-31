/* Lifted routines: structured C per routine with exact machine state (stage A),
 * run speculatively with an undo log (SPEC-cport.md 4.12, C44-C46, C50).
 *
 * A lifted routine `void l_<label>(Z80 *z)` is entered with PC at its label
 * (after the call / rst / interrupt entry) and ends by executing its own
 * `ret` (L_RET), or by a tail jump to another lifted routine. Its effect equals
 * the generated code from the same entry up to that ret: registers incl. F
 * bits 3 / 5, R, WZ, SP, PC, icount and memory writes in order.
 *
 * Conventions in lifted code (`z` is the Z80):
 *   L_STEP(at, c, m1)  basic block at address `at`: c cycles, m1 M1 fetches
 *                   (R); first, if the block might not finish within the
 *                   timeslice (icount - c <= 0), the run exits at `at` (C50)
 *   L_RD(a) / L_WR(a, v) / L_RD16 / L_WR16 / L_PUSH / L_POP   memory and stack
 *   L_TAKEN(c, t)   jr cc / djnz taken (extra cycles, WZ = t); L_JP(t) other
 *                   jumps; L_EX(c) ret cc taken
 *   L_LDA / L_STA / L_LDDE / L_STDE / L_LD16 / L_ST16 / L_ADDHL   forms that set WZ
 *   L_CALL(fn, t, ret)  call / rst t: push ret, WZ = t, run fn (the call's
 *                   cycles belong to the caller's L_STEP)
 *   L_TAIL(fn, t)   jp / jr to another lifted routine; L_FALL(fn) fall-through
 *                   into one (WZ unchanged)
 *   L_SPIN(at, c, m1)  endless one-block loop (C52), O(1) per slice
 *   L_RETN(at)      retn (C53)
 *   L_RET(at)       ret at address `at`: PRVPC, PC popped, WZ = PC
 *   L_LDIR(at)      ldir at address `at` (cycles and R per iteration)
 * Entry: any jump to the entry PC runs the routine from there to its ret at
 * call depth 0 (also a loop back to the entry, e.g. djnz rst18_fill).
 *
 * Machine run (lift_run, from the generated code at an entry PC):
 * - exit at the slice end (C50): at a block start the Z80 fields, memory and
 *   the return addresses on the Z80 stack are the state of the generated code
 *   at that PC; PC = block address, the state is kept and the generated code
 *   continues from there. PRVPC is not that of the generated code there
 *   (D-4a-5; read only by ctest --watch, which runs without lifting). An exit before the first block changes nothing and
 *   lets the generated code execute the entry instruction.
 * - abort (C45 (b), undo): any device access other than RAM, ROM, DSW reads,
 *   WSG writes and LATCH_NMION writes (C51: latch byte and NMI mask undone), a write to a live return address of a nested call (not a
 *   push), undo-log overflow; memory and the Z80 are restored and the
 *   generated code runs from the entry.
 * RAM / WSG writes are logged; write hooks (ctest --watch) are replayed in
 * order when the run completes or exits.
 *
 * Test run (ltest, lift_set_test_mode): memory through the Z80 bus, no aborts;
 * slice exits only when lift_slices is set (lift_test_call).
 */
#ifndef GALAGA_CORE_LIFT_H
#define GALAGA_CORE_LIFT_H

#include "z80core.h"

typedef void (*LiftFn)(Z80 *z);

enum { LIFT_ABORT_DEVICE, LIFT_ABORT_OTHER, LIFT_NABORT };

typedef struct {
    int cpu;
    uint16_t pc;                    /* entry address (cpuN_labels.h) */
    LiftFn fn;
    const char *name;
    int noret;                      /* C52: never executes its final ret (ends by an exit only) */
} LiftEntry;

/* Registry: c/lift/lift_all.c */
extern const LiftEntry galaga_lift[];
extern const unsigned galaga_nlift;

/* Counters per registry entry (machine runs) */
typedef struct {
    unsigned long done;             /* ran to its ret */
    unsigned long exited;           /* exit at a block start inside the routine (C50) */
    unsigned long deferred;         /* exit before the first block: nothing done */
    unsigned long aborted[LIFT_NABORT];
    unsigned long long cycles;      /* cycles executed lifted (completed and exited runs) */
} LiftCount;
extern LiftCount galaga_lift_count[];

/* Called by the generated code through z80_lift_try (z80core.h) */
int lift_run(Z80 *z);
void lift_set_test_mode(int on);
/* ltest: run fn with slice exits per lift_slices; 1 when it ran to its ret,
 * 0 on an exit (PC = block address, *depth = nested lifted calls then open) */
int lift_test_call(Z80 *z, LiftFn fn, int *depth);
extern int lift_slices;                 /* slice exits on (machine runs: 1) */
extern void (*lift_trace)(Z80 *z, uint16_t at, int line);   /* ltest: every L_STEP */

/* Primitives used by the macros */
void lift_exit(Z80 *z, uint16_t at);
uint8_t lift_rd(Z80 *z, uint16_t a);
void lift_wr(Z80 *z, uint16_t a, uint8_t v);
void lift_ldir(Z80 *z, uint16_t addr);
void lift_abort_other(Z80 *z);
extern int lift_test_mode;
extern int lift_steps, lift_depth;

static inline void lift_step(Z80 *z, uint16_t at, int c, int m1, int line)
{
    if (z->icount - c <= 0 && lift_slices)
        lift_exit(z, at);
    if (lift_trace)
        lift_trace(z, at, line);
    lift_steps++;
    z80_r_add(z, m1);
    Z80_CC(z, c);
}

/* Endless one-block loop at `at` (C52, e.g. `idle: jr idle`): every
 * iteration up to the slice end, charged at once: k = ceil(icount / c)
 * iterations (cycles k * c, R + k * m1, WZ = at: the block ends with a jump to
 * itself), then the exit at `at` with icount <= 0, the state of the generated
 * code after its last iteration in the slice (D-4b-4). Requires slice exits
 * (machine runs); without them one iteration per call. */
static inline void lift_spin(Z80 *z, uint16_t at, int c, int m1, int line)
{
    long k;
    if (!lift_slices) {
        lift_step(z, at, c, m1, line);
        z->wz = at;
        return;
    }
    if (z->icount <= 0)
        lift_exit(z, at);           /* nothing charged: deferred */
    if (lift_trace)
        lift_trace(z, at, line);
    k = ((long)z->icount + c - 1) / c;
    lift_steps += (int)k;
    z80_r_add(z, (int)(k * m1 & 0x7F));
    Z80_CC(z, k * c);
    z->wz = at;
    lift_exit(z, at);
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

#define L_STEP(at, c, m1) lift_step(z, (uint16_t)(at), (c), (m1), __LINE__)
/* Branches. WZ is exact at every block start (C50: the generated code may
 * continue there): jr / jp / djnz taken, jp cc either way, call, rst set WZ =
 * target; ret sets WZ = PC. */
#define L_TAKEN(c, target) do { Z80_CC(z, (c)); z->wz = (uint16_t)(target); } while (0)  /* jr cc / djnz taken: extra cycles, WZ */
#define L_JP(target) (z->wz = (uint16_t)(target))   /* jr / jp (cycles in the block), jp cc either way */
#define L_EX(c) Z80_CC(z, (c))          /* ret cc taken: extra cycles (L_RET follows) */
/* Instruction forms with WZ effects (MAME 0.242) */
#define L_LDA(nn) do { z->a = lift_rd(z, (uint16_t)(nn)); z->wz = (uint16_t)((nn) + 1); } while (0)          /* ld a,(nn) */
#define L_STA(nn) do { lift_wr(z, (uint16_t)(nn), z->a); z->wz = (uint16_t)(z->a << 8 | (((nn) + 1) & 0xFF)); } while (0)  /* ld (nn),a */
#define L_LDDE() do { z->a = lift_rd(z, Z80_DE(z)); z->wz = (uint16_t)(Z80_DE(z) + 1); } while (0)    /* ld a,(de) */
#define L_STDE() do { lift_wr(z, Z80_DE(z), z->a); z->wz = (uint16_t)(z->a << 8 | ((Z80_DE(z) + 1) & 0xFF)); } while (0) /* ld (de),a */
#define L_LD16(nn) (z->wz = (uint16_t)((nn) + 1), lift_rd16(z, (uint16_t)(nn)))      /* ld rr,(nn): value */
#define L_ST16(nn, v) do { lift_wr16(z, (uint16_t)(nn), (uint16_t)(v)); z->wz = (uint16_t)((nn) + 1); } while (0) /* ld (nn),rr */
#define L_ADDHL(v) do { uint16_t d_ = Z80_HL(z); z->wz = (uint16_t)(d_ + 1); Z80_SET16(z->h, z->l, z80_add16(d_, (uint16_t)(v), &z->f)); } while (0)
#define L_RD(a) lift_rd(z, (uint16_t)(a))
#define L_WR(a, v) lift_wr(z, (uint16_t)(a), (uint8_t)(v))
#define L_RD16(a) lift_rd16(z, (uint16_t)(a))
#define L_WR16(a, v) lift_wr16(z, (uint16_t)(a), (uint16_t)(v))
#define L_PUSH(v) lift_push(z, (uint16_t)(v))
#define L_POP() lift_pop(z)
/* call / rst `target`: push the return address, WZ = target, run the lifted
 * callee to its ret. A ret that popped another address (SP reloaded, e.g.
 * sound_reset: ld sp,#STACK_CPU2; ret) leaves the structure: the state is that
 * after the ret, and the run exits at the popped PC (D-4b-2). */
#define L_CALL(fn, target, ret) do { lift_push(z, (uint16_t)(ret)); z->wz = (uint16_t)(target); lift_depth++; fn(z); lift_depth--; \
                                     if (z->pc != (uint16_t)(ret)) lift_exit(z, z->pc); } while (0)
/* jp / jr to another lifted routine (WZ = its address) */
#define L_TAIL(fn, target) do { z->wz = (uint16_t)(target); fn(z); } while (0)
/* fall-through into another lifted routine (no jump: WZ unchanged) */
#define L_FALL(fn) fn(z)
/* ret at instruction address `at` (PRVPC) */
#define L_RET(at) do { z->prvpc = (uint16_t)(at); z->pc = lift_pop(z); z->wz = z->pc; } while (0)
/* retn (C53): ret, IFF1 = IFF2 */
#define L_RETN(at) do { L_RET(at); z->iff1 = z->iff2; } while (0)
#define L_SPIN(at, c, m1) lift_spin(z, (uint16_t)(at), (c), (m1), __LINE__)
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
