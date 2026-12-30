/* Routine-level differential test of lifted routines against the generated
 * code (SPEC-cport.md 4.12 C46).
 *
 *   ltest --set <set> --ref <refdir> [--trials N] [--name <label>] [--seed S] [--cover]
 *
 * For every registry entry (lift.h) and N seeded random states: both sides get
 * the same registers (all fields; PC = entry; no HALT, no pending interrupt,
 * no EI delay; SP in 0xA000-0xEFFF, clear of the RAM the routines index:
 * a routine that overwrites its own return addresses is outside the lifting
 * model and aborted by lift.c on the machine) and the same 64 KB memory
 * (bytes 0 with probability 1/2, 0xFF with 1/16, 0-0x3F with 3/16 (indices,
 * counters), else random, so that both zero and nonzero branches of flag
 * tests occur; the CPU's ROM chips overlaid). Side A runs the generated code
 * (CpuGen exec_insn after z80_boundary, per instruction) until a ret / retn /
 * reti at call depth 0; call depth from the opcode at PC in the ROM image:
 * call, taken conditional call and rst +1, taken ret -1 (taken: SP -2 / +2). Side B runs the
 * lifted function (test mode: no aborts, memory through the bus). icount
 * starts at 1 << 30. Compared: all Z80 fields incl. PRVPC and icount, the
 * memory image, the write sequence (count and hash; first differing write).
 * Exit 1 on any difference, on a fallback to the interpreter (no generated
 * head). A side-A run over the step cap (random states where a loop counter
 * is overwritten by the loop body, e.g. SND_NSTREAMS = SND_WAVEFORM + 6) is not
 * comparable: counted as skipped, not compared.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "machine.h"
#include "lift.h"

#define LOGN 4096
#define STEP_CAP 2000000L

typedef struct {
    uint8_t mem[0x10000];
    uint32_t log[LOGN];       /* addr << 8 | value */
    long nlog;
    uint64_t hash;
} TBus;

static uint8_t t_read(void *u, uint16_t a)
{
    return ((TBus *)u)->mem[a];
}

static void t_write(void *u, uint16_t a, uint8_t v)
{
    TBus *b = u;
    uint32_t w = (uint32_t)a << 8 | v;
    b->mem[a] = v;
    if (b->nlog < LOGN)
        b->log[b->nlog] = w;
    b->nlog++;
    b->hash = (b->hash ^ w) * 0x100000001B3ull;
}

static uint8_t t_in(void *u, uint16_t p)
{
    (void)u;
    return (uint8_t)((p * 0x9E37u) >> 8);
}

static void t_out(void *u, uint16_t p, uint8_t v)
{
    (void)u; (void)p; (void)v;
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
    z->sp = (uint16_t)(0xA000 + rnd() % 0x5000);
    z->wz = (uint16_t)rnd(); z->prvpc = (uint16_t)rnd(); z->pc = pc;
    z->i = (uint8_t)rnd(); z->r = (uint8_t)rnd();
    z->iff1 = (uint8_t)(rnd() & 1); z->iff2 = (uint8_t)(rnd() & 1); z->im = (uint8_t)(rnd() % 3);
    z->halted = 0; z->after_ei = 0; z->irq = 0; z->nmi_state = 0; z->nmi_pending = 0;
    z->irq_vector = 0xFF;
    z->icount = 1 << 30;
}

static const char *zdiff(const Z80 *x, const Z80 *y)
{
#define F(n) if (x->n != y->n) return #n
    F(a); F(f); F(b); F(c); F(d); F(e); F(h); F(l);
    F(a2); F(f2); F(b2); F(c2); F(d2); F(e2); F(h2); F(l2);
    F(ixh); F(ixl); F(iyh); F(iyl); F(sp); F(pc); F(wz); F(prvpc); F(i); F(r);
    F(iff1); F(iff2); F(im); F(halted); F(after_ei); F(icount);
#undef F
    return NULL;
}

/* Side A: generated code from the entry to its ret at depth 0. Returns the
 * instruction count, -1 on fallback, -2 over the cap. */
static uint8_t cover[0x10000];   /* --cover: PCs executed by side A */

static long run_gen(Z80 *z, const CpuGen *g, const uint8_t *rom)
{
    long n = 0;
    int depth = 0;
    for (;;) {
        uint16_t at = z->pc;
        uint8_t op = rom[at], op2 = rom[(uint16_t)(at + 1)];
        int is_ret = op == 0xC9 || (op & 0xC7) == 0xC0 || (op == 0xED && (op2 == 0x45 || op2 == 0x4D));
        int is_call = op == 0xCD || (op & 0xC7) == 0xC4;
        int is_rst = (op & 0xC7) == 0xC7;
        uint16_t sp = z->sp;
        cover[at] = 1;
        z80_boundary(z);
        if (!g->exec_insn(z))
            return -1;
        if (++n > STEP_CAP)
            return -2;
        /* taken: SP moved by the return address (PC alone is ambiguous when the
         * popped address equals the next instruction) */
        if (is_rst || (is_call && z->sp == (uint16_t)(sp - 2)))
            depth++;
        else if (is_ret && z->sp == (uint16_t)(sp + 2)) {
            if (depth == 0)
                return n;
            depth--;
        }
    }
}

int main(int argc, char **argv)
{
    const char *set = NULL, *ref = NULL, *only = NULL;
    int trials = 20000, i, show_cover = 0;
    uint64_t seed = 1;
    static Machine m;
    static TBus ba, bb;
    static uint8_t base[0x10000];
    Z80Bus busa = { t_read, t_write, t_in, t_out, &ba }, busb = { t_read, t_write, t_in, t_out, &bb };
    unsigned e, fails = 0;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--set") == 0 && i + 1 < argc)
            set = argv[++i];
        else if (strcmp(argv[i], "--ref") == 0 && i + 1 < argc)
            ref = argv[++i];
        else if (strcmp(argv[i], "--trials") == 0 && i + 1 < argc)
            trials = atoi(argv[++i]);
        else if (strcmp(argv[i], "--name") == 0 && i + 1 < argc)
            only = argv[++i];
        else if (strcmp(argv[i], "--cover") == 0)
            show_cover = 1;
        else if (strcmp(argv[i], "--seed") == 0 && i + 1 < argc)
            seed = strtoull(argv[++i], NULL, 0);
        else {
            fprintf(stderr, "usage: %s --set <set> --ref <refdir> [--trials N] [--name label] [--seed S] [--cover]\n", argv[0]);
            return 2;
        }
    }
    if (!set || !ref || strcmp(set, GALAGA_SET) != 0) {
        fprintf(stderr, "ltest: --set %s --ref required\n", GALAGA_SET);
        return 2;
    }
    machine_init(&m);
    if (machine_load_roms(&m, ref) != 0)
        return 1;
    z80_init_tables();
    lift_set_test_mode(1);

    for (e = 0; e < galaga_nlift; e++) {
        const LiftEntry *le = &galaga_lift[e];
        const CpuGen *g = &galaga_cpugen[le->cpu];
        long total = 0, maxn = 0;
        int t, bad = 0, skipped = 0;
        if (only && strcmp(only, le->name) != 0)
            continue;
        if (!g->exec_insn) {
            fprintf(stderr, "ltest: no generated code for cpu%d (%s)\n", le->cpu, le->name);
            return 2;
        }
        for (t = 0; t < trials && !bad; t++) {
            Z80 za, zb;
            const char *d = NULL;
            long n;
            int k;
            rng = 0x9E3779B97F4A7C15ull ^ ((uint64_t)le->pc << 32) ^ (uint64_t)(t + 1) * 0xD1B54A32D192ED03ull ^ seed;
            for (k = 0; k < 0x10000; k++)
                switch (rnd() & 15) {
                case 0: case 1: case 2: case 3: case 4: case 5: case 6: case 7: base[k] = 0; break;
                case 8: base[k] = 0xFF; break;
                case 9: case 10: case 11: base[k] = (uint8_t)(rnd() & 0x3F); break;
                default: base[k] = (uint8_t)rnd(); break;
                }
            for (k = 0; k < GALAGA_NCHIPS; k++)
                if (galaga_chips[k].cpu == le->cpu)
                    memcpy(&base[galaga_chips[k].base], &m.rom[le->cpu][galaga_chips[k].base], galaga_chips[k].size);
            memset(&za, 0, sizeof za);
            random_state(&za, le->pc);
            zb = za;
            za.bus = &busa;
            zb.bus = &busb;
            memcpy(ba.mem, base, sizeof base);
            memcpy(bb.mem, base, sizeof base);
            ba.nlog = bb.nlog = 0;
            ba.hash = bb.hash = 0xCBF29CE484222325ull;
            n = run_gen(&za, g, m.rom[le->cpu]);
            if (n == -1)
                d = "fallback (no generated head)";
            else if (n == -2)
                skipped++;
            else {
                total += n;
                if (n > maxn)
                    maxn = n;
                le->fn(&zb);
                d = zdiff(&za, &zb);
                if (!d && (ba.nlog != bb.nlog || ba.hash != bb.hash)) {
                    long w;
                    d = "write sequence";
                    for (w = 0; w < ba.nlog && w < bb.nlog && w < LOGN; w++)
                        if (ba.log[w] != bb.log[w])
                            break;
                    fprintf(stderr, "  writes gen %ld lift %ld; first difference at %ld: gen %06x lift %06x\n",
                            ba.nlog, bb.nlog, w, w < ba.nlog && w < LOGN ? ba.log[w] : 0,
                            w < bb.nlog && w < LOGN ? bb.log[w] : 0);
                }
                if (!d && memcmp(ba.mem, bb.mem, sizeof ba.mem) != 0)
                    d = "memory";
            }
            if (d) {
                fprintf(stderr, "ltest %s cpu%d %s (0x%04x) trial %d: %s differs "
                        "(gen pc %04x prvpc %04x icount %d af %02x%02x hl %02x%02x sp %04x; "
                        "lift pc %04x prvpc %04x icount %d af %02x%02x hl %02x%02x sp %04x)\n",
                        set, le->cpu, le->name, le->pc, t, d,
                        za.pc, za.prvpc, za.icount, za.a, za.f, za.h, za.l, za.sp,
                        zb.pc, zb.prvpc, zb.icount, zb.a, zb.f, zb.h, zb.l, zb.sp);
                bad = 1;
            }
        }
        printf("ltest: %s cpu%d %-14s 0x%04x: %d trials, %d skipped (step cap), %s (instructions mean %ld, max %ld)\n",
               set, le->cpu, le->name, le->pc, t, skipped, bad ? "DIFFERS" : "identical",
               t > skipped ? total / (t - skipped) : 0, maxn);
        fails += (unsigned)bad;
        if (show_cover) {
            int a;
            printf("cover %s:", le->name);
            for (a = 0; a < 0x10000; a++)
                if (cover[a])
                    printf(" %04x", a);
            printf("\n");
            memset(cover, 0, sizeof cover);
        }
    }
    return fails ? 1 : 0;
}
