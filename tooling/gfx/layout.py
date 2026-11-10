"""Tile decode/encode with MAME gfx_layout semantics (tooling/gfx/SPEC.md X7).

layout: {"w", "h", "planeoffset", "xoffset", "yoffset", "increment"} with all
offsets in bits. Bit n of a region is byte n // 8, mask 0x80 >> (n % 8).
planeoffset[0] is the most significant pen bit.
"""


def count(layout, region_size):
    return region_size * 8 // layout["increment"]


def _bit(data, n):
    return (data[n >> 3] >> (7 - (n & 7))) & 1


def decode(layout, data, index):
    """Entry `index` -> list of h rows, each a list of w pens."""
    base = index * layout["increment"]
    planes = layout["planeoffset"]
    np_ = len(planes)
    rows = []
    for y in range(layout["h"]):
        yo = base + layout["yoffset"][y]
        row = []
        for x in range(layout["w"]):
            o = yo + layout["xoffset"][x]
            pen = 0
            for p, po in enumerate(planes):
                pen |= _bit(data, o + po) << (np_ - 1 - p)
            row.append(pen)
        rows.append(row)
    return rows


def encode(layout, data, index, rows):
    """Write pens of entry `index` into bytearray `data` (inverse of decode)."""
    base = index * layout["increment"]
    planes = layout["planeoffset"]
    np_ = len(planes)
    for y in range(layout["h"]):
        yo = base + layout["yoffset"][y]
        for x in range(layout["w"]):
            o = yo + layout["xoffset"][x]
            pen = rows[y][x]
            for p, po in enumerate(planes):
                n = o + po
                m = 0x80 >> (n & 7)
                if (pen >> (np_ - 1 - p)) & 1:
                    data[n >> 3] |= m
                else:
                    data[n >> 3] &= ~m & 0xFF
