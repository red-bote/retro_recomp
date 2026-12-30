/* Fujitsu MB88xx MCU interpreter (MB8843 / MB8844: 1 KB program, 64 nibbles
 * data), SPEC-cport.md 4.9 C34. Behavior and cycle counts as MAME 0.242
 * src/devices/cpu/mb88xx/mb88xx.cpp: one machine cycle per instruction, two
 * for jpa / en / dis / call / jpl, three more for an interrupt entry; internal
 * timer prescaler 32; external counter input (TC) via mb88_clock_w. Serial
 * port as MAME: enable mode 0x20 starts a periodic timer at clock / 6 (owned by
 * the caller through `serial_timer`), each tick shifts SI into SB, sets the
 * full flag after 4 ticks and stops the timer after 1000 ticks without tsts;
 * other serial modes stop the run (MAME: fatalerror).
 */
#ifndef GALAGA_CORE_MB88_H
#define GALAGA_CORE_MB88_H

#include <stdint.h>

typedef struct {
    uint8_t (*read_k)(void *user);
    void (*write_o)(void *user, uint8_t v);
    void (*write_p)(void *user, uint8_t v);
    uint8_t (*read_r)(void *user, int port);       /* ports 0-3 */
    void (*write_r)(void *user, int port, uint8_t v);
    uint8_t (*read_si)(void *user);
    void (*serial_timer)(void *user, int enable);  /* start periodic (1) / stop (0) */
    void *user;
} Mb88Bus;

typedef struct {
    uint8_t pc, pa;
    uint16_t sp[4];
    uint8_t si, a, x, y;
    uint8_t st, zf, cf, vf, sf, nf;
    uint8_t pio;
    uint8_t th, tl, tp, ctr;
    uint8_t sb;
    uint16_t sbcount;
    uint8_t pending;
    int icount;
    int error;                     /* unsupported feature used (serial) */
    uint8_t rom[0x400];
    uint8_t ram[0x40];
    const Mb88Bus *bus;
} Mb88;

void mb88_power_on(Mb88 *m);              /* device_start (ctr = 0) and RAM clear */
void mb88_reset(Mb88 *m);                 /* device_reset */
void mb88_set_irq_line(Mb88 *m, int state); /* execute_set_input */
void mb88_clock_w(Mb88 *m, int state);    /* external counter (TC) input */
void mb88_execute(Mb88 *m);               /* execute_run: until icount <= 0 */
void mb88_serial_tick(Mb88 *m);           /* serial timer callback */

#endif
