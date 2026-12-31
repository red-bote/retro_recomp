/* Speculative execution of lifted routines with undo (SPEC-cport.md 4.12 C45,
 * C50 exits, C51 LATCH_NMION).
 * Single-threaded: one lifted run at a time (the scheduler runs one CPU at a
 * time). */
#include <setjmp.h>
#include <string.h>

#include "lift.h"
#include "machine.h"

#define UNDO_MAX 4096

typedef struct {
    uint8_t *cell;                  /* storage written (NULL: write ignored) */
    uint8_t old;
    uint8_t hook;                   /* 1: a CPU write (write hook replay); 0: second cell of it */
    uint16_t addr;
    uint8_t val;
} Undo;

static struct {
    jmp_buf jb;
    Z80 saved;
    Undo undo[UNDO_MAX];
    int n;
    int reason;
    int active;
    int in_push;
    uint16_t entry_sp;      /* SP at entry: return addresses of nested calls lie in [SP, entry_sp) */
} L;

int lift_test_mode;
int lift_slices = 1;
int lift_steps, lift_depth;
void (*lift_trace)(Z80 *z, uint16_t at, int line);
LiftCount galaga_lift_count[256];

void lift_push(Z80 *z, uint16_t v)
{
    z->sp = (uint16_t)(z->sp - 2);
    L.in_push = 1;
    lift_wr(z, z->sp, (uint8_t)v);
    lift_wr(z, (uint16_t)(z->sp + 1), (uint8_t)(v >> 8));
    L.in_push = 0;
}

void lift_set_test_mode(int on)
{
    lift_test_mode = on;
}

static void lift_abort(int reason)
{
    L.reason = reason;
    longjmp(L.jb, 1);
}

int lift_test_call(Z80 *z, LiftFn fn, int *depth)
{
    lift_depth = 0;
    lift_steps = 0;
    if (setjmp(L.jb)) {
        *depth = lift_depth;
        return 0;
    }
    fn(z);
    return 1;
}

void lift_exit(Z80 *z, uint16_t at)
{
    z->pc = at;
    longjmp(L.jb, 2);
}

void lift_abort_other(Z80 *z)
{
    (void)z;
    if (!lift_test_mode)
        lift_abort(LIFT_ABORT_OTHER);
}

uint8_t lift_rd(Z80 *z, uint16_t a)
{
    const CpuCtx *c;
    uint8_t v;
    if (lift_test_mode)
        return Z80_RD(z, a);
    c = z->bus->user;
    if (bus_lift_read(c->m, c->cpu, a, &v) != 0)
        lift_abort(LIFT_ABORT_DEVICE);
    return v;
}

void lift_wr(Z80 *z, uint16_t a, uint8_t v)
{
    const CpuCtx *c;
    uint8_t *cell, *cell2;
    if (lift_test_mode) {
        Z80_WR(z, a, v);
        return;
    }
    c = z->bus->user;
    if (bus_lift_cell(c->m, c->cpu, a, &cell, &cell2) != 0)
        lift_abort(LIFT_ABORT_DEVICE);
    /* A write to a live return address (not a push) would redirect a ret the
     * lifted code treats as structured: outside the model */
    if (!L.in_push && (uint16_t)(a - z->sp) < (uint16_t)(L.entry_sp - z->sp))
        lift_abort(LIFT_ABORT_OTHER);
    if (L.n + 2 > UNDO_MAX)
        lift_abort(LIFT_ABORT_OTHER);
    L.undo[L.n].cell = cell;
    L.undo[L.n].old = cell ? *cell : 0;
    L.undo[L.n].hook = 1;
    L.undo[L.n].addr = a;
    L.undo[L.n].val = v;
    L.n++;
    if (cell2) {
        L.undo[L.n] = L.undo[L.n - 1];
        L.undo[L.n].cell = cell2;
        L.undo[L.n].old = *cell2;
        L.undo[L.n].hook = 0;
        L.n++;
    }
    bus_lift_store(c->m, c->cpu, a, v);
}

/* ldir at `addr`: one instruction per byte as the generated code (16 T, R + 2;
 * repeat + 5 T, WZ = addr + 1). A slice exit between iterations leaves PC =
 * addr with the registers of the repeat. */
void lift_ldir(Z80 *z, uint16_t addr)
{
    for (;;) {
        uint8_t io;
        uint16_t bc;
        lift_step(z, addr, z80_cc_ed[0xB0], 2, __LINE__);
        io = lift_rd(z, Z80_HL(z));
        bc = (uint16_t)(Z80_BC(z) - 1);
        lift_wr(z, Z80_DE(z), io);
        z80_ldi_flags(z->a, io, bc, &z->f);
        Z80_SET16(z->h, z->l, Z80_HL(z) + 1);
        Z80_SET16(z->d, z->e, Z80_DE(z) + 1);
        Z80_SET16(z->b, z->c, bc);
        if (bc == 0)
            break;
        z->wz = (uint16_t)(addr + 1);
        Z80_CC(z, z80_cc_ex[0xB0]);   /* repeat: checked by the next L_STEP */
    }
    z->pc = (uint16_t)(addr + 2);
}

int lift_run(Z80 *z)
{
    const CpuCtx *c = z->bus->user;
    unsigned idx = (unsigned)(z->lift_idx[z->pc] - 1);
    const LiftEntry *e = &galaga_lift[idx];
    Machine *m = c->m;
    int i;

    /* An interrupt would be taken at a later instruction boundary of the
     * routine (IRQ held with IFF1, or an NMI latched): not lifted */
    if (z->nmi_pending || (z->irq && z->iff1)) {
        galaga_lift_count[idx].aborted[LIFT_ABORT_OTHER]++;
        return 0;
    }
    L.saved = *z;
    L.entry_sp = z->sp;
    L.in_push = 0;
    L.n = 0;
    L.active = 1;
    lift_steps = 0;
    lift_depth = 0;
    switch (setjmp(L.jb)) {
    case 0:
        break;
    case 2:                         /* slice end at a block start (C50) */
        L.active = 0;
        if (lift_steps == 0) {      /* before the first block: nothing changed */
            galaga_lift_count[idx].deferred++;
            return 0;
        }
        if (m->write_hook)
            for (i = 0; i < L.n; i++)
                if (L.undo[i].hook)
                    m->write_hook(m, c->cpu, L.undo[i].addr, L.undo[i].val, m->write_hook_ctx);
        galaga_lift_count[idx].exited++;
        galaga_lift_count[idx].cycles += (unsigned long long)(L.saved.icount - z->icount);
        return 1;
    default:                        /* abort: undo */
        for (i = L.n - 1; i >= 0; i--)
            if (L.undo[i].cell)
                *L.undo[i].cell = L.undo[i].old;
        *z = L.saved;
        L.active = 0;
        galaga_lift_count[idx].aborted[L.reason]++;
        return 0;
    }
    e->fn(z);
    L.active = 0;
    if (m->write_hook)
        for (i = 0; i < L.n; i++)
            if (L.undo[i].hook)
                m->write_hook(m, c->cpu, L.undo[i].addr, L.undo[i].val, m->write_hook_ctx);
    galaga_lift_count[idx].done++;
    galaga_lift_count[idx].cycles += (unsigned long long)(L.saved.icount - z->icount);
    return 1;
}

void lift_attach(Machine *m)
{
    unsigned i;
    int c;
    memset(m->lift_idx, 0, sizeof(m->lift_idx));
    memset(galaga_lift_count, 0, sizeof(galaga_lift_count));
    for (i = 0; i < galaga_nlift && i < 255; i++)
        m->lift_idx[galaga_lift[i].cpu][galaga_lift[i].pc] = (uint16_t)(i + 1);
    for (c = 0; c < GALAGA_NCPU; c++)
        m->cpu[c].lift_idx = m->lift_idx[c];
}

void lift_detach(Machine *m, int cpu)
{
    m->cpu[cpu].lift_idx = NULL;
}
