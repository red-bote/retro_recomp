/* Galaga C port test driver (SPEC-cport.md C15, C17).
 *
 * Runs the scaffold for N frames and writes the same per-frame RAM dump format
 * as the MAME harness (tooling/mame trace.py), so tooling/cport/ramcmp.py can
 * diff the two directly.
 *
 *   ctest --set galagao --ref <refdir> [--inputs <events>] \
 *         [--seed <mame.ram>] [--frames N] [--secs S] [--out <file>]
 *
 * --inputs: event list from tooling/cport/machine_c.py --inputs (Makefile).
 * --seed copies MAME's frame-0 record into RAM before running (plumbing check
 * for the dump/bus path; with no CPU execution the first divergence is frame
 * 1). Without --seed, RAM starts at power-on (zeroed). Frame count: --frames,
 * else --secs as MAME -seconds_to_run records it (floor(secs * 60.606) + 1:
 * 40 s -> 2425 records), else the seed's frame count, else 300.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "machine.h"

static uint32_t rd_u32le(const unsigned char *b)
{
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

static void usage(const char *prog)
{
    fprintf(stderr,
            "usage: %s --set <set> --ref <refdir> [--inputs <events>] [--seed <mame.ram>]\n"
            "          [--frames N] [--secs S] [--out <file>]\n",
            prog);
}

int main(int argc, char **argv)
{
    const char *set = NULL, *ref = NULL, *inputs = NULL, *seed = NULL, *out = NULL;
    long frames = -1, secs = -1;
    Machine *m;
    InputEvent *ev = NULL;
    size_t nev = 0;
    long ref_frames = 0, nframes;
    FILE *of = NULL;
    long f;
    int i, rc = 1;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--set") == 0 && i + 1 < argc)
            set = argv[++i];
        else if (strcmp(argv[i], "--ref") == 0 && i + 1 < argc)
            ref = argv[++i];
        else if (strcmp(argv[i], "--inputs") == 0 && i + 1 < argc)
            inputs = argv[++i];
        else if (strcmp(argv[i], "--seed") == 0 && i + 1 < argc)
            seed = argv[++i];
        else if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc)
            frames = strtol(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--secs") == 0 && i + 1 < argc)
            secs = strtol(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--out") == 0 && i + 1 < argc)
            out = argv[++i];
        else {
            usage(argv[0]);
            return 2;
        }
    }
    if (!set || !ref) {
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
    machine_init(m);

    if (machine_load_roms(m, ref) != 0)
        goto done;
    if (inputs && inputs_load(inputs, &ev, &nev) != 0)
        goto done;

    if (seed) {
        FILE *sf = fopen(seed, "rb");
        long sz, rec = 4 + GALAGA_DUMP_SIZE;
        unsigned char *rec0;
        if (!sf) {
            fprintf(stderr, "cannot open seed %s\n", seed);
            goto done;
        }
        fseek(sf, 0, SEEK_END);
        sz = ftell(sf);
        fseek(sf, 0, SEEK_SET);
        if (sz < rec || sz % rec != 0) {
            fprintf(stderr, "%s: not a frame dump (size %ld, record %ld)\n", seed, sz, rec);
            fclose(sf);
            goto done;
        }
        ref_frames = sz / rec;
        rec0 = malloc((size_t)rec);
        if (!rec0 || fread(rec0, 1, (size_t)rec, sf) != (size_t)rec) {
            fprintf(stderr, "%s: cannot read frame 0\n", seed);
            free(rec0);
            fclose(sf);
            goto done;
        }
        if (rd_u32le(rec0) != 0)
            fprintf(stderr, "%s: warning: first record frame is %u, not 0\n", seed, rd_u32le(rec0));
        memcpy(m->ram, rec0 + 4, GALAGA_DUMP_SIZE);
        free(rec0);
        fclose(sf);
    }

    if (frames > 0)
        nframes = frames;
    else if (secs > 0)   /* cycles per second / cycles per frame, integer (4.1) */
        nframes = (long)((uint64_t)secs * 3072000u / GALAGA_FRAME_CYCLES) + 1;
    else if (ref_frames > 0)
        nframes = ref_frames;
    else
        nframes = 300;

    if (out) {
        of = fopen(out, "wb");
        if (!of) {
            fprintf(stderr, "cannot create %s\n", out);
            goto done;
        }
    }

    for (f = 0; f < nframes; f++) {
        if (of && ramdump_write(of, m, (uint32_t)f) != 0) {
            fprintf(stderr, "write error at frame %ld\n", f);
            goto done;
        }
        inputs_apply(m, ev, nev, (uint32_t)f);
        if (f + 1 < nframes)
            machine_run_frame(m);
    }

    if (of && fclose(of) != 0) {
        of = NULL;
        fprintf(stderr, "write error closing %s\n", out);
        goto done;
    }
    of = NULL;
    fprintf(stderr, "ctest: set=%s frames=%ld seed=%s -> %s\n",
            set, nframes, seed ? seed : "none", out ? out : "(none)");
    rc = 0;

done:
    if (of)
        fclose(of);
    inputs_free(ev, nev);
    free(m);
    return rc;
}
