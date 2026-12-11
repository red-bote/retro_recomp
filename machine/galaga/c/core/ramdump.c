/* Galaga Core: per-frame RAM dump (SPEC-cport.md C6, C12, C17).
 *
 * Records, for each frame: [frame u32 little-endian][GALAGA_DUMP_SIZE bytes],
 * matching tooling/mame trace.py do_ramdump byte for byte. Bytes are read
 * through GALAGA_DUMP_CPU's program space (the shared RAM window), so holes
 * read as 0 (MAME unmap value) exactly as the reference dump does.
 */
#include "machine.h"

int ramdump_write(FILE *f, Machine *m, uint32_t frame)
{
    unsigned char hdr[4];
    unsigned char buf[GALAGA_DUMP_SIZE];
    size_t i;

    hdr[0] = (unsigned char)(frame & 0xFFu);
    hdr[1] = (unsigned char)((frame >> 8) & 0xFFu);
    hdr[2] = (unsigned char)((frame >> 16) & 0xFFu);
    hdr[3] = (unsigned char)((frame >> 24) & 0xFFu);
    if (fwrite(hdr, 1, sizeof(hdr), f) != sizeof(hdr))
        return -1;

    for (i = 0; i < GALAGA_DUMP_SIZE; i++)
        buf[i] = bus_read(m, GALAGA_DUMP_CPU, (uint16_t)(GALAGA_DUMP_BASE + i));
    if (fwrite(buf, 1, sizeof(buf), f) != sizeof(buf))
        return -1;
    return 0;
}
