# SPEC: Decompilation Candidate Selection

## 1. Objective

Identify a short list (3-6) of machines whose program code has the most existing knowledge, as candidates for a decompilation / reverse-engineering (RE) effort.

## 2. Inputs

| Input | Location |
|---|---|
| MAME source (shallow clone, read-only reference) | `~/Documents/recomp-retro/mame` |
| User ROM sets | `~/roms` (1321 zip sets) |
| External knowledge (released original source, published commented disassemblies) | Model knowledge; requires user confirmation |

## 3. Scope

- Default: restrict to systems with ROM sets present in `~/roms`.
- Out of scope: distributing ROM contents or derived code.

## 4. Selection Criteria

| ID | Criterion | Source |
|---|---|---|
| C1 | ROM set present in `~/roms` | filesystem |
| C2 | Emulation status: no `MACHINE_NOT_WORKING` / `MACHINE_IMPERFECT_*` flags; `MACHINE_SUPPORTS_SAVE` | `GAME(...)` macro in driver |
| C3 | Driver documentation volume (comment lines in driver source) | `src/mame/**` |
| C4 | Main CPU ISA with mature tooling (Z80, 6502, 6809, 68000): MAME disassembler + Ghidra/IDA support | driver machine config |
| C5 | Hardware simplicity (single main CPU, small ROM size) | driver, ROM_START |
| C6 | Existing public RE artifacts: original source released/leaked, commented disassembly published | external |
| C7 | Number of clones/revisions (enables diffing of ROM variants) | `mame.lst`, parent field |
| C8 | Reuse of project tooling and verified platform knowledge (added 2026-12-09 after Galaga P4) | `retro_recomp/tooling`, machine SPECs |

C6 has the highest weight: an existing original source or full commented disassembly provides ground truth for validating decompiler output.

## 5. Method

1. Map each zip in `~/roms` to its `@source:` driver via `src/mame/mame.lst`.
2. Per driver: parse `GAME` macros (flags, parent), count comment lines, detect main CPU device types.
3. Rank by C1-C5, C7 (scripted, `tooling/mame/rank_candidates.py`; env `MAME_SRC`, `ROMDIR`).
4. Overlay C6 from known public RE work; mark as unverified.
5. Present short list to user for confirmation.

## 6. Output

Ranked table: set name, driver, CPU, status, comment lines, clone count, known public RE artifacts.

## 6a. Results (2026-11-06, pending confirmation)

Scripted pass (C1-C5, C7): 644 parent sets in `~/roms` matched to drivers. C3 measures per-driver comment volume and reflects hardware documentation shared across all games in a driver, not per-game software knowledge; it is a weak proxy. C6 dominates the ranking.

| Rank | Set(s) | Driver | Main CPU | Program ROM (approx.) | Clones in MAME | C6 artifacts (unverified, model knowledge) |
|---|---|---|---|---|---|---|
| 1 | `pacman`, `puckman`, `mspacman` | `pacman/pacman.cpp` | Z80 | 16 KB | 37 (puckman), 30 (mspacman) | Multiple published commented disassemblies |
| 2 | `dkong`, `dkongjr` | `nintendo/dkong.cpp` | Z80 | 16 KB | 10 | Full commented disassembly (GitHub) |
| 3 | `galaxian` | `galaxian/galaxian.cpp` | Z80 | 10 KB | 42 | Full commented disassembly (GitHub) |
| 4 | `invaders` | `midw8080/mw8080bw.cpp` | i8080 | 8 KB | n/a | Full commented disassembly (Computer Archeology) |
| 5 | `robotron`, `joust`, `defender`, `sinistar` | `williams/williams.cpp` | MC6809E | 26-48 KB | 1-4 | Original developer source publicly released |
| 6 | `asteroid`, `missile`, `centiped`, `llander`, `bzone` | `atari/*.cpp` | M6502 | 6-12 KB | varies | Original developer source publicly released; Asteroids commented disassembly |

Secondary: `galaga` (3x Z80, partial public disassemblies), `scramble`, `frogger`.

## 6b. Review (2026-12-09, after Galaga P4)

C8 added. All candidates in 6a are present in `~/roms`. Re-assessment (C6 still unverified):

| Candidate | Main CPU / program | Revisions in `~/roms` | C8 |
|---|---|---|---|
| Donkey Kong (`nintendo/dkong.cpp`, config `dkong2b`) | Z80, 16 KB; sound MB8884 (MCS-48), 2 x 2 KB; i8257 sprite DMA | `dkong`, `dkongo`, `dkongjo`, `dkongjo1` | Z80 tooling; new hardware model; MCS-48 not supported |
| Dig Dug (`namco/digdug.cpp`) | 3 x Z80, 16 + 8 + 4 KB; 06xx / 51xx / 53xx | `digdug`, `digdugat` | Z80 tooling and Namco platform knowledge from Galaga |
| Pac-Man (`pacman/pacman.cpp`) | Z80, 16 KB | `puckman`, `pacman`, `mspacman`, many clones | Z80 tooling |

Decision (user, 2026-12-09): next target Donkey Kong; sets `dkong` + `dkongo` first (Japan sets after `merge.py` supports N sets); main Z80 first, sound CPU ROMs as typed data (MCS-48 later). Machine spec: `machine/dkong/SPEC.md`.

## 7. Open Questions (user confirmation required)

- Q1: Target output form: annotated disassembly, C-level decompilation, or matching (byte-identical) recompilation.
- Q2: Restrict to `~/roms` contents or consider all MAME systems. (2026-12-09: moot for the current candidates, all present in `~/roms`.)
- Q3: Preferred CPU family / toolchain (Ghidra, IDA, MAME debugger).

## 8. Change Log

- 2026-11-06: Initial spec.
- 2026-11-06: Added 6a results; C3 noted as weak proxy.
- 2026-11-06: User decisions: Q1 = commented disassembly, byte-identical rebuild, later C port; first target = Galaga; toolchain = ASxxxx (`asez80`/`aslink`, per-module relocatable objects, per-CPU 64K address spaces), Ghidra 12.1.2 at `~/applic/ghidra_12.1.2_PUBLIC`.
- 2026-11-06: Prior work found: `~/src/arcade/galag` (git `neiderm/arcade`; commented `galagao` ASxxxx source + partial C port) and `~/Documents/ga_dissasembly` (z80dasm-generated per-chip sources for 5 variants, `SPEC.md`, Ghidra project). `galagao_ASxxx` fresh build (from `distclean`, in scratch copy) with installed `asez80` V05.40 reproduces all 6 `galagao` program ROMs byte-identically. Base for continuation pending user decision.
- 2026-11-07: Relocated to `~/Documents/recomp-retro/retro_recomp/`; Galaga project at `machine/galaga`, generic tools at `tooling/z80`. Earlier paths `~/Documents/mame/...` in this log refer to the pre-move location.
- 2026-11-07: User decision: fresh project, target `galagao` + `galaga` rev. B. Project at `~/Documents/mame/galaga` (spec `galaga/SPEC.md`).
- 2026-11-10: MAME clone relocated from `mame/mame` to `mame/` (user); paths updated in this spec and `rank_candidates.py`.
- 2026-12-09: Criterion C8 (tooling / platform reuse); section 6b review; user decision: next target Donkey Kong (`dkong` + `dkongo`, main Z80 first); Q2 moot.
