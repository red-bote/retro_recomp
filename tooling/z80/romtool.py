#!/usr/bin/env python3
"""ROM utilities.

  romtool.py extract <set>                  ~/roms/<zip> -> ref/<set>/
  romtool.py split <set> <cpu> <ihx> <dir>  Intel HEX -> per-chip images
  romtool.py verify <set> <dir> [--report]  SHA1 + checksum vs ref/<set>/; --report: SHA1
                                            differences listed, not failing; bad checksum
                                            still fails (customization build, SPEC D50)
  romtool.py fixsum <set> <dir> [cpu]       patch each chip's checksum adjust byte (machine.py
                                            CSUM_ADJUST, default last byte) to a valid sum
  romtool.py linkargs <set> <cpu> [<opt>]   print aslink area placement options (<opt>:
                                            -b for ASxxxx V05 (default), -a for V06; SPEC D45)
  romtool.py modules <set> <cpu>            print module names for a CPU in link order
                                            (hint 'module', galaga SPEC D51)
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
    if sets.CPUS[cpu].get("checksum", "none") == "none":
        return True
    s = sum(data) & 0xFF
    return s == (0x00 if sets.CPUS[cpu]["checksum"] == "sum00" else 0xFF)


def verify(setname, dirpath, report=False):
    bad = []

    def csum(d, c, f):
        if sets.CPUS[c].get("checksum", "none") == "none":
            return "csum-none"
        if checksum_ok(c, d):
            return "csum-ok"
        bad.append(f)
        return "CSUM-BAD"
    items = [(romfile, cpu, base, lambda d, c=cpu, f=romfile: csum(d, c, f))
             for cpu, mod, romfile, base, size in sets.chips(setname)]
    rc = romset.verify(sets, setname, dirpath, items, report)
    return rc or (1 if bad else 0)


def stage(setname, romsdir, stagedir, extra=()):
    """Program chips from romsdir plus extra built files (same dir)."""
    built = [c[2] for c in sets.SETS[setname]["chips"]] + list(extra)
    return romset.stage(sets, setname, romsdir, built, stagedir)


def fixsum(setname, dirpath, cpu=None):
    """Set each chip's checksum adjust byte so the chip sum is valid (SPEC.md D7, D34)."""
    for chip in sets.chips(setname, cpu):
        c, mod, romfile, base, size = chip
        ca = romset.csum_addr(sets, setname, chip)
        if ca is None:
            continue
        off = ca - base
        p = os.path.join(dirpath, romfile)
        d = bytearray(open(p, "rb").read())
        target = 0x00 if sets.CPUS[c]["checksum"] == "sum00" else 0xFF
        old = d[off]
        d[off] = (target - (sum(d) - old)) & 0xFF
        open(p, "wb").write(d)
        print("fixsum %-12s 0x%04x 0x%02x -> 0x%02x" % (romfile, base + off, old, d[off]))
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
        sys.exit(verify(a[1], a[2], "--report" in a[3:]))
    elif a[0] == "linkargs":
        opt = a[3] if len(a) > 3 else "-b"
        print(" ".join("%s %s=0x%04x" % (opt, c[1].upper(), c[3]) for c in sets.chips(a[1], a[2])))
    elif a[0] == "modules":
        print(" ".join(x[1] for x in romset.modules(sets, a[1], a[2])))
    elif a[0] == "fixsum":
        sys.exit(fixsum(a[1], a[2], a[3] if len(a) > 3 else None))
    elif a[0] == "stage":
        sys.exit(stage(a[1], a[2], a[3], a[4:]))
    else:
        sys.exit(__doc__)
