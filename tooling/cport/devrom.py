#!/usr/bin/env python3
"""Extract the Namco custom-chip MCU programs for the C port (SPEC-cport.md 4.9 C34).

  devrom.py --set <set> --out-dir <dir>

Writes <dir>/51xx.bin and <dir>/54xx.bin (1 KB each, git-ignored build output,
never committed). Lookup as MAME 0.242 resolves device ROMs: the set zip, its
parent zip, then the device zip (namco51.zip / namco54.zip) in ROMDIR. Each
member is checked against the SHA1 of the device ROM_START in MAME 0.242
(machine/namco51.cpp, audio/namco54.cpp); a mismatch or a missing member stops.
"""
import argparse, hashlib, os, sys, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "common"))
import machine_loader

# MAME 0.242 device ROM_START: (member, device zip, sha1)
DEVROMS = [
    ("51xx.bin", "namco51.zip", "50de79e0d6a76bda95ffb02fcce369a79e6abfec"),
    ("54xx.bin", "namco54.zip", "01bdf984a49e8d0cc8761b2cc162fd6434d5afbe"),
]


def find(m, setname, member, devzip):
    s = m.SETS[setname]
    tried = []
    for z in (s["zip"], s.get("parent_zip"), devzip):
        if not z:
            continue
        p = os.path.join(m.ROMDIR, z)
        tried.append(p)
        if not os.path.isfile(p):
            continue
        with zipfile.ZipFile(p) as zf:
            if member in zf.namelist():
                return zf.read(member), p
    sys.exit("devrom: %s not found in %s" % (member, ", ".join(tried)))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--set", required=True)
    ap.add_argument("--out-dir", required=True)
    a = ap.parse_args()
    m = machine_loader.load()
    os.makedirs(a.out_dir, exist_ok=True)
    for member, devzip, sha1 in DEVROMS:
        data, src = find(m, a.set, member, devzip)
        h = hashlib.sha1(data).hexdigest()
        if h != sha1:
            sys.exit("devrom: %s from %s: SHA1 %s, expected %s" % (member, src, h, sha1))
        with open(os.path.join(a.out_dir, member), "wb") as f:
            f.write(data)
        print("devrom: %s <- %s (SHA1 ok)" % (member, src))


if __name__ == "__main__":
    main()
