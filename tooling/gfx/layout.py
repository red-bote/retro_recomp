"""Tile decode/encode with MAME gfx_layout semantics (tooling/gfx/SPEC.md X7).

layout: {"w", "h", "planeoffset", "xoffset", "yoffset", "increment"} with all
offsets in bits. Bit n of a region is byte n // 8, mask 0x80 >> (n % 8).
planeoffset[0] is the most significant pen bit.
"""


def count(layout, region_size):
    """Entries in the region; layout "total" overrides (MAME RGN_FRAC planar layouts,
    dkong SPEC.md T-K6)."""
    return layout.get("total") or region_size * 8 // layout["increment"]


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


# ---- screen orientation (tooling/gfx/SPEC.md X14) ----------------------------
# MAME src/emu/emucore.h: ORIENTATION_FLIP_X 1, FLIP_Y 2, SWAP_XY 4;
# ROT90 = SWAP_XY|FLIP_X, ROT180 = FLIP_X|FLIP_Y, ROT270 = SWAP_XY|FLIP_Y.
ORIENTATIONS = {"ROT0": 0, "ROT90": 5, "ROT180": 3, "ROT270": 6}


def to_screen(rows, orient):
    """Decoded entry (ROM orientation) -> screen orientation."""
    f = ORIENTATIONS[orient]
    if f & 4:
        rows = [list(c) for c in zip(*rows)]
    if f & 1:
        rows = [r[::-1] for r in rows]
    if f & 2:
        rows = rows[::-1]
    return rows


def from_screen(rows, orient):
    """Inverse of to_screen."""
    f = ORIENTATIONS[orient]
    if f & 2:
        rows = rows[::-1]
    if f & 1:
        rows = [r[::-1] for r in rows]
    if f & 4:
        rows = [list(c) for c in zip(*rows)]
    return rows


def cell_size(lo, orient):
    """(w, h) of one entry on the sheet."""
    return (lo["h"], lo["w"]) if ORIENTATIONS[orient] & 4 else (lo["w"], lo["h"])


def unaddressed(lo, region_size):
    """Number of region bits not written by encode() for any entry (XO4)."""
    hit = bytearray(region_size * 8)
    for i in range(count(lo, region_size)):
        base = i * lo["increment"]
        for yo in lo["yoffset"]:
            for xo in lo["xoffset"]:
                for po in lo["planeoffset"]:
                    hit[base + yo + xo + po] = 1
    return len(hit) - sum(hit)
