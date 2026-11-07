"""Galaga machine definition for tooling/z80 (loaded via machine_loader).
ROM sets from MAME src/mame/namco/galaga.cpp ROM_START."""
import os

ROMDIR = os.path.expanduser(os.environ.get("ROMDIR", "~/roms"))

# Equates parsed by gen.py for operand symbols; I/O ranges where 16-bit
# immediates are replaced by equate names.
EQUATE_FILES = ["src/inc/hw.inc"]
IO_RANGES = [(0x6800, 0x6831), (0x7000, 0x7101), (0xA000, 0xA008)]
# Generated modules live in src/<set>/<cpu>/ and are assembled from there.
MODULE_INCLUDE = '\t.include\t"../../inc/hw.inc"'

# checksum kinds: "sum00" -> sum of chip bytes == 0x00 mod 256
#                 "sumFF" -> sum of chip bytes == 0xFF mod 256
CPUS = {
    "cpu0": {"tag": "maincpu", "checksum": "sum00"},
    "cpu1": {"tag": "sub", "checksum": "sumFF"},
    "cpu2": {"tag": "sub2", "checksum": "sumFF"},
}

# chip tuple: (cpu, module name, rom file name in zip, base address, size)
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
            ("cpu0", "gg1_1b", "gg1_1b.3p", 0x0000, 0x1000),
            ("cpu0", "gg1_2b", "gg1_2b.3m", 0x1000, 0x1000),
            ("cpu0", "gg1_3", "gg1_3.2m", 0x2000, 0x1000),
            ("cpu0", "gg1_4b", "gg1_4b.2l", 0x3000, 0x1000),
            ("cpu1", "gg1_5b", "gg1_5b.3f", 0x0000, 0x1000),
            ("cpu2", "gg1_7b", "gg1_7b.2c", 0x0000, 0x1000),
        ],
    },
}


def chips(setname, cpu=None):
    return [c for c in SETS[setname]["chips"] if cpu is None or c[0] == cpu]


def ref_path(root, setname, romfile):
    return os.path.join(root, "ref", setname, romfile)
