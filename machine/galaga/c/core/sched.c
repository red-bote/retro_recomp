/* Device scheduler (SPEC-cport.md 4.9 C32): MAME 0.242 device_scheduler,
 * emu_timer and device_execute_interface timing, see sched.h. Function names
 * follow MAME's; comments give the MAME function where the logic comes from.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sched.h"

#define ASSERT_LINE 1
#define CLEAR_LINE 0

static void timer_list_remove(Sched *s, SchedTimer *t)
{
    if (t->prev)
        t->prev->next = t->next;
    else if (s->timer_list == t)
        s->timer_list = t->next;
    if (t->next)
        t->next->prev = t->prev;
    t->prev = t->next = NULL;
}

/* device_scheduler::timer_list_insert */
static void timer_list_insert(Sched *s, SchedTimer *t)
{
    AttoTime expire = t->enabled ? t->expire : at_never();
    SchedTimer *prev = NULL, *cur;
    for (cur = s->timer_list; cur; prev = cur, cur = cur->next) {
        if (at_lt(expire, cur->expire)) {
            t->prev = prev;
            t->next = cur;
            if (prev)
                prev->next = t;
            else
                s->timer_list = t;
            cur->prev = t;
            return;
        }
    }
    if (prev)
        prev->next = t;
    else
        s->timer_list = t;
    t->prev = prev;
    t->next = NULL;
}

static void exec_abort_timeslice(Sched *s, SchedExec *e)  /* device_execute_interface::abort_timeslice */
{
    if (s->executing != e || !e->icount)
        return;
    {
        int delta = *e->icount;
        e->cycles_stolen += delta;
        e->cycles_running -= delta;
        *e->icount -= delta;
    }
}

static void sched_abort_timeslice(Sched *s)
{
    if (s->executing)
        exec_abort_timeslice(s, s->executing);
}

/* device_t::clocks_to_attotime of cycles_to_clocks(cycles) */
static AttoTime cycles_to_attotime(const SchedExec *e, uint64_t cycles)
{
    uint64_t clocks = cycles * e->clock_divider;
    if (clocks < e->clock)
        return at_make(0, (int64_t)clocks * e->attoseconds_per_clock);
    return at_make((int32_t)(clocks / e->clock), (int64_t)(clocks % e->clock) * e->attoseconds_per_clock);
}

AttoTime sched_exec_local_time(const SchedExec *e)        /* local_time */
{
    return e->localtime;
}

static AttoTime exec_local_time_running(const Sched *s, const SchedExec *e)
{
    if (s->executing == e) {
        int cycles = e->cycles_running - *e->icount;
        return at_add(e->localtime, cycles_to_attotime(e, (uint64_t)cycles));
    }
    return e->localtime;
}

AttoTime sched_time(const Sched *s)                       /* device_scheduler::time */
{
    if (s->callback_timer)
        return s->callback_timer_expire;
    if (s->executing)
        return exec_local_time_running(s, s->executing);
    return s->basetime;
}

void sched_init(Sched *s, AttoTime quantum)
{
    SchedTimer *sentinel;
    memset(s, 0, sizeof(*s));
    s->quantum = quantum;
    sentinel = &s->timers[0];          /* never-expiring timer: the list is never empty */
    sentinel->allocated = 1;
    sentinel->temporary = 1;
    sentinel->enabled = 0;
    sentinel->expire = at_never();
    sentinel->period = at_never();
    s->timer_list = sentinel;
}

SchedExec *sched_add_exec(Sched *s, const char *name, void *dev, int *icount, void (*run)(void *),
                          void (*set_input)(void *, int, int), void (*reset)(void *),
                          uint32_t clock, uint32_t clock_divider)
{
    SchedExec *e = &s->exec[s->nexec];
    int64_t attos;
    int l;
    memset(e, 0, sizeof(*e));
    e->name = name;
    e->index = s->nexec++;
    e->dev = dev;
    e->icount = icount;
    e->run = run;
    e->set_input = set_input;
    e->reset = reset;
    e->clock = clock;
    e->clock_divider = clock_divider;
    /* device_execute_interface::interface_clock_changed */
    e->cycles_per_second = (clock + clock_divider - 1) / clock_divider;   /* clocks_to_cycles */
    e->attoseconds_per_cycle = at_hz_to_as(e->cycles_per_second);
    e->attoseconds_per_clock = at_hz_to_as(clock);
    attos = e->attoseconds_per_cycle;
    e->divshift = 0;
    while (attos >= (1LL << 31)) {
        e->divshift++;
        attos >>= 1;
    }
    e->divisor = (uint32_t)attos;
    for (l = 0; l < 3; l++) {
        e->inputs[l].exec = e;
        e->inputs[l].line = l;
    }
    /* rebuild_execute_list: configuration order (all active at start) */
    {
        SchedExec **tail = &s->execute_list;
        while (*tail)
            tail = &(*tail)->nextexec;
        *tail = e;
        e->nextexec = NULL;
    }
    return e;
}

SchedTimer *sched_timer_alloc(Sched *s, SchedCallback cb, void *ctx)
{
    int i;
    for (i = 1; i < SCHED_MAX_TIMERS; i++) {
        SchedTimer *t = &s->timers[i];
        if (!t->allocated) {
            memset(t, 0, sizeof(*t));
            t->allocated = 1;
            t->cb = cb;
            t->ctx = ctx;
            t->enabled = 0;
            t->expire = at_never();
            t->period = at_never();
            timer_list_insert(s, t);   /* emu_timer::init inserts (disabled: sorts as never) */
            return t;
        }
    }
    s->overflow = 1;
    fprintf(stderr, "sched: timer pool exhausted\n");
    exit(3);
}

/* emu_timer::adjust */
void sched_timer_adjust(Sched *s, SchedTimer *t, AttoTime delay, int param, AttoTime period)
{
    if (s->callback_timer == t)
        s->callback_timer_modified = 1;
    t->param = param;
    t->enabled = 1;
    if (delay.sec < 0)
        delay = at_zero();
    t->start = sched_time(s);
    t->expire = at_add(t->start, delay);
    t->period = period;
    timer_list_remove(s, t);
    timer_list_insert(s, t);
    if (t == s->timer_list)
        sched_abort_timeslice(s);
}

/* device_scheduler::synchronize = timer_set(zero): a temporary timer */
void sched_synchronize(Sched *s, SchedCallback cb, void *ctx, int param)
{
    SchedTimer *t = sched_timer_alloc(s, cb, ctx);
    t->temporary = 1;
    sched_timer_adjust(s, t, at_zero(), param, at_zero());
}

int sched_suspended(const SchedExec *e, uint32_t reason)  /* suspended(): next state */
{
    return (e->nextsuspend & reason) != 0;
}

static void exec_suspend_resume_changed(Sched *s, SchedExec *e)
{
    s->suspend_changes_pending = 1;
    exec_abort_timeslice(s, e);
}

static void exec_suspend(Sched *s, SchedExec *e, uint32_t reason, int eatcycles)
{
    e->nextsuspend |= reason;
    e->nexteatcycles = eatcycles;
    exec_suspend_resume_changed(s, e);
}

static void exec_resume(Sched *s, SchedExec *e, uint32_t reason)
{
    e->nextsuspend &= ~reason;
    exec_suspend_resume_changed(s, e);
}

/* device_input::empty_event_queue */
static void empty_event_queue(Sched *s, void *ctx, int param)
{
    SchedInput *in = ctx;
    SchedExec *e = in->exec;
    int i;
    (void)param;
    for (i = 0; i < in->qindex; i++) {
        in->curstate = in->queue[i];
        if (in->line == SCHED_LINE_RESET) {
            if (in->curstate == ASSERT_LINE) {
                exec_suspend(s, e, SUSPEND_REASON_RESET, 1);
            } else if (sched_suspended(e, SUSPEND_REASON_RESET)) {
                e->reset(e->dev);
                exec_resume(s, e, SUSPEND_REASON_RESET);
            }
        } else {
            e->set_input(e->dev, in->line, in->curstate == ASSERT_LINE ? ASSERT_LINE : CLEAR_LINE);
        }
    }
    in->qindex = 0;
}

/* device_input::set_state_synced */
void sched_set_input_line(Sched *s, SchedExec *e, int line, int state)
{
    SchedInput *in = &e->inputs[line];
    int idx = in->qindex++;
    if (idx >= SCHED_QUEUE) {
        fprintf(stderr, "sched: input queue overflow on %s line %d\n", e->name, line);
        exit(3);
    }
    in->queue[idx] = state ? ASSERT_LINE : CLEAR_LINE;
    if (idx == 0)
        sched_synchronize(s, empty_event_queue, in, 0);
}

/* device_scheduler::rebuild_execute_list: active devices, then suspended */
static void rebuild_execute_list(Sched *s)
{
    SchedExec *active = NULL, **atail = &active, *susp = NULL, **stail = &susp;
    int i;
    for (i = 0; i < s->nexec; i++) {
        SchedExec *e = &s->exec[i];
        e->nextexec = NULL;
        if (e->suspend == 0) {
            *atail = e;
            atail = &e->nextexec;
        } else {
            *stail = e;
            stail = &e->nextexec;
        }
    }
    *atail = susp;
    s->execute_list = active;
}

static void apply_suspend_changes(Sched *s)
{
    uint32_t changed = 0;
    SchedExec *e;
    for (e = s->execute_list; e; e = e->nextexec) {
        changed |= e->suspend ^ e->nextsuspend;
        e->suspend = e->nextsuspend;
        e->eatcycles = e->nexteatcycles;
    }
    if (changed)
        rebuild_execute_list(s);
    else
        s->suspend_changes_pending = 0;
}

/* emu_timer::schedule_next_period */
static void schedule_next_period(Sched *s, SchedTimer *t)
{
    t->start = t->expire;
    t->expire = at_add(t->expire, t->period);
    timer_list_remove(s, t);
    timer_list_insert(s, t);
}

/* device_scheduler::execute_timers */
static void execute_timers(Sched *s)
{
    while (at_le(s->timer_list->expire, s->basetime)) {
        SchedTimer *t = s->timer_list;
        int was_enabled = t->enabled;
        if ((t->period.sec == 0 && t->period.as == 0) || at_is_never(t->period))
            t->enabled = 0;
        s->callback_timer_modified = 0;
        s->callback_timer = t;
        s->callback_timer_expire = t->expire;
        if (was_enabled && t->cb)
            t->cb(s, t->ctx, t->param);
        if (!s->callback_timer_modified) {
            if (t->temporary) {
                timer_list_remove(s, t);
                t->allocated = 0;
            } else {
                schedule_next_period(s, t);
            }
        }
    }
    s->callback_timer = NULL;
}

/* device_scheduler::timeslice */
void sched_timeslice(Sched *s)
{
    while (at_lt(s->basetime, s->timer_list->expire)) {
        AttoTime target = at_add(s->basetime, s->quantum);
        SchedExec *e;
        if (at_lt(s->timer_list->expire, target))
            target = s->timer_list->expire;
        if (s->suspend_changes_pending)
            apply_suspend_changes(s);
        for (e = s->execute_list; e; e = e->nextexec) {
            if ((e->suspend == 0 || e->eatcycles) && target.sec >= e->localtime.sec) {
                int64_t delta = target.as - e->localtime.as;
                if (delta < 0 && target.sec > e->localtime.sec)
                    delta += AT_PER_SEC;
                if (delta >= e->attoseconds_per_cycle) {
                    int ran = e->cycles_running =
                        (int)(uint32_t)(((uint64_t)delta >> e->divshift) / e->divisor);
                    AttoTime dt;
                    if (e->suspend == 0) {
                        e->cycles_stolen = 0;
                        s->executing = e;
                        *e->icount = e->cycles_running;
                        e->run(e->dev);
                        ran -= *e->icount;
                        ran -= e->cycles_stolen;
                    }
                    e->totalcycles += (uint64_t)ran;
                    if ((uint32_t)ran < e->cycles_per_second)
                        dt = at_make(0, e->attoseconds_per_cycle * ran);
                    else
                        dt = at_make((int32_t)((uint32_t)ran / e->cycles_per_second),
                                     (int64_t)((uint32_t)ran % e->cycles_per_second) * e->attoseconds_per_cycle);
                    e->localtime = at_add(e->localtime, dt);
                    if (at_lt(e->localtime, target))
                        target = at_lt(e->localtime, s->basetime) ? s->basetime : e->localtime;
                }
            }
        }
        s->executing = NULL;
        s->basetime = target;
    }
    execute_timers(s);
}
