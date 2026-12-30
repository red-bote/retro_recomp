/* Galaga Core: devices on the scheduler (SPEC-cport.md 4.9, C31-C34).
 *
 * MAME 0.242 sources modeled here:
 *   drivers/galaga.cpp   galaga machine config, misclatch callbacks, vblank_irq,
 *                        cpu3_interrupt_callback (CPU2 NMI at lines 64 / 192)
 *   machine/namco06.cpp  06xx: control / data, NMI timer, chip select, R/W
 *   machine/namco51.cpp  51xx: MB8843 ports K, O, R0-R3, P; RESET, IRQ, TC
 *   audio/namco54.cpp    54xx: MB8844 ports K, R0, O, R1; RESET, IRQ
 *   emu/screen.cpp       configure, time_until_pos, vblank_begin / vblank_end,
 *                        scanline 0 timer; frame_number counts VBLANK ends
 *   emu/sound.cpp        sound_manager update timer (50 Hz)
 *   machine/watchdog.cpp VBLANK-count watchdog (8)
 *   machine/74259.cpp    LS259: callbacks on change only, outputs cleared at reset
 * Every timer that MAME runs is created here, including those without an effect
 * on emulated state (scanline 0, VBLANK end, sound update), because each one
 * ends a scheduler timeslice and so changes the CPU interleave.
 */
#include <stdlib.h>
#include <string.h>

#include "machine.h"
#include "lift.h"

#define ASSERT_LINE 1
#define CLEAR_LINE 0

/* ---- Z80 bus ---------------------------------------------------------- */

static uint8_t z_read(void *u, uint16_t a)
{
    CpuCtx *c = u;
    return bus_read(c->m, c->cpu, a);
}

static void z_write(void *u, uint16_t a, uint8_t v)
{
    CpuCtx *c = u;
    bus_write(c->m, c->cpu, a, v);
}

static uint8_t z_in(void *u, uint16_t p)
{
    (void)u; (void)p;
    return 0x00;                                 /* no I/O space mapped */
}

static void z_out(void *u, uint16_t p, uint8_t v)
{
    (void)u; (void)p; (void)v;
}

/* Generated code where cgen.py produced it, else the interpreter (C41) */
static void z_run(void *dev)
{
    Z80 *z = dev;
    const CpuCtx *c = z->bus->user;
    c->m->zrun[c->cpu](z);
}

void machine_use_interpreter(Machine *m, int cpu)
{
    m->zrun[cpu] = z80_execute;
}

static void z_set_input(void *dev, int line, int state)
{
    if (line == SCHED_LINE_NMI)
        z80_set_nmi_line((Z80 *)dev, state);
    else
        z80_set_irq_line((Z80 *)dev, state);
}

static void z_reset(void *dev)
{
    z80_reset((Z80 *)dev);
}

/* ---- MB88xx (51xx, 54xx) ------------------------------------------------ */

static void mb_run(void *dev)
{
    mb88_execute((Mb88 *)dev);
}

static void mb_set_input(void *dev, int line, int state)
{
    (void)line;
    mb88_set_irq_line((Mb88 *)dev, state);
}

static void mb_reset(void *dev)
{
    mb88_reset((Mb88 *)dev);
}

/* 51xx: K = R/W << 3 | O & 7; R0-R3 = IN0 low, IN0 high, IN1 low, IN1 high */
static uint8_t n51_k_r(void *u)
{
    Machine *m = u;
    return (uint8_t)((m->n51_rw << 3) | (m->n51_porto & 0x07));
}

static uint8_t n51_r_r(void *u, int port)
{
    Machine *m = u;
    switch (port) {
    case 0: return m->in[0] & 0x0F;
    case 1: return m->in[0] >> 4;
    case 2: return m->in[1] & 0x0F;
    default: return m->in[1] >> 4;
    }
}

static void n51_o_w_sync(Sched *s, void *ctx, int param)
{
    Machine *m = ctx;
    uint8_t out = (uint8_t)(param & 0x0F);
    (void)s;
    if (param & 0x10)
        m->n51_porto = (uint8_t)((m->n51_porto & 0x0F) | (out << 4));
    else
        m->n51_porto = (uint8_t)((m->n51_porto & 0xF0) | out);
}

static void n51_o_w(void *u, uint8_t v)
{
    Machine *m = u;
    sched_synchronize(&m->sched, n51_o_w_sync, m, v);
}

static void n51_p_w(void *u, uint8_t v)
{
    (void)u; (void)v;                            /* galaga_state::out: LEDs, coin counters */
}

static void mb_r_w_none(void *u, int port, uint8_t v)
{
    (void)u; (void)port; (void)v;
}

static uint8_t mb_si_none(void *u)
{
    (void)u;
    return 0;                                    /* SI not connected (resolve_safe(0)) */
}

/* MB88xx serial timer: from_hz(clock / SERIAL_PRESCALE) periodic, or never */
static void serial_timer_ctl(Machine *m, SchedTimer *t, int enable)
{
    if (enable) {
        AttoTime p = at_from_hz(GALAGA_MCU_CLOCK / 6);
        sched_timer_adjust(&m->sched, t, p, 0, p);
    } else {
        sched_timer_adjust(&m->sched, t, at_never(), 0, at_never());
    }
}

static void serial51_ctl(void *u, int enable)
{
    Machine *m = u;
    serial_timer_ctl(m, m->serial51_timer, enable);
}

static void serial54_ctl(void *u, int enable)
{
    Machine *m = u;
    serial_timer_ctl(m, m->serial54_timer, enable);
}

static void serial51_tick(Sched *s, void *ctx, int param)
{
    (void)s; (void)param;
    mb88_serial_tick(&((Machine *)ctx)->mcu51);
}

static void serial54_tick(Sched *s, void *ctx, int param)
{
    (void)s; (void)param;
    mb88_serial_tick(&((Machine *)ctx)->mcu54);
}

static void n51_rw_sync(Sched *s, void *ctx, int param)
{
    (void)s;
    ((Machine *)ctx)->n51_rw = param;
}

static void n51_write_sync(Sched *s, void *ctx, int param)
{
    (void)s;
    ((Machine *)ctx)->n51_porto = (uint8_t)param;
}

/* 54xx: K = command >> 4, R0 = command & 0x0F, other R ports 0; O, R1 to the
 * discrete sound circuit (no effect here) */
static uint8_t n54_k_r(void *u)
{
    return (uint8_t)(((Machine *)u)->n54_cmd >> 4);
}

static uint8_t n54_r_r(void *u, int port)
{
    return port == 0 ? (uint8_t)(((Machine *)u)->n54_cmd & 0x0F) : 0;
}

static void n54_o_w(void *u, uint8_t v)
{
    (void)u; (void)v;
}

static void n54_write_sync(Sched *s, void *ctx, int param)
{
    (void)s;
    ((Machine *)ctx)->n54_cmd = (uint8_t)param;
}

/* ---- 06xx (namco06.cpp) ------------------------------------------------- */

static void n06_set_nmi(Machine *m, int state)
{
    if (!sched_suspended(m->zexec[0], SUSPEND_REASON_HALT | SUSPEND_REASON_RESET | SUSPEND_REASON_DISABLE))
        sched_set_input_line(&m->sched, m->zexec[0], SCHED_LINE_NMI, state);
}

static void n06_chipsel(Machine *m, int chip, int state)
{
    if (chip == 0)
        sched_set_input_line(&m->sched, m->xexec51, SCHED_LINE_IRQ0, state);
    else if (chip == 3)
        sched_set_input_line(&m->sched, m->xexec54, SCHED_LINE_IRQ0, state);
}

static void n06_nmi_generate(Sched *s, void *ctx, int param)
{
    Machine *m = ctx;
    int next = m->n06_next_timer_state;
    (void)param;
    if (next)                                    /* rw[0]: 51xx; rw[1-3] not connected */
        sched_synchronize(s, n51_rw_sync, m, (m->n06_control >> 4) & 1);
    if (next && !m->n06_read_stretch)
        n06_set_nmi(m, ASSERT_LINE);
    else
        n06_set_nmi(m, CLEAR_LINE);
    m->n06_read_stretch = 0;
    n06_chipsel(m, 0, (m->n06_control & 0x01) && next);
    n06_chipsel(m, 3, (m->n06_control & 0x08) && next);
    m->n06_next_timer_state = !next;
}

uint8_t n06_data_r(Machine *m)
{
    uint8_t result = 0xFF;
    if (!(m->n06_control & 0x10))
        return 0;                                /* read in write mode */
    if (m->n06_control & 0x01)
        result &= m->n51_porto;                  /* 51xx read() */
    return result;                               /* chips 1-3: no read callback (0xFF) */
}

static void n06_write_sync(Sched *s, void *ctx, int param)
{
    Machine *m = ctx;
    if (m->n06_control & 0x10)
        return;                                  /* write in read mode */
    if (m->n06_control & 0x01)
        sched_synchronize(s, n51_write_sync, m, param);
    if (m->n06_control & 0x08)
        sched_synchronize(s, n54_write_sync, m, param);
}

void n06_data_w(Machine *m, uint8_t v)
{
    sched_synchronize(&m->sched, n06_write_sync, m, v);
}

uint8_t n06_ctrl_r(Machine *m)
{
    return m->n06_control;
}

static void n06_ctrl_w_sync(Sched *s, void *ctx, int param)
{
    Machine *m = ctx;
    m->n06_control = (uint8_t)param;
    if ((m->n06_control & 0xE0) == 0) {
        sched_timer_adjust(s, m->n06_timer, at_never(), 0, at_never());
        m->n06_next_timer_state = 1;
        n06_set_nmi(m, CLEAR_LINE);
        n06_chipsel(m, 0, CLEAR_LINE);
        n06_chipsel(m, 3, CLEAR_LINE);
    } else {
        unsigned shifts = (m->n06_control & 0xE0u) >> 5;
        uint32_t divisor = 1u << shifts;
        AttoTime period = at_div(at_from_hz(GALAGA_06XX_CLOCK / divisor), 2);
        AttoTime delay = at_div(at_from_hz(GALAGA_06XX_CLOCK), 4);
        if (m->n06_control & 0x10) {
            n06_set_nmi(m, CLEAR_LINE);
            m->n06_read_stretch = 1;
        } else {
            m->n06_read_stretch = 0;
        }
        if (!m->n06_next_timer_state)
            sched_timer_adjust(s, m->n06_timer, at_add(delay, at_from_hz(GALAGA_06XX_CLOCK / divisor)), 0, period);
        else
            sched_timer_adjust(s, m->n06_timer, delay, 0, period);
    }
}

void n06_ctrl_w(Machine *m, uint8_t v)
{
    sched_synchronize(&m->sched, n06_ctrl_w_sync, m, v);
}

/* ---- LS259 3C (misclatch) ------------------------------------------------ */

static void misclatch_cb(Machine *m, unsigned bit, unsigned d)
{
    Sched *s = &m->sched;
    switch (bit) {
    case 0:                                      /* irq1_clear_w */
        m->main_irq_mask = (uint8_t)d;
        if (!d)
            sched_set_input_line(s, m->zexec[0], SCHED_LINE_IRQ0, CLEAR_LINE);
        break;
    case 1:                                      /* irq2_clear_w */
        m->sub_irq_mask = (uint8_t)d;
        if (!d)
            sched_set_input_line(s, m->zexec[1], SCHED_LINE_IRQ0, CLEAR_LINE);
        break;
    case 2:                                      /* nmion_w */
        m->sub2_nmi_mask = (uint8_t)!d;
        break;
    case 3:                                      /* RESET: sub, sub2 (inverted), 51xx, 54xx */
        sched_set_input_line(s, m->zexec[1], SCHED_LINE_RESET, !d);
        sched_set_input_line(s, m->zexec[2], SCHED_LINE_RESET, !d);
        sched_set_input_line(s, m->xexec51, SCHED_LINE_RESET, !d);
        sched_set_input_line(s, m->xexec54, SCHED_LINE_RESET, !d);
        break;
    default:
        break;
    }
}

void latch_write(Machine *m, unsigned bit, unsigned d)  /* write_d0: update_bit */
{
    if (((m->misclatch >> bit) & 1u) == d)
        return;
    m->misclatch = (uint8_t)((m->misclatch & ~(1u << bit)) | (d << bit));
    misclatch_cb(m, bit, d);
}

static void misclatch_reset(Machine *m)        /* clear_outputs(0) from 0xFF */
{
    uint8_t changed = m->misclatch;
    unsigned bit;
    m->misclatch = 0;
    for (bit = 0; bit < 8; bit++)
        if (changed & (1u << bit))
            misclatch_cb(m, bit, 0);
}

/* ---- screen (screen.cpp) ------------------------------------------------- */

static AttoTime time_until_pos(Machine *m, int vpos, int hpos)
{
    int64_t targetdelta, curdelta;
    vpos += GALAGA_VTOTAL - GALAGA_VBSTART;
    vpos %= GALAGA_VTOTAL;
    targetdelta = (int64_t)vpos * m->scantime + (int64_t)hpos * m->pixeltime;
    curdelta = at_as_attoseconds(at_sub(sched_time(&m->sched), m->vblank_start_time));
    if (targetdelta <= curdelta + m->pixeltime / 2)
        targetdelta += m->frame_period;
    while (targetdelta <= curdelta)
        targetdelta += m->frame_period;
    return at_make(0, targetdelta - curdelta);
}

static AttoTime time_until_vblank_end(Machine *m)
{
    AttoTime now = sched_time(&m->sched);
    AttoTime target = m->vblank_end_time;
    int vblank = at_lt(now, m->vblank_end_time);   /* screen_device::vblank() */
    if (!vblank)
        target = at_add(target, at_make(0, m->frame_period));
    return at_sub(target, now);
}

static void vblank_begin(Sched *s, void *ctx, int param)
{
    Machine *m = ctx;
    (void)param;
    m->vblank_start_time = sched_time(s);
    m->vblank_end_time = at_add(m->vblank_start_time, at_make(0, m->vblank_period));
    if (m->frame_hook)                           /* video frame_update: Lua hook, input ports */
        m->frame_hook(m, m->frame_hook_ctx);
    if (--m->watchdog_counter == 0) {            /* watchdog_vblank */
        fprintf(stderr, "galaga: watchdog fired at frame %u\n", m->frame_number);
        m->error = 1;
    }
    /* screen_vblank(1): galaga_state::screen_vblank_galaga (no effect on
     * VBLANK start), vblank_irq, 51xx vblank (TC low) */
    if (m->main_irq_mask)
        sched_set_input_line(s, m->zexec[0], SCHED_LINE_IRQ0, ASSERT_LINE);
    if (m->sub_irq_mask)
        sched_set_input_line(s, m->zexec[1], SCHED_LINE_IRQ0, ASSERT_LINE);
    mb88_clock_w(&m->mcu51, 0);
    sched_timer_adjust(s, m->vblank_begin_timer, time_until_pos(m, GALAGA_VBSTART, 0), 0, at_never());
    sched_timer_adjust(s, m->vblank_end_timer, time_until_vblank_end(m), 0, at_never());
}

static void vblank_end(Sched *s, void *ctx, int param)
{
    Machine *m = ctx;
    (void)s; (void)param;
    mb88_clock_w(&m->mcu51, 1);                  /* 51xx vblank(0): TC high */
    m->frame_number++;
}

static void scanline0(Sched *s, void *ctx, int param)
{
    Machine *m = ctx;
    (void)param;
    sched_timer_adjust(s, m->scanline0_timer, time_until_pos(m, 0, 0), 0, at_never());  /* reset_partial_updates */
}

static void cpu3_interrupt(Sched *s, void *ctx, int scanline)
{
    Machine *m = ctx;
    if (m->sub2_nmi_mask) {                      /* pulse_input_line(NMI, zero) */
        sched_set_input_line(s, m->zexec[2], SCHED_LINE_NMI, ASSERT_LINE);
        sched_set_input_line(s, m->zexec[2], SCHED_LINE_NMI, CLEAR_LINE);
    }
    scanline += 128;
    if (scanline >= 272)
        scanline = 64;
    sched_timer_adjust(s, m->cpu3_timer, time_until_pos(m, scanline, 0), scanline, at_never());
}

static void sound_update(Sched *s, void *ctx, int param)
{
    (void)s; (void)ctx; (void)param;             /* stream flush: no emulated state */
}

/* ---- construction, power-on, reset ---------------------------------------- */

void machine_init(Machine *m)
{
    int c;

    memset(m, 0, sizeof(*m));
    z80_init_tables();                           /* flag tables (z80flags.c) */
    memset(m->in, 0xFF, sizeof(m->in));
    m->dswa = GALAGA_DSWA_DEFAULT;               /* machine.py DIP_DEFAULTS (CO3) */
    m->dswb = GALAGA_DSWB_DEFAULT;
    m->misclatch = 0xFF;                         /* LS259 device_start: arbitrary 0xFF */
    m->video_latch = 0xFF;
    sched_init(&m->sched, at_from_hz(GALAGA_QUANTUM_HZ));
    for (c = 0; c < GALAGA_NCPU; c++) {
        m->zctx[c].m = m;
        m->zctx[c].cpu = c;
        m->zbus[c].read = z_read;
        m->zbus[c].write = z_write;
        m->zbus[c].in = z_in;
        m->zbus[c].out = z_out;
        m->zbus[c].user = &m->zctx[c];
        m->cpu[c].bus = &m->zbus[c];
        m->zrun[c] = galaga_cpugen[c].execute ? galaga_cpugen[c].execute : z80_execute;
        m->cpu[c].lift_idx = NULL;
        m->zexec[c] = sched_add_exec(&m->sched, galaga_cpu_names[c], &m->cpu[c], &m->cpu[c].icount,
                                     z_run, z_set_input, z_reset, GALAGA_CPU_CLOCK, 1);
    }
    m->mbus51.read_k = n51_k_r;
    m->mbus51.write_o = n51_o_w;
    m->mbus51.write_p = n51_p_w;
    m->mbus51.read_r = n51_r_r;
    m->mbus51.write_r = mb_r_w_none;
    m->mbus51.read_si = mb_si_none;
    m->mbus51.serial_timer = serial51_ctl;
    m->mbus51.user = m;
    m->mcu51.bus = &m->mbus51;
    m->xexec51 = sched_add_exec(&m->sched, "51xx", &m->mcu51, &m->mcu51.icount,
                                mb_run, mb_set_input, mb_reset, GALAGA_MCU_CLOCK, 6);
    m->mbus54.read_k = n54_k_r;
    m->mbus54.write_o = n54_o_w;
    m->mbus54.write_p = n54_o_w;
    m->mbus54.read_r = n54_r_r;
    m->mbus54.write_r = mb_r_w_none;
    m->mbus54.read_si = mb_si_none;
    m->mbus54.serial_timer = serial54_ctl;
    m->mbus54.user = m;
    m->mcu54.bus = &m->mbus54;
    m->xexec54 = sched_add_exec(&m->sched, "54xx", &m->mcu54, &m->mcu54.icount,
                                mb_run, mb_set_input, mb_reset, GALAGA_MCU_CLOCK, 6);
    /* screen configure (set_raw): frame period from the pixel clock */
    m->frame_period = at_hz_to_as(GALAGA_PIXEL_CLOCK) * GALAGA_HTOTAL * GALAGA_VTOTAL;
    m->scantime = m->frame_period / GALAGA_VTOTAL;
    m->pixeltime = m->frame_period / (GALAGA_VTOTAL * GALAGA_HTOTAL);
    m->vblank_period = m->scantime * (GALAGA_VTOTAL - GALAGA_VBSTART);
}

/* running_machine::start and soft_reset at time 0, in MAME's order */
void machine_start(Machine *m)
{
    Sched *s = &m->sched;
    int c;

    /* sound_manager constructor: periodic update timer */
    m->sound_timer = sched_timer_alloc(s, sound_update, m);
    sched_timer_adjust(s, m->sound_timer, at_from_hz(GALAGA_SOUND_UPDATE_HZ), 0,
                       at_from_hz(GALAGA_SOUND_UPDATE_HZ));
    /* device_start, configuration order */
    for (c = 0; c < GALAGA_NCPU; c++)
        z80_power_on(&m->cpu[c]);
    lift_attach(m);                               /* lifted routines (C45); after power-on */
    mb88_power_on(&m->mcu51);
    m->serial51_timer = sched_timer_alloc(s, serial51_tick, m);
    mb88_power_on(&m->mcu54);
    m->serial54_timer = sched_timer_alloc(s, serial54_tick, m);
    m->n06_timer = sched_timer_alloc(s, n06_nmi_generate, m);
    m->vblank_begin_timer = sched_timer_alloc(s, vblank_begin, m);
    m->vblank_end_timer = sched_timer_alloc(s, vblank_end, m);
    m->scanline0_timer = sched_timer_alloc(s, scanline0, m);
    m->vblank_start_time = at_zero();             /* configure() at time 0 */
    sched_timer_adjust(s, m->vblank_begin_timer, time_until_pos(m, GALAGA_VBSTART, 0), 0, at_never());
    sched_timer_adjust(s, m->scanline0_timer, time_until_pos(m, 0, 0), 0, at_never());
    m->vblank_start_time = at_zero();
    m->vblank_end_time = at_make(0, m->vblank_period);
    m->cpu3_timer = sched_timer_alloc(s, cpu3_interrupt, m);   /* galaga_state::machine_start */
    /* soft_reset: device_reset in configuration order */
    for (c = 0; c < GALAGA_NCPU; c++)
        z80_reset(&m->cpu[c]);
    misclatch_reset(m);
    mb88_reset(&m->mcu51);
    mb88_reset(&m->mcu54);
    m->n06_control = 0;
    m->video_latch = 0;
    m->watchdog_counter = GALAGA_WATCHDOG_VBLANKS;
    /* galaga_state::machine_reset */
    sched_timer_adjust(s, m->cpu3_timer, time_until_pos(m, 64, 0), 64, at_never());
}

void machine_run_timeslice(Machine *m)
{
    sched_timeslice(&m->sched);
    if (m->mcu51.error || m->mcu54.error) {
        fprintf(stderr, "galaga: MCU serial port enabled (not modeled)\n");
        m->error = 1;
    }
}
