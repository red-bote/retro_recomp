/* Z80 interpreter (SPEC-cport.md 4.8, C25-C28). Reference: MAME 0.242.
 *
 * Decoding by the opcode fields x = op >> 6, y = (op >> 3) & 7, z = op & 7,
 * p = y >> 1, q = y & 1. DD / FD select IX / IY for HL, H, L and (HL) -> (IX+d);
 * an instruction with an (IX+d) operand keeps H and L as real registers.
 *
 * Cycle accounting as MAME 0.242 z80.cpp (3b, C31): `icount` is decremented by
 * the cycle-table entry before the instruction body (cc_op at dispatch, cc_xy /
 * cc_cb / cc_ed / cc_xycb after a prefix) and by cc_ex at the branch point of a
 * taken jr / djnz / call / ret / block repeat, so a bus access sees the same
 * elapsed cycle count as in MAME (scheduler local time, SPEC-cport.md 4.9).
 * Interrupt acknowledge pushes before its cycles are counted. Block I/O flags
 * are not used by Galaga (4.7 scope) and remain unverified.
 */
#include "z80.h"
#include "z80flags.h"

/* MAME 0.242 cycle tables (cc_op, cc_cb, cc_ed, cc_xy, cc_xycb, cc_ex). */
static const uint8_t cc_op[256] = {
	4,10, 7, 6, 4, 4, 7, 4, 4,11, 7, 6, 4, 4, 7, 4,
	8,10, 7, 6, 4, 4, 7, 4,12,11, 7, 6, 4, 4, 7, 4,
	7,10,16, 6, 4, 4, 7, 4, 7,11,16, 6, 4, 4, 7, 4,
	7,10,13, 6,11,11,10, 4, 7,11,13, 6, 4, 4, 7, 4,
	4, 4, 4, 4, 4, 4, 7, 4, 4, 4, 4, 4, 4, 4, 7, 4,
	4, 4, 4, 4, 4, 4, 7, 4, 4, 4, 4, 4, 4, 4, 7, 4,
	4, 4, 4, 4, 4, 4, 7, 4, 4, 4, 4, 4, 4, 4, 7, 4,
	7, 7, 7, 7, 7, 7, 4, 7, 4, 4, 4, 4, 4, 4, 7, 4,
	4, 4, 4, 4, 4, 4, 7, 4, 4, 4, 4, 4, 4, 4, 7, 4,
	4, 4, 4, 4, 4, 4, 7, 4, 4, 4, 4, 4, 4, 4, 7, 4,
	4, 4, 4, 4, 4, 4, 7, 4, 4, 4, 4, 4, 4, 4, 7, 4,
	4, 4, 4, 4, 4, 4, 7, 4, 4, 4, 4, 4, 4, 4, 7, 4,
	5,10,10,10,10,11, 7,11, 5,10,10, 0,10,17, 7,11, 
	5,10,10,11,10,11, 7,11, 5, 4,10,11,10, 0, 7,11, 
	5,10,10,19,10,11, 7,11, 5, 4,10, 4,10, 0, 7,11, 
	5,10,10, 4,10,11, 7,11, 5, 6,10, 4,10, 0, 7,11  
};

static const uint8_t cc_cb[256] = {
	8, 8, 8, 8, 8, 8,15, 8, 8, 8, 8, 8, 8, 8,15, 8,
	8, 8, 8, 8, 8, 8,15, 8, 8, 8, 8, 8, 8, 8,15, 8,
	8, 8, 8, 8, 8, 8,15, 8, 8, 8, 8, 8, 8, 8,15, 8,
	8, 8, 8, 8, 8, 8,15, 8, 8, 8, 8, 8, 8, 8,15, 8,
	8, 8, 8, 8, 8, 8,12, 8, 8, 8, 8, 8, 8, 8,12, 8,
	8, 8, 8, 8, 8, 8,12, 8, 8, 8, 8, 8, 8, 8,12, 8,
	8, 8, 8, 8, 8, 8,12, 8, 8, 8, 8, 8, 8, 8,12, 8,
	8, 8, 8, 8, 8, 8,12, 8, 8, 8, 8, 8, 8, 8,12, 8,
	8, 8, 8, 8, 8, 8,15, 8, 8, 8, 8, 8, 8, 8,15, 8,
	8, 8, 8, 8, 8, 8,15, 8, 8, 8, 8, 8, 8, 8,15, 8,
	8, 8, 8, 8, 8, 8,15, 8, 8, 8, 8, 8, 8, 8,15, 8,
	8, 8, 8, 8, 8, 8,15, 8, 8, 8, 8, 8, 8, 8,15, 8,
	8, 8, 8, 8, 8, 8,15, 8, 8, 8, 8, 8, 8, 8,15, 8,
	8, 8, 8, 8, 8, 8,15, 8, 8, 8, 8, 8, 8, 8,15, 8,
	8, 8, 8, 8, 8, 8,15, 8, 8, 8, 8, 8, 8, 8,15, 8,
	8, 8, 8, 8, 8, 8,15, 8, 8, 8, 8, 8, 8, 8,15, 8
};

static const uint8_t cc_ed[256] = {
	8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8,
	8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8,
	8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8,
	8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8,
	12,12,15,20,8,14, 8, 9,12,12,15,20, 8,14, 8, 9,
	12,12,15,20,8,14, 8, 9,12,12,15,20, 8,14, 8, 9,
	12,12,15,20,8,14, 8,18,12,12,15,20, 8,14, 8,18,
	12,12,15,20,8,14, 8, 8,12,12,15,20, 8,14, 8, 8,
	8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8,
	8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8,
	16,16,16,16,8, 8, 8, 8,16,16,16,16, 8, 8, 8, 8,
	16,16,16,16,8, 8, 8, 8,16,16,16,16, 8, 8, 8, 8,
	8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8,
	8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8,
	8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8,
	8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8
};

static const uint8_t cc_xy[256] = {
	4+4,10+4, 7+4, 6+4, 4+4, 4+4, 7+4, 4+4, 4+4,11+4, 7+4, 6+4, 4+4, 4+4, 7+4, 4+4,
	8+4,10+4, 7+4, 6+4, 4+4, 4+4, 7+4, 4+4,12+4,11+4, 7+4, 6+4, 4+4, 4+4, 7+4, 4+4,
	7+4,10+4,16+4, 6+4, 4+4, 4+4, 7+4, 4+4, 7+4,11+4,16+4, 6+4, 4+4, 4+4, 7+4, 4+4,
	7+4,10+4,13+4, 6+4,23  ,23  ,19  , 4+4, 7+4,11+4,13+4, 6+4, 4+4, 4+4, 7+4, 4+4,
	4+4, 4+4, 4+4, 4+4, 4+4, 4+4,19  , 4+4, 4+4, 4+4, 4+4, 4+4, 4+4, 4+4,19  , 4+4,
	4+4, 4+4, 4+4, 4+4, 4+4, 4+4,19  , 4+4, 4+4, 4+4, 4+4, 4+4, 4+4, 4+4,19  , 4+4,
	4+4, 4+4, 4+4, 4+4, 4+4, 4+4,19  , 4+4, 4+4, 4+4, 4+4, 4+4, 4+4, 4+4,19  , 4+4,
	19 ,19  ,19  ,19  ,19  ,19  , 4+4,19  , 4+4, 4+4, 4+4, 4+4, 4+4, 4+4,19  , 4+4,
	4+4, 4+4, 4+4, 4+4, 4+4, 4+4,19  , 4+4, 4+4, 4+4, 4+4, 4+4, 4+4, 4+4,19  , 4+4,
	4+4, 4+4, 4+4, 4+4, 4+4, 4+4,19  , 4+4, 4+4, 4+4, 4+4, 4+4, 4+4, 4+4,19  , 4+4,
	4+4, 4+4, 4+4, 4+4, 4+4, 4+4,19  , 4+4, 4+4, 4+4, 4+4, 4+4, 4+4, 4+4,19  , 4+4,
	4+4, 4+4, 4+4, 4+4, 4+4, 4+4,19  , 4+4, 4+4, 4+4, 4+4, 4+4, 4+4, 4+4,19  , 4+4,
	5+4,10+4,10+4,10+4,10+4,11+4, 7+4,11+4, 5+4,10+4,10+4, 0  ,10+4,17+4, 7+4,11+4, 
	5+4,10+4,10+4,11+4,10+4,11+4, 7+4,11+4, 5+4, 4+4,10+4,11+4,10+4, 4  , 7+4,11+4, 
	5+4,10+4,10+4,19+4,10+4,11+4, 7+4,11+4, 5+4, 4+4,10+4, 4+4,10+4, 4  , 7+4,11+4, 
	5+4,10+4,10+4, 4+4,10+4,11+4, 7+4,11+4, 5+4, 6+4,10+4, 4+4,10+4, 4  , 7+4,11+4  
};

static const uint8_t cc_xycb[256] = {
	23,23,23,23,23,23,23,23,23,23,23,23,23,23,23,23,
	23,23,23,23,23,23,23,23,23,23,23,23,23,23,23,23,
	23,23,23,23,23,23,23,23,23,23,23,23,23,23,23,23,
	23,23,23,23,23,23,23,23,23,23,23,23,23,23,23,23,
	20,20,20,20,20,20,20,20,20,20,20,20,20,20,20,20,
	20,20,20,20,20,20,20,20,20,20,20,20,20,20,20,20,
	20,20,20,20,20,20,20,20,20,20,20,20,20,20,20,20,
	20,20,20,20,20,20,20,20,20,20,20,20,20,20,20,20,
	23,23,23,23,23,23,23,23,23,23,23,23,23,23,23,23,
	23,23,23,23,23,23,23,23,23,23,23,23,23,23,23,23,
	23,23,23,23,23,23,23,23,23,23,23,23,23,23,23,23,
	23,23,23,23,23,23,23,23,23,23,23,23,23,23,23,23,
	23,23,23,23,23,23,23,23,23,23,23,23,23,23,23,23,
	23,23,23,23,23,23,23,23,23,23,23,23,23,23,23,23,
	23,23,23,23,23,23,23,23,23,23,23,23,23,23,23,23,
	23,23,23,23,23,23,23,23,23,23,23,23,23,23,23,23
};

static const uint8_t cc_ex[256] = {
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 
	5, 0, 0, 0, 0, 0, 0, 0, 5, 0, 0, 0, 0, 0, 0, 0, 
	5, 0, 0, 0, 0, 0, 0, 0, 5, 0, 0, 0, 0, 0, 0, 0, 
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	5, 5, 5, 5, 0, 0, 0, 0, 5, 5, 5, 5, 0, 0, 0, 0, 
	6, 0, 0, 0, 7, 0, 0, 2, 6, 0, 0, 0, 7, 0, 0, 2,
	6, 0, 0, 0, 7, 0, 0, 2, 6, 0, 0, 0, 7, 0, 0, 2,
	6, 0, 0, 0, 7, 0, 0, 2, 6, 0, 0, 0, 7, 0, 0, 2,
	6, 0, 0, 0, 7, 0, 0, 2, 6, 0, 0, 0, 7, 0, 0, 2
};

#define CC(v) (z->icount -= (int)(v))


#define RD(a) z->bus->read(z->bus->user, (uint16_t)(a))
#define WR(a, v) z->bus->write(z->bus->user, (uint16_t)(a), (uint8_t)(v))

static void r_inc(Z80 *z)
{
    z->r = (uint8_t)((z->r & 0x80) | ((z->r + 1) & 0x7F));
}

static uint8_t fetch_m1(Z80 *z)
{
    r_inc(z);
    return RD(z->pc++);
}

static uint8_t arg8(Z80 *z)
{
    return RD(z->pc++);
}

static uint16_t arg16(Z80 *z)
{
    uint8_t lo = RD(z->pc++);
    return (uint16_t)(lo | RD(z->pc++) << 8);
}

static uint16_t rd16(Z80 *z, uint16_t a)
{
    return (uint16_t)(RD(a) | RD((uint16_t)(a + 1)) << 8);
}

static void wr16(Z80 *z, uint16_t a, uint16_t v)
{
    WR(a, v & 0xFF);
    WR((uint16_t)(a + 1), v >> 8);
}

/* MAME 0.242 push: SP -= 2, then wm16 (low byte first) */
static void push(Z80 *z, uint16_t v)
{
    z->sp = (uint16_t)(z->sp - 2);
    wr16(z, z->sp, v);
}

static uint16_t pop(Z80 *z)
{
    uint16_t v = rd16(z, z->sp);
    z->sp = (uint16_t)(z->sp + 2);
    return v;
}

/* Index context: HL or IX or IY. */
typedef struct {
    uint8_t *h, *l;
    int xy;            /* 0 HL, 1 IX, 2 IY */
} Idx;

static uint16_t idx_get(const Idx *x)
{
    return (uint16_t)(*x->h << 8 | *x->l);
}

static void idx_set(const Idx *x, uint16_t v)
{
    *x->h = (uint8_t)(v >> 8);
    *x->l = (uint8_t)v;
}

static uint16_t rp_get(Z80 *z, const Idx *x, int p)
{
    switch (p) {
    case 0: return Z80_BC(z);
    case 1: return Z80_DE(z);
    case 2: return idx_get(x);
    default: return z->sp;
    }
}

static void rp_set(Z80 *z, const Idx *x, int p, uint16_t v)
{
    switch (p) {
    case 0: z->b = (uint8_t)(v >> 8); z->c = (uint8_t)v; break;
    case 1: z->d = (uint8_t)(v >> 8); z->e = (uint8_t)v; break;
    case 2: idx_set(x, v); break;
    default: z->sp = v; break;
    }
}

static uint16_t rp2_get(Z80 *z, const Idx *x, int p)
{
    return p == 3 ? Z80_AF(z) : rp_get(z, x, p);
}

static void rp2_set(Z80 *z, const Idx *x, int p, uint16_t v)
{
    if (p == 3) {
        z->a = (uint8_t)(v >> 8);
        z->f = (uint8_t)v;
    } else {
        rp_set(z, x, p, v);
    }
}

/* 8-bit register by index (6 = memory, handled by the caller); `hl_real`
 * forces H/L (instructions with an (IX+d) operand). */
static uint8_t *r8(Z80 *z, const Idx *x, int i, int hl_real)
{
    switch (i) {
    case 0: return &z->b;
    case 1: return &z->c;
    case 2: return &z->d;
    case 3: return &z->e;
    case 4: return hl_real ? &z->h : x->h;
    case 5: return hl_real ? &z->l : x->l;
    default: return &z->a;
    }
}

/* Effective address of (HL) / (IX+d): fetches d in index mode; WZ = EA for (IX+d). */
static uint16_t mem_ea(Z80 *z, const Idx *x)
{
    if (!x->xy)
        return Z80_HL(z);
    {
        int8_t d = (int8_t)arg8(z);
        uint16_t ea = (uint16_t)(idx_get(x) + d);
        z->wz = ea;
        return ea;
    }
}

static int cond(Z80 *z, int y)
{
    switch (y) {
    case 0: return !(z->f & Z80_ZF);
    case 1: return (z->f & Z80_ZF) != 0;
    case 2: return !(z->f & Z80_CF);
    case 3: return (z->f & Z80_CF) != 0;
    case 4: return !(z->f & Z80_PF);
    case 5: return (z->f & Z80_PF) != 0;
    case 6: return !(z->f & Z80_SF);
    default: return (z->f & Z80_SF) != 0;
    }
}

static void alu(Z80 *z, int y, uint8_t v)
{
    switch (y) {
    case 0: z->a = z80_add8(z->a, v, &z->f); break;
    case 1: z->a = z80_adc8(z->a, v, &z->f); break;
    case 2: z->a = z80_sub8(z->a, v, &z->f); break;
    case 3: z->a = z80_sbc8(z->a, v, &z->f); break;
    case 4: z->a = z80_and8(z->a, v, &z->f); break;
    case 5: z->a = z80_xor8(z->a, v, &z->f); break;
    case 6: z->a = z80_or8(z->a, v, &z->f); break;
    default: (void)z80_cp8(z->a, v, &z->f); break;
    }
}

static uint8_t rot(Z80 *z, int y, uint8_t v)
{
    switch (y) {
    case 0: return z80_rlc(v, &z->f);
    case 1: return z80_rrc(v, &z->f);
    case 2: return z80_rl(v, &z->f);
    case 3: return z80_rr(v, &z->f);
    case 4: return z80_sla(v, &z->f);
    case 5: return z80_sra(v, &z->f);
    case 6: {                                    /* SLL (undocumented): shift in 1 */
        uint8_t r = (uint8_t)((v << 1) | 1);
        z->f = (uint8_t)(z80_SZP[r] | (v >> 7));
        return r;
    }
    default: return z80_srl(v, &z->f);
    }
}

/* CB prefix. In index mode `ea` is (IX+d) (already fetched) and the result is
 * also copied to register z unless z == 6 (undocumented). */
static void exec_cb(Z80 *z, const Idx *x, uint16_t ea)
{
    uint8_t op = x->xy ? arg8(z) : fetch_m1(z);
    int cx = op >> 6, y = (op >> 3) & 7, zz = op & 7;
    int mem;
    uint16_t a;
    uint8_t v, r;

    CC(x->xy ? cc_xycb[op] : cc_cb[op]);
    mem = x->xy || zz == 6;
    a = x->xy ? ea : Z80_HL(z);
    v = mem ? RD(a) : *r8(z, x, zz, 1);

    if (cx == 1) {                               /* BIT */
        if (x->xy)
            z80_bit_mem(y, v, (uint8_t)(ea >> 8), &z->f);
        else if (zz == 6)
            z80_bit_mem(y, v, (uint8_t)(z->wz >> 8), &z->f);
        else
            z80_bit(y, v, &z->f);
        return;
    }
    if (cx == 0)
        r = rot(z, y, v);
    else if (cx == 2)
        r = (uint8_t)(v & ~(1u << y));
    else
        r = (uint8_t)(v | (1u << y));
    if (mem) {
        WR(a, r);
        if (x->xy && zz != 6)
            *r8(z, x, zz, 1) = r;
    } else {
        *r8(z, x, zz, 1) = r;
    }
}

static void block_ld(Z80 *z, int dir)
{
    uint8_t io = RD(Z80_HL(z));
    uint16_t bc = (uint16_t)(Z80_BC(z) - 1);
    WR(Z80_DE(z), io);
    z80_ldi_flags(z->a, io, bc, &z->f);
    {
        uint16_t hl = (uint16_t)(Z80_HL(z) + dir), de = (uint16_t)(Z80_DE(z) + dir);
        z->h = (uint8_t)(hl >> 8); z->l = (uint8_t)hl;
        z->d = (uint8_t)(de >> 8); z->e = (uint8_t)de;
    }
    z->b = (uint8_t)(bc >> 8); z->c = (uint8_t)bc;
}

static void block_cp(Z80 *z, int dir)
{
    uint8_t val = RD(Z80_HL(z));
    uint16_t bc = (uint16_t)(Z80_BC(z) - 1);
    uint16_t hl = (uint16_t)(Z80_HL(z) + dir);
    z80_cpi_flags(z->a, val, bc, &z->f);
    z->wz = (uint16_t)(z->wz + dir);
    z->h = (uint8_t)(hl >> 8); z->l = (uint8_t)hl;
    z->b = (uint8_t)(bc >> 8); z->c = (uint8_t)bc;
}

/* Block I/O (not used by Galaga; MAME 0.242 formulas, unverified). */
static void block_in(Z80 *z, int dir)
{
    uint8_t t = z->bus->in(z->bus->user, Z80_BC(z));
    unsigned t2;
    uint16_t hl;
    z->wz = (uint16_t)(Z80_BC(z) + dir);
    z->b--;
    WR(Z80_HL(z), t);
    hl = (uint16_t)(Z80_HL(z) + dir);
    z->h = (uint8_t)(hl >> 8); z->l = (uint8_t)hl;
    z->f = z80_SZ[z->b];
    t2 = (unsigned)t + (uint8_t)(z->c + dir);
    if (t & Z80_SF) z->f |= Z80_NF;
    if (t2 & 0x100) z->f |= Z80_HF | Z80_CF;
    z->f |= z80_SZP[(uint8_t)((t2 & 7) ^ z->b)] & Z80_PF;
}

static void block_out(Z80 *z, int dir)
{
    uint8_t t = RD(Z80_HL(z));
    unsigned t2;
    uint16_t hl;
    z->b--;
    z->wz = (uint16_t)(Z80_BC(z) + dir);
    z->bus->out(z->bus->user, Z80_BC(z), t);
    hl = (uint16_t)(Z80_HL(z) + dir);
    z->h = (uint8_t)(hl >> 8); z->l = (uint8_t)hl;
    z->f = z80_SZ[z->b];
    t2 = (unsigned)t + z->l;
    if (t & Z80_SF) z->f |= Z80_NF;
    if (t2 & 0x100) z->f |= Z80_HF | Z80_CF;
    z->f |= z80_SZP[(uint8_t)((t2 & 7) ^ z->b)] & Z80_PF;
}

static void exec_ed(Z80 *z)
{
    uint8_t op = fetch_m1(z);
    int x = op >> 6, y = (op >> 3) & 7, zz = op & 7, p = y >> 1, q = y & 1;
    Idx hl = { &z->h, &z->l, 0 };

    CC(cc_ed[op]);

    if (x == 1) {
        switch (zz) {
        case 0: {                                /* IN r,(C); y == 6: flags only */
            uint8_t v = z->bus->in(z->bus->user, Z80_BC(z));
            z->wz = (uint16_t)(Z80_BC(z) + 1);
            z->f = (uint8_t)((z->f & Z80_CF) | z80_SZP[v]);
            if (y != 6)
                *r8(z, &hl, y, 1) = v;
            return;
        }
        case 1:                                  /* OUT (C),r; y == 6: OUT (C),0 */
            z->bus->out(z->bus->user, Z80_BC(z), y == 6 ? 0 : *r8(z, &hl, y, 1));
            z->wz = (uint16_t)(Z80_BC(z) + 1);
            return;
        case 2: {                                /* SBC / ADC HL,rr */
            uint16_t v = rp_get(z, &hl, p), h16 = Z80_HL(z), r;
            z->wz = (uint16_t)(h16 + 1);
            r = q ? z80_adc16(h16, v, &z->f) : z80_sbc16(h16, v, &z->f);
            z->h = (uint8_t)(r >> 8); z->l = (uint8_t)r;
            return;
        }
        case 3: {                                /* LD (nn),rr / LD rr,(nn) */
            uint16_t nn = arg16(z);
            if (q)
                rp_set(z, &hl, p, rd16(z, nn));
            else
                wr16(z, nn, rp_get(z, &hl, p));
            z->wz = (uint16_t)(nn + 1);
            return;
        }
        case 4:                                  /* NEG (and mirrors) */
            z->a = z80_neg(z->a, &z->f);
            return;
        case 5:                                  /* RETN / RETI (0x4D) */
            z->pc = pop(z);
            z->wz = z->pc;
            z->iff1 = z->iff2;
            return;
        case 6:                                  /* IM */
            z->im = (uint8_t)((y & 3) == 0 || (y & 3) == 1 ? 0 : (y & 3) - 1);
            return;
        default:
            switch (y) {
            case 0: z->i = z->a; return;
            case 1: z->r = z->a; return;
            case 2:
            case 3:
                z->a = y == 2 ? z->i : z->r;
                z->f = (uint8_t)((z->f & Z80_CF) | z80_SZ[z->a] | (z->iff2 ? Z80_PF : 0));
                return;
            case 4: {                            /* RRD */
                uint8_t m = RD(Z80_HL(z));
                z->wz = (uint16_t)(Z80_HL(z) + 1);
                z->a = z80_rrd(z->a, &m, &z->f);
                WR(Z80_HL(z), m);
                return;
            }
            case 5: {                            /* RLD */
                uint8_t m = RD(Z80_HL(z));
                z->wz = (uint16_t)(Z80_HL(z) + 1);
                z->a = z80_rld(z->a, &m, &z->f);
                WR(Z80_HL(z), m);
                return;
            }
            default:
                return;                          /* ED 77 / ED 7F: NOP */
            }
        }
    }
    if (x == 2 && zz <= 3 && y >= 4) {           /* block instructions */
        int dir = (y & 1) ? -1 : 1, rep = y >= 6;
        switch (zz) {
        case 0: block_ld(z, dir); break;
        case 1: block_cp(z, dir); break;
        case 2: block_in(z, dir); break;
        default: block_out(z, dir); break;
        }
        if (rep) {
            int again;
            if (zz == 0)
                again = Z80_BC(z) != 0;
            else if (zz == 1)
                again = Z80_BC(z) != 0 && !(z->f & Z80_ZF);
            else
                again = z->b != 0;
            if (again) {
                z->pc = (uint16_t)(z->pc - 2);
                if (zz <= 1)
                    z->wz = (uint16_t)(z->pc + 1);
                CC(cc_ex[op]);
            }
        }
        return;
    }
    /* undefined ED: NOP */
}

/* Body of one instruction after the M1 fetch of `op` and its cycle-table
 * entry; xy: 0 none, 1 IX, 2 IY. */
static void exec_main(Z80 *z, uint8_t op, int xy)
{
    Idx x;
    int ox = op >> 6, y = (op >> 3) & 7, zz = op & 7, p = y >> 1, q = y & 1;

    x.xy = xy;
    x.h = xy == 1 ? &z->ixh : xy == 2 ? &z->iyh : &z->h;
    x.l = xy == 1 ? &z->ixl : xy == 2 ? &z->iyl : &z->l;

    switch (ox) {
    case 0:
        switch (zz) {
        case 0:
            switch (y) {
            case 0: break;                                      /* NOP */
            case 1: {                                           /* EX AF,AF' */
                uint8_t t = z->a; z->a = z->a2; z->a2 = t;
                t = z->f; z->f = z->f2; z->f2 = t;
                break;
            }
            case 2: {                                           /* DJNZ */
                int8_t d = (int8_t)arg8(z);
                if (--z->b) {
                    z->pc = (uint16_t)(z->pc + d);
                    z->wz = z->pc;
                    CC(cc_ex[op]);
                }
                break;
            }
            case 3: {                                           /* JR */
                int8_t d = (int8_t)arg8(z);
                z->pc = (uint16_t)(z->pc + d);
                z->wz = z->pc;
                break;
            }
            default: {                                          /* JR cc */
                int8_t d = (int8_t)arg8(z);
                if (cond(z, y - 4)) {
                    z->pc = (uint16_t)(z->pc + d);
                    z->wz = z->pc;
                    CC(cc_ex[op]);
                }
                break;
            }
            }
            break;
        case 1:
            if (!q) {
                rp_set(z, &x, p, arg16(z));                     /* LD rr,nn */
            } else {                                            /* ADD HL,rr */
                uint16_t d = idx_get(&x);
                z->wz = (uint16_t)(d + 1);
                idx_set(&x, z80_add16(d, rp_get(z, &x, p), &z->f));
            }
            break;
        case 2:
            switch (y) {
            case 0: WR(Z80_BC(z), z->a); z->wz = (uint16_t)((z->a << 8) | ((Z80_BC(z) + 1) & 0xFF)); break;
            case 1: z->a = RD(Z80_BC(z)); z->wz = (uint16_t)(Z80_BC(z) + 1); break;
            case 2: WR(Z80_DE(z), z->a); z->wz = (uint16_t)((z->a << 8) | ((Z80_DE(z) + 1) & 0xFF)); break;
            case 3: z->a = RD(Z80_DE(z)); z->wz = (uint16_t)(Z80_DE(z) + 1); break;
            case 4: { uint16_t nn = arg16(z); wr16(z, nn, idx_get(&x)); z->wz = (uint16_t)(nn + 1); break; }
            case 5: { uint16_t nn = arg16(z); idx_set(&x, rd16(z, nn)); z->wz = (uint16_t)(nn + 1); break; }
            case 6: { uint16_t nn = arg16(z); WR(nn, z->a); z->wz = (uint16_t)((z->a << 8) | ((nn + 1) & 0xFF)); break; }
            default: { uint16_t nn = arg16(z); z->a = RD(nn); z->wz = (uint16_t)(nn + 1); break; }
            }
            break;
        case 3:
            rp_set(z, &x, p, (uint16_t)(rp_get(z, &x, p) + (q ? -1 : 1)));
            break;
        case 4:
        case 5:
            if (y == 6) {                                       /* INC / DEC (HL) / (IX+d) */
                uint16_t ea = mem_ea(z, &x);
                uint8_t v = RD(ea);
                v = zz == 4 ? z80_inc8(v, &z->f) : z80_dec8(v, &z->f);
                WR(ea, v);
            } else {
                uint8_t *r = r8(z, &x, y, 0);
                *r = zz == 4 ? z80_inc8(*r, &z->f) : z80_dec8(*r, &z->f);
            }
            break;
        case 6:
            if (y == 6) {                                       /* LD (HL)/(IX+d),n */
                uint16_t ea = mem_ea(z, &x);
                WR(ea, arg8(z));
            } else {
                *r8(z, &x, y, 0) = arg8(z);
            }
            break;
        default:
            switch (y) {
            case 0: z->a = z80_rlca(z->a, &z->f); break;
            case 1: z->a = z80_rrca(z->a, &z->f); break;
            case 2: z->a = z80_rla(z->a, &z->f); break;
            case 3: z->a = z80_rra(z->a, &z->f); break;
            case 4: z->a = z80_daa(z->a, &z->f); break;
            case 5: z->a = z80_cpl(z->a, &z->f); break;
            case 6: z80_scf(z->a, &z->f); break;
            default: z80_ccf(z->a, &z->f); break;
            }
            break;
        }
        break;
    case 1:
        if (y == 6 && zz == 6) {                                /* HALT: NOPs until an interrupt (z80_execute) */
            z->halted = 1;
        } else if (zz == 6) {
            uint16_t ea = mem_ea(z, &x);
            *r8(z, &x, y, 1) = RD(ea);
        } else if (y == 6) {
            uint16_t ea = mem_ea(z, &x);
            WR(ea, *r8(z, &x, zz, 1));
        } else {
            *r8(z, &x, y, 0) = *r8(z, &x, zz, 0);
        }
        break;
    case 2:
        if (zz == 6) {
            uint16_t ea = mem_ea(z, &x);
            alu(z, y, RD(ea));
        } else {
            alu(z, y, *r8(z, &x, zz, 0));
        }
        break;
    default:
        switch (zz) {
        case 0:                                                 /* RET cc */
            if (cond(z, y)) {
                z->pc = pop(z);
                z->wz = z->pc;
                CC(cc_ex[op]);
            }
            break;
        case 1:
            if (!q) {
                rp2_set(z, &x, p, pop(z));                      /* POP */
            } else {
                switch (p) {
                case 0: z->pc = pop(z); z->wz = z->pc; break;   /* RET */
                case 1: {                                       /* EXX */
                    uint8_t t;
                    t = z->b; z->b = z->b2; z->b2 = t;
                    t = z->c; z->c = z->c2; z->c2 = t;
                    t = z->d; z->d = z->d2; z->d2 = t;
                    t = z->e; z->e = z->e2; z->e2 = t;
                    t = z->h; z->h = z->h2; z->h2 = t;
                    t = z->l; z->l = z->l2; z->l2 = t;
                    break;
                }
                case 2: z->pc = idx_get(&x); break;             /* JP (HL) */
                default: z->sp = idx_get(&x); break;            /* LD SP,HL */
                }
            }
            break;
        case 2: {                                               /* JP cc,nn */
            uint16_t nn = arg16(z);
            z->wz = nn;
            if (cond(z, y))
                z->pc = nn;
            break;
        }
        case 3:
            switch (y) {
            case 0: z->pc = arg16(z); z->wz = z->pc; break;     /* JP nn */
            case 1:                                             /* CB */
                exec_cb(z, &x, xy ? mem_ea(z, &x) : 0);
                break;
            case 2: {                                           /* OUT (n),A */
                uint8_t n = arg8(z);
                z->bus->out(z->bus->user, (uint16_t)(n | z->a << 8), z->a);
                z->wz = (uint16_t)((z->a << 8) | ((n + 1) & 0xFF));
                break;
            }
            case 3: {                                           /* IN A,(n) */
                uint8_t n = arg8(z);
                uint16_t port = (uint16_t)(n | z->a << 8);
                z->a = z->bus->in(z->bus->user, port);
                z->wz = (uint16_t)(port + 1);
                break;
            }
            case 4: {                                           /* EX (SP),HL */
                uint16_t t = rd16(z, z->sp);
                wr16(z, z->sp, idx_get(&x));
                idx_set(&x, t);
                z->wz = t;
                break;
            }
            case 5: {                                           /* EX DE,HL (never IX) */
                uint8_t t = z->d; z->d = z->h; z->h = t;
                t = z->e; z->e = z->l; z->l = t;
                break;
            }
            case 6: z->iff1 = z->iff2 = 0; break;               /* DI */
            default: z->iff1 = z->iff2 = 1; z->after_ei = 1; break; /* EI */
            }
            break;
        case 4: {                                               /* CALL cc,nn */
            uint16_t nn = arg16(z);
            z->wz = nn;
            if (cond(z, y)) {
                push(z, z->pc);
                z->pc = nn;
                CC(cc_ex[op]);
            }
            break;
        }
        case 5:
            if (!q) {
                push(z, rp2_get(z, &x, p));                     /* PUSH */
            } else {
                switch (p) {
                case 0: {                                       /* CALL nn */
                    uint16_t nn = arg16(z);
                    z->wz = nn;
                    push(z, z->pc);
                    z->pc = nn;
                    break;
                }
                case 1:                                         /* DD (after DD/FD: cc_xy[DD] = 4 already counted) */
                case 3: {                                       /* FD */
                    uint8_t op2 = fetch_m1(z);
                    CC(cc_xy[op2]);
                    exec_main(z, op2, p == 1 ? 1 : 2);
                    break;
                }
                default:                                        /* ED (an index prefix before it is ignored) */
                    exec_ed(z);
                    break;
                }
            }
            break;
        case 6: alu(z, y, arg8(z)); break;                      /* ALU n */
        default:                                                /* RST */
            push(z, z->pc);
            z->pc = (uint16_t)(y * 8);
            z->wz = z->pc;
            break;
        }
        break;
    }
}

void z80_init_tables(void)
{
    z80flags_init();
}

/* MAME 0.242 z80_device::device_start: all registers 0 */
void z80_power_on(Z80 *z)
{
    const Z80Bus *bus = z->bus;
    Z80 zero = {0};
    *z = zero;
    z->bus = bus;
    z->irq_vector = 0xFF;                /* default_irq_vector: open bus */
    z->ixh = z->ixl = z->iyh = z->iyl = 0xFF;   /* device_start: IX = IY = 0xffff */
    z->f = Z80_ZF;                              /* device_start: F = ZF */
}

/* MAME 0.242 z80_device::device_reset: PC, I, R, IFF, halt, pending NMI, EI
 * delay; registers and IM keep their values */
void z80_reset(Z80 *z)
{
    z->halted = 0;
    z->pc = 0;
    z->i = 0;
    z->r = 0;
    z->nmi_pending = 0;
    z->after_ei = 0;
    z->iff1 = z->iff2 = 0;
    z->wz = z->pc;
}

void z80_set_irq_line(Z80 *z, int state)
{
    z->irq = (uint8_t)(state != 0);
}

void z80_set_nmi_line(Z80 *z, int state)
{
    if (!z->nmi_state && state)          /* rising edge */
        z->nmi_pending = 1;
    z->nmi_state = (uint8_t)(state != 0);
}

static void take_nmi(Z80 *z)
{
    z->halted = 0;
    z->iff1 = 0;
    push(z, z->pc);
    z->pc = 0x0066;
    z->wz = z->pc;
    CC(11);
    z->nmi_pending = 0;
}

static void take_irq(Z80 *z)
{
    z->halted = 0;
    z->iff1 = z->iff2 = 0;
    if (z->im == 2) {
        uint16_t v = (uint16_t)(z->i << 8 | z->irq_vector);
        push(z, z->pc);
        z->pc = rd16(z, v);
        CC(cc_op[0xCD] + cc_ex[0xFF]);
    } else if (z->im == 1) {
        push(z, z->pc);
        z->pc = 0x0038;
        CC(cc_op[0xFF] + cc_ex[0xFF]);
    } else {
        if (z->irq_vector != 0x00) {     /* one-byte RST on the bus */
            push(z, z->pc);
            z->pc = (uint16_t)(z->irq_vector & 0x38);
            CC(cc_op[0xFF]);
        }
        CC(cc_ex[0xFF]);
    }
    z->wz = z->pc;
}

/* MAME z80_device::execute_run: instructions until icount <= 0 */
void z80_execute(Z80 *z)
{
    do {
        uint8_t op;
        if (z->nmi_pending)
            take_nmi(z);
        else if (z->irq && z->iff1 && !z->after_ei)
            take_irq(z);
        z->after_ei = 0;
        z->prvpc = z->pc;
        op = fetch_m1(z);
        if (z->halted) {                 /* HALT: the fetched opcode is not executed */
            z->pc--;
            op = 0x00;
        }
        CC(cc_op[op]);
        exec_main(z, op, 0);
    } while (z->icount > 0);
}

int z80_step(Z80 *z)
{
    z->icount = 1;
    z80_execute(z);
    return 1 - z->icount;
}
