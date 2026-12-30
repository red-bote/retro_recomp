/* Z80 flag helpers (SPEC-cport.md 4.7, C19-C23).
 *
 * Reference: MAME 0.242 behavior as observed by `make flagtest` (C20). Flag bit
 * names follow MAME (SF ZF YF HF XF PF/VF NF CF). Each helper takes the operand
 * values and the incoming F where it matters, returns the result and writes F.
 * Context-free: the generated baseline (cgen.py) maps registers onto them.
 * Call z80flags_init() once before use (lookup tables).
 */
#ifndef GALAGA_CORE_Z80FLAGS_H
#define GALAGA_CORE_Z80FLAGS_H

#include <stdint.h>

#define Z80_CF 0x01
#define Z80_NF 0x02
#define Z80_PF 0x04
#define Z80_VF Z80_PF
#define Z80_XF 0x08
#define Z80_HF 0x10
#define Z80_YF 0x20
#define Z80_ZF 0x40
#define Z80_SF 0x80

extern uint8_t z80_SZ[256];       /* S, Z, bits 5/3 */
extern uint8_t z80_SZ_BIT[256];   /* S, Z, P/V for BIT (P/V = Z) */
extern uint8_t z80_SZP[256];      /* S, Z, bits 5/3, parity */
extern uint8_t z80_SZHV_inc[256]; /* INC r flags without C, indexed by result */
extern uint8_t z80_SZHV_dec[256]; /* DEC r flags without C, indexed by result */

void z80flags_init(void);

/* 8-bit ALU: A op v. */
static inline uint8_t z80_add8(uint8_t a, uint8_t v, uint8_t *f)
{
    unsigned r = (unsigned)a + v;
    *f = (uint8_t)(z80_SZ[r & 0xFF] | ((r >> 8) & Z80_CF) | ((a ^ r ^ v) & Z80_HF)
                   | (((v ^ a ^ 0x80) & (v ^ r) & 0x80) >> 5));
    return (uint8_t)r;
}

static inline uint8_t z80_adc8(uint8_t a, uint8_t v, uint8_t *f)
{
    unsigned c = *f & Z80_CF;
    unsigned r = (unsigned)a + v + c;
    *f = (uint8_t)(z80_SZ[r & 0xFF] | ((r >> 8) & Z80_CF) | ((a ^ r ^ v) & Z80_HF)
                   | (((v ^ a ^ 0x80) & (v ^ r) & 0x80) >> 5));
    return (uint8_t)r;
}

static inline uint8_t z80_sub8(uint8_t a, uint8_t v, uint8_t *f)
{
    unsigned r = (unsigned)a - v;
    *f = (uint8_t)(z80_SZ[r & 0xFF] | ((r >> 8) & Z80_CF) | Z80_NF | ((a ^ r ^ v) & Z80_HF)
                   | (((v ^ a) & (a ^ r) & 0x80) >> 5));
    return (uint8_t)r;
}

static inline uint8_t z80_sbc8(uint8_t a, uint8_t v, uint8_t *f)
{
    unsigned c = *f & Z80_CF;
    unsigned r = (unsigned)a - v - c;
    *f = (uint8_t)(z80_SZ[r & 0xFF] | ((r >> 8) & Z80_CF) | Z80_NF | ((a ^ r ^ v) & Z80_HF)
                   | (((v ^ a) & (a ^ r) & 0x80) >> 5));
    return (uint8_t)r;
}

/* CP: bits 5/3 from the operand, not the result. Returns A unchanged. */
static inline uint8_t z80_cp8(uint8_t a, uint8_t v, uint8_t *f)
{
    unsigned r = (unsigned)a - v;
    *f = (uint8_t)((z80_SZ[r & 0xFF] & ~(Z80_YF | Z80_XF)) | (v & (Z80_YF | Z80_XF))
                   | ((r >> 8) & Z80_CF) | Z80_NF | ((a ^ r ^ v) & Z80_HF)
                   | ((((v ^ a) & (a ^ r)) >> 5) & Z80_VF));
    return a;
}

static inline uint8_t z80_and8(uint8_t a, uint8_t v, uint8_t *f)
{
    a &= v;
    *f = (uint8_t)(z80_SZP[a] | Z80_HF);
    return a;
}

static inline uint8_t z80_or8(uint8_t a, uint8_t v, uint8_t *f)
{
    a |= v;
    *f = z80_SZP[a];
    return a;
}

static inline uint8_t z80_xor8(uint8_t a, uint8_t v, uint8_t *f)
{
    a ^= v;
    *f = z80_SZP[a];
    return a;
}

/* INC r / DEC r (8-bit): C preserved. */
static inline uint8_t z80_inc8(uint8_t v, uint8_t *f)
{
    v++;
    *f = (uint8_t)((*f & Z80_CF) | z80_SZHV_inc[v]);
    return v;
}

static inline uint8_t z80_dec8(uint8_t v, uint8_t *f)
{
    v--;
    *f = (uint8_t)((*f & Z80_CF) | z80_SZHV_dec[v]);
    return v;
}

/* Accumulator rotates: S, Z, P/V preserved. */
static inline uint8_t z80_rlca(uint8_t a, uint8_t *f)
{
    a = (uint8_t)((a << 1) | (a >> 7));
    *f = (uint8_t)((*f & (Z80_SF | Z80_ZF | Z80_PF)) | (a & (Z80_YF | Z80_XF | Z80_CF)));
    return a;
}

static inline uint8_t z80_rrca(uint8_t a, uint8_t *f)
{
    uint8_t c = a & Z80_CF;
    a = (uint8_t)((a >> 1) | (a << 7));
    *f = (uint8_t)((*f & (Z80_SF | Z80_ZF | Z80_PF)) | c | (a & (Z80_YF | Z80_XF)));
    return a;
}

static inline uint8_t z80_rla(uint8_t a, uint8_t *f)
{
    uint8_t r = (uint8_t)((a << 1) | (*f & Z80_CF));
    uint8_t c = (a & 0x80) ? Z80_CF : 0;
    *f = (uint8_t)((*f & (Z80_SF | Z80_ZF | Z80_PF)) | c | (r & (Z80_YF | Z80_XF)));
    return r;
}

static inline uint8_t z80_rra(uint8_t a, uint8_t *f)
{
    uint8_t r = (uint8_t)((a >> 1) | (*f << 7));
    uint8_t c = a & Z80_CF;
    *f = (uint8_t)((*f & (Z80_SF | Z80_ZF | Z80_PF)) | c | (r & (Z80_YF | Z80_XF)));
    return r;
}

/* CB rotates and shifts (any register or memory operand): F = SZP | C. */
static inline uint8_t z80_rlc(uint8_t v, uint8_t *f)
{
    uint8_t r = (uint8_t)((v << 1) | (v >> 7));
    *f = (uint8_t)(z80_SZP[r] | (v >> 7));
    return r;
}

static inline uint8_t z80_rrc(uint8_t v, uint8_t *f)
{
    uint8_t r = (uint8_t)((v >> 1) | (v << 7));
    *f = (uint8_t)(z80_SZP[r] | (v & Z80_CF));
    return r;
}

static inline uint8_t z80_rl(uint8_t v, uint8_t *f)
{
    uint8_t r = (uint8_t)((v << 1) | (*f & Z80_CF));
    *f = (uint8_t)(z80_SZP[r] | (v >> 7));
    return r;
}

static inline uint8_t z80_rr(uint8_t v, uint8_t *f)
{
    uint8_t r = (uint8_t)((v >> 1) | (*f << 7));
    *f = (uint8_t)(z80_SZP[r] | (v & Z80_CF));
    return r;
}

static inline uint8_t z80_sla(uint8_t v, uint8_t *f)
{
    uint8_t r = (uint8_t)(v << 1);
    *f = (uint8_t)(z80_SZP[r] | (v >> 7));
    return r;
}

static inline uint8_t z80_sra(uint8_t v, uint8_t *f)
{
    uint8_t r = (uint8_t)((v >> 1) | (v & 0x80));
    *f = (uint8_t)(z80_SZP[r] | (v & Z80_CF));
    return r;
}

static inline uint8_t z80_srl(uint8_t v, uint8_t *f)
{
    uint8_t r = (uint8_t)(v >> 1);
    *f = (uint8_t)(z80_SZP[r] | (v & Z80_CF));
    return r;
}

/* BIT n,r: bits 5/3 from the register value; C preserved. The (hl) and
 * (ix+d) forms take bits 5/3 from elsewhere (WZ, tests `wz`, next batch). */
static inline void z80_bit(int n, uint8_t v, uint8_t *f)
{
    *f = (uint8_t)((*f & Z80_CF) | Z80_HF | (z80_SZ_BIT[v & (1u << n)] & ~(Z80_YF | Z80_XF))
                   | (v & (Z80_YF | Z80_XF)));
}

/* BIT n,(hl) / BIT n,(ix+d): bits 5/3 from `yx` (WZ high byte for (hl), EA
 * high byte for (ix+d); test `wz`); C preserved. */
static inline void z80_bit_mem(int n, uint8_t v, uint8_t yx, uint8_t *f)
{
    *f = (uint8_t)((*f & Z80_CF) | Z80_HF | (z80_SZ_BIT[v & (1u << n)] & ~(Z80_YF | Z80_XF))
                   | (yx & (Z80_YF | Z80_XF)));
}

/* 16-bit arithmetic: ADD keeps S, Z, P/V; bits 5/3 and H from the high byte. */
static inline uint16_t z80_add16(uint16_t d, uint16_t s, uint8_t *f)
{
    uint32_t r = (uint32_t)d + s;
    *f = (uint8_t)((*f & (Z80_SF | Z80_ZF | Z80_VF)) | (((d ^ r ^ s) >> 8) & Z80_HF)
                   | ((r >> 16) & Z80_CF) | ((r >> 8) & (Z80_YF | Z80_XF)));
    return (uint16_t)r;
}

static inline uint16_t z80_adc16(uint16_t hl, uint16_t v, uint8_t *f)
{
    uint32_t r = (uint32_t)hl + v + (*f & Z80_CF);
    *f = (uint8_t)((((hl ^ r ^ v) >> 8) & Z80_HF) | ((r >> 16) & Z80_CF)
                   | ((r >> 8) & (Z80_SF | Z80_YF | Z80_XF)) | ((r & 0xFFFF) ? 0 : Z80_ZF)
                   | (((v ^ hl ^ 0x8000) & (v ^ r) & 0x8000) >> 13));
    return (uint16_t)r;
}

static inline uint16_t z80_sbc16(uint16_t hl, uint16_t v, uint8_t *f)
{
    uint32_t r = (uint32_t)hl - v - (*f & Z80_CF);
    *f = (uint8_t)((((hl ^ r ^ v) >> 8) & Z80_HF) | Z80_NF | ((r >> 16) & Z80_CF)
                   | ((r >> 8) & (Z80_SF | Z80_YF | Z80_XF)) | ((r & 0xFFFF) ? 0 : Z80_ZF)
                   | (((v ^ hl) & (hl ^ r) & 0x8000) >> 13));
    return (uint16_t)r;
}

/* RLD / RRD: *m is (HL); C preserved. */
static inline uint8_t z80_rld(uint8_t a, uint8_t *m, uint8_t *f)
{
    uint8_t n = *m;
    *m = (uint8_t)((n << 4) | (a & 0x0F));
    a = (uint8_t)((a & 0xF0) | (n >> 4));
    *f = (uint8_t)((*f & Z80_CF) | z80_SZP[a]);
    return a;
}

static inline uint8_t z80_rrd(uint8_t a, uint8_t *m, uint8_t *f)
{
    uint8_t n = *m;
    *m = (uint8_t)((n >> 4) | (a << 4));
    a = (uint8_t)((a & 0xF0) | (n & 0x0F));
    *f = (uint8_t)((*f & Z80_CF) | z80_SZP[a]);
    return a;
}

/* LDI / LDD flags: io = byte moved, bc = BC after the decrement; S, Z, C kept. */
static inline void z80_ldi_flags(uint8_t a, uint8_t io, uint16_t bc, uint8_t *f)
{
    uint8_t n = (uint8_t)(a + io);
    *f = (uint8_t)((*f & (Z80_SF | Z80_ZF | Z80_CF)) | ((n & 0x02) ? Z80_YF : 0) | ((n & 0x08) ? Z80_XF : 0)
                   | (bc ? Z80_VF : 0));
}

/* CPI / CPD flags: val = (HL), bc = BC after the decrement; C kept. */
static inline void z80_cpi_flags(uint8_t a, uint8_t val, uint16_t bc, uint8_t *f)
{
    uint8_t r = (uint8_t)(a - val);
    uint8_t nf = (uint8_t)((*f & Z80_CF) | (z80_SZ[r] & ~(Z80_YF | Z80_XF)) | ((a ^ val ^ r) & Z80_HF) | Z80_NF);
    if (nf & Z80_HF)
        r--;
    if (r & 0x02) nf |= Z80_YF;
    if (r & 0x08) nf |= Z80_XF;
    if (bc) nf |= Z80_VF;
    *f = nf;
}

static inline uint8_t z80_daa(uint8_t a, uint8_t *f)
{
    uint8_t r = a;
    if (*f & Z80_NF) {
        if ((*f & Z80_HF) || (a & 0x0F) > 9) r -= 6;
        if ((*f & Z80_CF) || a > 0x99) r -= 0x60;
    } else {
        if ((*f & Z80_HF) || (a & 0x0F) > 9) r += 6;
        if ((*f & Z80_CF) || a > 0x99) r += 0x60;
    }
    *f = (uint8_t)((*f & (Z80_CF | Z80_NF)) | (a > 0x99 ? Z80_CF : 0) | ((a ^ r) & Z80_HF) | z80_SZP[r]);
    return r;
}

static inline uint8_t z80_cpl(uint8_t a, uint8_t *f)
{
    a ^= 0xFF;
    *f = (uint8_t)((*f & (Z80_SF | Z80_ZF | Z80_PF | Z80_CF)) | Z80_HF | Z80_NF | (a & (Z80_YF | Z80_XF)));
    return a;
}

static inline uint8_t z80_neg(uint8_t a, uint8_t *f)
{
    return z80_sub8(0, a, f);
}

/* SCF / CCF: bits 5/3 = F | A (no Q latch; test `q` decides, next batch). */
static inline void z80_scf(uint8_t a, uint8_t *f)
{
    *f = (uint8_t)((*f & (Z80_SF | Z80_ZF | Z80_YF | Z80_XF | Z80_PF)) | Z80_CF | (a & (Z80_YF | Z80_XF)));
}

static inline void z80_ccf(uint8_t a, uint8_t *f)
{
    *f = (uint8_t)(((*f & (Z80_SF | Z80_ZF | Z80_YF | Z80_XF | Z80_PF | Z80_CF)) | ((*f & Z80_CF) << 4)
                    | (a & (Z80_YF | Z80_XF))) ^ Z80_CF);
}

#endif
