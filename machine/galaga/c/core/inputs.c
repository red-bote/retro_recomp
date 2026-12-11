/* Galaga Core: scripted inputs (SPEC-cport.md 4.2, C15).
 *
 * Reads the event list written by tooling/cport/machine_c.py --inputs, which
 * parses trace/<name>.inputs with the MAME reference run's parser:
 *   press <port> <mask> <on> <off>
 *   poke <frame> <cpu> <addr> <n> <byte> ...
 * Application order per frame matches trace.lua T12: dump, presses, pokes.
 */
#include <stdlib.h>
#include <string.h>

#include "machine.h"

int inputs_load(const char *path, InputEvent **out, size_t *n)
{
    FILE *f = fopen(path, "r");
    InputEvent *ev = NULL;
    size_t cnt = 0, cap = 0;
    char kind[16];

    *out = NULL;
    *n = 0;
    if (!f) {
        fprintf(stderr, "cannot open %s\n", path);
        return -1;
    }
    while (fscanf(f, "%15s", kind) == 1) {
        InputEvent e;
        unsigned port, mask, on, off, cpu, addr, b;
        size_t i;

        memset(&e, 0, sizeof(e));
        if (strcmp(kind, "press") == 0 && fscanf(f, "%u %x %u %u", &port, &mask, &on, &off) == 4
            && port < GALAGA_NPORTS) {
            e.kind = INPUT_PRESS;
            e.port = (int)port;
            e.mask = (uint8_t)mask;
            e.on = on;
            e.off = off;
        } else if (strcmp(kind, "poke") == 0 && fscanf(f, "%u %u %x %zu", &on, &cpu, &addr, &e.n) == 4
                   && cpu < GALAGA_NCPU && e.n > 0) {
            e.kind = INPUT_POKE;
            e.on = on;
            e.cpu = (int)cpu;
            e.addr = (uint16_t)addr;
            e.data = malloc(e.n);
            for (i = 0; e.data && i < e.n && fscanf(f, "%x", &b) == 1; i++)
                e.data[i] = (uint8_t)b;
            if (!e.data || i != e.n) {
                free(e.data);
                goto bad;
            }
        } else {
            goto bad;
        }
        if (cnt == cap) {
            InputEvent *p = realloc(ev, (cap = cap ? 2 * cap : 64) * sizeof(*ev));
            if (!p) {
                free(e.data);
                goto bad;
            }
            ev = p;
        }
        ev[cnt++] = e;
    }
    fclose(f);
    *out = ev;
    *n = cnt;
    return 0;
bad:
    fprintf(stderr, "%s: bad event %zu (%s)\n", path, cnt + 1, kind);
    fclose(f);
    inputs_free(ev, cnt);
    return -1;
}

void inputs_free(InputEvent *ev, size_t n)
{
    size_t i;

    for (i = 0; ev && i < n; i++)
        free(ev[i].data);
    free(ev);
}

void inputs_apply(Machine *m, const InputEvent *ev, size_t n, uint32_t frame)
{
    size_t i, k;

    memset(m->in, 0xFF, sizeof(m->in));
    for (i = 0; i < n; i++)
        if (ev[i].kind == INPUT_PRESS && frame >= ev[i].on && frame < ev[i].off)
            m->in[ev[i].port] &= (uint8_t)~ev[i].mask;
    for (i = 0; i < n; i++)
        if (ev[i].kind == INPUT_POKE && frame == ev[i].on)
            for (k = 0; k < ev[i].n; k++)
                bus_write(m, ev[i].cpu, (uint16_t)(ev[i].addr + k), ev[i].data[k]);
}
