/* Galaga C port test driver (SPEC-cport.md C15, 4.9 C35).
 *
 * Runs the machine from power-on (RAM 0x00, MAME memory shares are zero
 * filled) with all CPUs interpreted and writes the per-frame RAM dump in the
 * MAME harness format (tooling/mame trace.py ramdump), so
 * tooling/cport/ramcmp.py compares the two directly.
 *
 *   ctest --set galagao --ref <refdir> --devroms <dir> [--inputs <events>] \
 *         [--frames N] [--secs S] [--out <file>] [--watch <file.watch> --log <file>]
 *         [--interp <cpu>]...
 *
 * CPUs with generated code (tooling/z80/cgen.py) run it unless --interp <n>
 * selects the interpreter (C41). A generated-code PC outside its heads runs
 * on the interpreter and is counted (C39); any such fallback fails the run.
 *
 * --watch (diagnosis): numeric lines "<cpuN> w <start> [<end>]" of a trace.py
 * watch file; CPU writes in those ranges are logged to --log in the trace.lua
 * raw format "W <frame> <cpu> <pc> w <addr> <data>" (pc: instruction start).
 *
 * Dump points as in MAME 0.242 with trace.lua: the Lua frame hook runs in
 * video_manager::frame_update at each VBLANK start (first at one frame period),
 * with the screen frame number (incremented at VBLANK end); per hook: dump,
 * presses, pokes (T12). The run ends after the last dump, as -seconds_to_run.
 * Frame count: --frames, else --secs as MAME records it (floor(secs x
 * 3,072,000 / 50,688) + 1), else 300.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "machine.h"
#include "lift.h"

typedef struct {
    int cpu;
    unsigned lo, hi;
} WatchRange;

typedef struct {
    WatchRange r[64];
    int n;
    FILE *log;
} Watch;

static void write_hook(Machine *m, int cpu, uint16_t a, uint8_t v, void *ctx)
{
    Watch *w = ctx;
    int i;
    for (i = 0; i < w->n; i++)
        if (w->r[i].cpu == cpu && a >= w->r[i].lo && a <= w->r[i].hi) {
            fprintf(w->log, "W %u cpu%d %04x w %04x %02x\n", m->frame_number, cpu, m->cpu[cpu].prvpc, a, v);
            return;
        }
}

static int load_watch(const char *path, Watch *w)
{
    char line[256];
    FILE *f = fopen(path, "r");
    if (!f)
        return -1;
    while (fgets(line, sizeof line, f) && w->n < 64) {
        int cpu;
        char rw[8];
        unsigned lo, hi;
        int k = sscanf(line, "cpu%d %7s %x %x", &cpu, rw, &lo, &hi);
        if (k < 3 || strchr(rw, 'w') == NULL)
            continue;
        w->r[w->n].cpu = cpu;
        w->r[w->n].lo = lo;
        w->r[w->n].hi = k == 4 ? hi : lo;
        w->n++;
    }
    fclose(f);
    return 0;
}

typedef struct {
    FILE *out;
    const InputEvent *ev;
    size_t nev;
    long nframes, dumped;
    int write_error;
} Run;

static void frame_hook(Machine *m, void *ctx)
{
    Run *r = ctx;
    if (r->dumped >= r->nframes)
        return;
    if (r->out && ramdump_write(r->out, m, m->frame_number) != 0)
        r->write_error = 1;
    inputs_apply(m, r->ev, r->nev, m->frame_number);
    r->dumped++;
}

static void usage(const char *prog)
{
    fprintf(stderr,
            "usage: %s --set <set> --ref <refdir> --devroms <dir> [--inputs <events>]\n"
            "          [--frames N] [--secs S] [--out <file>] [--watch <f> --log <f>] [--interp <cpu>]... [--nolift]\n",
            prog);
}

int main(int argc, char **argv)
{
    const char *set = NULL, *ref = NULL, *devroms = NULL, *inputs = NULL, *out = NULL;
    const char *watch = NULL, *logpath = NULL;
    int interp[GALAGA_NCPU] = {0};
    int nolift = 0;
    static Watch w;
    long frames = -1, secs = -1;
    Machine *m;
    InputEvent *ev = NULL;
    size_t nev = 0;
    Run run;
    int i, rc = 1;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--set") == 0 && i + 1 < argc)
            set = argv[++i];
        else if (strcmp(argv[i], "--ref") == 0 && i + 1 < argc)
            ref = argv[++i];
        else if (strcmp(argv[i], "--devroms") == 0 && i + 1 < argc)
            devroms = argv[++i];
        else if (strcmp(argv[i], "--inputs") == 0 && i + 1 < argc)
            inputs = argv[++i];
        else if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc)
            frames = strtol(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--secs") == 0 && i + 1 < argc)
            secs = strtol(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--out") == 0 && i + 1 < argc)
            out = argv[++i];
        else if (strcmp(argv[i], "--watch") == 0 && i + 1 < argc)
            watch = argv[++i];
        else if (strcmp(argv[i], "--log") == 0 && i + 1 < argc)
            logpath = argv[++i];
        else if (strcmp(argv[i], "--interp") == 0 && i + 1 < argc) {
            int c = atoi(argv[++i]);
            if (c < 0 || c >= GALAGA_NCPU) {
                usage(argv[0]);
                return 2;
            }
            interp[c] = 1;
        }
        else if (strcmp(argv[i], "--nolift") == 0)
            nolift = 1;
        else {
            usage(argv[0]);
            return 2;
        }
    }
    if (!set || !ref || !devroms) {
        usage(argv[0]);
        return 2;
    }
    if (strcmp(set, GALAGA_SET) != 0) {
        fprintf(stderr, "ctest built for %s, not %s (make -C machine/galaga/c SET=%s)\n",
                GALAGA_SET, set, set);
        return 2;
    }
    m = malloc(sizeof(*m));
    if (!m) {
        fprintf(stderr, "out of memory\n");
        return 1;
    }
    memset(&run, 0, sizeof(run));
    machine_init(m);
    if (machine_load_roms(m, ref) != 0 || machine_load_devroms(m, devroms) != 0)
        goto done;
    if (inputs && inputs_load(inputs, &ev, &nev) != 0)
        goto done;
    if (frames > 0)
        run.nframes = frames;
    else if (secs > 0)
        run.nframes = (long)((uint64_t)secs * GALAGA_CPU_CLOCK / GALAGA_FRAME_CYCLES) + 1;
    else
        run.nframes = 300;
    if (out) {
        run.out = fopen(out, "wb");
        if (!run.out) {
            fprintf(stderr, "cannot create %s\n", out);
            goto done;
        }
    }
    run.ev = ev;
    run.nev = nev;
    if (watch) {
        if (!logpath || load_watch(watch, &w) != 0 || !(w.log = fopen(logpath, "w"))) {
            fprintf(stderr, "ctest: --watch needs a readable watch file and --log\n");
            goto done;
        }
        m->write_hook = write_hook;
        m->write_hook_ctx = &w;
    }
    for (i = 0; i < GALAGA_NCPU; i++)
        if (interp[i])
            machine_use_interpreter(m, i);
    m->frame_hook = frame_hook;
    m->frame_hook_ctx = &run;
    machine_start(m);
    if (watch)
        nolift = 1;     /* write log PCs (PRVPC) are exact only without lifting (D-4a-5) */
    if (nolift)
        for (i = 0; i < GALAGA_NCPU; i++)
            lift_detach(m, i);
    while (run.dumped < run.nframes && !m->error && !run.write_error)
        machine_run_timeslice(m);
    if (run.out && fclose(run.out) != 0)
        run.write_error = 1;
    run.out = NULL;
    if (run.write_error) {
        fprintf(stderr, "ctest: write error on %s\n", out);
        goto done;
    }
    if (m->error)
        goto done;
    fprintf(stderr, "ctest: set=%s frames=%ld -> %s; cpus:", set, run.nframes, out ? out : "(none)");
    for (i = 0; i < GALAGA_NCPU; i++)
        fprintf(stderr, " %s=%s", galaga_cpu_names[i], m->zrun[i] == z80_execute ? "interp" : "gen");
    fprintf(stderr, "%s\n", nolift ? " (lifting off)" : "");
    if (!nolift)
        for (i = 0; i < (int)galaga_nlift; i++) {
            const LiftCount *c = &galaga_lift_count[i];
            fprintf(stderr, "ctest: lift %s %-14s completed %8lu, exited at slice end %8lu, deferred %lu, aborted device %lu other %lu, cycles %llu\n",
                    galaga_cpu_names[galaga_lift[i].cpu], galaga_lift[i].name, c->done, c->exited, c->deferred,
                    c->aborted[LIFT_ABORT_DEVICE], c->aborted[LIFT_ABORT_OTHER], c->cycles);
        }
    rc = 0;
    for (i = 0; i < GALAGA_NCPU; i++) {
        const Z80 *z = &m->cpu[i];
        unsigned k;
        if (!z->fallbacks)
            continue;
        fprintf(stderr, "ctest: %s: %lu instructions outside the generated heads (C39), PCs:",
                galaga_cpu_names[i], (unsigned long)z->fallbacks);
        for (k = 0; k < z->n_fallback_pc; k++)
            fprintf(stderr, " %04x", z->fallback_pc[k]);
        fprintf(stderr, "\n");
        rc = 3;
    }
done:
    if (w.log)
        fclose(w.log);
    if (run.out)
        fclose(run.out);
    inputs_free(ev, nev);
    free(m);
    return rc;
}
