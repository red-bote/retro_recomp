#!/usr/bin/env python3
"""ROM utilities.

  romtool.py extract <set>                  ~/roms/<zip> -> ref/<set>/
  romtool.py split <set> <cpu> <ihx> <dir>  Intel HEX -> per-chip images
  romtool.py verify <set> <dir>             SHA1 + checksum vs ref/<set>/
  romtool.py fixsum <set> <dir>             patch last byte of each chip to a valid checksum
  romtool.py linkargs <set> <cpu>           print aslink -b area placement options
  romtool.py modules <set> <cpu>            print module names for a CPU
  romtool.py stage <set> <romsdir> <stage>  MAME rompath dir: built chips + non-program files
"""
import hashlib, os, sys, zipfile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import machine_loader
sets = machine_loader.load()

ROOT = sets.ROOT


def extract(setname):
    s = sets.SETS[setname]
    out = os.path.join(ROOT, "ref", setname)
    os.makedirs(out, exist_ok=True)
    zips = [os.path.join(sets.ROMDIR, s["zip"])]
    want = {c[2] for c in s["chips"]}
    for zp in zips:
        with zipfile.ZipFile(zp) as z:
            for n in z.namelist():
                if n in want:
                    with open(os.path.join(out, n), "wb") as f:
                        f.write(z.read(n))
                    want.discard(n)
    if want:
        sys.exit("missing in %s: %s" % (zips, sorted(want)))
    print("extracted %s -> %s" % (setname, out))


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
    rc = 0
    for cpu, mod, romfile, base, size in sets.chips(setname):
        p = os.path.join(dirpath, romfile)
        r = sets.ref_path(ROOT, setname, romfile)
        if not os.path.exists(p):
            print("FAIL %-12s missing" % romfile)
            rc = 1
            continue
        d = open(p, "rb").read()
        ref = open(r, "rb").read()
        h, hr = hashlib.sha1(d).hexdigest(), hashlib.sha1(ref).hexdigest()
        cs = "csum-ok" if checksum_ok(cpu, d) else "CSUM-BAD"
        if h == hr:
            print("OK   %-12s %s %s %s" % (romfile, cpu, h, cs))
        else:
            ndiff = sum(1 for a, b in zip(d, ref) if a != b)
            first = next((i for i, (a, b) in enumerate(zip(d, ref)) if a != b), None)
            print("FAIL %-12s %s %s %s  %d bytes differ, first at 0x%04x"
                  % (romfile, cpu, h, cs, ndiff, base + (first or 0)))
            rc = 1
    return rc


def stage(setname, romsdir, stagedir):
    """MAME rompath staging: <stagedir>/<set>/ = built program chips plus all
    non-program files from the set zip and parent zip. No path to ~/roms is
    given to MAME, so only built program chips can satisfy the set."""
    s = sets.SETS[setname]
    out = os.path.join(stagedir, setname)
    os.makedirs(out, exist_ok=True)
    prog = {c[2] for c in s["chips"]}
    for zname in [z for z in (s.get("parent_zip"), s["zip"]) if z]:
        with zipfile.ZipFile(os.path.join(sets.ROMDIR, zname)) as z:
            for n in z.namelist():
                if n not in prog:
                    with open(os.path.join(out, n), "wb") as f:
                        f.write(z.read(n))
    for n in prog:
        with open(os.path.join(romsdir, n), "rb") as src, open(os.path.join(out, n), "wb") as f:
            f.write(src.read())
    print("staged %s -> %s" % (setname, out))
    return 0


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
        sys.exit(stage(a[1], a[2], a[3]))
    else:
        sys.exit(__doc__)
