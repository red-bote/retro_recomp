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
MODULE_INCLUDE = '\t.include\t"../../inc/hw.inc"\n\t.include\t"../../inc/ram.inc"'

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

ORIENTATION = "ROT270"


def chips(setname, cpu=None):
    return [c for c in SETS[setname]["chips"] if cpu is None or c[0] == cpu]


def ref_path(root, setname, romfile):
    return os.path.join(root, "ref", setname, romfile)
RST_JTAB = (0x28,)   # rst 0x28: A = index into the inline jump table after the rst (l_0028)
