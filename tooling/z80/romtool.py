#!/usr/bin/env python3
"""ROM utilities.

  romtool.py extract <set>                  ~/roms/<zip> -> ref/<set>/
  romtool.py split <set> <cpu> <ihx> <dir>  Intel HEX -> per-chip images
  romtool.py verify <set> <dir>             SHA1 + checksum vs ref/<set>/
  romtool.py fixsum <set> <dir>             patch last byte of each chip to a valid checksum
  romtool.py linkargs <set> <cpu>           print aslink -b area placement options
  romtool.py modules <set> <cpu>            print module names for a CPU
  romtool.py stage <set> <romsdir> <stage> [<file>...]
                                            MAME rompath dir: built program chips (+ listed
                                            extra built files, e.g. gfx) + other zip members
"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "common"))
import machine_loader, romset
sets = machine_loader.load()

ROOT = sets.ROOT


def extract(setname):
    romset.extract(sets, setname, [c[2] for c in sets.SETS[setname]["chips"]])


def read_ihx(path):
    mem = {}
    upper = 0
    for line in open(path):
        line = line.strip()
        if not line.startswith(":"):
            continue
        b = bytes.fromhex(line[1:])
        n, addr, typ = b[0], (b[1] << 8) | b[2], b[3]
        if (sum(b) & 0xFF) != 0:
            sys.exit("%s: bad record checksum: %s" % (path, line))
        data = b[4:4 + n]
        if typ == 0:
            for i, v in enumerate(data):
                a = upper + addr + i
                if a in mem and mem[a] != v:
                    sys.exit("%s: overlapping data at 0x%x" % (path, a))
                mem[a] = v
        elif typ == 1:
            break
        elif typ == 2:
            upper = ((data[0] << 8) | data[1]) << 4
        elif typ == 4:
            upper = ((data[0] << 8) | data[1]) << 16
    return mem


def split(setname, cpu, ihx, outdir):
    mem = read_ihx(ihx)
    os.makedirs(outdir, exist_ok=True)
    used = set()
    rc = 0
    for _, mod, romfile, base, size in sets.chips(setname, cpu):
        img = bytearray(size)
        missing = []
        for i in range(size):
            a = base + i
            if a in mem:
                img[i] = mem[a]
                used.add(a)
            else:
                img[i] = 0xFF
                missing.append(a)
        if missing:
            print("WARN %s: %d bytes not emitted by link (filled 0xFF), first 0x%04x"
                  % (romfile, len(missing), missing[0]))
        with open(os.path.join(outdir, romfile), "wb") as f:
            f.write(img)
    extra = sorted(set(mem) - used)
    if extra:
        print("ERROR %s: %d linked bytes outside ROM chips, first 0x%04x" % (cpu, len(extra), extra[0]))
        rc = 1
    return rc


def checksum_ok(cpu, data):
    s = sum(data) & 0xFF
    return s == (0x00 if sets.CPUS[cpu]["checksum"] == "sum00" else 0xFF)


def verify(setname, dirpath):
    items = [(romfile, cpu, base, lambda d, c=cpu: "csum-ok" if checksum_ok(c, d) else "CSUM-BAD")
             for cpu, mod, romfile, base, size in sets.chips(setname)]
    return romset.verify(sets, setname, dirpath, items)


def stage(setname, romsdir, stagedir, extra=()):
    """Program chips from romsdir plus extra built files (same dir)."""
    built = [c[2] for c in sets.SETS[setname]["chips"]] + list(extra)
    return romset.stage(sets, setname, romsdir, built, stagedir)


def fixsum(setname, dirpath):
    for cpu, mod, romfile, base, size in sets.chips(setname):
        p = os.path.join(dirpath, romfile)
        d = bytearray(open(p, "rb").read())
        target = 0x00 if sets.CPUS[cpu]["checksum"] == "sum00" else 0xFF
        d[-1] = (target - sum(d[:-1])) & 0xFF
        open(p, "wb").write(d)
        print("fixsum %s last=0x%02x" % (romfile, d[-1]))
    return 0


if __name__ == "__main__":
    a = sys.argv[1:]
    if not a:
        sys.exit(__doc__)
    if a[0] == "extract":
        extract(a[1])
    elif a[0] == "split":
        sys.exit(split(a[1], a[2], a[3], a[4]))
    elif a[0] == "verify":
        sys.exit(verify(a[1], a[2]))
    elif a[0] == "linkargs":
        print(" ".join("-b %s=0x%04x" % (c[1].upper(), c[3]) for c in sets.chips(a[1], a[2])))
    elif a[0] == "modules":
        print(" ".join(c[1] for c in sets.chips(a[1], a[2])))
    elif a[0] == "fixsum":
        sys.exit(fixsum(a[1], a[2]))
    elif a[0] == "stage":
        sys.exit(stage(a[1], a[2], a[3], a[4:]))
    else:
        sys.exit(__doc__)
