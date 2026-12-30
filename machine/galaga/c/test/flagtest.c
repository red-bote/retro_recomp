/* Z80 flag test, C side (SPEC-cport.md 4.7, C21, C23).
 *
 * Runs every test of the generated table (flagtest_cases.h, from
 * tooling/cport/flagtest.py) through the helpers in core/z80flags.h with the
 * enumeration of the Z80 test program and prints "<name> <D> <crc> <sum>" per
 * test and D block of 256 cases (CRC-16/CCITT, polynomial 0x1021, init 0xFFFF,
 * and 16-bit byte sum over the test's captured bytes, both reset per block);
 * flagtest.py check compares with the MAME digests. Each setup kind below
 * mirrors the kind's Z80 setup in flagtest.py.
 *
 *   flagtest [<name>]     all tests, or one test with every case listed
 *                         ("<D> <E> <captured bytes>", diagnosis, 4.7)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "z80flags.h"
#include "flagtest_cases.h"

static uint16_t crc_tab[256];

static void crc_init(void)
{
    for (unsigned i = 0; i < 256; i++) {
        uint16_t c = (uint16_t)(i << 8);
        for (int b = 0; b < 8; b++)
            c = (uint16_t)((c << 1) ^ ((c & 0x8000) ? 0x1021 : 0));
        crc_tab[i] = c;
    }
}

static uint16_t crc_byte(uint16_t crc, uint8_t b)
{
    return (uint16_t)((crc << 8) ^ crc_tab[(crc >> 8) ^ b]);
}

/* State after one case, indexed by the capture ids FT_C_*. */
typedef struct { uint8_t v[FT_C_DST + 1]; } St;

static void die(const FtCase *t)
{
    fprintf(stderr, "flagtest: %s: no C mapping for kind %d op %d\n", t->name, t->kind, t->op);
    exit(2);
}

static void run_case(const FtCase *t, uint8_t d, uint8_t e, St *s)
{
    uint8_t a = d, f = 0, *x;
    memset(s, 0, sizeof *s);
    switch (t->kind) {
    case FT_K_ALU:
        f = (uint8_t)(z80_SZP[d] | (t->cin ? Z80_CF : 0));   /* `or a` [+ `scf`] */
        switch (t->op) {
        case FT_ADD: a = z80_add8(a, e, &f); break;
        case FT_ADC: a = z80_adc8(a, e, &f); break;
        case FT_SUB: a = z80_sub8(a, e, &f); break;
        case FT_SBC: a = z80_sbc8(a, e, &f); break;
        case FT_AND: a = z80_and8(a, e, &f); break;
        case FT_XOR: a = z80_xor8(a, e, &f); break;
        case FT_OR:  a = z80_or8(a, e, &f); break;
        case FT_CP:  a = z80_cp8(a, e, &f); break;
        default: die(t);
        }
        break;
    case FT_K_AF:
    case FT_K_AFINCB:
        f = e;
        if (t->kind == FT_K_AFINCB)
            (void)z80_inc8(e, &f);                              /* `ld b,e` + `inc b` */
        switch (t->op) {
        case FT_INC:  a = z80_inc8(a, &f); break;
        case FT_DEC:  a = z80_dec8(a, &f); break;
        case FT_RLCA: a = z80_rlca(a, &f); break;
        case FT_RRCA: a = z80_rrca(a, &f); break;
        case FT_RLA:  a = z80_rla(a, &f); break;
        case FT_RRA:  a = z80_rra(a, &f); break;
        case FT_RLC:  a = z80_rlc(a, &f); break;
        case FT_RRC:  a = z80_rrc(a, &f); break;
        case FT_RL:   a = z80_rl(a, &f); break;
        case FT_RR:   a = z80_rr(a, &f); break;
        case FT_SLA:  a = z80_sla(a, &f); break;
        case FT_SRA:  a = z80_sra(a, &f); break;
        case FT_SRL:  a = z80_srl(a, &f); break;
        case FT_DAA:  a = z80_daa(a, &f); break;
        case FT_CPL:  a = z80_cpl(a, &f); break;
        case FT_NEG:  a = z80_neg(a, &f); break;
        case FT_SCF:  z80_scf(a, &f); break;
        case FT_CCF:  z80_ccf(a, &f); break;
        case FT_BIT:  z80_bit(t->param, a, &f); break;
        default: die(t);
        }
        break;
    case FT_K_BITHL:                                            /* WZ = E << 8, `xor a` */
        a = 0;
        f = z80_SZP[0];
        z80_bit_mem(t->param, d, e, &f);
        break;
    case FT_K_BITIX:                                            /* EA = IXTAB[E], `xor a` */
        a = 0;
        f = z80_SZP[0];
        z80_bit_mem(t->param, d, (uint8_t)(ft_ixtab[e] >> 8), &f);
        break;
    case FT_K_RXD:
        f = (uint8_t)(z80_SZP[d] | (t->cin ? Z80_CF : 0));
        s->v[FT_C_VAL] = e;
        if (t->op == FT_RLD)
            a = z80_rld(a, &s->v[FT_C_VAL], &f);
        else if (t->op == FT_RRD)
            a = z80_rrd(a, &s->v[FT_C_VAL], &f);
        else
            die(t);
        break;
    case FT_K_BLK: {
        uint16_t bc = (uint16_t)(t->param - 1);
        f = (uint8_t)(z80_SZP[d] | (t->cin ? Z80_CF : 0));
        if (t->op == FT_LDI || t->op == FT_LDD) {
            z80_ldi_flags(a, e, bc, &f);
            s->v[FT_C_DST] = e;
        } else if (t->op == FT_CPI) {
            z80_cpi_flags(a, e, bc, &f);
        } else {
            die(t);
        }
        s->v[FT_C_C] = (uint8_t)bc;
        break;
    }
    case FT_K_W16: {
        uint16_t hl = (uint16_t)(d << 8 | t->lo_h), de = (uint16_t)(e << 8 | t->lo_d), r = 0;
        a = 0;
        f = (uint8_t)(0xFE | t->cin);
        switch (t->op) {
        case FT_ADD16: case FT_ADDIX16: r = z80_add16(hl, de, &f); break;
        case FT_ADC16: r = z80_adc16(hl, de, &f); break;
        case FT_SBC16: r = z80_sbc16(hl, de, &f); break;
        default: die(t);
        }
        if (t->op == FT_ADDIX16) {
            s->v[FT_C_IXH] = (uint8_t)(r >> 8);
            s->v[FT_C_IXL] = (uint8_t)r;
        } else {
            s->v[FT_C_H] = (uint8_t)(r >> 8);
            s->v[FT_C_L] = (uint8_t)r;
        }
        break;
    }
    case FT_K_IDX: {
        int hi = t->iy ? FT_C_IYH : FT_C_IXH, lo = t->iy ? FT_C_IYL : FT_C_IXL;
        s->v[hi] = e;
        s->v[lo] = (uint8_t)~e;
        f = z80_SZP[d];
        x = &s->v[t->param ? hi : lo];                          /* selected half */
        switch (t->op) {
        case FT_ADD:  a = z80_add8(a, *x, &f); break;
        case FT_SUB:  a = z80_sub8(a, *x, &f); break;
        case FT_XOR:  a = z80_xor8(a, *x, &f); break;
        case FT_INCL: *x = z80_inc8(*x, &f); break;
        case FT_DECL: *x = z80_dec8(*x, &f); break;
        case FT_LDA:  a = *x; break;
        case FT_LDXA: *x = a; break;
        default: die(t);
        }
        break;
    }
    default:
        die(t);
    }
    s->v[FT_C_A] = a;
    s->v[FT_C_F] = f;
}

int main(int argc, char **argv)
{
    const char *only = argc > 1 ? argv[1] : NULL;
    int found = 0;
    z80flags_init();
    crc_init();
    for (int i = 0; i < FT_NCASES; i++) {
        const FtCase *t = &ft_cases[i];
        if (only && strcmp(only, t->name) != 0)
            continue;
        if (t->noc) {                   /* not modeled here (e.g. R, C27) */
            if (only) {
                fprintf(stderr, "flagtest: %s is not on the C side (noc)\n", t->name);
                return 1;
            }
            continue;
        }
        found = 1;
        for (unsigned d = 0; d < 256; d++) {
            uint16_t crc = 0xFFFF, sum = 0;
            for (unsigned e = 0; e < 256; e++) {
                St s;
                run_case(t, (uint8_t)d, (uint8_t)e, &s);
                if (only)
                    printf("%02x %02x", d, e);
                for (int k = 0; k < t->ncap; k++) {
                    uint8_t b = s.v[t->cap[k]];
                    crc = crc_byte(crc, b);
                    sum = (uint16_t)(sum + b);
                    if (only)
                        printf(" %02x", b);
                }
                if (only)
                    printf("\n");
            }
            if (!only)
                printf("%s %02x %04x %04x\n", t->name, d, crc, sum);
        }
    }
    if (only && !found) {
        fprintf(stderr, "flagtest: no test %s\n", only);
        return 1;
    }
    return 0;
}
