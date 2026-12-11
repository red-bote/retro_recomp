"""Galaga machine definition for tooling/z80 (loaded via machine_loader).
ROM sets from MAME src/mame/namco/galaga.cpp ROM_START."""
import os

ROMDIR = os.path.expanduser(os.environ.get("ROMDIR", "~/roms"))

# Equates parsed by gen.py for operand symbols; I/O ranges where 16-bit
# immediates are replaced by equate names.
EQUATE_FILES = ["src/inc/ram.inc", "src/inc/hw.inc", "src/inc/msg.inc"]
# Shared work RAM; 16-bit immediates here are replaced by ram.inc names (SPEC.md D31)
RAM_RANGES = [(0x8000, 0x8800), (0x8800, 0x8C00), (0x9000, 0x9400), (0x9800, 0x9C00)]
# Tile RAM area bases (hw.inc): expression bases only, never substituted by value (SPEC.md D43)
EQU_NO_AUTO = ("TILE_PF", "TILE_TOP", "TILE_BOT")


def tile_xy(v):
    """Tile / color RAM address -> screen coordinate expression (gen.py hint 'txy', SPEC.md D43).
    Screen x 0-27 left to right, y 0-35 top to bottom (MAME galaga.cpp tilemap_scan, ROT90):
    y 2-33 TILE_PF-x*0x20+y; y 0-1 TILE_TOP-x+y*0x20; y 34-35 TILE_BOT-x+y*0x20; color RAM +0x400.
    x 28/29 are the off-screen cells of the top/bottom rows. None outside 0x8000-0x87FF."""
    if not 0x8000 <= v < 0x8800:
        return None
    o = v & 0x3FF
    hi, lo = o >> 5, o & 0x1F
    if (hi >= 30 or hi <= 1) and lo >= 30:
        return None                         # unused cells (x would be negative)
    if hi >= 30:
        expr = "TILE_TOP-%d+%d*0x20" % (29 - lo, hi - 30)
    elif hi <= 1:
        expr = "TILE_BOT-%d+%d*0x20" % (29 - lo, 34 + hi)
    else:
        expr = "TILE_PF-%d*0x20+%d" % (29 - hi, lo + 2)
    return expr + ("+0x400" if v & 0x400 else "")
IO_RANGES = [(0x6800, 0x6831), (0x7000, 0x7101), (0xA000, 0xA008)]
# Generated modules live in src/<set>/<cpu>/ and are assembled from there.
MODULE_INCLUDE = '\t.include\t"../../inc/hw.inc"\n\t.include\t"../../inc/ram.inc"\n\t.include\t"../../inc/msg.inc"\n\t.include\t"../../inc/gfx.inc"'
# Symbol files for gen.py hints sym/dbsym/str/text (SPEC.md D23); text sheet.
SYMBOL_FILES = ["src/inc/gfx.inc"]
TEXT_SHEET = "chars"

# checksum kinds: "sum00" -> sum of chip bytes == 0x00 mod 256
#                 "sumFF" -> sum of chip bytes == 0xFF mod 256
# Cross-CPU ROM symbols (SPEC.md D48): CPU -> CPUs whose hint labels it references
# (hint terms cpu<N>:<label>); its link then depends on those CPUs' links.
XREF = {"cpu0": ("cpu1",)}

# C port equivalence harness (SPEC-cport.md C6, C12; SPEC-trace.md T12): RAM
# range dumped per frame, read through this CPU's program space (shared RAM).
RAMDUMP = ("cpu0", 0x8000, 0x9FFF)

# DIP switch defaults per MAME port tag (MAME src/mame/namco/galaga.cpp
# INPUT_PORTS_START(galaga), used by galaga and galagao; unused active-low
# switches read 1). C port power-on state (SPEC-cport.md CO3).
DIP_DEFAULTS = {"DSWA": 0xF7, "DSWB": 0x97}

CPUS = {
    "cpu0": {"tag": "maincpu", "checksum": "sum00"},
    "cpu1": {"tag": "sub", "checksum": "sumFF"},
    "cpu2": {"tag": "sub2", "checksum": "sumFF"},
}

# Checksum adjust byte per chip (CPU address) where it is not the chip's last
# byte (SPEC.md D34). CPU1/CPU2 chips end in 0xFF fill; the adjust byte is the
# single non-0xFF byte in the trailing fill (inferred: the sum test cannot
# identify the byte; confirmed as convention by the user 2026-12-02).
CSUM_ADJUST = {
    "galagao": {"gg1_5": 0x0FFD, "gg1_7": 0x0F2E},
    "galaga": {"gg1_5": 0x0FFD, "gg1_7": 0x0F5F},
}

# chip tuple: (cpu, module name, rom file name in zip, base address, size)
# Module names are shared by all sets (SPEC.md D26): src/shared/<cpu>/<module>.s
SETS = {
    "galagao": {
        "zip": "galagao.zip",
        "parent_zip": "galaga.zip",
        "chips": [
            ("cpu0", "gg1_1", "gg1-1.3p", 0x0000, 0x1000),
            ("cpu0", "gg1_2", "gg1-2.3m", 0x1000, 0x1000),
            ("cpu0", "gg1_3", "gg1-3.2m", 0x2000, 0x1000),
            ("cpu0", "gg1_4", "gg1-4.2l", 0x3000, 0x1000),
            ("cpu1", "gg1_5", "gg1-5.3f", 0x0000, 0x1000),
            ("cpu2", "gg1_7", "gg1-7.2c", 0x0000, 0x1000),
        ],
    },
    "galaga": {
        "zip": "galaga.zip",
        "parent_zip": None,
        "chips": [
            ("cpu0", "gg1_1", "gg1_1b.3p", 0x0000, 0x1000),
            ("cpu0", "gg1_2", "gg1_2b.3m", 0x1000, 0x1000),
            ("cpu0", "gg1_3", "gg1_3.2m", 0x2000, 0x1000),
            ("cpu0", "gg1_4", "gg1_4b.2l", 0x3000, 0x1000),
            ("cpu1", "gg1_5", "gg1_5b.3f", 0x0000, 0x1000),
            ("cpu2", "gg1_7", "gg1_7b.2c", 0x0000, 0x1000),
        ],
    },
}

# Known-good SHA1 per zip member name (SPEC.md D46), from MAME
# src/mame/namco/galaga.cpp ROM_START(galaga) / ROM_START(galagao). romset.py
# checks every member read from a zip and every ref/ file against this table.
ROM_SHA1 = {
    # galagao
    "gg1-1.3p": "6907773db7c002ecde5e41853603d53387c5c7cd",
    "gg1-2.3m": "666975aed5ce84f09794c54b550d64d95ab311f0",
    "gg1-3.2m": "481f443aea3ed3504ec2f3a6bfcf3cd47e2f8f81",
    "gg1-4.2l": "366cb0dbd31b787e64f88d182108b670d03b393e",
    "gg1-5.3f": "d29b68d6aab3217fa2106b3507b9273ff3f927bf",
    "gg1-7.2c": "d6cb439de0718826d1a0363c9d77de8740b18ecf",
    "gg1-9.4l": "62f1279a784ab2f8218c4137c7accda00e6a3490",
    "gg1-11.4d": "e697c180178cabd1d32483c5d8889a40633f7857",
    "gg1-10.4f": "c340ed8c25e0979629a9a1730edc762bd72d0cff",
    # galaga (rev. B)
    "gg1_1b.3p": "ca7f5da42d4e76fd89bb0b35198a23c01462fbfe",
    "gg1_2b.3m": "ab202aa259c3d332ef13dfb8fc8580ce2a5a253d",
    "gg1_3.2m": "481f443aea3ed3504ec2f3a6bfcf3cd47e2f8f81",
    "gg1_4b.2l": "ddb8b121903646c320939c7d13f4aa4ebb130378",
    "gg1_5b.3f": "e957a581463caac27bc37ca2e2a90f27e4f62b6f",
    "gg1_7b.2c": "44c1a04fba3c7c826ff484185cb881b4b22e6657",
    "gg1_9.4l": "62f1279a784ab2f8218c4137c7accda00e6a3490",
    "gg1_11.4d": "e697c180178cabd1d32483c5d8889a40633f7857",
    "gg1_10.4f": "c340ed8c25e0979629a9a1730edc762bd72d0cff",
    # PROMs (both sets)
    "prom-5.5n": "1a6dea13b4af155d9cb5b999a75d4f1eb9c71346",
    "prom-4.2n": "0281de86c236c88739297ff712e0a4f5c8bf8ab9",
    "prom-3.1c": "cdd4bc1013f5c11984fdc4fd10e2d2e27120c1e5",
    "prom-1.1d": "085ada18c498fdb18ecedef0ea8fe9217edb7b46",
    "prom-2.5c": "0c4d0bee858b97632411c440bea6948a74759746",
}


def chips(setname, cpu=None):
    return [c for c in SETS[setname]["chips"] if cpu is None or c[0] == cpu]


def ref_path(root, setname, romfile):
    return os.path.join(root, "ref", setname, romfile)


# --- Graphics and color PROMs (tooling/gfx/SPEC.md; SPEC.md section 3a) ---
# Source: MAME src/mame/namco/galaga.cpp (gfx layouts 726-751, palette 360-424,
# ROM_START). Bit offsets follow MAME gfx_layout: bit n = byte n/8, mask 0x80>>(n%8).

def _step(start, step, n):
    return [start + i * step for i in range(n)]


# Screen orientation from the GAME() macro (galaga.cpp:1325); sheets are stored
# in screen orientation (tooling/gfx/SPEC.md X14).
ORIENTATION = "ROT90"

GFX_REGIONS = {"gfx1": 0x1000, "gfx2": 0x2000}

GFX = {
    "chars": {
        "region": "gfx1",
        "layout": {"w": 8, "h": 8, "planeoffset": [0, 4],
                   "xoffset": _step(64, 1, 4) + _step(0, 1, 4),
                   "yoffset": _step(0, 8, 8), "increment": 16 * 8},
        "colorsets": 64, "clut": "clut_chars", "columns": 16,
    },
    "sprites": {
        "region": "gfx2",
        "layout": {"w": 16, "h": 16, "planeoffset": [0, 4],
                   "xoffset": _step(0, 1, 4) + _step(64, 1, 4) + _step(128, 1, 4) + _step(192, 1, 4),
                   "yoffset": _step(0, 8, 8) + _step(256, 8, 8), "increment": 64 * 8},
        "colorsets": 64, "clut": "clut_sprites", "columns": 16,
    },
}

PROMS = {"palette": 0x20, "clut_chars": 0x100, "clut_sprites": 0x100, "waveforms": 0x100}
# Row tables (tooling/gfx/SPEC.md X17): (samples per row, bits per sample).
# waveforms: Namco WSG, 8 waveforms x 32 4-bit samples (SPEC.md D39).
PROM_ROWS = {"waveforms": (32, 4)}

# (target region or PROM table, rom file, offset in target, size, CRC32).
# CRC allows lookup when a zip stores the chip under the parent set's name.
_GFX_COMMON = [
    ("gfx1", "9.4l", 0x0000, 0x1000, 0x58b2f47c),
    ("gfx2", "11.4d", 0x0000, 0x1000, 0xad447c80),
    ("gfx2", "10.4f", 0x1000, 0x1000, 0xdd6f1afc),
]
_PROM_CHIPS = [
    ("palette", "prom-5.5n", 0, 0x20, 0x54603c6b),
    ("clut_chars", "prom-4.2n", 0, 0x100, 0x59b6edab),
    ("clut_sprites", "prom-3.1c", 0, 0x100, 0x4a04bb6b),
    ("waveforms", "prom-1.1d", 0, 0x100, 0x7a2815b4),
]
GFX_CHIPS = {
    "galagao": [(t, "gg1-" + f, o, n, c) for t, f, o, n, c in _GFX_COMMON] + _PROM_CHIPS,
    "galaga": [(t, "gg1_" + f, o, n, c) for t, f, o, n, c in _GFX_COMMON] + _PROM_CHIPS,
}


def palette_rgb(tables):
    """{sheet: [(r,g,b)] * colorsets*4} from PROM tables (galaga_palette)."""
    import resnet          # tooling/gfx, on sys.path when called from gfxtool
    res = [1000, 470, 220]
    rw = resnet.compute_resistor_weights(0, 255, -1.0, [(res, 0, 0), (res, 0, 0), (res[1:], 0, 0)])
    core = []
    for v in tables["palette"]:
        bits = [(v >> i) & 1 for i in range(8)]
        core.append((resnet.combine_weights(rw[0], bits[0:3]),
                     resnet.combine_weights(rw[1], bits[3:6]),
                     resnet.combine_weights(rw[2], bits[6:8])))
    return {
        "chars": [core[(b & 0x0F) | 0x10] for b in tables["clut_chars"]],
        "sprites": [core[b & 0x0F] for b in tables["clut_sprites"]],
    }


def prom_comment(table, index, value):
    """Decoded fields for PROM text tables."""
    if table == "palette":
        return "r=%d g=%d b=%d" % (value & 7, (value >> 3) & 7, value >> 6)
    if table == "clut_chars":
        return "set %2d pen %d -> palette 0x%02x" % (index >> 2, index & 3, (value & 0x0F) | 0x10)
    if table == "clut_sprites":
        return "set %2d pen %d -> palette 0x%02x" % (index >> 2, index & 3, value & 0x0F)
    if table == "waveforms":    # index = waveform, value = its 32 samples
        return "waveform %d: min %d max %d" % (index, min(value), max(value))
    return ""


def gfx_lint(regions):
    """Machine checks for gfxtool lint (SPEC.md O6): chars 0x80-0xFF equal
    chars 0x00-0x7F with bit order reversed within each nibble."""
    rev = lambda b: (b & 0x88) >> 3 | (b & 0x44) >> 1 | (b & 0x22) << 1 | (b & 0x11) << 3
    d, out = regions["gfx1"], []
    for i in range(0x80):
        lo_, hi_ = d[i * 16:(i + 1) * 16], d[(i + 0x80) * 16:(i + 0x81) * 16]
        if bytes(rev(b) for b in lo_) != bytes(hi_):
            out.append("chars 0x%02x / 0x%02x: O6 nibble-reversal relation broken" % (i, i + 0x80))
    return out


# Bytecode formats for gen.py hint 'script' (SPEC.md D24, section 6a).
# command byte -> (mnemonic, length incl. command, goto field offset or None,
# continues to next instruction); "default" = any byte not in "cmds".
def _note(raw):
    """CPU2 note event: low nibble = note index into note_freq (12 = rest),
    high nibble = right shift of the frequency (larger = lower pitch),
    second byte = duration (scaled by sound_tempo)."""
    n, o = raw[0] & 0x0F, raw[0] >> 4
    return ("rest" if n == 12 else "note %d shr %d" % (n, o)) + " dur %d" % raw[1]


def _stream_header(raw):
    """CPU2 stream header (copied to SND_STREAM_HDR; volume code stream_step ss_vol_ptr..ss_full):
    +0 attack: 0 none, 1 rise (volume 2t), 2+ fall (15-t), for tick t < 6;
    +1 hold: 0 constant volume 10, else 10 until t >= hold, then release to 0 over 10 ticks;
    +2 WSG waveform (prom-1.1d row)."""
    att = {0: "none", 1: "rise (2t, t<6)"}.get(raw[0], "fall (15-t, t<6)")
    hold = "constant" if raw[1] == 0 else "%d then release" % raw[1]
    return "header: attack %s, hold %s, waveform %d" % (att, hold, raw[2])


def _wave_header(raw):
    """Wave definition header (build_waves): WAVE_FIRE_INTERVAL, WAVE_FIRE_MASK."""
    return "fire interval 0x%02x, fire mask 0x%02x" % (raw[0], raw[1])


def _wave(raw):
    """Wave entry [extras][path A][path B] (build_waves, wave_entry; SPEC.md change log 2026-12-09 W1):
    extras low nibble = count in SLOT_AUX, high nibble = type bit per extra, MSB first (1 butterfly,
    0 bee, boss in the 2nd wave), alternating columns A, B; path bit 7 no 8-frame pacing, bit 6 mirrored
    start position (start_pos_tab +3), bits 5-0 motion_start_tab index."""
    def path(b):
        return "0x%02x%s%s" % (b & 0x3F, " +mirror" if b & 0x40 else "", " nopace" if b & 0x80 else "")
    t = "A path %s, B path %s" % (path(raw[1]), path(raw[2]))
    n = raw[0] & 0x0F
    if n:
        ex = []
        for k in range(n):
            col = "A" if (n - k) % 2 == 0 else "B"
            ex.append("%s %s" % (col, "butterfly" if (raw[0] << k) & 0x80 else "bee"))
        t += "; extras %d: %s" % (n, ", ".join(ex))
    return t


def _demo(raw):
    """CPU0 attract-mode demo stream element: bits 7-5 = handler (per-frame table
    0x1713, init table 0x1786), bits 4-0 = argument; ops 4/5 have a count byte.
    Roles traced (SPEC.md D41 batch 3, trace ram92_demo)."""
    b, op = raw[0], raw[0] >> 5
    if op in (0, 1):
        return "target slot 0x%02x" % ((b << 1) & 0x7E)
    if op == 2:
        return "wait %d x16 frames" % (b & 0x1F)
    if op == 3:
        return "message 0x%02x" % (b & 0x1F)
    if op in (4, 5) and len(raw) > 1:
        how = "toward DEMO_TARGET" if b & 1 else {0x0A: "hold", 0x08: "right", 0x02: "left"}.get(b & 0x0A, "both")
        return "move %s%s, 0x%02x x4 frames, then fire" % (how, " firing each frame" if op == 5 else "", raw[1])
    return "demo op %d arg 0x%02x" % (op, b & 0x1F)


BYTECODE = {
    "demo": {     # CPU0 attract demo control stream (pointer 0x9282), 0x1700-0x1785
        "default": ("demo", 1, None, True),
        "describe": _demo,
        "cmds": dict([(b, ("demo", 2, None, True)) for b in range(0x80, 0xC0)]
                     + [(0xC0, ("end", 1, None, False))]),
    },
    "wave": {     # CPU0 wave definitions (wave_def_normal / wave_def_chal), read by build_waves
        "header": (_wave_header, 2),
        "default": ("wave", 3, None, True),
        "describe": _wave,
        "cmds": {0xFF: ("end", 1, None, False)},
    },
    "music": {    # CPU2 sound streams (stream_table 0x0748), played at 0x0560
        "header": (_stream_header, 3),
        "default": ("note", 2, None, True),
        "describe": _note,
        "cmds": {0xFF: ("end", 1, None, False)},
    },
    "motion": {   # CPU1 motion script interpreter 0x0902
        "default": ("step speed/heading/duration", 3, None, True),
        "cmds": {
            0xFF: ("end", 1, None, False),
            0xFE: ("dur by player (8-byte table)", 9, None, True),
            0xFD: ("goto", 3, 1, False),
            0xFC: ("until y", 2, None, True),
            0xFB: ("cmd_fb (formation target)", 1, None, True),
            0xFA: ("goto if ((TASKEN_29 - 1) & ENEMIES_LOW) == 0", 3, 1, True),
            0xF9: ("x = formation column", 1, None, True),
            0xF8: ("y = top (0x9C)", 1, None, True),
            0xF7: ("goto if slot & 0x38 == 0x38", 3, 1, True),
            0xF6: ("heading, fire reload", 2, None, True),
            0xF5: ("state flying", 1, None, True),
            0xF4: ("cmd_f4 (aim at player x)", 1, None, True),
            0xF3: ("dur by dx (8-byte table)", 9, None, True),
            0xF2: ("spawn child with script", 3, 1, True),
            0xF1: ("y = formation row + 0x20", 1, None, True),
            0xF0: ("goto if DIFF_FAST_ENTRY", 3, 1, True),
            0xEF: ("goto if DIFF_FAST_REDIVE", 3, 1, True),
        },
    },
}
