/* Galaga C port core state and bus interface (SPEC-cport.md C15-C18).
 *
 * Scaffold (plan step 2a): CPU contexts exist but execute no instructions yet.
 * The bus, scheduler events and per-frame RAM dump are functional; instruction
 * execution and flags arrive with cgen.py (plan step 2b/3). Machine constants
 * come from the generated galaga_machine.h (C16).
 */
#ifndef GALAGA_CORE_MACHINE_H
#define GALAGA_CORE_MACHINE_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "galaga_machine.h"

#define GALAGA_ROM_SIZE 0x10000 /* per-CPU program-space image (only chips loaded) */
#define GALAGA_RAM_SIZE GALAGA_DUMP_SIZE /* shared RAM 0x8000-0x9FFF */

/* One Z80 program context. Field layout is enough for the generated baseline
 * (C9); none of these are executed in the scaffold. */
typedef struct {
    uint16_t af, bc, de, hl;
    uint16_t af2, bc2, de2, hl2;
    uint16_t ix, iy, sp, pc;
    uint8_t i, r, iff1, iff2, im, halted;
    uint64_t cycles;   /* absolute cycle count */
    int irq;           /* level-triggered INT input (0/1) */
    int nmi;           /* latched NMI edge (consumed by the CPU in step 3) */
    int in_reset;      /* held in reset while the LS259 Q3 output is 0 */
    uint8_t rom[GALAGA_ROM_SIZE];
} Z80Ctx;

typedef struct {
    uint8_t ram[GALAGA_RAM_SIZE];      /* shared RAM, holes kept 0 */
    Z80Ctx cpu[GALAGA_NCPU];
    uint8_t in[GALAGA_NPORTS];         /* IN0, IN1: active-low, 1 = released (51xx input, C10) */
    uint8_t dswa, dswb;                /* DIP switch banks (MAME defaults, bus.c; CO3) */
    uint8_t misclatch;                 /* LS259 3C Q0-Q7 (IRQ/NMI/reset) */
    uint8_t video_latch;               /* LS259 5K Q0-Q7 (starfield/flip) */
    uint8_t wsg[0x20];                 /* recorded WSG register writes */
    uint8_t io06xx_data, io06xx_ctrl;  /* 06xx register stubs */
    uint64_t watchdog_writes;
    uint32_t frame;                    /* completed frames */
    uint64_t total_cycles;             /* absolute cycle count at frame start */
} Machine;

/* bus.c */
void machine_init(Machine *m);
int machine_load_roms(Machine *m, const char *refdir); /* 0 on success */
uint8_t bus_read(Machine *m, int cpu, uint16_t addr);
void bus_write(Machine *m, int cpu, uint16_t addr, uint8_t val);

/* sched.c */
#define GALAGA_FRAME_CYCLES 50688u /* 192 cycles/line * 264 lines */
#define GALAGA_QUANTUM 512u        /* MAME max quantum 1/6000 s */
#define GALAGA_NSLICES (GALAGA_FRAME_CYCLES / GALAGA_QUANTUM) /* 99 */

void machine_run_frame(Machine *m);

/* inputs.c: event list from tooling/cport/machine_c.py --inputs (same parser as
 * the MAME reference run, trace.py parse_inputs) */
enum { INPUT_PRESS, INPUT_POKE };
typedef struct {
    int kind;
    int port;          /* press: 0 = IN0, 1 = IN1 */
    uint8_t mask;      /* press: bit(s) pressed (driven low) */
    uint32_t on, off;  /* press: frames [on, off); poke: frame = on */
    int cpu;           /* poke: CPU whose program space is written */
    uint16_t addr;     /* poke: first address */
    size_t n;          /* poke: byte count */
    uint8_t *data;     /* poke: bytes */
} InputEvent;

int inputs_load(const char *path, InputEvent **out, size_t *n); /* 0 on success */
void inputs_free(InputEvent *ev, size_t n);
/* Frame start, after the dump (trace.lua T12 order): presses, then pokes. */
void inputs_apply(Machine *m, const InputEvent *ev, size_t n, uint32_t frame);

/* ramdump.c: records [frame u32 LE][GALAGA_DUMP_SIZE bytes] */
int ramdump_write(FILE *f, Machine *m, uint32_t frame);

#endif /* GALAGA_CORE_MACHINE_H */
