/* Galaga C port core state and bus interface (SPEC-cport.md C15-C18, 4.9).
 *
 * Plan step 3b: three interpreted Z80s (core/z80.c), the 51xx and 54xx MCUs
 * (core/mb88.c), the 06xx, LS259 latches, screen timing (VBLANK, CPU2 NMI),
 * watchdog and MAME's sound update timer, all driven by the MAME 0.242
 * scheduler model (core/sched.c). Machine constants come from the generated
 * galaga_machine.h (C16).
 */
#ifndef GALAGA_CORE_MACHINE_H
#define GALAGA_CORE_MACHINE_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "galaga_machine.h"
#include "mb88.h"
#include "sched.h"
#include "z80.h"
#include "cpugen.h"

#define GALAGA_ROM_SIZE 0x10000 /* per-CPU program-space image (only chips loaded) */
#define GALAGA_RAM_SIZE GALAGA_DUMP_SIZE /* shared RAM 0x8000-0x9FFF */

/* Clocks (MAME 0.242 galaga.cpp, MASTER_CLOCK 18.432 MHz) */
#define GALAGA_CPU_CLOCK 3072000u      /* MASTER_CLOCK / 6 */
#define GALAGA_MCU_CLOCK 1536000u      /* MASTER_CLOCK / 6 / 2, internally / 6 */
#define GALAGA_06XX_CLOCK 48000u       /* MASTER_CLOCK / 6 / 64 */
#define GALAGA_PIXEL_CLOCK 6144000u    /* MASTER_CLOCK / 3 */
#define GALAGA_HTOTAL 384
#define GALAGA_VTOTAL 264
#define GALAGA_VBSTART 224             /* visible lines 0-223 */
#define GALAGA_QUANTUM_HZ 6000u        /* set_maximum_quantum */
#define GALAGA_SOUND_UPDATE_HZ 50u     /* sound_manager STREAMS_UPDATE_FREQUENCY */
#define GALAGA_WATCHDOG_VBLANKS 8
#define GALAGA_FRAME_CYCLES 50688u     /* 192 cycles/line * 264 lines (4.1) */

typedef struct Machine Machine;

typedef struct {
    Machine *m;
    int cpu;
} CpuCtx;

/* Called at each VBLANK start before the VBLANK callbacks, where MAME runs the
 * Lua frame hook (trace.lua dump, presses, pokes) and the input port update. */
typedef void (*FrameHook)(Machine *m, void *ctx);

struct Machine {
    Sched sched;
    Z80 cpu[GALAGA_NCPU];
    Z80Bus zbus[GALAGA_NCPU];
    CpuCtx zctx[GALAGA_NCPU];
    void (*zrun[GALAGA_NCPU])(Z80 *z);    /* generated execute or z80_execute (C41) */
    uint16_t lift_idx[GALAGA_NCPU][0x10000]; /* lifted routine per entry PC: registry index + 1 (C45) */
    SchedExec *zexec[GALAGA_NCPU];
    uint8_t rom[GALAGA_NCPU][GALAGA_ROM_SIZE];
    Mb88 mcu51, mcu54;
    Mb88Bus mbus51, mbus54;
    SchedExec *xexec51, *xexec54;

    uint8_t ram[GALAGA_RAM_SIZE];      /* shared RAM, holes kept 0 */
    uint8_t in[GALAGA_NPORTS];         /* IN0, IN1: active-low, 1 = released (51xx R ports) */
    uint8_t dswa, dswb;                /* DIP switch banks (machine.py DIP_DEFAULTS) */
    uint8_t misclatch;                 /* LS259 3C Q0-Q7 */
    uint8_t video_latch;               /* LS259 5K Q0-Q7 */
    uint8_t main_irq_mask, sub_irq_mask, sub2_nmi_mask;
    uint8_t wsg[0x20];                 /* recorded WSG register writes */

    /* Namco 06xx */
    uint8_t n06_control;
    int n06_next_timer_state, n06_read_stretch;
    SchedTimer *n06_timer;
    SchedTimer *serial51_timer, *serial54_timer;   /* MB88xx serial timers */
    /* Namco 51xx / 54xx glue */
    uint8_t n51_porto;
    int n51_rw;
    uint8_t n54_cmd;

    /* screen */
    int64_t frame_period, scantime, pixeltime, vblank_period;
    AttoTime vblank_start_time, vblank_end_time;
    SchedTimer *vblank_begin_timer, *vblank_end_timer, *scanline0_timer;
    SchedTimer *cpu3_timer, *sound_timer;
    uint32_t frame_number;             /* screen_device::frame_number (VBLANK end) */
    int watchdog_counter;
    uint64_t watchdog_writes;

    FrameHook frame_hook;
    void *frame_hook_ctx;
    /* diagnosis: called for every CPU write (ctest --watch) */
    void (*write_hook)(Machine *m, int cpu, uint16_t addr, uint8_t val, void *ctx);
    void *write_hook_ctx;
    int error;                         /* watchdog fired, MCU serial use */
};

/* bus.c */
void machine_init(Machine *m);                       /* power-on and reset (time 0) */
int machine_load_roms(Machine *m, const char *refdir); /* 0 on success */
int machine_load_devroms(Machine *m, const char *dir); /* 51xx.bin, 54xx.bin; 0 on success */
uint8_t bus_read(Machine *m, int cpu, uint16_t addr);
void bus_write(Machine *m, int cpu, uint16_t addr, uint8_t val);
int bus_lift_read(Machine *m, int cpu, uint16_t addr, uint8_t *val);      /* lift.c (C45) */
int bus_lift_cell(Machine *m, int cpu, uint16_t addr, uint8_t **cell, uint8_t **cell2);
void bus_lift_store(Machine *m, int cpu, uint16_t addr, uint8_t val);

/* galaga.c: devices and timers on the scheduler */
void machine_start(Machine *m);                      /* after ROM load: timers, reset */
void machine_use_interpreter(Machine *m, int cpu);   /* ctest --interp (C41) */
void machine_run_timeslice(Machine *m);
void latch_write(Machine *m, unsigned bit, unsigned d);
uint8_t n06_data_r(Machine *m);
void n06_data_w(Machine *m, uint8_t v);
uint8_t n06_ctrl_r(Machine *m);
void n06_ctrl_w(Machine *m, uint8_t v);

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
/* Frame hook, after the dump (trace.lua T12 order): presses, then pokes. */
void inputs_apply(Machine *m, const InputEvent *ev, size_t n, uint32_t frame);

/* ramdump.c: records [frame u32 LE][GALAGA_DUMP_SIZE bytes] */
int ramdump_write(FILE *f, Machine *m, uint32_t frame);

#endif /* GALAGA_CORE_MACHINE_H */
