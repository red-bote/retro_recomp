/* Z80 core primitives shared by the interpreter (z80.c) and the generated code
 * (tooling/z80/cgen.py output), SPEC-cport.md 4.10 C38: MAME 0.242 cycle
 * tables, R, memory / stack / I/O access, block instruction bodies, and the
 * instruction-boundary steps (interrupt acknowledge, HALT). One implementation
 * of these rules for both execution forms.
 */
#ifndef GALAGA_CORE_Z80CORE_H
#define GALAGA_CORE_Z80CORE_H

#include "z80.h"
#include "z80flags.h"

/* MAME 0.242 cycle tables, defined in z80.c; cgen.py reads the same
 * definitions from z80.c to emit its cycle constants. */
extern const uint8_t z80_cc_op[256], z80_cc_cb[256], z80_cc_ed[256];
extern const uint8_t z80_cc_xy[256], z80_cc_xycb[256], z80_cc_ex[256];

#define Z80_CC(z, v) ((z)->icount -= (int)(v))
#define Z80_RD(z, a) ((z)->bus->read((z)->bus->user, (uint16_t)(a)))
#define Z80_WR(z, a, v) ((z)->bus->write((z)->bus->user, (uint16_t)(a), (uint8_t)(v)))
#define Z80_IN(z, p) ((z)->bus->in((z)->bus->user, (uint16_t)(p)))
#define Z80_OUT(z, p, v) ((z)->bus->out((z)->bus->user, (uint16_t)(p), (uint8_t)(v)))
#define Z80_SET16(hi, lo, v) do { uint16_t t16_ = (uint16_t)(v); (hi) = (uint8_t)(t16_ >> 8); (lo) = (uint8_t)t16_; } while (0)

/* R: bit 7 kept, bits 0-6 count M1 cycles (C27) */
static inline void z80_r_add(Z80 *z, int n)
{
    z->r = (uint8_t)((z->r & 0x80) | ((z->r + n) & 0x7F));
}

static inline uint16_t z80_rd16(Z80 *z, uint16_t a)
{
    return (uint16_t)(Z80_RD(z, a) | Z80_RD(z, (uint16_t)(a + 1)) << 8);
}

static inline void z80_wr16(Z80 *z, uint16_t a, uint16_t v)
{
    Z80_WR(z, a, v & 0xFF);
    Z80_WR(z, (uint16_t)(a + 1), v >> 8);
}

/* MAME 0.242 push: SP -= 2, then wm16 (low byte first) */
static inline void z80_push(Z80 *z, uint16_t v)
{
    z->sp = (uint16_t)(z->sp - 2);
    z80_wr16(z, z->sp, v);
}

static inline uint16_t z80_pop(Z80 *z)
{
    uint16_t v = z80_rd16(z, z->sp);
    z->sp = (uint16_t)(z->sp + 2);
    return v;
}

/* SLL (undocumented CB 30-37): shift left, 1 into bit 0 */
static inline uint8_t z80_sll(uint8_t v, uint8_t *f)
{
    uint8_t r = (uint8_t)((v << 1) | 1);
    *f = (uint8_t)(z80_SZP[r] | (v >> 7));
    return r;
}

/* One step of LDI / LDD (dir +1 / -1) */
static inline void z80_block_ld(Z80 *z, int dir)
{
    uint8_t io = Z80_RD(z, Z80_HL(z));
    uint16_t bc = (uint16_t)(Z80_BC(z) - 1);
    Z80_WR(z, Z80_DE(z), io);
    z80_ldi_flags(z->a, io, bc, &z->f);
    Z80_SET16(z->h, z->l, Z80_HL(z) + dir);
    Z80_SET16(z->d, z->e, Z80_DE(z) + dir);
    Z80_SET16(z->b, z->c, bc);
}

/* One step of CPI / CPD */
static inline void z80_block_cp(Z80 *z, int dir)
{
    uint8_t val = Z80_RD(z, Z80_HL(z));
    uint16_t bc = (uint16_t)(Z80_BC(z) - 1);
    z80_cpi_flags(z->a, val, bc, &z->f);
    z->wz = (uint16_t)(z->wz + dir);
    Z80_SET16(z->h, z->l, Z80_HL(z) + dir);
    Z80_SET16(z->b, z->c, bc);
}

/* Block I/O (not used by Galaga; MAME 0.242 formulas, unverified). */
static inline void z80_block_in(Z80 *z, int dir)
{
    uint8_t t = Z80_IN(z, Z80_BC(z));
    unsigned t2;
    z->wz = (uint16_t)(Z80_BC(z) + dir);
    z->b--;
    Z80_WR(z, Z80_HL(z), t);
    Z80_SET16(z->h, z->l, Z80_HL(z) + dir);
    z->f = z80_SZ[z->b];
    t2 = (unsigned)t + (uint8_t)(z->c + dir);
    if (t & Z80_SF) z->f |= Z80_NF;
    if (t2 & 0x100) z->f |= Z80_HF | Z80_CF;
    z->f |= z80_SZP[(uint8_t)((t2 & 7) ^ z->b)] & Z80_PF;
}

static inline void z80_block_out(Z80 *z, int dir)
{
    uint8_t t = Z80_RD(z, Z80_HL(z));
    unsigned t2;
    z->b--;
    z->wz = (uint16_t)(Z80_BC(z) + dir);
    Z80_OUT(z, Z80_BC(z), t);
    Z80_SET16(z->h, z->l, Z80_HL(z) + dir);
    z->f = z80_SZ[z->b];
    t2 = (unsigned)t + z->l;
    if (t & Z80_SF) z->f |= Z80_NF;
    if (t2 & 0x100) z->f |= Z80_HF | Z80_CF;
    z->f |= z80_SZP[(uint8_t)((t2 & 7) ^ z->b)] & Z80_PF;
}

/* Instruction boundary (MAME execute_run loop head): pending NMI / IRQ
 * acknowledge, EI delay, prvpc. Defined in z80.c. */
void z80_boundary(Z80 *z);

/* HALT state: the opcode fetch (R + 1) is replaced by a NOP (4 T) */
static inline void z80_halt_cycle(Z80 *z)
{
    z80_r_add(z, 1);
    Z80_CC(z, z80_cc_op[0x00]);
}

/* One instruction at PC on the interpreter (no boundary step); the generated
 * code's fallback for a PC outside its heads (C39). Defined in z80.c. */
void z80_exec_insn(Z80 *z);

/* Lifted routine at PC (lift.c, C45): 1 when it ran to its ret */
int lift_run(Z80 *z);
static inline int z80_lift_try(Z80 *z)
{
    return z->lift_idx && z->lift_idx[z->pc] && lift_run(z);
}

/* Fallback bookkeeping for generated code (C39) */
static inline void z80_note_fallback(Z80 *z)
{
    unsigned i;
    z->fallbacks++;
    for (i = 0; i < z->n_fallback_pc; i++)
        if (z->fallback_pc[i] == z->pc)
            return;
    if (z->n_fallback_pc < Z80_FALLBACK_PCS)
        z->fallback_pc[z->n_fallback_pc++] = z->pc;
}

#endif
