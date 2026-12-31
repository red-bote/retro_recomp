/* Galaga Core: memory map, ROM loading (SPEC-cport.md 4.2, C17, 4.9).
 *
 * Map (MAME 0.242 galaga.cpp galaga_map), the same for all three CPUs except the ROM:
 *   0x0000-0x3FFF ROM (region image, zero filled beyond the chips; writes ignored)
 *   0x6800-0x6807 DSW read; 0x6800-0x681F WSG write; 0x6820-0x6827 LS259 3C;
 *   0x6830 watchdog; 0x7000-0x70FF / 0x7100 06xx data / control;
 *   shared RAM banks (machine.py RAM_RANGES) inside 0x8000-0x9FFF;
 *   0xA000-0xA007 LS259 5K (video latch).
 * Everything else, including the RAM holes, reads 0x00 (MAME address space
 * unmap value; the driver sets no unmap_value_high) and ignores writes.
 */
#include <string.h>

#include "machine.h"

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
        n = fread(&m->rom[ch->cpu][ch->base], 1, ch->size, f);
        fclose(f);
        if (n != ch->size) {
            fprintf(stderr, "%s: %zu bytes, expected %u\n", path, n, (unsigned)ch->size);
            return -1;
        }
    }
    return 0;
}

static int load_file(const char *dir, const char *name, uint8_t *dst, size_t size)
{
    char path[1024];
    FILE *f;
    size_t n;

    snprintf(path, sizeof(path), "%s/%s", dir, name);
    f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "cannot open %s (tooling/cport/devrom.py, C34)\n", path);
        return -1;
    }
    n = fread(dst, 1, size, f);
    fclose(f);
    if (n != size) {
        fprintf(stderr, "%s: %zu bytes, expected %zu\n", path, n, size);
        return -1;
    }
    return 0;
}

/* Custom-chip MCU programs (C34), extracted by tooling/cport/devrom.py */
int machine_load_devroms(Machine *m, const char *dir)
{
    if (load_file(dir, "51xx.bin", m->mcu51.rom, sizeof(m->mcu51.rom)) != 0)
        return -1;
    return load_file(dir, "54xx.bin", m->mcu54.rom, sizeof(m->mcu54.rom));
}

static int ram_index(uint16_t a)
{
    int i;

    for (i = 0; i < GALAGA_NRAMBANKS; i++)
        if (a >= galaga_ram_banks[i][0] && a < galaga_ram_banks[i][1])
            return (int)(a - GALAGA_DUMP_BASE);
    return -1;
}

uint8_t bus_read(Machine *m, int cpu, uint16_t a)
{
    int r;

    if (a < 0x4000u)
        return m->rom[cpu][a];
    if (a >= DSW_BASE && a < DSW_BASE + 8u) {           /* bosco_dsw_r */
        unsigned o = a - DSW_BASE;
        return (uint8_t)(((m->dswb >> o) & 1u) | (((m->dswa >> o) & 1u) << 1));
    }
    if (a >= IO_06XX_DATA && a < IO_06XX_DATA + 0x100u)
        return n06_data_r(m);
    if (a == IO_06XX_CTRL)
        return n06_ctrl_r(m);
    r = ram_index(a);
    return r >= 0 ? m->ram[r] : 0x00;
}

void bus_write(Machine *m, int cpu, uint16_t a, uint8_t v)
{
    if (m->write_hook)
        m->write_hook(m, cpu, a, v, m->write_hook_ctx);
    bus_lift_store(m, cpu, a, v);
}

/* Lifted-routine access (lift.c, C45). Reads: device reads (06xx) refused,
 * everything else as bus_read (no side effects). */
int bus_lift_read(Machine *m, int cpu, uint16_t a, uint8_t *v)
{
    if ((a >= IO_06XX_DATA && a < IO_06XX_DATA + 0x100u) || a == IO_06XX_CTRL)
        return -1;
    *v = bus_read(m, cpu, a);
    return 0;
}

/* Writes: storage cell of a RAM or WSG write (undo log), NULL for an ignored
 * write (ROM, RAM holes, unmapped); -1 for a device with side effects (latch,
 * watchdog, 06xx, starfield / flip latch). LATCH_NMION (C51): the latch byte
 * and the NMI mask, which MAME nmion_w only sets (read by the scanline timer
 * between slices), are the two cells; *cell2 is NULL for every other address. */
int bus_lift_cell(Machine *m, int cpu, uint16_t a, uint8_t **cell, uint8_t **cell2)
{
    int r;
    (void)cpu;
    *cell = NULL;
    *cell2 = NULL;
    if (a == LATCH_NMION) {
        *cell = &m->misclatch;
        *cell2 = &m->sub2_nmi_mask;
        return 0;
    }
    if (a < 0x4000u)
        return 0;
    if (a >= WSG_BASE && a < WSG_BASE + 0x20u) {
        *cell = &m->wsg[a - WSG_BASE];
        return 0;
    }
    if ((a >= LATCH_IRQ1 && a < LATCH_IRQ1 + 8u) || a == WATCHDOG
        || (a >= IO_06XX_DATA && a < IO_06XX_DATA + 0x100u) || a == IO_06XX_CTRL
        || (a >= STAR_CTRL && a < STAR_CTRL + 8u))
        return -1;
    r = ram_index(a);
    if (r >= 0)
        *cell = &m->ram[r];
    return 0;
}

/* Store without the write hook (bus_write; lift.c after logging) */
void bus_lift_store(Machine *m, int cpu, uint16_t a, uint8_t v)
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
        latch_write(m, a - LATCH_IRQ1, v & 1u);
        return;
    }
    if (a == WATCHDOG) {
        m->watchdog_writes++;
        m->watchdog_counter = GALAGA_WATCHDOG_VBLANKS;  /* watchdog_reset (VBLANK count) */
        return;
    }
    if (a >= IO_06XX_DATA && a < IO_06XX_DATA + 0x100u) {
        n06_data_w(m, v);
        return;
    }
    if (a == IO_06XX_CTRL) {
        n06_ctrl_w(m, v);
        return;
    }
    r = ram_index(a);
    if (r >= 0) {
        m->ram[r] = v;
        return;
    }
    if (a >= STAR_CTRL && a < STAR_CTRL + 8u) {         /* LS259 5K: starfield, flip (no RAM effect) */
        unsigned b = a - STAR_CTRL;
        m->video_latch = (uint8_t)((m->video_latch & ~(1u << b)) | ((v & 1u) << b));
    }
}
