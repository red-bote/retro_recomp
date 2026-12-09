"""Shared ROM set access (tooling/gfx/SPEC.md X13).

Machine object `m` is the module returned by machine_loader.load().
Set entries in m.SETS carry "zip" and optional "parent_zip"; members are
looked up in the set zip first, then the parent zip (MAME clone semantics).
Optional m.ROM_SHA1 {member name: sha1}: every member read from a zip and
every ref/ file is checked against it (galaga SPEC D46).
"""
import hashlib, os, sys, zipfile


def zip_paths(m, setname):
    s = m.SETS[setname]
    paths = [os.path.join(m.ROMDIR, z) for z in (s["zip"], s.get("parent_zip")) if z]
    for p in paths:
        if not os.path.isfile(p):
            sys.exit("ROM zip not found: %s\nset ROMDIR (environment, make ROMDIR=<dir>, "
                     "or local.mk at the repository root; see local.mk.example)" % p)
    return paths


def check_sha1(m, name, data, where):
    """Known-good SHA1 check (m.ROM_SHA1); no-op for machines without the table."""
    table = getattr(m, "ROM_SHA1", None)
    if table is None:
        return
    if name not in table:
        sys.exit("%s: %s has no known-good SHA1 in machine.py ROM_SHA1" % (where, name))
    h = hashlib.sha1(data).hexdigest()
    if h != table[name]:
        sys.exit("%s: %s SHA1 %s, expected %s (machine.py ROM_SHA1); bad or different ROM dump"
                 % (where, name, h, table[name]))


def read_members(m, setname, names, crcs=None):
    """Return {name: bytes} for names; exit if any is missing.
    crcs: optional {name: crc32}; a member with a matching CRC is used when
    no member has the name (zip stores the chip under another set's name)."""
    want, out = set(names), {}
    crcs = crcs or {}
    for zp in zip_paths(m, setname):
        with zipfile.ZipFile(zp) as z:
            for n in z.namelist():
                if n in want and n not in out:
                    out[n] = z.read(n)
    for zp in zip_paths(m, setname):
        with zipfile.ZipFile(zp) as z:
            by_crc = {i.CRC: i.filename for i in z.infolist()}
            for n in want - set(out):
                if n in crcs and crcs[n] in by_crc:
                    out[n] = z.read(by_crc[crcs[n]])
    missing = sorted(want - set(out))
    if missing:
        sys.exit("missing in %s: %s" % (zip_paths(m, setname), missing))
    for n, d in out.items():
        check_sha1(m, n, d, "ROM set %s" % setname)
    return out


def ref_dir(m, setname):
    return os.path.join(m.ROOT, "ref", setname)


def extract(m, setname, names, crcs=None):
    """Copy named members into ref/<set>/."""
    out = ref_dir(m, setname)
    os.makedirs(out, exist_ok=True)
    for n, d in read_members(m, setname, names, crcs).items():
        with open(os.path.join(out, n), "wb") as f:
            f.write(d)
    print("extracted %s (%d files) -> %s" % (setname, len(names), out))


def read_ref(m, setname, name, crc=None):
    """Reference file from ref/<set>/; extracted on demand."""
    p = os.path.join(ref_dir(m, setname), name)
    if not os.path.exists(p):
        extract(m, setname, [name], {name: crc} if crc is not None else None)
    with open(p, "rb") as f:
        d = f.read()
    check_sha1(m, name, d, p)
    return d


def verify(m, setname, dirpath, items, report=False):
    """SHA1-compare built files against ref/<set>/.
    items: list of (romfile, label, base, extra) where extra(data) -> str
    or None. Returns 0 if all match. report=True (customization build, D50):
    a SHA1 mismatch is listed as DIFF and does not fail; a missing file fails."""
    rc = 0
    ndiffer = 0
    for romfile, label, base, extra in items:
        p = os.path.join(dirpath, romfile)
        if not os.path.exists(p):
            print("FAIL %-12s missing" % romfile)
            rc = 1
            continue
        with open(p, "rb") as f:
            d = f.read()
        ref = read_ref(m, setname, romfile)
        h, hr = hashlib.sha1(d).hexdigest(), hashlib.sha1(ref).hexdigest()
        tail = (" " + extra(d)) if extra else ""
        if h == hr:
            print("OK   %-12s %s %s%s" % (romfile, label, h, tail))
        else:
            ndiff = sum(1 for a, b in zip(d, ref) if a != b) + abs(len(d) - len(ref))
            first = next((i for i, (a, b) in enumerate(zip(d, ref)) if a != b), min(len(d), len(ref)))
            print("%s %-12s %s %s%s  %d bytes differ, first at 0x%04x"
                  % ("DIFF" if report else "FAIL", romfile, label, h, tail, ndiff, base + first))
            ndiffer += 1
            if not report:
                rc = 1
    if report:
        print("%s: %d of %d chips differ from ref/%s" % (setname, ndiffer, len(items), setname))
    return rc


def stage(m, setname, builtdir, built, stagedir):
    """MAME rompath staging: <stagedir>/<set>/ = files in `built` (from
    builtdir) plus every other member of the set and parent zips. ROMDIR is
    not given to MAME, so only built files can satisfy those entries."""
    out = os.path.join(stagedir, setname)
    os.makedirs(out, exist_ok=True)
    built = set(built)
    for zp in reversed(zip_paths(m, setname)):     # set zip overrides parent
        with zipfile.ZipFile(zp) as z:
            for n in z.namelist():
                if n not in built:
                    with open(os.path.join(out, n), "wb") as f:
                        f.write(z.read(n))
    for n in sorted(built):
        with open(os.path.join(builtdir, n), "rb") as src, open(os.path.join(out, n), "wb") as f:
            f.write(src.read())
    print("staged %s -> %s (%d built files)" % (setname, out, len(built)))
    return 0


def csum_addr(m, setname, chip):
    """CPU address of a chip's checksum adjust byte: machine.py
    CSUM_ADJUST[set][module] if given, else the chip's last byte; None for a
    CPU with checksum "none" (dkong SPEC.md K5)."""
    cpu, mod, _, base, size = chip
    if m.CPUS[cpu].get("checksum", "none") == "none":
        return None
    return getattr(m, "CSUM_ADJUST", {}).get(setname, {}).get(mod, base + size - 1)


def modules(m, setname, cpu):
    """Source modules of one CPU in address (link) order (galaga SPEC D51):
    [(chip, name, start, end)], chip = machine chip tuple, name = file/module
    name, end exclusive. 'module <addr> <name>' lines in hints/<set>/<cpu>.hints
    split a chip into <chip>_<name> modules; a chip with such lines needs one
    at its base. A chip without them is one module named like the chip."""
    bounds = {}
    p = os.path.join(m.ROOT, "hints", setname, cpu + ".hints")
    if os.path.exists(p):
        for n, line in enumerate(open(p), 1):
            f = line.split("#", 1)[0].split()
            if f and f[0] == "module":
                if len(f) != 3:
                    sys.exit("%s:%d: expected 'module <addr> <name>'" % (p, n))
                bounds[int(f[1], 0)] = f[2]
    out = []
    used = set()
    for chip in m.chips(setname, cpu):
        _, mod, _, base, size = chip
        bs = sorted(a for a in bounds if base <= a < base + size)
        if not bs:
            out.append((chip, mod, base, base + size))
            continue
        if bs[0] != base:
            sys.exit("%s: chip %s has module hints but none at its base 0x%04x" % (p, mod, base))
        for i, a in enumerate(bs):
            end = bs[i + 1] if i + 1 < len(bs) else base + size
            out.append((chip, "%s_%s" % (mod, bounds[a]), a, end))
        used.update(bs)
    stray = sorted(set(bounds) - used)
    if stray:
        sys.exit("%s: module hint outside ROM chips: 0x%04x" % (p, stray[0]))
    return out
