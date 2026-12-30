/* Per-instruction differential test of generated code against the interpreter
 * (SPEC-cport.md 4.10 C40 (1)).
 *
 *   cgtest --set <set> --ref <refdir> --cpu <n> [--trials N] [--head 0xADDR]
 *
 * For every instruction head of the CPU's generated code (CpuGen table) and N
 * seeded random states: both sides get the same registers (all fields incl.
 * IX / IY halves, R, WZ, IFF, IM, I, F; PC = head; no HALT, no pending
 * interrupt, no EI delay) and the same 64 KB memory (random bytes, the CPU's
 * ROM chips overlaid so the interpreter fetches the real opcode bytes). The
 * generated case (exec_insn) and the interpreter (z80_exec_insn) each run one
 * instruction on their own copy. Compared: all register fields, R, WZ, PC,
 * IFF, HALT, EI delay, icount, the memory image, and the sequence of writes and
 * port outputs (address, value, order). Port inputs return a hash of the port.
 * Exit 1 on any difference.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "machine.h"
#include "z80core.h"

#define LOGN 64

typedef struct {
    uint8_t mem[0x10000];
    uint32_t log[LOGN];       /* kind << 24 | addr << 8 | value */
    int nlog;
} TBus;

static uint8_t t_read(void *u, uint16_t a)
{
    return ((TBus *)u)->mem[a];
}

static void t_log(TBus *b, uint32_t kind, uint16_t a, uint8_t v)
{
    if (b->nlog < LOGN)
        b->log[b->nlog] = kind << 24 | (uint32_t)a << 8 | v;
    b->nlog++;
}

static void t_write(void *u, uint16_t a, uint8_t v)
{
    TBus *b = u;
    b->mem[a] = v;
    t_log(b, 1, a, v);
}

static uint8_t t_in(void *u, uint16_t p)
{
    (void)u;
    return (uint8_t)((p * 0x9E37u) >> 8);
}

static void t_out(void *u, uint16_t p, uint8_t v)
{
    t_log(u, 2, p, v);
}

static uint64_t rng;

static uint32_t rnd(void)
{
    rng ^= rng << 13;
    rng ^= rng >> 7;
    rng ^= rng << 17;
    return (uint32_t)(rng >> 16);
}

static void random_state(Z80 *z, uint16_t pc)
{
    z->a = (uint8_t)rnd(); z->f = (uint8_t)rnd(); z->b = (uint8_t)rnd(); z->c = (uint8_t)rnd();
    z->d = (uint8_t)rnd(); z->e = (uint8_t)rnd(); z->h = (uint8_t)rnd(); z->l = (uint8_t)rnd();
    z->a2 = (uint8_t)rnd(); z->f2 = (uint8_t)rnd(); z->b2 = (uint8_t)rnd(); z->c2 = (uint8_t)rnd();
    z->d2 = (uint8_t)rnd(); z->e2 = (uint8_t)rnd(); z->h2 = (uint8_t)rnd(); z->l2 = (uint8_t)rnd();
    z->ixh = (uint8_t)rnd(); z->ixl = (uint8_t)rnd(); z->iyh = (uint8_t)rnd(); z->iyl = (uint8_t)rnd();
    z->sp = (uint16_t)rnd(); z->wz = (uint16_t)rnd(); z->prvpc = pc; z->pc = pc;
    z->i = (uint8_t)rnd(); z->r = (uint8_t)rnd();
    z->iff1 = (uint8_t)(rnd() & 1); z->iff2 = (uint8_t)(rnd() & 1); z->im = (uint8_t)(rnd() % 3);
    z->halted = 0; z->after_ei = 0; z->irq = 0; z->nmi_state = 0; z->nmi_pending = 0;
    z->irq_vector = 0xFF;
    z->icount = 1000;
}

/* Field-wise comparison; returns the first differing field name or NULL. */
static const char *zdiff(const Z80 *x, const Z80 *y)
{
#define F(n) if (x->n != y->n) return #n
    F(a); F(f); F(b); F(c); F(d); F(e); F(h); F(l);
    F(a2); F(f2); F(b2); F(c2); F(d2); F(e2); F(h2); F(l2);
    F(ixh); F(ixl); F(iyh); F(iyl); F(sp); F(pc); F(wz); F(i); F(r);
    F(iff1); F(iff2); F(im); F(halted); F(after_ei); F(icount);
#undef F
    return NULL;
}

int main(int argc, char **argv)
{
    const char *set = NULL, *ref = NULL;
    int cpu = -1, trials = 256, i;
    long head_only = -1;
    static Machine m;
    static TBus ba, bb;
    static uint8_t base[0x10000];
    Z80Bus busa = { t_read, t_write, t_in, t_out, &ba }, busb = { t_read, t_write, t_in, t_out, &bb };
    const CpuGen *g;
    unsigned h, fails = 0, cases = 0;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--set") == 0 && i + 1 < argc)
            set = argv[++i];
        else if (strcmp(argv[i], "--ref") == 0 && i + 1 < argc)
            ref = argv[++i];
        else if (strcmp(argv[i], "--cpu") == 0 && i + 1 < argc)
            cpu = atoi(argv[++i]);
        else if (strcmp(argv[i], "--trials") == 0 && i + 1 < argc)
            trials = atoi(argv[++i]);
        else if (strcmp(argv[i], "--head") == 0 && i + 1 < argc)
            head_only = strtol(argv[++i], NULL, 0);
        else {
            fprintf(stderr, "usage: %s --set <set> --ref <refdir> --cpu <n> [--trials N] [--head 0xADDR]\n", argv[0]);
            return 2;
        }
    }
    if (!set || !ref || cpu < 0 || cpu >= GALAGA_NCPU || strcmp(set, GALAGA_SET) != 0) {
        fprintf(stderr, "cgtest: --set %s --ref --cpu 0..%d required\n", GALAGA_SET, GALAGA_NCPU - 1);
        return 2;
    }
    g = &galaga_cpugen[cpu];
    if (!g->exec_insn) {
        fprintf(stderr, "cgtest: no generated code for cpu%d\n", cpu);
        return 2;
    }
    machine_init(&m);
    if (machine_load_roms(&m, ref) != 0)
        return 1;
    z80_init_tables();

    for (h = 0; h < g->nheads; h++) {
        uint16_t pc = g->heads[h];
        int t;
        if (head_only >= 0 && pc != head_only)
            continue;
        for (t = 0; t < trials; t++) {
            Z80 za, zb;
            const char *d;
            int ra, k;
            rng = 0x9E3779B97F4A7C15ull ^ ((uint64_t)pc << 32) ^ (uint64_t)(t + 1) * 0xD1B54A32D192ED03ull;
            for (k = 0; k < 0x10000; k++)
                base[k] = (uint8_t)rnd();
            for (k = 0; k < GALAGA_NCHIPS; k++)
                if (galaga_chips[k].cpu == cpu)
                    memcpy(&base[galaga_chips[k].base], &m.rom[cpu][galaga_chips[k].base], galaga_chips[k].size);
            memset(&za, 0, sizeof za);
            random_state(&za, pc);
            zb = za;
            za.bus = &busa;
            zb.bus = &busb;
            memcpy(ba.mem, base, sizeof base);
            memcpy(bb.mem, base, sizeof base);
            ba.nlog = bb.nlog = 0;
            ra = g->exec_insn(&za);
            z80_exec_insn(&zb);
            cases++;
            d = ra ? zdiff(&za, &zb) : "not a head";
            if (!d && (ba.nlog != bb.nlog || memcmp(ba.log, bb.log, sizeof(uint32_t) * (ba.nlog < LOGN ? ba.nlog : LOGN)) != 0))
                d = "write sequence";
            if (!d && memcmp(ba.mem, bb.mem, sizeof ba.mem) != 0)
                d = "memory";
            if (d) {
                if (fails < 20)
                    fprintf(stderr, "cgtest cpu%d 0x%04x trial %d: %s differs (gen pc %04x icount %d, interp pc %04x icount %d)\n",
                            cpu, pc, t, d, za.pc, za.icount, zb.pc, zb.icount);
                fails++;
                break;
            }
        }
    }
    printf("cgtest: %s cpu%d: %u heads x %d trials, %u cases, %u heads differ\n",
           set, cpu, g->nheads, trials, cases, fails);
    return fails ? 1 : 0;
}
