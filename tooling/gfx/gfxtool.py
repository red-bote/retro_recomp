#!/usr/bin/env python3
"""Graphics ROM / color PROM re-authoring (tooling/gfx/SPEC.md).

  gfxtool.py extract <set> [--force]   ROMs -> gfx/<sheet>.png, gfx/<sheet>.txt,
                                       gfx/<prom>.txt (one-time; G1)
  gfxtool.py sheet                     rewrite PNG palettes from gfx/<prom>.txt;
                                       pixels unchanged

Run with MACHINE_DIR set to the machine directory (default: cwd).
"""
import os, sys
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "common"))
import machine_loader, romset, layout, png

m = machine_loader.load()
GFXDIR = os.path.join(m.ROOT, "gfx")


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


def write_table(setname, t, data):
    src = [c[1] for c in m.GFX_CHIPS[setname] if c[0] == t]
    with open(table_path(t), "w") as f:
        f.write("# %s: %s, %d bytes (set %s naming)\n" % (t, ", ".join(src), len(data), setname))
        f.write("# Columns: index  value  ; decoded fields (comment, ignored on input)\n")
        for i, v in enumerate(data):
            c = m.prom_comment(t, i, v) if hasattr(m, "prom_comment") else ""
            f.write("0x%02x  0x%02x%s\n" % (i, v, ("  ; " + c) if c else ""))


def read_table(t):
    size = m.PROMS[t]
    data = bytearray(size)
    seen = set()
    with open(table_path(t)) as f:
        for ln, line in enumerate(f, 1):
            line = line.split(";", 1)[0].split("#", 1)[0].strip()
            if not line:
                continue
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

def cmd_extract(setname, force):
    outs = [png_path(s) for s in m.GFX] + [meta_path(s) for s in m.GFX] + [table_path(t) for t in m.PROMS]
    exist = [p for p in outs if os.path.exists(p)]
    if exist and not force:
        sys.exit("refusing to overwrite (X12; use --force):\n  " + "\n  ".join(exist))
    for s in m.GFX:
        check_index_space(s)
    regions, tables = load_roms(setname)
    os.makedirs(GFXDIR, exist_ok=True)
    for t, d in tables.items():
        write_table(setname, t, d)
        print("table %-13s %4d bytes -> %s" % (t, len(d), os.path.relpath(table_path(t), m.ROOT)))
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


def cmd_sheet():
    tables = {t: read_table(t) for t in m.PROMS}
    rgb = m.palette_rgb(tables)
    for s in m.GFX:
        w, h, rows, _ = png.read(png_path(s))
        png.write(png_path(s), w, h, rows, sheet_plte(s, rgb))
        print("palette rewritten: %s" % os.path.relpath(png_path(s), m.ROOT))
    return 0


if __name__ == "__main__":
    a = sys.argv[1:]
    if a[:1] == ["extract"] and len(a) >= 2:
        sys.exit(cmd_extract(a[1], "--force" in a[2:]))
    if a[:1] == ["sheet"]:
        sys.exit(cmd_sheet())
    sys.exit(__doc__)
