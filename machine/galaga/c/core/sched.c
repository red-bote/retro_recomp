/* Galaga Core: frame scheduler and wired events (SPEC-cport.md C17, C18).
 *
 * MAME galaga.cpp runs the three Z80s on 1/6000 s slices (max quantum, 512 CPU
 * cycles here). One frame is 192 cycles/line * 264 lines = 50688 cycles = 99
 * slices. The wired IRQ/NMI events all fall on slice boundaries:
 *   CPU2 NMI: screen line 64 and 192  -> cycles 12288 and 36864
 *   VBLANK IRQ (CPU0/CPU1 if enabled): line 224 -> cycle 43008
 */
#include "machine.h"

static void nmi_event(Machine *m)
{
    /* LS259 Q2 = NMION, active low: CPU2's NMI is enabled while Q2 == 0. */
    if (!(m->misclatch & 0x04u))
        m->cpu[2].nmi = 1;
}

static void vblank_event(Machine *m)
{
    /* LS259 Q0/Q1 are the CPU0/CPU1 IRQ enable masks. */
    if (m->misclatch & 0x01u)
        m->cpu[0].irq = 1;
    if (m->misclatch & 0x02u)
        m->cpu[1].irq = 1;
}

static void cpu_run_slice(Machine *m, int c, uint64_t target)
{
    /* Scaffold: no instruction execution yet (plan step 2a); the CPU only
     * advances its cycle count. cgen.py provides the executing core (2b/3). */
    m->cpu[c].cycles = target;
}

void machine_run_frame(Machine *m)
{
    uint64_t base = m->total_cycles;
    unsigned s;

    for (s = 1; s <= GALAGA_NSLICES; s++) {
        uint32_t sc = (uint32_t)(s - 1) * GALAGA_QUANTUM;
        uint64_t target = base + (uint64_t)s * GALAGA_QUANTUM;
        int c;

        if (sc == 12288u || sc == 36864u)
            nmi_event(m);
        else if (sc == 43008u)
            vblank_event(m);

        for (c = 0; c < GALAGA_NCPU; c++)
            cpu_run_slice(m, c, target);
    }

    m->total_cycles = base + GALAGA_FRAME_CYCLES;
    m->frame++;
}
