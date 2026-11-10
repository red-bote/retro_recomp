# SPEC: Graphics ROM Re-authoring (tooling/gfx)

## 1. Objective

Machine-agnostic tooling that:

1. Extracts tile/sprite graphics ROMs and color PROMs once per machine into editable source: indexed PNG sheets plus text tables (one-time process).
2. Rebuilds the graphics ROM and color PROM images from that source at build time, SHA1-identical to the reference set.
3. Emits assembler equates for named tiles, sprites and color sets, for use in the commented program source.

| Phase | Deliverable | Exit criterion |
|---|---|---|
| G1 | `gfxtool.py extract`, `sheet` (PNG writer); Galaga sheets and tables committed | Sheets open in an indexed-mode editor with correct colors |
| G2 | `gfxtool.py build`, `verify` (PNG reader, encoder); Makefile integration; MAME staging uses built gfx/PROM chips | All Galaga gfx and color PROM chips SHA1-identical; `make mameverify` good |
| G3 | Metadata names, `gfxtool.py inc`; `src/inc/gfx.inc` | Equates assemble; program chips still SHA1-identical |
| G4 | Second machine (from SPEC-decompilation-candidates) | Same exit criteria as G2 for that machine |

## 2. Decisions

| ID | Decision | Rationale |
|---|---|---|
| X1 | Pixel source of truth: 8-bit indexed PNG, one sheet per gfx region (e.g. chars, sprites) | Editable in standard pixel editors (Aseprite, GIMP indexed mode); viewable |
| X2 | Pixel index = `colorset * 2^bpp + pen` when `colorsets * 2^bpp <= 256`; build recovers pen as `index & (2^bpp - 1)` | Pen values (not colors) are the ROM content; colors are many-to-one, so an RGB image cannot round-trip. Index encoding keeps pens exact while displaying true colors |
| X3 | Fallback when `colorsets * 2^bpp > 256`: index = pen; one sheet PLTE from a selected color set; optional per-set preview PNGs (generated, not source) | Keeps X2 lossless property for 3-4 bpp machines |
| X4 | PNG PLTE is generated from the PROM text tables; never read back as source | Lookup PROM bytes cannot be recovered from RGB (duplicate colors, ignored upper bits) |
| X5 | Color PROMs (palette, lookup tables) source: text tables, one byte per entry in hex, with decoded fields as comments | Byte-exact including bits the hardware ignores; diffable |
| X6 | Per-sheet metadata text file: one line per entry: index, display color set, symbol name, optional note | Display set is a runtime choice of the game code, not ROM content; names feed X10 |
| X7 | Graphics layout described in `machine.py` with MAME `gfx_layout` semantics (plane offsets, x/y bit offsets, increment, region fraction); helpers for `STEP4`/`STEP8` | Direct transcription from MAME drivers; one generic encoder/decoder |
| X8 | Palette RGB decode is machine-specific Python in `machine.py` (`palette_rgb(proms)`); generic resistor-network helper in `tooling/gfx/resnet.py` ported from MAME `src/emu/video/resnet.cpp` `compute_resistor_weights` | Decode differs per machine; port gives the same display colors as MAME. Display only, no effect on ROM output |
| X9 | PNG read/write in Python 3.10 stdlib only (`zlib`, `struct`). Reader accepts color type 3, bit depth 1/2/4/8, non-interlaced, filters 0-4; rejects other forms with an error naming the required mode | Project constraint (galaga D10); editors write filtered rows |
| X10 | `gfxtool.py inc` emits `src/inc/gfx.inc`: `<NAME> = 0x<nn>` for named entries and color sets. Generated file committed; Makefile regenerates it when metadata changes | Symbolic tile/sprite/color operands in program source (galaga P4) |
| X11 | Sheet grid: fixed columns (default 16), no gutters; multi-part objects (e.g. 2x2 sprites) are entries in metadata, not sheet layout | Grid maps 1:1 to ROM order; editors provide grid overlays |
| X12 | `extract` refuses to overwrite existing sheets/tables unless `--force` | One-time process; protects edits and names |
| X13 | Refactor: `tooling/z80/machine_loader.py` moves to `tooling/common/`; zip lookup (set zip, then parent zip), reference extraction, SHA1 verify and MAME staging move from `tooling/z80/romtool.py` into shared `tooling/common/romset.py`, used by `romtool.py` and `gfxtool.py`. `machine.py` gains non-CPU chip lists | Avoids a second copy of zip/verify logic; staging must use built gfx chips. Chosen for maintainability over the smaller change of duplicating code in gfxtool |

## 3. machine.py Additions (interface)

```
GFX_REGIONS = {"<region>": <size>, ...}
GFX = {
  "<sheet>": {
    "region": "<region>",
    "layout": {"w":8, "h":8, "planeoffset":[0,4],          # bpp = len(planeoffset)
               "xoffset":[...], "yoffset":[...], "increment":128},
    "colorsets": 64,
    "clut": "<prom table name>",
    "columns": 16,
  },
}
PROMS = {"<table>": <size>, ...}
GFX_CHIPS = {"<set>": [("<region>|<table>", "<romfile>", <offset>, <size>, <crc32>), ...]}
def palette_rgb(tables) -> {"<sheet>": [(r,g,b)] * (colorsets * 2^bpp)}
def prom_comment(table, index, value) -> str              # optional; decoded-field comments
```

CRC32 in `GFX_CHIPS` lets `romset.read_members` find a chip stored under another set's file name. Fixed in G1 (2026-11-10).

Implementation (G1):

| File | Content |
|---|---|
| `tooling/gfx/gfxtool.py` | CLI: `extract`, `sheet` |
| `tooling/gfx/layout.py` | `decode`/`encode`/`count`; MAME `readbit` semantics (`mame/src/emu/drawgfx.cpp:24, 297-313`) |
| `tooling/gfx/png.py` | indexed PNG writer and reader (X9) |
| `tooling/gfx/resnet.py` | port of `compute_resistor_weights` / `combine_weights` (X8) |
| `tooling/common/machine_loader.py` | moved from `tooling/z80/` (X13) |
| `tooling/common/romset.py` | zip lookup (name, then CRC), `extract`, `read_ref`, `verify`, `stage` (X13) |

## 4. Commands

| Command | Action |
|---|---|
| `gfxtool.py extract <set> [--force]` | ROMs -> `gfx/<sheet>.png`, `gfx/<sheet>.txt`, `gfx/<prom>.txt` (one-time) |
| `gfxtool.py build <set> <outdir>` | sheets + tables -> chip images |
| `gfxtool.py verify <set> <dir>` | SHA1 vs `ref/<set>/` (via `tooling/common/romset.py`) |
| `gfxtool.py sheet` | rewrite PLTE of existing sheets from PROM tables (after table edits); pixels unchanged |
| `gfxtool.py inc` | metadata -> `src/inc/gfx.inc` |
| `gfxtool.py lint` | entries drawn with indices from more than one color set; names not valid assembler symbols; duplicate names |

## 5. Verification

- Round trip: `extract` then `build` gives SHA1-identical chips (G2 exit).
- PNG reader tested against files written by the writer and against a sheet re-saved by an external editor (manual step, user).
- Display colors: spot comparison against a MAME snapshot (manual, user).

## 6. Open Items

- XO1: Resolved 2026-11-10: `mame/src/emu/video/resnet.cpp` is BSD-3-Clause (copyright-holders: Couriersud). Port keeps the license notice and attribution in `tooling/gfx/resnet.py`.
- XO2: X3 fallback design validated only when a machine needs it (G4).
- XO3: Sheet orientation. G1 stores entries in ROM orientation (MAME decode, before screen rotation); ROT90 games appear rotated 90 degrees on the sheet. Option: store in screen orientation (rotation applied at extract, inverted at build; lossless). Pending user decision.
- XO4: `layout.encode` writes only bits addressed by the layout. Layouts that leave bits unaddressed need the reference bytes as a base or an explicit fill value; G2 `build` reports unaddressed bits. Not applicable to Galaga (full coverage).

## 6a. Status (2026-11-10)

- G1 complete for Galaga (`galagao`): sheets and tables in `machine/galaga/gfx/`. Verified: decode/encode round trip and PNG read-back round trip byte-identical for both regions (in-memory check, scratch script; `verify` command is G2). Sprites visually correct; chars glyphs correct.

## 7. Change Log

- 2026-11-10: Initial spec. User decisions: sheets committed to the private repo (amends galaga D8); tile/sprite names emitted as assembler equates (X10).
- 2026-11-10: G1 implemented. X13 refactor done (`romtool.py` uses `romset`; build, `make gen`, `mameverify`, selftest unchanged). Section 3 interface fixed; XO3, XO4 added.
