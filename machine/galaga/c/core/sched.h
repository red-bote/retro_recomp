/* Device scheduler, model of MAME 0.242 emu/schedule.cpp and emu/diexec.cpp
 * (SPEC-cport.md 4.9 C32).
 *
 * - timeslice(): target = min(basetime + quantum, first timer); every
 *   executing (or suspended with eatcycles) device runs from its local time to
 *   the target in list order; a device that ends before the target (rounding,
 *   abort) lowers the target for the devices after it; basetime = target; then
 *   all timers with expire <= basetime fire in list order.
 * - Timers: list sorted by expire, a new timer goes after timers with the same
 *   expire; adjust() of the head timer during execution aborts the executing
 *   device's timeslice (synchronize() = temporary timer, zero delay).
 * - Input lines: set_input_line() queues the state and, for the first queued
 *   event, synchronizes; the queue is applied in the timer callback (RESET
 *   suspends / resets the device).
 * - Device list: active devices in configuration order, then suspended ones.
 * All times in AttoTime with MAME's integer arithmetic.
 */
#ifndef GALAGA_CORE_SCHED_H
#define GALAGA_CORE_SCHED_H

#include <stdint.h>

#include "attotime.h"

#define SCHED_MAX_EXEC 8
#define SCHED_MAX_TIMERS 256
#define SCHED_QUEUE 32

#define SUSPEND_REASON_HALT 0x0001u
#define SUSPEND_REASON_RESET 0x0002u
#define SUSPEND_REASON_DISABLE 0x0010u

typedef struct Sched Sched;
typedef struct SchedExec SchedExec;
typedef struct SchedTimer SchedTimer;

typedef void (*SchedCallback)(Sched *s, void *ctx, int param);

struct SchedTimer {
    AttoTime start, expire, period;
    int param;
    int enabled;
    int temporary;
    int allocated;
    SchedCallback cb;
    void *ctx;
    SchedTimer *prev, *next;
};

typedef struct {
    SchedExec *exec;
    int line;
    int qindex;
    int queue[SCHED_QUEUE];
    int curstate;
} SchedInput;

struct SchedExec {
    const char *name;
    int index;                      /* configuration order */
    int *icount;                    /* the device's cycle counter (MAME m_icountptr) */
    void (*run)(void *dev);         /* execute_run */
    void (*set_input)(void *dev, int line, int state);   /* execute_set_input */
    void (*reset)(void *dev);       /* device reset on RESET release */
    void *dev;
    uint32_t clock;                 /* device clock (Hz) */
    uint32_t clock_divider;         /* clocks per cycle (Z80 1, MB88xx 6) */
    uint32_t cycles_per_second;
    int64_t attoseconds_per_cycle;
    int64_t attoseconds_per_clock;
    int divshift;
    uint32_t divisor;
    int cycles_running, cycles_stolen;
    AttoTime localtime;
    uint64_t totalcycles;
    uint32_t suspend, nextsuspend;
    int eatcycles, nexteatcycles;
    SchedExec *nextexec;
    SchedInput inputs[3];           /* SCHED_LINE_IRQ0, SCHED_LINE_NMI, SCHED_LINE_RESET */
};

#define SCHED_LINE_IRQ0 0
#define SCHED_LINE_NMI 1
#define SCHED_LINE_RESET 2

struct Sched {
    AttoTime basetime;
    AttoTime quantum;
    SchedExec exec[SCHED_MAX_EXEC];
    int nexec;
    SchedExec *execute_list;
    SchedExec *executing;
    SchedTimer timers[SCHED_MAX_TIMERS];
    SchedTimer *timer_list;
    SchedTimer *callback_timer;
    AttoTime callback_timer_expire;
    int callback_timer_modified;
    int suspend_changes_pending;
    int overflow;                   /* timer pool exhausted */
};

void sched_init(Sched *s, AttoTime quantum);
SchedExec *sched_add_exec(Sched *s, const char *name, void *dev, int *icount, void (*run)(void *),
                          void (*set_input)(void *, int, int), void (*reset)(void *),
                          uint32_t clock, uint32_t clock_divider);
SchedTimer *sched_timer_alloc(Sched *s, SchedCallback cb, void *ctx);
void sched_timer_adjust(Sched *s, SchedTimer *t, AttoTime delay, int param, AttoTime period);
void sched_synchronize(Sched *s, SchedCallback cb, void *ctx, int param);
AttoTime sched_time(const Sched *s);
AttoTime sched_exec_local_time(const SchedExec *e);
void sched_set_input_line(Sched *s, SchedExec *e, int line, int state);
int sched_suspended(const SchedExec *e, uint32_t reason);
void sched_timeslice(Sched *s);

#endif
