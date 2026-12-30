/* Fujitsu MB88xx MCU interpreter (SPEC-cport.md 4.9 C34). Reference: MAME
 * 0.242 src/devices/cpu/mb88xx/mb88xx.cpp (execute_run, update_pio,
 * execute_set_input, clock_w); same flag rules, cycle counts and interrupt
 * entry. Program space 10 bits, data space 6 bits (MB8843 / MB8844).
 */
#include <string.h>

#include "mb88.h"

#define TIMER_PRESCALE 32
#define SERIAL_DISABLE_THRESH 1000
#define INT_CAUSE_SERIAL 0x01
#define INT_CAUSE_TIMER 0x02
#define INT_CAUSE_EXTERNAL 0x04

#define READOP(a) (m->rom[(a) & 0x3FF])
#define RDMEM(a) (m->ram[(a) & 0x3F])
#define WRMEM(a, v) (m->ram[(a) & 0x3F] = (uint8_t)(v))
#define GETPC() (((int)m->pa << 6) + m->pc)
#define GETEA() ((m->x << 4) + m->y)
#define TEST_CF() (m->cf & 1)
#define TEST_ZF() (m->zf & 1)
#define TEST_ST() (m->st & 1)
#define UPDATE_ST_C(v) (m->st = ((v) & 0x10) ? 0 : 1)
#define UPDATE_ST_Z(v) (m->st = ((v) == 0) ? 0 : 1)
#define UPDATE_CF(v) (m->cf = (((v) & 0x10) == 0) ? 0 : 1)
#define UPDATE_ZF(v) (m->zf = ((v) != 0) ? 0 : 1)

static void incpc(Mb88 *m)
{
    m->pc++;
    if (m->pc >= 0x40) {
        m->pc = 0;
        m->pa++;
    }
}

static uint8_t pla(int ina, int inb)            /* no PLA configured: index */
{
    return (uint8_t)(((inb & 1) << 4) | (ina & 0x0F));
}

void mb88_power_on(Mb88 *m)
{
    const Mb88Bus *bus = m->bus;
    uint8_t rom[0x400];
    memcpy(rom, m->rom, sizeof(rom));
    memset(m, 0, sizeof(*m));
    memcpy(m->rom, rom, sizeof(rom));
    m->bus = bus;
    m->ctr = 0;
}

void mb88_reset(Mb88 *m)
{
    m->pc = 0;
    m->pa = 0;
    m->sp[0] = m->sp[1] = m->sp[2] = m->sp[3] = 0;
    m->si = 0;
    m->a = 0;
    m->x = 0;
    m->y = 0;
    m->st = 1;
    m->zf = 0;
    m->cf = 0;
    m->vf = 0;
    m->sf = 0;
    m->nf = 0;
    m->pio = 0;
    m->th = 0;
    m->tl = 0;
    m->tp = 0;
    m->sb = 0;
    m->sbcount = 0;
    m->pending = 0;
}

void mb88_set_irq_line(Mb88 *m, int state)
{
    /* rising edge (logical level) triggers the external interrupt */
    if ((m->pio & INT_CAUSE_EXTERNAL) && !m->nf && state)
        m->pending |= INT_CAUSE_EXTERNAL;
    m->nf = (uint8_t)(state != 0);
}

static void update_pio_enable(Mb88 *m, uint8_t newpio)
{
    if ((m->pio ^ newpio) & 0x30) {
        if ((newpio & 0x30) == 0)
            m->bus->serial_timer(m->bus->user, 0);
        else if ((newpio & 0x30) == 0x20)
            m->bus->serial_timer(m->bus->user, 1);
        else
            m->error = 1;                        /* MAME: fatalerror */
    }
    m->pio = newpio;
}

void mb88_serial_tick(Mb88 *m)
{
    m->sbcount++;
    if (m->sbcount >= SERIAL_DISABLE_THRESH)
        m->bus->serial_timer(m->bus->user, 0);
    if (!m->sf) {
        m->sb = (uint8_t)((m->sb >> 1) | (m->bus->read_si(m->bus->user) ? 8 : 0));
        if (m->sbcount >= 4) {
            m->sf = 1;
            m->pending |= INT_CAUSE_SERIAL;
        }
    }
}

static void increment_timer(Mb88 *m)
{
    m->tl = (uint8_t)((m->tl + 1) & 0x0F);
    if (m->tl == 0) {
        m->th = (uint8_t)((m->th + 1) & 0x0F);
        if (m->th == 0) {
            m->vf = 1;
            m->pending |= INT_CAUSE_TIMER;
        }
    }
}

static void update_pio(Mb88 *m, int cycles)
{
    if (m->pio & 0x80) {
        m->tp = (uint8_t)(m->tp + cycles);
        while (m->tp >= TIMER_PRESCALE) {
            m->tp = (uint8_t)(m->tp - TIMER_PRESCALE);
            increment_timer(m);
        }
    }
    if (m->pending & m->pio) {
        m->sp[m->si] = (uint16_t)GETPC();
        m->sp[m->si] |= (uint16_t)(TEST_CF() << 15);
        m->sp[m->si] |= (uint16_t)(TEST_ZF() << 14);
        m->sp[m->si] |= (uint16_t)(TEST_ST() << 13);
        m->si = (uint8_t)((m->si + 1) & 3);
        if (m->pending & m->pio & INT_CAUSE_EXTERNAL) {
            m->pio &= (uint8_t)~INT_CAUSE_EXTERNAL;
            m->pc = 0x02;
        } else if (m->pending & m->pio & INT_CAUSE_TIMER) {
            m->pc = 0x04;
        } else if (m->pending & m->pio & INT_CAUSE_SERIAL) {
            m->pc = 0x06;
        }
        m->pa = 0x00;
        m->st = 1;
        m->pending = 0;
        m->icount -= 3;
    }
}

void mb88_clock_w(Mb88 *m, int state)
{
    if (state != m->ctr) {
        m->ctr = (uint8_t)state;
        if (m->ctr == 0 && (m->pio & 0x40))
            increment_timer(m);
    }
}

static uint8_t rd_r(Mb88 *m, int port)
{
    return m->bus->read_r(m->bus->user, port & 3);
}

static void wr_r(Mb88 *m, int port, uint8_t v)
{
    m->bus->write_r(m->bus->user, port & 3, v);
}

void mb88_execute(Mb88 *m)
{
    while (m->icount > 0) {
        uint8_t opcode, arg;
        int oc;

        opcode = READOP(GETPC());
        incpc(m);
        oc = 1;
        switch (opcode) {
        case 0x00: m->st = 1; break;                                   /* nop */
        case 0x01: m->bus->write_o(m->bus->user, pla(m->a, TEST_CF())); m->st = 1; break; /* outO */
        case 0x02: m->bus->write_p(m->bus->user, m->a); m->st = 1; break; /* outP */
        case 0x03: wr_r(m, m->y & 3, m->a); m->st = 1; break;         /* outR */
        case 0x04: m->y = m->a; m->st = 1; break;                      /* tay */
        case 0x05: m->th = m->a; m->st = 1; break;                     /* tath */
        case 0x06: m->tl = m->a; m->st = 1; break;                     /* tatl */
        case 0x07: m->sb = m->a; m->st = 1; break;                     /* tas */
        case 0x08:                                                     /* icy */
            m->y++;
            UPDATE_ST_C(m->y);
            m->y &= 0x0F;
            UPDATE_ZF(m->y);
            break;
        case 0x09:                                                     /* icm */
            arg = RDMEM(GETEA());
            arg++;
            UPDATE_ST_C(arg);
            arg &= 0x0F;
            UPDATE_ZF(arg);
            WRMEM(GETEA(), arg);
            break;
        case 0x0A:                                                     /* stic */
            WRMEM(GETEA(), m->a);
            m->y++;
            UPDATE_ST_C(m->y);
            m->y &= 0x0F;
            UPDATE_ZF(m->y);
            break;
        case 0x0B:                                                     /* x */
            arg = RDMEM(GETEA());
            WRMEM(GETEA(), m->a);
            m->a = arg;
            UPDATE_ZF(m->a);
            m->st = 1;
            break;
        case 0x0C:                                                     /* rol */
            m->a = (uint8_t)(m->a << 1);
            m->a |= (uint8_t)TEST_CF();
            UPDATE_ST_C(m->a);
            m->cf = m->st ^ 1;
            m->a &= 0x0F;
            UPDATE_ZF(m->a);
            break;
        case 0x0D:                                                     /* l */
            m->a = RDMEM(GETEA());
            UPDATE_ZF(m->a);
            m->st = 1;
            break;
        case 0x0E:                                                     /* adc */
            arg = RDMEM(GETEA());
            arg = (uint8_t)(arg + m->a);
            arg = (uint8_t)(arg + TEST_CF());
            UPDATE_ST_C(arg);
            m->cf = m->st ^ 1;
            m->a = arg & 0x0F;
            UPDATE_ZF(m->a);
            break;
        case 0x0F:                                                     /* and */
            m->a &= RDMEM(GETEA());
            UPDATE_ZF(m->a);
            m->st = m->zf ^ 1;
            break;
        case 0x10:                                                     /* daa */
            if (TEST_CF() || m->a > 9)
                m->a = (uint8_t)(m->a + 6);
            UPDATE_ST_C(m->a);
            m->cf = m->st ^ 1;
            m->a &= 0x0F;
            break;
        case 0x11:                                                     /* das */
            if (TEST_CF() || m->a > 9)
                m->a = (uint8_t)(m->a + 10);
            UPDATE_ST_C(m->a);
            m->cf = m->st ^ 1;
            m->a &= 0x0F;
            break;
        case 0x12:                                                     /* inK */
            m->a = m->bus->read_k(m->bus->user) & 0x0F;
            UPDATE_ZF(m->a);
            m->st = 1;
            break;
        case 0x13:                                                     /* inR */
            m->a = rd_r(m, m->y & 3) & 0x0F;
            UPDATE_ZF(m->a);
            m->st = 1;
            break;
        case 0x14: m->a = m->y; UPDATE_ZF(m->a); m->st = 1; break;     /* tya */
        case 0x15: m->a = m->th; UPDATE_ZF(m->a); m->st = 1; break;    /* ttha */
        case 0x16: m->a = m->tl; UPDATE_ZF(m->a); m->st = 1; break;    /* ttla */
        case 0x17: m->a = m->sb; UPDATE_ZF(m->a); m->st = 1; break;    /* tsa */
        case 0x18:                                                     /* dcy */
            m->y--;
            UPDATE_ST_C(m->y);
            m->y &= 0x0F;
            break;
        case 0x19:                                                     /* dcm */
            arg = RDMEM(GETEA());
            arg--;
            UPDATE_ST_C(arg);
            arg &= 0x0F;
            UPDATE_ZF(arg);
            WRMEM(GETEA(), arg);
            break;
        case 0x1A:                                                     /* stdc */
            WRMEM(GETEA(), m->a);
            m->y--;
            UPDATE_ST_C(m->y);
            m->y &= 0x0F;
            UPDATE_ZF(m->y);
            break;
        case 0x1B:                                                     /* xx */
            arg = m->x;
            m->x = m->a;
            m->a = arg;
            UPDATE_ZF(m->a);
            m->st = 1;
            break;
        case 0x1C:                                                     /* ror */
            m->a |= (uint8_t)(TEST_CF() << 4);
            UPDATE_ST_C((uint8_t)(m->a << 4));
            m->cf = m->st ^ 1;
            m->a >>= 1;
            m->a &= 0x0F;
            UPDATE_ZF(m->a);
            break;
        case 0x1D: WRMEM(GETEA(), m->a); m->st = 1; break;             /* st */
        case 0x1E:                                                     /* sbc */
            arg = RDMEM(GETEA());
            arg = (uint8_t)(arg - m->a);
            arg = (uint8_t)(arg - TEST_CF());
            UPDATE_ST_C(arg);
            m->cf = m->st ^ 1;
            m->a = arg & 0x0F;
            UPDATE_ZF(m->a);
            break;
        case 0x1F:                                                     /* or */
            m->a |= RDMEM(GETEA());
            UPDATE_ZF(m->a);
            m->st = m->zf ^ 1;
            break;
        case 0x20:                                                     /* setR */
            arg = rd_r(m, m->y / 4);
            wr_r(m, m->y / 4, (uint8_t)(arg | (1 << (m->y % 4))));
            m->st = 1;
            break;
        case 0x21: m->cf = 1; m->st = 1; break;                        /* setc */
        case 0x22:                                                     /* rstR */
            arg = rd_r(m, m->y / 4);
            wr_r(m, m->y / 4, (uint8_t)(arg & ~(1 << (m->y % 4))));
            m->st = 1;
            break;
        case 0x23: m->cf = 0; m->st = 1; break;                        /* rstc */
        case 0x24:                                                     /* tstr */
            arg = rd_r(m, m->y / 4);
            m->st = (arg & (1 << (m->y % 4))) ? 0 : 1;
            break;
        case 0x25: m->st = m->nf ^ 1; break;                           /* tsti */
        case 0x26: m->st = m->vf ^ 1; m->vf = 0; break;                /* tstv */
        case 0x27:                                                     /* tsts */
            m->st = m->sf ^ 1;
            if (m->sf) {
                if (m->sbcount >= SERIAL_DISABLE_THRESH)
                    m->bus->serial_timer(m->bus->user, 1);
                m->sbcount = 0;
            }
            m->sf = 0;
            break;
        case 0x28: m->st = m->cf ^ 1; break;                           /* tstc */
        case 0x29: m->st = m->zf ^ 1; break;                           /* tstz */
        case 0x2A:                                                     /* sts */
            WRMEM(GETEA(), m->sb);
            UPDATE_ZF(m->sb);
            m->st = 1;
            break;
        case 0x2B:                                                     /* ls */
            m->sb = RDMEM(GETEA());
            UPDATE_ZF(m->sb);
            m->st = 1;
            break;
        case 0x2C:                                                     /* rts */
            m->si = (uint8_t)((m->si - 1) & 3);
            m->pc = (uint8_t)(m->sp[m->si] & 0x3F);
            m->pa = (uint8_t)((m->sp[m->si] >> 6) & 0x1F);
            m->st = 1;
            break;
        case 0x2D:                                                     /* neg */
            m->a = (uint8_t)((~m->a) + 1);
            m->a &= 0x0F;
            UPDATE_ST_Z(m->a);
            break;
        case 0x2E:                                                     /* c */
            arg = RDMEM(GETEA());
            arg = (uint8_t)(arg - m->a);
            UPDATE_CF(arg);
            arg &= 0x0F;
            UPDATE_ST_Z(arg);
            m->zf = m->st ^ 1;
            break;
        case 0x2F:                                                     /* eor */
            m->a ^= RDMEM(GETEA());
            UPDATE_ST_Z(m->a);
            m->zf = m->st ^ 1;
            break;
        case 0x30: case 0x31: case 0x32: case 0x33:                    /* sbit */
            arg = RDMEM(GETEA());
            WRMEM(GETEA(), arg | (1 << (opcode & 3)));
            m->st = 1;
            break;
        case 0x34: case 0x35: case 0x36: case 0x37:                    /* rbit */
            arg = RDMEM(GETEA());
            WRMEM(GETEA(), arg & ~(1 << (opcode & 3)));
            m->st = 1;
            break;
        case 0x38: case 0x39: case 0x3A: case 0x3B:                    /* tbit */
            arg = RDMEM(GETEA());
            m->st = (arg & (1 << (opcode & 3))) ? 0 : 1;
            break;
        case 0x3C:                                                     /* rti */
            m->si = (uint8_t)((m->si - 1) & 3);
            m->pc = (uint8_t)(m->sp[m->si] & 0x3F);
            m->pa = (uint8_t)((m->sp[m->si] >> 6) & 0x1F);
            m->st = (uint8_t)((m->sp[m->si] >> 13) & 1);
            m->zf = (uint8_t)((m->sp[m->si] >> 14) & 1);
            m->cf = (uint8_t)((m->sp[m->si] >> 15) & 1);
            break;
        case 0x3D:                                                     /* jpa imm */
            m->pa = READOP(GETPC()) & 0x1F;
            m->pc = (uint8_t)(m->a * 4);
            oc = 2;
            m->st = 1;
            break;
        case 0x3E:                                                     /* en imm */
            update_pio_enable(m, (uint8_t)(m->pio | READOP(GETPC())));
            incpc(m);
            oc = 2;
            m->st = 1;
            break;
        case 0x3F:                                                     /* dis imm */
            update_pio_enable(m, (uint8_t)(m->pio & ~READOP(GETPC())));
            incpc(m);
            oc = 2;
            m->st = 1;
            break;
        case 0x40: case 0x41: case 0x42: case 0x43:                    /* setD */
            arg = rd_r(m, 0);
            arg |= (uint8_t)(1 << (opcode & 3));
            wr_r(m, 0, arg);
            m->st = 1;
            break;
        case 0x44: case 0x45: case 0x46: case 0x47:                    /* rstD */
            arg = rd_r(m, 0);
            arg &= (uint8_t)~(1 << (opcode & 3));
            wr_r(m, 0, arg);
            m->st = 1;
            break;
        case 0x48: case 0x49: case 0x4A: case 0x4B:                    /* tstD */
            arg = rd_r(m, 2);
            m->st = (arg & (1 << (opcode & 3))) ? 0 : 1;
            break;
        case 0x4C: case 0x4D: case 0x4E: case 0x4F:                    /* tba */
            m->st = (m->a & (1 << (opcode & 3))) ? 0 : 1;
            break;
        case 0x50: case 0x51: case 0x52: case 0x53:                    /* xd */
            arg = RDMEM(opcode & 3);
            WRMEM(opcode & 3, m->a);
            m->a = arg;
            UPDATE_ZF(m->a);
            m->st = 1;
            break;
        case 0x54: case 0x55: case 0x56: case 0x57:                    /* xyd */
            arg = RDMEM((opcode & 3) + 4);
            WRMEM((opcode & 3) + 4, m->y);
            m->y = arg;
            UPDATE_ZF(m->y);
            m->st = 1;
            break;
        case 0x58: case 0x59: case 0x5A: case 0x5B:
        case 0x5C: case 0x5D: case 0x5E: case 0x5F:                    /* lxi */
            m->x = opcode & 7;
            UPDATE_ZF(m->x);
            m->st = 1;
            break;
        case 0x60: case 0x61: case 0x62: case 0x63:
        case 0x64: case 0x65: case 0x66: case 0x67:                    /* call imm */
            arg = READOP(GETPC());
            incpc(m);
            oc = 2;
            if (TEST_ST()) {
                m->sp[m->si] = (uint16_t)GETPC();
                m->si = (uint8_t)((m->si + 1) & 3);
                m->pc = arg & 0x3F;
                m->pa = (uint8_t)(((opcode & 7) << 2) | (arg >> 6));
            }
            m->st = 1;
            break;
        case 0x68: case 0x69: case 0x6A: case 0x6B:
        case 0x6C: case 0x6D: case 0x6E: case 0x6F:                    /* jpl imm */
            arg = READOP(GETPC());
            incpc(m);
            oc = 2;
            if (TEST_ST()) {
                m->pc = arg & 0x3F;
                m->pa = (uint8_t)(((opcode & 7) << 2) | (arg >> 6));
            }
            m->st = 1;
            break;
        default:
            if (opcode >= 0x70 && opcode <= 0x7F) {                    /* ai */
                arg = opcode & 0x0F;
                arg = (uint8_t)(arg + m->a);
                UPDATE_ST_C(arg);
                m->cf = m->st ^ 1;
                m->a = arg & 0x0F;
                UPDATE_ZF(m->a);
            } else if (opcode >= 0x80 && opcode <= 0x8F) {             /* lyi */
                m->y = opcode & 0x0F;
                UPDATE_ZF(m->y);
                m->st = 1;
            } else if (opcode >= 0x90 && opcode <= 0x9F) {             /* li */
                m->a = opcode & 0x0F;
                UPDATE_ZF(m->a);
                m->st = 1;
            } else if (opcode >= 0xA0 && opcode <= 0xAF) {             /* cyi */
                arg = (uint8_t)((opcode & 0x0F) - m->y);
                UPDATE_CF(arg);
                arg &= 0x0F;
                UPDATE_ST_Z(arg);
                m->zf = m->st ^ 1;
            } else if (opcode >= 0xB0 && opcode <= 0xBF) {             /* ci */
                arg = (uint8_t)((opcode & 0x0F) - m->a);
                UPDATE_CF(arg);
                arg &= 0x0F;
                UPDATE_ST_Z(arg);
                m->zf = m->st ^ 1;
            } else {                                                   /* jmp */
                if (TEST_ST())
                    m->pc = opcode & 0x3F;
                m->st = 1;
            }
            break;
        }
        m->icount -= oc;
        update_pio(m, oc);
    }
}
