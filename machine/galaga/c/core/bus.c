/* Galaga Core: memory and I/O map, power-on state, ROM loading (SPEC-cport.md 4.2, C17).
 *
 * Map (MAME galaga.cpp galaga_map), the same for all three CPUs except the ROM:
 *   0x0000-0x3FFF ROM (region image, zero filled beyond the chips; writes ignored)
 *   0x6800-0x6807 DSW read; 0x6800-0x681F WSG write; 0x6820-0x6827 LS259 3C;
 *   0x6830 watchdog; 0x7000-0x70FF / 0x7100 06xx data / control (stubs);
 *   shared RAM banks (machine.py RAM_RANGES) inside 0x8000-0x9FFF;
 *   0xA000-0xA007 LS259 5K (video latch).
 * Everything else, including the RAM holes, reads 0x00 (MAME address space
 * unmap value; the driver sets no unmap_value_high) and ignores writes.
 */
#include <string.h>

#include "machine.h"

/* DIP defaults: MAME galaga.cpp INPUT_PORTS_START(galaga) (used by galaga and
 * galagao); unused active-low switches read 1. DSWA 0xF7: difficulty 0x03,
 * demo sounds on (0x08 = 0), freeze off, rack test off, upright. DSWB 0x97:
 * coinage 0x07, bonus life 0x10, lives 0x80. Source of truth open (CO3). */
#define DSWA_DEFAULT 0xF7u
#define DSWB_DEFAULT 0x97u

static void cpu_reset(Z80Ctx *z)
{
    z->pc = 0;
    z->i = z->r = 0;
    z->iff1 = z->iff2 = 0;
    z->im = 0;
    z->halted = 0;
}

/* Power-on. LS259 latches clear all outputs at reset (MAME 74259.cpp
 * device_reset): IRQ enables 0, CPU2 NMI enabled (Q2 = 0), CPU1/CPU2 held in
 * reset (Q3 = 0). Inputs released. RAM 0x00 (ctest --seed replaces it). */
void machine_init(Machine *m)
{
    int c;

    memset(m, 0, sizeof(*m));
    for (c = 0; c < GALAGA_NCPU; c++)
        cpu_reset(&m->cpu[c]);
    m->cpu[1].in_reset = m->cpu[2].in_reset = 1;
    memset(m->in, 0xFF, sizeof(m->in));
    m->dswa = DSWA_DEFAULT;
    m->dswb = DSWB_DEFAULT;
}

int machine_load_roms(Machine *m, const char *refdir)
{
    int i;

    for (i = 0; i < GALAGA_NCHIPS; i++) {
        const GalagaChip *ch = &galaga_chips[i];
        char path[1024];
        FILE *f;
        size_t n;

        snprintf(path, sizeof(path), "%s/%s", refdir, ch->romfile);
        f = fopen(path, "rb");
        if (!f) {
            fprintf(stderr, "cannot open %s (make refs in machine/galaga)\n", path);
            return -1;
        }
        n = fread(&m->cpu[ch->cpu].rom[ch->base], 1, ch->size, f);
        fclose(f);
        if (n != ch->size) {
            fprintf(stderr, "%s: %zu bytes, expected %u\n", path, n, (unsigned)ch->size);
            return -1;
        }
    }
    return 0;
}

static int ram_index(uint16_t a)
{
    int i;

    for (i = 0; i < GALAGA_NRAMBANKS; i++)
        if (a >= galaga_ram_banks[i][0] && a < galaga_ram_banks[i][1])
            return (int)(a - GALAGA_DUMP_BASE);
    return -1;
}

/* LS259 3C (MAME galaga.cpp misclatch callbacks; they fire on change only). */
static void misclatch_w(Machine *m, unsigned bit, unsigned d)
{
    uint8_t old = m->misclatch;

    m->misclatch = (uint8_t)((old & ~(1u << bit)) | (d << bit));
    if (m->misclatch == old)
        return;
    switch (bit) {
    case 0:                                  /* irq1_clear_w */
        if (!d)
            m->cpu[0].irq = 0;
        break;
    case 1:                                  /* irq2_clear_w */
        if (!d)
            m->cpu[1].irq = 0;
        break;
    case 3:                                  /* RESET to CPU1, CPU2 (inverted) */
        m->cpu[1].in_reset = m->cpu[2].in_reset = !d;
        if (!d) {
            cpu_reset(&m->cpu[1]);
            cpu_reset(&m->cpu[2]);
        }
        break;
    default:                                 /* Q2 NMION: read by sched.c; Q4-Q7 unused */
        break;
    }
}

uint8_t bus_read(Machine *m, int cpu, uint16_t a)
{
    int r;

    if (a < 0x4000u)
        return m->cpu[cpu].rom[a];
    if (a >= DSW_BASE && a < DSW_BASE + 8u) {           /* bosco_dsw_r */
        unsigned o = a - DSW_BASE;
        return (uint8_t)(((m->dswb >> o) & 1u) | (((m->dswa >> o) & 1u) << 1));
    }
    if (a >= IO_06XX_DATA && a < IO_06XX_DATA + 0x100u)
        return 0x00;                                    /* 06xx data_r stub (4.4) */
    if (a == IO_06XX_CTRL)
        return m->io06xx_ctrl;                          /* 06xx ctrl_r stub */
    r = ram_index(a);
    return r >= 0 ? m->ram[r] : 0x00;
}

void bus_write(Machine *m, int cpu, uint16_t a, uint8_t v)
{
    int r;

    (void)cpu;
    if (a < 0x4000u)
        return;                                         /* nopw */
    if (a >= WSG_BASE && a < WSG_BASE + 0x20u) {
        m->wsg[a - WSG_BASE] = v & 0x0Fu;               /* recorded for the frontend */
        return;
    }
    if (a >= LATCH_IRQ1 && a < LATCH_IRQ1 + 8u) {
        misclatch_w(m, a - LATCH_IRQ1, v & 1u);
        return;
    }
    if (a == WATCHDOG) {
        m->watchdog_writes++;
        return;
    }
    if (a >= IO_06XX_DATA && a < IO_06XX_DATA + 0x100u) {
        m->io06xx_data = v;                             /* 06xx stub */
        return;
    }
    if (a == IO_06XX_CTRL) {
        m->io06xx_ctrl = v;                             /* 06xx stub: no NMI generation yet */
        return;
    }
    r = ram_index(a);
    if (r >= 0) {
        m->ram[r] = v;
        return;
    }
    if (a >= STAR_CTRL && a < STAR_CTRL + 8u) {         /* LS259 5K */
        unsigned b = a - STAR_CTRL;
        m->video_latch = (uint8_t)((m->video_latch & ~(1u << b)) | ((v & 1u) << b));
    }
}
