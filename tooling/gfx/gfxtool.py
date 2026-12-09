#!/usr/bin/env python3
"""Graphics ROM / color PROM re-authoring (tooling/gfx/SPEC.md).

  gfxtool.py extract <set> [--force] [--table <t> ...]
                                       ROMs -> assets/<sheet>.png, assets/<sheet>.txt,
                                       assets/<prom>.txt (one-time; G1); --table: only
                                       the named PROM tables (X18)
  gfxtool.py build <set> <outdir>      assets/ sheets + tables -> gfx/PROM chip images (G2)
  gfxtool.py verify <set> <dir> [--report]
                                       SHA1 of built chips vs ref/<set>/; --report:
                                       differences listed, not failing (SPEC D50)
  gfxtool.py chips <set>               print gfx/PROM chip file names
  gfxtool.py lint                      color-set mixing, names, machine gfx_lint(); exit 1 on warnings
  gfxtool.py inc                       assets/<sheet>.txt + assets/colorsets.txt names -> src/inc/gfx.inc (G3)
  gfxtool.py sheet                     rewrite PNG palettes from assets/<prom>.txt and re-base
                                       pixel indices to metadata color sets; pens unchanged

Run with MACHINE_DIR set to the machine directory (default: cwd).
"""
import os, re, sys
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "common"))
import machine_loader, romset, layout, png

m = machine_loader.load()
GFXDIR = os.path.join(m.ROOT, "assets")    # galaga SPEC.md D40


def bpp(sheet):
    return len(m.GFX[sheet]["layout"]["planeoffset"])


def check_index_space(sheet):
    n = m.GFX[sheet]["colorsets"] << bpp(sheet)
    if n > 256:
        sys.exit("%s: %d color sets x %d pens > 256; X3 fallback not implemented (XO2)"
                 % (sheet, m.GFX[sheet]["colorsets"], 1 << bpp(sheet)))


# ---- ROM input -------------------------------------------------------------

def load_roms(setname):
    """-> ({region: bytearray}, {table: bytes}) from ref/<set>/."""
    regions = {r: bytearray(n) for r, n in m.GFX_REGIONS.items()}
    tables = {t: bytearray(n) for t, n in m.PROMS.items()}
    for target, romfile, off, size, crc in m.GFX_CHIPS[setname]:
        d = romset.read_ref(m, setname, romfile, crc)
        if len(d) != size:
            sys.exit("%s: size %d, expected %d" % (romfile, len(d), size))
        dst = regions[target] if target in regions else tables[target]
        dst[off:off + size] = d
    return regions, {t: bytes(v) for t, v in tables.items()}


# ---- text tables -------------------------------------------------------------

def table_path(t):
    return os.path.join(GFXDIR, t + ".txt")


def rows_of(t):
    """(row_len, bits) for row tables (X17), else None."""
    return getattr(m, "PROM_ROWS", {}).get(t)


def write_table(setname, t, data):
    src = [c[1] for c in m.GFX_CHIPS[setname] if c[0] == t]
    rows = rows_of(t)
    with open(table_path(t), "w") as f:
        f.write("# %s: %s, %d bytes (set %s naming)\n" % (t, ", ".join(src), len(data), setname))
        if rows:
            n, bits = rows
            bad = [i for i, v in enumerate(data) if v >> bits]
            if bad:
                sys.exit("%s: value 0x%02x at 0x%02x exceeds %d bits (X17)" % (t, data[bad[0]], bad[0], bits))
            f.write("# Columns: row  %d samples (one hex digit each, %d bits)  ; note (ignored on input)\n"
                    % (n, bits))
            for r in range(len(data) // n):
                c = m.prom_comment(t, r, data[r * n:(r + 1) * n]) if hasattr(m, "prom_comment") else ""
                f.write("0x%02x  %s%s\n" % (r, "".join("%x" % v for v in data[r * n:(r + 1) * n]),
                                            ("  ; " + c) if c else ""))
            return
        f.write("# Columns: index  value  ; decoded fields (comment, ignored on input)\n")
        for i, v in enumerate(data):
            c = m.prom_comment(t, i, v) if hasattr(m, "prom_comment") else ""
            f.write("0x%02x  0x%02x%s\n" % (i, v, ("  ; " + c) if c else ""))


def _table_lines(t):
    with open(table_path(t)) as f:
        for ln, line in enumerate(f, 1):
            line = line.split(";", 1)[0].split("#", 1)[0].strip()
            if line:
                yield ln, line


def read_table(t):
    size = m.PROMS[t]
    data = bytearray(size)
    seen = set()
    rows = rows_of(t)
    if rows:
        n, bits = rows
        for ln, line in _table_lines(t):
            f = line.split()
            try:
                r = int(f[0], 0)
                vals = [int(c, 16) for c in f[1]] if len(f) == 2 else None
            except ValueError:
                vals = None
            if vals is None or len(vals) != n or not 0 <= r < size // n or r in seen \
                    or any(v >> bits for v in vals):
                sys.exit("%s:%d: expected '<row> <%d hex digits>' (row < %d, unique)"
                         % (table_path(t), ln, n, size // n))
            seen.add(r)
            data[r * n:(r + 1) * n] = bytes(vals)
        if len(seen) != size // n:
            sys.exit("%s: %d of %d rows present" % (table_path(t), len(seen), size // n))
        return bytes(data)
    for ln, line in _table_lines(t):
        try:
            i, v = (int(x, 0) for x in line.split())
        except ValueError:
            sys.exit("%s:%d: expected '<index> <value>'" % (table_path(t), ln))
        if not (0 <= i < size and 0 <= v <= 0xFF) or i in seen:
            sys.exit("%s:%d: index/value out of range or duplicate" % (table_path(t), ln))
        seen.add(i)
        data[i] = v
    if len(seen) != size:
        sys.exit("%s: %d of %d entries present" % (table_path(t), len(seen), size))
    return bytes(data)


# ---- sheets --------------------------------------------------------------------

def meta_path(sheet):
    return os.path.join(GFXDIR, sheet + ".txt")


def png_path(sheet):
    return os.path.join(GFXDIR, sheet + ".png")


def sheet_plte(sheet, rgb):
    pal = list(rgb[sheet])
    return pal + [(0, 0, 0)] * (256 - len(pal)) if len(pal) < 256 else pal


def default_set(sheet, rgb):
    """First color set whose pens map to distinct colors (galaga SPEC 3a)."""
    np_ = 1 << bpp(sheet)
    for s in range(m.GFX[sheet]["colorsets"]):
        if len(set(rgb[sheet][s * np_:(s + 1) * np_])) == np_:
            return s
    return 0


def orientation():
    return getattr(m, "ORIENTATION", "ROT0")


def write_meta(sheet, n, dset):
    g = m.GFX[sheet]
    cw, ch = layout.cell_size(g["layout"], orientation())
    with open(meta_path(sheet), "w") as f:
        f.write("# %s: %d entries, %dx%d, %d bpp, region %s, %d per sheet row, %s (screen orientation)\n"
                % (sheet, n, cw, ch, bpp(sheet), g["region"], g["columns"], orientation()))
        f.write("# Columns: index  colorset  name  [note]\n")
        f.write("#   colorset: display color set; PNG index = colorset * %d + pen\n" % (1 << bpp(sheet)))
        f.write("#   name: assembler symbol for src/inc/gfx.inc, '-' if unnamed\n")
        for i in range(n):
            f.write("0x%02x  %2d  -\n" % (i, dset))


def write_sheet(sheet, data, sets_, plte):
    g = m.GFX[sheet]
    lo = g["layout"]
    n = layout.count(lo, len(data))
    cols = g["columns"]
    rows_n = (n + cols - 1) // cols
    cw, ch = layout.cell_size(lo, orientation())
    w, h = cols * cw, rows_n * ch
    img = [bytearray(w) for _ in range(h)]
    np_ = 1 << bpp(sheet)
    for i in range(n):
        ox, oy = (i % cols) * cw, (i // cols) * ch
        for y, row in enumerate(layout.to_screen(layout.decode(lo, data, i), orientation())):
            for x, pen in enumerate(row):
                img[oy + y][ox + x] = sets_[i] * np_ + pen
    png.write(png_path(sheet), w, h, img, plte)
    return n, w, h


# ---- commands ------------------------------------------------------------------

def cmd_extract(setname, force, only=None):
    """only: list of PROM table names (X18); sheets are then not written."""
    if only:
        unknown = [t for t in only if t not in m.PROMS]
        if unknown:
            sys.exit("unknown PROM table(s): %s" % " ".join(unknown))
        outs = [table_path(t) for t in only]
    else:
        outs = [png_path(s) for s in m.GFX] + [meta_path(s) for s in m.GFX] + [table_path(t) for t in m.PROMS]
    exist = [p for p in outs if os.path.exists(p)]
    if exist and not force:
        sys.exit("refusing to overwrite (X12; use --force):\n  " + "\n  ".join(exist))
    for s in m.GFX:
        check_index_space(s)
    regions, tables = load_roms(setname)
    os.makedirs(GFXDIR, exist_ok=True)
    for t, d in tables.items():
        if only and t not in only:
            continue
        write_table(setname, t, d)
        print("table %-13s %4d bytes -> %s" % (t, len(d), os.path.relpath(table_path(t), m.ROOT)))
    if only:
        return 0
    rgb = m.palette_rgb(tables)
    for s, g in m.GFX.items():
        data = regions[g["region"]]
        n = layout.count(g["layout"], len(data))
        dset = default_set(s, rgb)
        write_meta(s, n, dset)
        n, w, h = write_sheet(s, data, [dset] * n, sheet_plte(s, rgb))
        print("sheet %-13s %4d entries, %dx%d px, display set %d -> %s"
              % (s, n, w, h, dset, os.path.relpath(png_path(s), m.ROOT)))
    return 0


# ---- sheet input ---------------------------------------------------------------

SYMBOL = re.compile(r"^[A-Za-z_][A-Za-z0-9_]*$")


def read_meta(sheet):
    """-> list of (colorset, name or None, note) indexed by entry."""
    g = m.GFX[sheet]
    n = layout.count(g["layout"], m.GFX_REGIONS[g["region"]])
    ent = [None] * n
    p = meta_path(sheet)
    with open(p) as f:
        for ln, line in enumerate(f, 1):
            body = line.split("#", 1)[0].strip()
            if not body:
                continue
            fld = body.split(None, 3)
            try:
                i, cs = int(fld[0], 0), int(fld[1], 0)
            except (ValueError, IndexError):
                sys.exit("%s:%d: expected '<index> <colorset> <name> [note]'" % (p, ln))
            if not 0 <= i < n or ent[i] is not None:
                sys.exit("%s:%d: index out of range or duplicate" % (p, ln))
            if not 0 <= cs < g["colorsets"]:
                sys.exit("%s:%d: colorset %d out of range" % (p, ln, cs))
            name = fld[2] if len(fld) > 2 and fld[2] != "-" else None
            ent[i] = (cs, name, fld[3] if len(fld) > 3 else "")
    missing = [i for i, e in enumerate(ent) if e is None]
    if missing:
        sys.exit("%s: %d entries missing, first 0x%02x" % (p, len(missing), missing[0]))
    return ent


def read_cells(sheet):
    """-> list per entry of screen-orientation rows of PNG indices."""
    g = m.GFX[sheet]
    lo = g["layout"]
    n = layout.count(lo, m.GFX_REGIONS[g["region"]])
    cols = g["columns"]
    cw, ch = layout.cell_size(lo, orientation())
    w, h, rows, _ = png.read(png_path(sheet))
    ew, eh = cols * cw, ((n + cols - 1) // cols) * ch
    if (w, h) != (ew, eh):
        sys.exit("%s: %dx%d px, expected %dx%d" % (png_path(sheet), w, h, ew, eh))
    cells = []
    for i in range(n):
        ox, oy = (i % cols) * cw, (i // cols) * ch
        cells.append([list(rows[oy + y][ox:ox + cw]) for y in range(ch)])
    return cells


def build_regions():
    """Sheets -> {region: bytearray} (pens only, X2)."""
    regions = {r: bytearray(n) for r, n in m.GFX_REGIONS.items()}
    for s, g in m.GFX.items():
        lo, mask = g["layout"], (1 << bpp(s)) - 1
        data = regions[g["region"]]
        un = layout.unaddressed(lo, len(data))
        if un:
            sys.exit("%s: %d region bits not addressed by the layout (XO4)" % (s, un))
        for i, cell in enumerate(read_cells(s)):
            pens = [[v & mask for v in row] for row in cell]
            layout.encode(lo, data, i, layout.from_screen(pens, orientation()))
    return regions


def gfx_items(setname):
    return [(romfile, target, off, crc) for target, romfile, off, size, crc in m.GFX_CHIPS[setname]]


# ---- commands (build side) -----------------------------------------------------

def cmd_build(setname, outdir):
    regions = build_regions()
    tables = {t: read_table(t) for t in m.PROMS}
    os.makedirs(outdir, exist_ok=True)
    for target, romfile, off, size, crc in m.GFX_CHIPS[setname]:
        src = regions[target] if target in regions else tables[target]
        with open(os.path.join(outdir, romfile), "wb") as f:
            f.write(bytes(src[off:off + size]))
    print("built %d gfx/PROM chips -> %s" % (len(m.GFX_CHIPS[setname]), outdir))
    return 0


def cmd_verify(setname, dirpath, report=False):
    for romfile, target, off, crc in gfx_items(setname):    # ref by CRC if renamed
        romset.read_ref(m, setname, romfile, crc)
    items = [(romfile, target, off, None) for romfile, target, off, crc in gfx_items(setname)]
    return romset.verify(m, setname, dirpath, items, report)


def colorsets_path():
    return os.path.join(GFXDIR, "colorsets.txt")


def read_colorsets():
    """assets/colorsets.txt (optional) -> list of (sheet, set, name or None, note)."""
    p = colorsets_path()
    if not os.path.exists(p):
        return []
    out = []
    with open(p) as f:
        for ln, line in enumerate(f, 1):
            body = line.split("#", 1)[0].strip()
            if not body:
                continue
            fld = body.split(None, 3)
            try:
                sheet, cs = fld[0], int(fld[1], 0)
            except (ValueError, IndexError):
                sys.exit("%s:%d: expected '<sheet> <set> <name> [note]'" % (p, ln))
            if sheet not in m.GFX or not 0 <= cs < m.GFX[sheet]["colorsets"]:
                sys.exit("%s:%d: unknown sheet or set out of range" % (p, ln))
            name = fld[2] if len(fld) > 2 and fld[2] != "-" else None
            out.append((sheet, cs, name, fld[3] if len(fld) > 3 else ""))
    return out


def inc_path():
    return os.path.join(m.ROOT, "src", "inc", "gfx.inc")


def cmd_inc():
    """Named entries and color sets -> src/inc/gfx.inc (X10)."""
    L = [";;" + "=" * 77,
         ";; gfx.inc: graphics symbols. Generated by tooling/gfx/gfxtool.py inc from",
         ";; assets/<sheet>.txt and assets/colorsets.txt; edit those files, not this one.",
         ";;" + "=" * 77]
    for s, g in m.GFX.items():
        L += ["", ";; %s (region %s): entry codes" % (s, g["region"])]
        for i, (cs, name, note) in enumerate(read_meta(s)):
            if name:
                L.append("%-23s = 0x%02x%s" % (name, i, ("        ; " + note) if note else ""))
    cs_ = [c for c in read_colorsets() if c[2]]
    if cs_:
        L += ["", ";; color sets"]
        for sheet, cs, name, note in cs_:
            L.append("%-23s = 0x%02x        ; %s%s" % (name, cs, sheet, (": " + note) if note else ""))
    os.makedirs(os.path.dirname(inc_path()), exist_ok=True)
    with open(inc_path(), "w") as f:
        f.write("\n".join(L) + "\n")
    print("%s: %d symbols" % (os.path.relpath(inc_path(), m.ROOT), sum(1 for l in L if " = 0x" in l)))
    return 0


def cmd_chips(setname):
    print(" ".join(c[1] for c in m.GFX_CHIPS[setname]))
    return 0


def cmd_lint():
    """Warnings only; exit 1 if any (tooling/gfx/SPEC.md section 4)."""
    warn = []
    names = {}
    for s, g in m.GFX.items():
        shift = bpp(s)
        meta = read_meta(s)
        for i, (cell, (cs, name, _)) in enumerate(zip(read_cells(s), meta)):
            used = {v >> shift for row in cell for v in row}
            if len(used) > 1:
                warn.append("%s 0x%02x: pixels from color sets %s" % (s, i, sorted(used)))
            elif used != {cs}:
                warn.append("%s 0x%02x: drawn in color set %d, metadata says %d (run 'sheet')"
                            % (s, i, used.pop(), cs))
            if name:
                if not SYMBOL.match(name):
                    warn.append("%s 0x%02x: name %r is not an assembler symbol" % (s, i, name))
                if name in names:
                    warn.append("%s 0x%02x: name %r already used by %s" % (s, i, name, names[name]))
                names[name] = "%s 0x%02x" % (s, i)
    for sheet, cs, name, _ in read_colorsets():
        if name:
            if not SYMBOL.match(name):
                warn.append("colorsets %s %d: name %r is not an assembler symbol" % (sheet, cs, name))
            if name in names:
                warn.append("colorsets %s %d: name %r already used by %s" % (sheet, cs, name, names[name]))
            names[name] = "colorsets %s %d" % (sheet, cs)
    if hasattr(m, "gfx_lint"):
        regions = build_regions()
        warn += m.gfx_lint(regions)
    for w in warn:
        print("LINT " + w)
    print("lint: %d warning(s)" % len(warn))
    return 1 if warn else 0


def cmd_sheet():
    """Rewrite PLTE from PROM tables; re-base pixel indices to metadata colorsets."""
    tables = {t: read_table(t) for t in m.PROMS}
    rgb = m.palette_rgb(tables)
    for s, g in m.GFX.items():
        lo, mask = g["layout"], (1 << bpp(s)) - 1
        cols = g["columns"]
        cw, ch = layout.cell_size(lo, orientation())
        w, h, rows, _ = png.read(png_path(s))
        rows = [bytearray(r) for r in rows]
        for i, (cs, _, _) in enumerate(read_meta(s)):
            ox, oy = (i % cols) * cw, (i // cols) * ch
            for y in range(ch):
                r = rows[oy + y]
                for x in range(ox, ox + cw):
                    r[x] = (cs << bpp(s)) | (r[x] & mask)
        png.write(png_path(s), w, h, rows, sheet_plte(s, rgb))
        print("sheet rewritten (palette, color sets): %s" % os.path.relpath(png_path(s), m.ROOT))
    return 0


if __name__ == "__main__":
    a = sys.argv[1:]
    cmds = {
        "extract": (2, lambda: cmd_extract(a[1], "--force" in a[2:],
                                           [a[i + 1] for i in range(2, len(a) - 1) if a[i] == "--table"])),
        "build": (3, lambda: cmd_build(a[1], a[2])),
        "verify": (3, lambda: cmd_verify(a[1], a[2], "--report" in a[3:])),
        "chips": (2, lambda: cmd_chips(a[1])),
        "lint": (1, cmd_lint),
        "sheet": (1, cmd_sheet),
        "inc": (1, cmd_inc),
    }
    if not a or a[0] not in cmds or len(a) < cmds[a[0]][0]:
        sys.exit(__doc__)
    sys.exit(cmds[a[0]][1]())
