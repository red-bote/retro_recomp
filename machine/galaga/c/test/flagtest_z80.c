/* Flag test ROM on the interpreter (SPEC-cport.md 4.8, C26 (1)).
 *
 *   flagtest_z80 <flagtest.ihx> <flagtest.watch> <out.raw> [<max seconds>]
 *
 * Runs the test program assembled for MAME (tooling/cport/flagtest.py) on
 * core/z80.c with the CPU0 view of the Galaga map that the program uses: ROM
 * 0x0000-0x3FFF from the Intel HEX (bytes not emitted 0xFF, as romtool.py split
 * fills the chips), RAM 0x8000-0x9FFF, everything else reads 0x00 and ignores
 * writes (watchdog, latches untouched by the program). Writes to the watched
 * addresses are logged in the trace.lua raw format ("W <frame> cpu0 <pc> w
 * <addr> <data> <cycles>", frame = cycles / 50,688, cycles at the start of the
 * writing instruction; the extra field is ignored by the parsers), so flagtest.py checkraw compares
 * the run with MAME's. Stops after the done marker or at the time limit.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "z80.h"

#define FRAME_CYCLES 50688u
#define CLOCK 3072000u
#define DONE 0x8BF0
#define DONE_VALUE 0xA5

typedef struct {
    uint8_t rom[0x4000];
    uint8_t ram[0x2000];
    uint8_t watch[0x10000];
    uint64_t cycles;
    Z80 *z;
    FILE *out;
    int done;
} Sys;

static uint8_t rd(void *u, uint16_t a)
{
    Sys *s = u;
    if (a < 0x4000)
        return s->rom[a];
    if (a >= 0x8000 && a < 0xA000)
        return s->ram[a - 0x8000];
    return 0x00;
}

static void wr(void *u, uint16_t a, uint8_t v)
{
    Sys *s = u;
    if (a >= 0x8000 && a < 0xA000)
        s->ram[a - 0x8000] = v;
    if (s->watch[a])
        fprintf(s->out, "W %u cpu0 %04x w %04x %02x %llu\n", (unsigned)(s->cycles / FRAME_CYCLES),
                s->z->prvpc, a, v, (unsigned long long)s->cycles);
    if (a == DONE && v == DONE_VALUE)
        s->done = 1;
}

static uint8_t in_(void *u, uint16_t p)
{
    (void)u; (void)p;
    return 0x00;
}

static void out_(void *u, uint16_t p, uint8_t v)
{
    (void)u; (void)p; (void)v;
}

static int load_ihx(const char *path, uint8_t *rom)
{
    char line[600];
    FILE *f = fopen(path, "r");
    if (!f)
        return -1;
    memset(rom, 0xFF, 0x4000);
    while (fgets(line, sizeof line, f)) {
        unsigned n, addr, typ, i, b;
        if (line[0] != ':' || sscanf(line + 1, "%2x%4x%2x", &n, &addr, &typ) != 3)
            continue;
        if (typ == 1)
            break;
        if (typ != 0)
            continue;
        for (i = 0; i < n; i++) {
            if (sscanf(line + 9 + 2 * i, "%2x", &b) != 1)
                return fclose(f), -1;
            if (addr + i < 0x4000)
                rom[addr + i] = (uint8_t)b;
        }
    }
    fclose(f);
    return 0;
}

static int load_watch(const char *path, uint8_t *watch)
{
    char line[256];
    FILE *f = fopen(path, "r");
    if (!f)
        return -1;
    while (fgets(line, sizeof line, f)) {
        char cpu[16], rw[8];
        unsigned lo, hi;
        int k = sscanf(line, "%15s %7s %x %x", cpu, rw, &lo, &hi);
        if (line[0] == '#' || k < 3)
            continue;
        if (k == 3)
            hi = lo;
        for (; lo <= hi && lo < 0x10000; lo++)
            watch[lo] = 1;
    }
    fclose(f);
    return 0;
}

int main(int argc, char **argv)
{
    static Sys s;
    Z80 z;
    Z80Bus bus = { rd, wr, in_, out_, &s };
    uint64_t limit;

    if (argc < 4) {
        fprintf(stderr, "usage: flagtest_z80 <flagtest.ihx> <flagtest.watch> <out.raw> [<max seconds>]\n");
        return 2;
    }
    if (load_ihx(argv[1], s.rom) || load_watch(argv[2], s.watch)) {
        fprintf(stderr, "flagtest_z80: cannot read %s or %s\n", argv[1], argv[2]);
        return 2;
    }
    s.out = fopen(argv[3], "w");
    if (!s.out) {
        perror(argv[3]);
        return 2;
    }
    limit = (uint64_t)(argc > 4 ? atoi(argv[4]) : 2400) * CLOCK;
    z80_init_tables();
    memset(&z, 0, sizeof z);
    z.bus = &bus;
    z80_power_on(&z);
    z80_reset(&z);
    s.z = &z;
    while (!s.done && s.cycles < limit)
        s.cycles += (uint64_t)z80_step(&z);
    fclose(s.out);
    printf("flagtest_z80: %s at frame %u (%llu cycles)\n", s.done ? "done" : "time limit",
           (unsigned)(s.cycles / FRAME_CYCLES), (unsigned long long)s.cycles);
    return s.done ? 0 : 1;
}
