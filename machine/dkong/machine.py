"""Donkey Kong machine definition for the shared tools (loaded via machine_loader).
ROM sets from MAME src/mame/nintendo/dkong.cpp ROM_START(dkong) / ROM_START(dkongo)."""
import os

ROMDIR = os.path.expanduser(os.environ.get("ROMDIR", "~/roms"))

EQUATE_FILES = ["src/inc/ram.inc", "src/inc/hw.inc"]
# Main CPU work RAM, sprite RAM and video RAM (dkong.cpp:796-798): 16-bit immediates here are
# replaced by ram.inc / hw.inc names (galaga SPEC.md D31)
RAM_RANGES = [(0x6000, 0x6C00), (0x7000, 0x7800)]
# I/O (dkong.cpp:799-812)
IO_RANGES = [(0x7800, 0x7810), (0x7C00, 0x7C01), (0x7C80, 0x7C81), (0x7D00, 0x7D08), (0x7D80, 0x7D88)]
MODULE_INCLUDE = '\t.include\t"../../inc/hw.inc"\n\t.include\t"../../inc/ram.inc"\n\t.include\t"../../inc/gfx.inc"'
SYMBOL_FILES = ["src/inc/gfx.inc"]
TEXT_SHEET = "chars"

# isa: "z80" decoded by gen.py; other values: chips emitted as typed data (SPEC.md K3).
# checksum: "sum00" / "sumFF" / "none" (no checksum adjust byte known).
CPUS = {
    "cpu0": {"tag": "maincpu", "checksum": "none"},
    "cpu1": {"tag": "soundcpu", "checksum": "none", "isa": "mcs48"},
}

# chip tuple: (cpu, module name, rom file name in zip, base address, size).
# Module names (shared by both sets) from the dkong file names. The sound ROM s_3i_b.bin
# is also mirrored at 0x0800 (ROM_RELOAD); the mirror is a load detail, not a chip (SPEC.md DK2).
SETS = {
    "dkong": {
        "zip": "dkong.zip",
        "parent_zip": None,
        "chips": [
            ("cpu0", "c_5et", "c_5et_g.bin", 0x0000, 0x1000),
            ("cpu0", "c_5ct", "c_5ct_g.bin", 0x1000, 0x1000),
            ("cpu0", "c_5bt", "c_5bt_g.bin", 0x2000, 0x1000),
            ("cpu0", "c_5at", "c_5at_g.bin", 0x3000, 0x1000),
            ("cpu1", "s_3i", "s_3i_b.bin", 0x0000, 0x0800),
            ("cpu1", "s_3j", "s_3j_b.bin", 0x1000, 0x0800),
        ],
    },
    "dkongo": {
        "zip": "dkongo.zip",
        "parent_zip": "dkong.zip",
        "chips": [
            ("cpu0", "c_5et", "c_5f_b.bin", 0x0000, 0x1000),
            ("cpu0", "c_5ct", "c_5ct_g.bin", 0x1000, 0x1000),
            ("cpu0", "c_5bt", "c_5h_b.bin", 0x2000, 0x1000),
            ("cpu0", "c_5at", "tkg3c.5k", 0x3000, 0x1000),
            ("cpu1", "s_3i", "s_3i_b.bin", 0x0000, 0x0800),
            ("cpu1", "s_3j", "s_3j_b.bin", 0x1000, 0x0800),
        ],
    },
}

# Known-good SHA1 per zip member name (galaga SPEC.md D46), from MAME
# src/mame/nintendo/dkong.cpp ROM_START(dkong) / ROM_START(dkongo).
ROM_SHA1 = {
    "c_5et_g.bin": "d76ebecfea1af098d843ee7e578e480cd658ac1a",
    "c_5ct_g.bin": "acb11a8fbdbb3ab46068385fe465f681e3c824bd",
    "c_5bt_g.bin": "c7966261f3a1d3296927e0b6ee1c58039fc53c1f",
    "c_5at_g.bin": "3fe3599f6fa7c496f782053ddf7bacb453d197c4",
    "c_5f_b.bin": "e4f096f2bbd37281f42a5f8e083738f55c07f3dd",
    "c_5h_b.bin": "63792cab215fc2a7b0e8ee61d8115045571e9d42",
    "tkg3c.5k": "61611df9e2748fdcd31821038dcc0e16dc933873",
    "s_3i_b.bin": "144d24464c1f9f01894eb12f846952290e6e32ef",
    "s_3j_b.bin": "6c82b57637c0212a580591397e6a5a1718f19fd2",
    "v_5h_b.bin": "a57ff5a231c45252a63b354137c920a1379b70a3",
    "v_3pt.bin": "976eb1e18c74018193a35aa86cff482ebfc5cc4e",
    "l_4m_b.bin": "793dba9bf5a5fe76328acdfb90815c243d2a65f1",
    "l_4n_b.bin": "92e5d379f4838ac1fa44d448ce7d142dae42102f",
    "l_4r_b.bin": "ecf95db5a20098804fc8bd59232c66e2e0ed3db4",
    "l_4s_b.bin": "3bc482a38bf579033f50082748ee95205b0f673d",
    "c-2k.bpr": "b50ec9e1837c00c20fb2a4369ec7dd0358321127",
    "c-2j.bpr": "f9c872da2fe8e800574ae3bf483fb3ccacc92eb3",
    "v-5e.bpr": "c2bdccbf2654b64ea55cd589fd21323a9178a660",
}

# Sheet orientation (tooling/gfx/SPEC.md X14): GAME() is ROT270 (dkong.cpp:3908), but the program
# writes FLIP_SCREEN = 1 (trace flip: 0x01E4, 0x02AF, 0x0991, value 1 only), and MAME then flips tilemaps
# and sprites in X and Y (dkong_v.cpp:510-513, 967): displayed orientation ROT270 + 180 = ROT90.
ORIENTATION = "ROT90"


def chips(setname, cpu=None):
    return [c for c in SETS[setname]["chips"] if cpu is None or c[0] == cpu]


def ref_path(root, setname, romfile):
    return os.path.join(root, "ref", setname, romfile)
RST_JTAB = (0x28,)   # rst 0x28: A = index into the inline jump table after the rst (l_0028)


# --- Graphics and color PROMs (tooling/gfx/SPEC.md; SPEC.md section 3b) ---
# Source: MAME src/mame/nintendo/dkong.cpp (gfx_dkong 1686-1689, spritelayout 1675-1684,
# ROM_START), src/emu/video/generic.cpp gfx_8x8x2_planar, dkong_v.cpp dkong2b_palette.
# Offsets in bits; RGN_FRAC resolved for the region sizes below.

def _step(start, step, n):
    return [start + i * step for i in range(n)]


GFX_REGIONS = {"gfx1": 0x1000, "gfx2": 0x2000}

GFX = {
    "chars": {         # gfx_8x8x2_planar: planes RGN_FRAC(1,2), RGN_FRAC(0,2); 256 entries
        "region": "gfx1",
        "layout": {"w": 8, "h": 8, "planeoffset": [0x800 * 8, 0],
                   "xoffset": _step(0, 1, 8), "yoffset": _step(0, 8, 8), "increment": 8 * 8,
                   "total": 256},
        "colorsets": 64, "columns": 16,
    },
    "sprites": {       # spritelayout: planes RGN_FRAC(1,2), RGN_FRAC(0,2); halves RGN_FRAC(1,4) apart; 128 entries
        "region": "gfx2",
        "layout": {"w": 16, "h": 16, "planeoffset": [0x1000 * 8, 0],
                   "xoffset": _step(0, 1, 8) + _step(0x800 * 8, 1, 8), "yoffset": _step(0, 8, 16),
                   "increment": 16 * 8, "total": 128},
        "colorsets": 64, "columns": 16,
    },
}

# c-2k: palette low 4 bits, c-2j: palette high 4 bits (both inverted); v-5e: char color code per column
PROMS = {"pal_lo": 0x100, "pal_hi": 0x100, "char_colors": 0x100}

_GFX_CHIPS = [
    ("gfx1", "v_5h_b.bin", 0x0000, 0x0800, 0x12c8c95d),
    ("gfx1", "v_3pt.bin", 0x0800, 0x0800, 0x15e9c5e9),
    ("gfx2", "l_4m_b.bin", 0x0000, 0x0800, 0x59f8054d),
    ("gfx2", "l_4n_b.bin", 0x0800, 0x0800, 0x672e4714),
    ("gfx2", "l_4r_b.bin", 0x1000, 0x0800, 0xfeaa59ee),
    ("gfx2", "l_4s_b.bin", 0x1800, 0x0800, 0x20f2ef7e),
    ("pal_lo", "c-2k.bpr", 0, 0x100, 0xe273ede5),
    ("pal_hi", "c-2j.bpr", 0, 0x100, 0xd6412358),
    ("char_colors", "v-5e.bpr", 0, 0x100, 0xb869b8f5),
]
GFX_CHIPS = {"dkong": _GFX_CHIPS, "dkongo": _GFX_CHIPS}


def _pal_fields(lo, hi):
    """dkong_decode_info: R = (hi >> 1) & 7, G = (hi << 2) & 4 | (lo >> 2) & 3, B = lo & 3 (3/3/2 bits)."""
    return (hi >> 1) & 7, ((hi << 2) & 4) | ((lo >> 2) & 3), lo & 3


def palette_rgb(tables):
    """{sheet: [(r,g,b)] * 256}: colorset c pen p = palette entry 4c+p (chars: color code + 16 *
    palette bank; sprites: attribute color + 16 * palette bank). Preview approximation, not MAME
    resnet: inverted PROM outputs scaled linearly; pen 0 of each set black (tri-state background).
    Sheet colors do not affect the built chips (SPEC.md DK4)."""
    out = []
    for i in range(256):
        r, g, b = _pal_fields(tables["pal_lo"][i], tables["pal_hi"][i])
        if i & 3 == 0:
            out.append((0, 0, 0))
        else:
            out.append(((7 - r) * 255 // 7, (7 - g) * 255 // 7, (3 - b) * 255 // 3))
    return {"chars": out, "sprites": out}


def prom_comment(table, index, value):
    """Decoded fields for PROM text tables."""
    if table == "pal_lo":
        return "entry 0x%02x: G bits 1-0 = %d, B = %d (inverted)" % (index, (value >> 2) & 3, value & 3)
    if table == "pal_hi":
        return "entry 0x%02x: R = %d, G bit 2 = %d (inverted)" % (index, (value >> 1) & 7, value & 1)
    if table == "char_colors":
        return "column %d row group %d: color code %d" % (index % 32, index // 32, value & 0x0F)
    return ""
STR_TERM = 0x3F   # text string terminator (strings [video address][chars][0x3F]; SPEC.md P2)
