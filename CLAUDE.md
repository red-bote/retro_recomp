# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Purpose

Reverse engineering of arcade machine program ROMs: commented assembly that rebuilds the ROMs byte-identically, as the basis for C ports. Target selection rationale: `SPEC-decompilation-candidates.md`.

## Activities (concurrent, one session per worktree)

Check `git branch --show-current` at session start.

| Branch | Worktree | Activity | Owned paths |
|---|---|---|---|
| `master` | `~/Documents/recomp-retro/retro_recomp` | RE: byte-exact rebuildable assembly per machine (dkong, galaga, later machines) | `machine/<name>/` (except `machine/galaga/c/`), shared `tooling/`, this file |
| `cport` | `~/Documents/recomp-retro/retro_recomp-cport` | Galaga C port: timing-equivalent C (`machine/galaga/SPEC-cport.md`) | `machine/galaga/c/`, `tooling/cport/`, `tooling/z80/cgen.py`, `machine/galaga/SPEC-cport.md` |

- On `cport`: read `machine/galaga/c/CLAUDE.md` before any work; it adds the C port rules and lists the read-only paths there.
- This file is edited on `master` only; C port rules go in `machine/galaga/c/CLAUDE.md`. Avoids merge conflicts when the user merges `master` into `cport`.
- Shared tooling, hints, `src/shared` and `src/inc` change on `master` only. A change needed by `cport` is proposed as a `master` item and reaches `cport` through the user's merge.
- `build/`, `ref/` and `local.mk` are git-ignored and exist per worktree: concurrent builds and MAME runs do not collide; a `local.mk` is created in each worktree separately.

## Workspace boundaries

- Sandbox: `~/Documents/recomp-retro`. Read, search or act outside it only with explicit user approval per occasion; state the source path of any information used. Approval in one context does not carry to the next.
- Approved outside paths (standing, confirmed 2026-11-10): the ROM directory `$ROMDIR` (default `~/roms`; D44; read-only, via Makefile/`romtool.py`/`gfxtool.py`), `/usr/local/bin/asez80`, `/usr/local/bin/aslink`, `/usr/games/mame` (execute only); `~/src/mame0242/galaga` (execute only, confirmed 2026-12-04).
- Claude Code memory directory (`~/.claude/projects/...`) is not used; durable rules go in this file.
- Write only inside `~/Documents/recomp-retro/retro_recomp` (git repo) and its sibling worktree `~/Documents/recomp-retro/retro_recomp-cport` (branch `cport`, Galaga C port, `machine/galaga/SPEC-cport.md` C14; user decision 2026-12-09). Session and ownership split: see Activities.
- `~/Documents/recomp-retro/mame/` (shallow MAME clone, inside the sandbox; user decision 2026-12-10) is a read-only reference: free to read and search, write nothing there.
- ROM sets: `$ROMDIR` (default `~/roms`; read-only input). Never commit ROMs or ROM-derived binaries (`ref/`, `build/` are git-ignored per machine).
- Git: the user makes all commits and pushes. Do not run `git commit`/`git push`; give a suggested commit message (no Co-Authored-By line) at the end of each work item (user instruction 2026-12-02).
- Each machine has a `SPEC.md`; create one before starting work on a new machine and keep it current (decisions table, status, change log).

## Fresh environment

Not in git: ROM sets and everything derived from them (`ref/`, `build/`). A new development machine needs:

- ROM directory with the zips of each machine's sets (`galagao`, `galaga`; `dkong`, `dkongo`), located by `ROMDIR` (default `~/roms`; set in git-ignored `local.mk` at the worktree root from `local.mk.example`, in the environment, or as `make ROMDIR=<dir>`; missing zip: `romset.py` names the path). `romset.py` matches zip members by name, then CRC32, and checks each against the known-good SHA1 in `machine.py` `ROM_SHA1` (from MAME `ROM_START`, SPEC.md D46); built chips are SHA1-compared with `ref/`.
- `asez80` and `aslink`: ASxxxx V05.40 or V06.10 (SPEC.md D45); default `/usr/local/bin`, set `ASEZ80` / `ASLINK` per machine. No installer: build `asxv?pxx/asxmak/linux/build` with `make asez80 aslink`, binaries in `../exe`.
- MAME 0.242 or newer (0.242 and 0.285 verified, see Known environments; others untested), for traces, `mame` and `mameverify`. Make variable `MAME`, default `mame` on `PATH`, set per machine in `local.mk`. `make mamecheck` verifies path and version >= `MAME_MIN` and warns for versions not in `MAME_VERIFIED`; add a version there when an environment row verifies it.
- Python 3.10+ (3.8.10 verified for `make`, `make gen`, `make trace` on 2026-12-04).
- `local.mk` per worktree: each worktree (Activities) needs its own copy.

MAME source: distribution package if it ships 0.242 or newer (e.g. `/usr/games/mame`, 0.242, on one development machine), else a source build. The Ubuntu 20.04 package is 0.220; its Lua API is incompatible with `trace.lua` (`manager.machine` is a function there), and `make trace` then reports success with an empty log (`make mamecheck` now rejects it). Source build of 0.242 with only the Galaga driver:

```
git clone --depth 1 --branch mame0242 https://github.com/mamedev/mame.git ~/src/mame0242
cd ~/src/mame0242 && make -j$(nproc) OVERRIDE_CC=gcc-10 OVERRIDE_CXX=g++-10 SUBTARGET=galaga SOURCES=src/mame/drivers/galaga.cpp USE_QTDEBUG=0
export MAME=$HOME/src/mame0242/galaga   # or MAME=... per make call, or in local.mk
```

Prerequisites: `gcc-10 g++-10 libsdl2-dev libsdl2-ttf-dev libfontconfig-dev libpulse-dev`. No Qt (`USE_QTDEBUG=0`). MAME run from a source directory may leave `history/` (plugin cache) in the working directory; delete it. Check with `make && make SET=galaga` in `machine/galaga` (13/13 OK each). Current status and resume points: each machine's `SPEC.md` (plan, open items, change log).

Known environments (record each verified environment; tool paths go in its `local.mk`, not here):

| Environment | OS | MAME | ASxxxx | Python | Verified |
|---|---|---|---|---|---|
| VirtualBox VM `xubuntu-VirtualBox` (22.04) | Ubuntu 22.04.5 | package `mame` 0.242+dfsg.1-1, `/usr/games/mame` (default `MAME=mame`, no `local.mk`) | V05.40 prebuilt, `/usr/local/bin` | 3.10.12 | 2026-12-08: `make`, `make SET=galaga` 13/13 OK; `mamecheck`, `mameverify`, `trace`, `tracecov` OK |
| Ubuntu 20.04 machine | Ubuntu 20.04 | source build 0.242, `~/src/mame0242/galaga` (package 0.220 rejected) | V05.40 (unconfirmed 2026-12-08), `/usr/local/bin` | 3.8.10 | 2026-12-04: `make`, `make gen`, `make trace` |
| VirtualBox VM `xubuntu-VirtualBox` (26.04) | Ubuntu 26.04.1 | package `mame` 0.285+dfsg1-1, `/usr/games/mame` (default `MAME=mame`) | V06.10 source build, `/usr/local/bin` | 3.14.4 | 2026-12-08: `make selftest` 754/0; `make`, `make SET=galaga` 13/13 OK; `mamecheck`, `mameverify` both sets, `trace` (`tasks`, non-empty), `tracecov` OK; `local.mk` sets `ROMDIR` only; V05.40 source build also 13/13 OK (D45) |

Trace check: a watch log with a frame gate (`after N` in the `.watch` file) is empty when `SECS` ends before frame N; use `make tracecov` (fetch coverage, never empty when the Lua taps work) to tell this apart from a MAME Lua API mismatch.

## Work item routine: RAM map pass (P4, D41; any machine)

Run in `machine/<name>`; set names and verify criterion per the Commands table.

1. `make ramrefs RANGE="<lo> <hi>"` for the region; group addresses into batches.
2. Read the code; write `trace/<name>.watch` (numeric addresses or equate names, no labels) and run `make trace WATCH=<name> INPUTS=<name>` (`trace/<name>.inputs`, e.g. galaga `play`, `stage9`, `chal_stage`, `boss_dive`).
3. Present a proposal table (address, proposed name, code basis, trace observation) plus unconfirmed points; no edits before the user accepts.
4. Apply: `src/inc/ram.inc` equates (hex values, traced role), hint comments/`addr` hints (`NAME+off` for structure offsets, D31), `machine.py` command texts where affected.
5. `make gen && make && make SET=<SECONDARY>`: verify criterion met for both sets (galaga: 13/13 OK).
6. `SPEC.md` change log entry (and O-items / decisions where affected).
7. For the user to run: give commit steps as commands run from the repo root with full paths: `git add ...`, `git commit -m "..."` (no Co-Authored-By), `git status --short`, `git log --oneline -1`, `git push`. Before starting the next item, confirm with `git log` that the previous commit is in.

## Layout

- `tooling/common/`: `machine_loader.py` (loads `machine.py` from `MACHINE_DIR`, default cwd) and `romset.py` (zip lookup by name then CRC, known-good SHA1 check against `machine.py` `ROM_SHA1`, `ref/` extraction, SHA1 verify, MAME staging). Shared by all tools.
- `tooling/z80/`: machine-agnostic Z80 tools (Python 3.10 stdlib only).
  - `z80dis.py` decoder emitting ASxxxx syntax; `gen.py` tracer + source emitter driven by hints files; `analyze.py` finds indirect jumps / table references / unknown ranges; `romtool.py` extract, split Intel HEX, verify SHA1 + chip checksums, MAME staging; `selftest_dis.py` decoder vs. assembler encoding test.
  - `make gen` pipeline (D25-D27, D33): `align.py` address alignment between two sets; `porthints.py` ports `PRIMARY` hints to `SECONDARY`; `merge.py` merges both generated trees into `src/shared` with `.if <COND>`.
  - `ramrefs.py` raw RAM address references in `src/shared` (P4 RAM map pass, D41).
  - `xref.py` cross-CPU ROM symbols (SPEC.md D48): `build/<set>/<cpu>/xref.s` with `c<N>_<label> == addr` from CPU N's linked listings, for the CPUs in `machine.py` `XREF`; hint terms `cpu<N>:<label>` in `ref` / `addr`.
- `tooling/machine.mk`: shared build rules included by each `machine/<name>/Makefile` (which sets `PRIMARY`, `SECONDARY`, `COND`, `CPUS`, `GFXINC`).
- `tooling/asx.mk`: `ASEZ80` / `ASLINK` defaults and the ASxxxx V05/V06 invocation macros (`ASXV`, `asx_check`, `asx_obj`, `asx_ihx`, `asx_area`; SPEC.md D45); included by `machine.mk` and by `machine/galaga/c/Makefile` (SPEC-cport.md C22, M1). The includer includes `local.mk` first and includes `asx.mk` before any `export ASEZ80`.
- `tooling/mame/rank_candidates.py`: ranks `~/roms` sets by MAME driver metadata.
- `tooling/mame/trace.lua` + `trace.py` (spec `tooling/mame/SPEC-trace.md`): headless MAME runtime tracing via Lua memory taps: watch logs (`machine/<name>/trace/*.watch`), scripted inputs (`*.inputs`), ROM fetch/read coverage vs. `gen.py` classification. Output in `build/<set>/trace/` (not committed); `trace.py --stage <dir> --outdir <dir>` overrides the staging and output dirs (T13). Trace results are observations from the runs reached; roles inferred from them still need user confirmation.
- `tooling/gfx/` (spec `tooling/gfx/SPEC.md`; G1-G3 done): graphics ROM / color PROM re-authoring. Sheets are 8-bit indexed PNG with index = `colorset * 2^bpp + pen`; build uses only `index & (2^bpp-1)`, so editors must stay in indexed mode. PNG palettes are generated from the PROM text tables (`gfxtool.py sheet`), never read as source. Entries are stored in screen orientation (`ORIENTATION` in `machine.py`, MAME ROT flags), not ROM orientation. `src/inc/gfx.inc` is generated from names in `assets/*.txt`: edit the `.txt`, not the `.inc`. `assets/waveforms.txt` (sound waveform PROM, row table X17: one line of 32 hex-digit samples per waveform) is built and verified with the PROMs. Names noted `proposed;` are unconfirmed by the user.
- `tooling/cport/` (`ramcmp.py`) and `tooling/z80/cgen.py`: C port tooling, owned by `cport` (Activities).
- Machines: `machine/galaga/` (3 Z80s; C port in `machine/galaga/c/` with `SPEC-cport.md`, branch `cport`), `machine/dkong/` (main Z80; MCS-48 sound CPU carried as typed `.db` data, `machine/dkong/SPEC.md` K3; tooling generalizations T-K*, K5).
- `machine/<name>/`: `machine.py` (ROM sets, chips (chip/area names shared by all sets; source modules per chip from `module` hints, SPEC.md D51), CPUs, equate files, I/O ranges, gfx layouts/PROMs/palette decode), `assets/` (sheets + tables, committed), `hints/<set>/<cpu>.hints`, `src/shared/<cpu>/<chip>_<name>.s`, `src/inc/*.inc`, `Makefile`, `SPEC.md`.

## Commands (run in `machine/<name>`)

Targets come from `tooling/machine.mk` and apply to every machine; the machine `Makefile` sets:

| Machine | `PRIMARY` (default `SET`) | `SECONDARY` | `COND` | `CPUS` | Verify |
|---|---|---|---|---|---|
| galaga | `galagao` | `galaga` | `REVB` | cpu0 cpu1 cpu2 | 13/13 OK each set |
| dkong | `dkong` | `dkongo` | `DKONGO` | cpu0 cpu1 | per phase exit criterion, `machine/dkong/SPEC.md` section 1 |

Examples below use Galaga names; substitute the table values for other machines.

```
make [SET=galagao|galaga]    # default goal verify (alias all); assemble src/shared (REVB=0|1), link per CPU, split chips, build gfx/PROM
                             # chips from gfx/, SHA1-verify all vs ref/ (default SET=PRIMARY)
make roms                    # assemble, link, split CPU chips only; no gfx build, no SHA1 verify
make gen [ADDR=1|BYTES=1]    # (ADDR/BYTES: temporary address / opcode comments, never commit; SPEC D32)
                             # regenerate src/shared: porthints galagao->galaga, gen both into build/gen/,
                             # merge with .if REVB (overwrites src/shared);
                             # BYTES=1 adds opcode bytes to instruction comments (default: address only)
make FIXSUM=1                # recompute checksum adjust bytes (machine.py CSUM_ADJUST, SPEC D34); strict SHA1 verify
make CUSTOM=1                # customization branch build (SPEC D50): FIXSUM=1, SHA1 differences reported per chip,
                             # not failing; bad checksum / missing chip fails; mode switch rebuilds chips (no -B)
make coverage                # code/data/unknown bytes per chip
make trace WATCH=tasks [INPUTS=play] [SECS=n]   # MAME watch log trace/tasks.watch -> build/<set>/trace/tasks.log
make tracecov [INPUTS=play] [SECS=n]            # MAME fetch/read coverage vs. classification -> build/<set>/trace/cov.txt
make ramdump [INPUTS=play] [SECS=n] [CHECK=1]   # per-frame shared RAM -> build/<set>/trace/<inputs>.ram (C port reference,
                             # SPEC-cport.md C6; CHECK=1: two identical MAME runs required, CO1)
make analyze CPU=cpu0 [ARGS="--list 0x1700 0x1720"]
make ramrefs RANGE="0x9200 0x92ff"   # raw RAM operands per address/routine (P4 RAM map pass, SPEC D41)
make selftest                # decoder self-test (all documented Z80 forms through asez80)
make refs                    # extract reference ROMs of all sets from $ROMDIR into ref/
make stage                   # verify, then stage built chips + set files into isolated MAME dir build/<set>/mame/
make mamecheck               # MAME binary runnable, version >= MAME_MIN; warning if not in MAME_VERIFIED
make mameverify              # MAME -verifyroms against isolated staging dir (no ~/roms on rompath)
make mame                    # run MAME on the staged built set
make clean                   # remove build/ (ref/ kept)
make build/galagao/cpu0/gg1_2_attract.rel   # assemble one module (src/shared/<cpu>/<chip>_<name>.s, SPEC D51)
make gfxextract [FORCE=1]    # one-time gfx extraction to assets/ (refuses overwrite)
make gfx | gfxinc | gfxlint | gfxsheet   # gfx build+verify | regen gfx.inc | sheet/metadata checks | re-apply palette/colorsets after assets/*.txt edits
```

After any hints or generator change: `make gen && make && make SET=<SECONDARY>` must still report OK for every chip. After a shared tooling change, also rebuild every other machine (Galaga: 13/13 OK each set; dkong SPEC.md K5).

`master` is generator-based (SPEC.md D37): `src/shared` is never edited by hand; all changes go through hints and `make gen`. A hand-maintained branch is created only for program changes, from a tagged commit (D36). Content changes (graphics re-authoring, program changes) belong on customization branches; on `master`, `assets/` and `src/shared` stay byte-identical to the original sets (D38).

Hints are edited for the `PRIMARY` set only (`hints/<PRIMARY>/`); `hints/<SECONDARY>/*.hints` are generated by `porthints.py` (hand additions go in `hints/<SECONDARY>/*.extra.hints`; alignment overrides in `hints/<SECONDARY>/*.anchors`, SPEC.md D33; dkong K4). The source tree is `src/shared/` (conditional on `COND`: `REVB`, `DKONGO`); per-set generated trees are intermediates in `build/gen/`.

P4 (naming, SPEC.md D28-D31): names and comments also enter only through hints (`label`, `comment`, `eol`, `addr`, `ref`, `txy` for tile RAM cells and data word ranges, D43; `num` keeps a 16-bit constant numeric where it equals a labeled address, D47; `cpu<N>:<label>` in `ref` / `addr` for another CPU's label, D48); ROM address constants are written as label expressions (`ref`, D33), not per-set `.if <COND>` constants; RAM variables live in `src/inc/ram.inc` (only verified roles); message numbers in `src/inc/msg.inc`; equate values must be written in hex (`0x..`) for `gen.py` to read them.

Graphics symbols enter the `.s` files only through hints (`sym`, `sym16`, `dbsym`, `rec`, `str`, `text`; format in `machine/galaga/SPEC.md` 5a), never by hand-editing generated source while `gen.py` is active (P2). `gen.py` checks each `sym` value against `src/inc/gfx.inc`. Renaming an entry in `assets/*.txt` requires `make gen` (and updating any `sym` hints that use the old name).

## Addresses

`src/shared` has no address comments (SPEC.md D32). Absolute addresses and opcode bytes per line: `build/<set>/<cpu>/<module>.rst` (written by `aslink -u` during `make`); `.lst` files are area-relative.

## Editor

`.vscode/` (committed): recommended extensions (`mborik.z80-macroasm` highlighting, `maziac.asm-code-lens` label navigation), `*.s`/`*.inc` mapped to `z80-macroasm`, build tasks for the Makefile targets with a problem matcher for `?ASxxxx-Error-<c> in line N of FILE`. Tasks cover galaga only (cwd `machine/galaga`, matcher searches `machine/galaga/src/shared`); dkong builds run from the shell.

## Toolchain notes (ASxxxx V05.40 / V06.10, `$(ASEZ80)`, `$(ASLINK)`)

- `.include` resolves against the working directory: assemble from the source directory.
- Long file specs fail (`filspc to long`): pass relative output paths.
- `asez80` writes a `.rel` even on error: Makefiles use `.DELETE_ON_ERROR`.
- `aslink` V05 may write the Intel HEX as `<cpu>.i86`; the link rule moves the newest `<cpu>.i*` to `<cpu>.ihx` after every link (SPEC.md D49). A build tree older than this fix: `make -B` once.
- `jr`/`djnz` with numeric absolute targets mis-encode: always use labels.
- `ld b,b`/`ld c,c`/`ld d,d`/`ld e,e` and undocumented forms are rejected or re-encoded: emit as `.db` with the mnemonic in a comment.
- Immediates use `#`; index form `(ix+d)`.
- One `aslink` run per CPU (separate 64K spaces); areas placed with `-b <AREA>=<addr>` (V05) or `-a <AREA>=<addr>` (V06) from `romtool.py linkargs`.
- V05 and V06 differ in output naming (V05: first file argument; V06: `-o+<name>`, `-i+<name>.ihx`) and area-base option; `tooling/asx.mk` selects by the assembler banner (SPEC.md D45). New invocations must go through `asx_obj` / `asx_ihx` / `asx_area`.

## MAME reference (`~/Documents/recomp-retro/mame`)

- Drivers: `src/mame/<manufacturer>/<driver>.cpp`; `ROM_START` gives chip names, load addresses, CRC/SHA1; `*_map()` functions give address maps; machine config gives CPUs, clocks, interrupt wiring. Galaga: `src/mame/namco/galaga.cpp`. Donkey Kong: `src/mame/nintendo/dkong.cpp`, `dkong_a.cpp` (sound), `dkong_v.cpp` (video).
- Driver-to-source index: `src/mame/mame.lst` (`@source:` lines).
- Devices: `src/devices/` (CPU cores, sound, support chips); core: `src/emu/`.
- Binary: MAME 0.242, location per machine (package `/usr/games/mame` or source build `~/src/mame0242/galaga`; make variable `MAME`, `local.mk`; see Fresh environment), used for `-verifyroms` and running built sets. The clone is a shallow clone of upstream master and is newer than the binary; `ROM_START`/address-map differences between the two are possible.
