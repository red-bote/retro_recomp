/* Routine-level differential test of lifted routines against the generated
 * code (SPEC-cport.md 4.12 C46, C50).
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
 * call, taken conditional call and rst +1, taken ret -1 (taken: SP -2 / +2).
 * Side B runs the lifted function (test mode: memory through the bus, no
 * aborts). Two runs per trial:
 * (1) full: icount 1 << 30, no slice exits. Every L_STEP of side B is checked
 *     against side A's instruction with the same icount (unique: icount
 *     decreases by at least 4 per instruction): PC = block address, AF, BC,
 *     DE, HL, SP, WZ, R equal (the state C50 exits with).
 * (2) slice (C50): icount 1..3000 on both sides; side A runs while icount > 0
 *     as the execute loop does; side B runs the lifted function with slice
 *     exits, then the generated code from the exit PC (call depth = open
 *     lifted calls) while icount > 0. PRVPC is not compared when the run
 *     ends at the exit itself (no instruction after it; D-4a-5).
 * A non-returning entry (C52; registry noret) has no full run: its slice run
 * uses icount 1..NORET_IC (cpu2_init ROM sum: about 106,000 cycles) with the
 * block-start check of (1) active.
 * A run that reaches a PC without a generated head (a ret through a reloaded
 * SP into random memory) ends there on both sides and is compared there
 * (counted as "left the code"; D-4b-3). Fallbacks of the machine run are
 * checked by ctest (C39).
 * Compared after each run: all Z80 fields incl. PRVPC and icount, the memory
 * image, the write sequence (count and hash; first differing write). Exit 1 on
 * any difference. A
 * full side-A run over the step cap (random states where a loop counter is
 * overwritten by the loop body, e.g. SND_NSTREAMS = SND_WAVEFORM + 6) is not
 * comparable: counted as skipped.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "machine.h"
#include "lift.h"

#define LOGN 4096
#define STEP_CAP 2000000L
#define NORET_IC 200000     /* slice length bound, non-returning entries (C52) */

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

static uint8_t cover[0x10000];   /* --cover: PCs executed by side A */
static uint8_t exit_pc[0x10000]; /* slice runs: exit block addresses */

/* Side A state before each instruction (full run) */
typedef struct {
    int icount;
    uint16_t pc, af, bc, de, hl, sp, wz;
    uint8_t r;
} Snap;
static Snap *trace;
static long ntrace, tpos;
static int trace_on;
static const char *tbad;
static int tbad_line;
static Snap tbad_a, tbad_b;

static void snap(Snap *s, const Z80 *z, uint16_t pc)
{
    s->icount = z->icount; s->pc = pc; s->af = Z80_AF(z); s->bc = Z80_BC(z); s->de = Z80_DE(z);
    s->hl = Z80_HL(z); s->sp = z->sp; s->wz = z->wz; s->r = z->r;
}

/* Side B, every L_STEP: the state equals side A's at the same icount */
static void on_step(Z80 *z, uint16_t at, int line)
{
    Snap b;
    const Snap *a;
    if (tbad)
        return;
    while (tpos < ntrace && trace[tpos].icount > z->icount)
        tpos++;
    snap(&b, z, at);
    a = tpos < ntrace ? &trace[tpos] : NULL;
    if (!a || a->icount != b.icount)
        tbad = "icount (no instruction of the generated run there)";
    else if (a->pc != b.pc) tbad = "PC (block address)";
    else if (a->af != b.af) tbad = "AF";
    else if (a->bc != b.bc) tbad = "BC";
    else if (a->de != b.de) tbad = "DE";
    else if (a->hl != b.hl) tbad = "HL";
    else if (a->sp != b.sp) tbad = "SP";
    else if (a->wz != b.wz) tbad = "WZ";
    else if (a->r != b.r) tbad = "R";
    if (tbad) {
        tbad_line = line;
        tbad_b = b;
        if (a)
            tbad_a = *a;
    }
}

/* Side A: generated code from PC at call depth `depth` until a ret at depth 0
 * or, with `slice`, until icount <= 0 before an instruction, or at a PC
 * without a generated head (the run left the code, e.g. a ret through a
 * reloaded SP: `left` set). Returns the instruction count, -2 over the cap. */
static int left;
static long run_gen(Z80 *z, const CpuGen *g, const uint8_t *rom, int depth, int slice)
{
    long n = 0;
    for (;;) {
        uint16_t at = z->pc;
        uint8_t op = rom[at], op2 = rom[(uint16_t)(at + 1)];
        int is_ret = op == 0xC9 || (op & 0xC7) == 0xC0 || (op == 0xED && (op2 == 0x45 || op2 == 0x4D));
        int is_call = op == 0xCD || (op & 0xC7) == 0xC4;
        int is_rst = (op & 0xC7) == 0xC7;
        uint16_t sp = z->sp;
        if (slice && z->icount <= 0)
            return n;
        cover[at] = 1;
        if (trace_on && ntrace < STEP_CAP)
            snap(&trace[ntrace++], z, at);
        z80_boundary(z);
        if (!g->exec_insn(z)) {
            left = 1;
            return n;
        }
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

/* Final comparison of both sides; NULL when equal */
static const char *compare(const Z80 *za, const Z80 *zb, const TBus *ba, const TBus *bb)
{
    const char *d = zdiff(za, zb);
    if (!d && (ba->nlog != bb->nlog || ba->hash != bb->hash)) {
        long w;
        d = "write sequence";
        for (w = 0; w < ba->nlog && w < bb->nlog && w < LOGN; w++)
            if (ba->log[w] != bb->log[w])
                break;
        fprintf(stderr, "  writes gen %ld lift %ld; first difference at %ld: gen %06x lift %06x\n",
                ba->nlog, bb->nlog, w, w < ba->nlog && w < LOGN ? ba->log[w] : 0,
                w < bb->nlog && w < LOGN ? bb->log[w] : 0);
    }
    if (!d && memcmp(ba->mem, bb->mem, sizeof ba->mem) != 0)
        d = "memory";
    return d;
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
    trace = malloc(sizeof(Snap) * (size_t)STEP_CAP);
    if (!trace)
        return 1;

    for (e = 0; e < galaga_nlift; e++) {
        const LiftEntry *le = &galaga_lift[e];
        const CpuGen *g = &galaga_cpugen[le->cpu];
        long total = 0, maxn = 0, exits = 0, deferred = 0, nleft = 0;
        int t, bad = 0, skipped = 0, nexit_pc = 0, k2;
        if (only && strcmp(only, le->name) != 0)
            continue;
        if (!g->exec_insn) {
            fprintf(stderr, "ltest: no generated code for cpu%d (%s)\n", le->cpu, le->name);
            return 2;
        }
        for (t = 0; t < trials && !bad; t++) {
            Z80 zs, za, zb;
            const char *d = NULL;
            long n;
            int k, depth;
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
            memset(&zs, 0, sizeof zs);
            random_state(&zs, le->pc);
            /* (1) full run (not for a non-returning entry, C52) */
            if (le->noret)
                goto slice_run;
            za = zs; zb = zs;
            za.bus = &busa;
            zb.bus = &busb;
            memcpy(ba.mem, base, sizeof base);
            memcpy(bb.mem, base, sizeof base);
            ba.nlog = bb.nlog = 0;
            ba.hash = bb.hash = 0xCBF29CE484222325ull;
            ntrace = tpos = 0;
            trace_on = 1;
            left = 0;
            n = run_gen(&za, g, m.rom[le->cpu], 0, 0);
            nleft += left;
            trace_on = 0;
            if (n == -2)
                skipped++;
            else {
                total += n;
                if (n > maxn)
                    maxn = n;
                tbad = NULL;
                lift_slices = 0;
                lift_trace = n < STEP_CAP ? on_step : NULL;
                k = lift_test_call(&zb, le->fn, &depth);
                lift_trace = NULL;
                if (!k && !tbad)        /* exit through a broken call structure (D-4b-2) */
                    run_gen(&zb, g, m.rom[le->cpu], depth, 0);
                if (tbad) {
                    fprintf(stderr, "  block state at lift/... line %d: %s; gen pc %04x af %04x bc %04x de %04x hl %04x sp %04x wz %04x r %02x icount %d;"
                            " lift at %04x af %04x bc %04x de %04x hl %04x sp %04x wz %04x r %02x icount %d\n",
                            tbad_line, tbad, tbad_a.pc, tbad_a.af, tbad_a.bc, tbad_a.de, tbad_a.hl, tbad_a.sp, tbad_a.wz, tbad_a.r, tbad_a.icount,
                            tbad_b.pc, tbad_b.af, tbad_b.bc, tbad_b.de, tbad_b.hl, tbad_b.sp, tbad_b.wz, tbad_b.r, tbad_b.icount);
                    d = "block start state";
                } else
                    d = compare(&za, &zb, &ba, &bb);
            }
            /* (2) slice run (C50); for a non-returning entry with up to
             * NORET_IC cycles and the block-start check */
        slice_run:
            if (!d) {
                int ic = (int)(1 + rnd() % (le->noret ? NORET_IC : 3000));
                za = zs; zb = zs;
                za.icount = zb.icount = ic;
                za.bus = &busa;
                zb.bus = &busb;
                memcpy(ba.mem, base, sizeof base);
                memcpy(bb.mem, base, sizeof base);
                ba.nlog = bb.nlog = 0;
                ba.hash = bb.hash = 0xCBF29CE484222325ull;
                ntrace = tpos = 0;
                trace_on = le->noret;
                left = 0;
                run_gen(&za, g, m.rom[le->cpu], 0, 1);
                nleft += left;
                trace_on = 0;
                lift_slices = 1;
                tbad = NULL;
                lift_trace = le->noret && ntrace < STEP_CAP ? on_step : NULL;
                k = !d ? lift_test_call(&zb, le->fn, &depth) : 1;
                lift_trace = NULL;
                if (tbad) {
                    fprintf(stderr, "  block state at lift/... line %d: %s; gen pc %04x af %04x bc %04x de %04x hl %04x sp %04x wz %04x r %02x icount %d;"
                            " lift at %04x af %04x bc %04x de %04x hl %04x sp %04x wz %04x r %02x icount %d\n",
                            tbad_line, tbad, tbad_a.pc, tbad_a.af, tbad_a.bc, tbad_a.de, tbad_a.hl, tbad_a.sp, tbad_a.wz, tbad_a.r, tbad_a.icount,
                            tbad_b.pc, tbad_b.af, tbad_b.bc, tbad_b.de, tbad_b.hl, tbad_b.sp, tbad_b.wz, tbad_b.r, tbad_b.icount);
                    d = "block start state";
                }
                if (!d && !k) {
                    if (lift_steps) {
                        exits++;
                        exit_pc[zb.pc] = 1;
                    } else
                        deferred++;
                    n = run_gen(&zb, g, m.rom[le->cpu], depth, 1);
                    if (n == 0)    /* run ended at the exit: PRVPC (debugger CURPC) not modelled there */
                        zb.prvpc = za.prvpc;
                }
                lift_slices = 0;
                if (!d && (d = compare(&za, &zb, &ba, &bb)) != NULL)
                    fprintf(stderr, "  slice run: icount %d\n", ic);
                if (d && le->noret)
                    fprintf(stderr, "  slice run (non-returning entry): icount %d\n", ic);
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
        for (k2 = 0; k2 < 0x10000; k2++)
            nexit_pc += exit_pc[k2];
        memset(exit_pc, 0, sizeof exit_pc);
        printf("ltest: %s cpu%d %-14s 0x%04x: %d trials, %d skipped (step cap), %s (instructions mean %ld, max %ld;"
               " slice runs: %ld exits at %d block addresses, %ld before the first block; %ld runs left the code)\n",
               set, le->cpu, le->name, le->pc, t, skipped, bad ? "DIFFERS" : "identical",
               t > skipped ? total / (t - skipped) : 0, maxn, exits, nexit_pc, deferred, nleft);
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
