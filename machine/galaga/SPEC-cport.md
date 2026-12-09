# Galaga C Port (P5) Specification

Status: 2026-12-09. Decisions C1-C8 accepted by the user (as proposed); detailed design (section 4) and C9-C12 accepted by the user; implementation per section 5. Parent spec: `SPEC.md` (P1-P4, D1-D51).

## 1. Objective

A C implementation of the Galaga program (`galagao` first, rev. B later) that reproduces the game behavior of the three Z80 programs, verified against MAME by per-frame RAM comparison under scripted inputs. Readability target: one C module per assembly module (D51), names from `ram.inc`, `gfx.inc`, `msg.inc` and the routine labels.

Long-term goal (user, 2026-12-09; not scheduled): timing-accurate port to a high-level language on another machine or an FPGA (e.g. Amiga). Language and target to be selected and specified. The C core (C1: per-frame equivalence) is the intermediate step; timing accuracy below frame level is beyond C1 and needs its own decision.

Out of scope: hardware-accurate video/audio emulation beyond what the frontend needs to display and play the game; other Galaga variants.

## 2. Inputs

- `src/shared/<cpu>/<chip>_<name>.s` (37 modules, D51), `src/inc/*.inc`, `assets/` (gfx, PROM tables).
- `tooling/z80/gen.py` model: decoded instructions, labels, typed data, hints.
- `tooling/mame/trace.lua` / `trace.py` and `trace/*.inputs` (scripted inputs).
- Prior partial C port in `~/src/arcade/galag` (outside the sandbox; read only with explicit user approval; not used so far).

## 3. Decisions (accepted 2026-12-09)

| ID | Topic | Options | Decision |
|---|---|---|---|
| C1 | Fidelity | (a) behavior-equivalent, verified per frame against MAME; (b) approximate re-implementation | (a): equivalence is the correctness anchor for every later refactoring step |
| C2 | Translation method | (a) hand-written C per module; (b) static recompilation only (register-level C, Z80 flags, cycle counts); (c) hybrid: generated register-level C as an equivalent baseline, then module-by-module lifting to idiomatic C, each step verified | (c): working and verifiable from the first build; lifting effort spread per module; generator reuse (`gen.py` model) |
| C3 | Structure | (a) core library (portable C99, no dependencies: CPU state, shared RAM, frame step, input/output interface) + separate frontend; (b) single program | (a): headless core for the equivalence harness; frontend replaceable |
| C4 | Frontend | (a) SDL2 (video from `assets/` sheets and PROM tables, WSG audio from `SND_WSG_REGS` / waveform PROM, keyboard input); (b) none (headless only) at first | (b) first, (a) after the core passes the equivalence harness; SDL2 dev package not installed on this machine |
| C5 | CPU model | (a) three program contexts (CPU0/1/2) stepped in a fixed interleave with cycle budgets per frame, IRQ/NMI delivered as in MAME's machine config; shared RAM as one array at the Z80 addresses; (b) merged single game loop | (a) for the baseline (needed for equivalence: busy-wait loops and cross-CPU handshakes depend on interleave); (b) considered only after lifting |
| C6 | Equivalence harness | (a) MAME per-frame RAM dump (work RAM 0x8800-0x9FFF, tile RAM 0x8000-0x87FF) with a `trace/*.inputs` script vs. core run with the same script; report first differing frame/address/value and the writer label; (b) final-state comparison only | (a); MAME interleave and timing parameters taken from `galaga.cpp` machine config; tolerance rules (e.g. RAM test residue, uninitialized RAM) recorded as decisions |
| C7 | Location and build | (a) `machine/galaga/c/` (`core/`, `gen/` generated, `test/`, later `sdl/`) on `master`, Makefile targets `make cport`, `make ctest INPUTS=<script>`; generated C under `build/`, not committed, like `build/gen`; (b) separate repository or branch | (a); generated register-level C is a build product of `gen.py`; lifted modules are committed source |
| C8 | Revisions | (a) `galagao` first, rev. B by `#if REVB` from the same conditional source (D26); (b) both from the start | (a) |

## 4. Detailed design (2026-12-09; C9-C12 accepted)

### 4.1 Timing reference (MAME `src/mame/namco/galaga.cpp`, clone newer than 0.242; to be rechecked against the 0.242 binary's behavior in the harness)

| Item | Value | Source |
|---|---|---|
| CPU0 / CPU1 / CPU2 clock | 18.432 MHz / 6 = 3.072 MHz each | `:251`, `:757-763` |
| Screen | pixel clock 6.144 MHz, 384 x 264 total, 288 x 224 visible: 50,688 CPU cycles per frame, 192 per line, 60.606 Hz | `:806` |
| Scheduler quantum | 1/6000 s = 512 CPU cycles (99 slices per frame) | `:802` |
| CPU0 / CPU1 IRQ | asserted at VBLANK start (line 224, cycle 43,008) if enabled; held until cleared by LATCH_IRQ1 / LATCH_IRQ2 write 0 | `:292-299`, `:264-275`, `:767-768` |
| CPU2 NMI | pulse at lines 64 and 192 (cycles 12,288 and 36,864) while LATCH_NMION enables it | `:307-319`, `:279-282` |
| Namco 06xx | clock 18.432 MHz / 6 / 64 = 48 kHz; NMI to CPU0 per transfer step while a command is active | `:787-794`, `namco06.cpp` |
| Namco 51xx (inputs, coins) | MB8843 MCU at 1.536 MHz running its own ROM `51xx.bin` (device ROM, not in the game zips) | `:775-781`, `namco51.cpp:136-141` |
| Namco 54xx (noise sound), 05xx (starfield) | outputs only; no effect on Z80 RAM | `:783-785`, `starfield_05xx.cpp` |
| Watchdog | 8 VBLANKs | `:800` |

### 4.2 Execution model

- `core_frame(inputs)`: 99 slices of 512 cycles; per slice CPU0, CPU1, CPU2 run in this order (MAME device order) until their cycle counter reaches the slice end; events (IRQ assert at 43,008, CPU2 NMI at 12,288 / 36,864, 06xx NMI steps) are applied at the first instruction boundary at or after their cycle. RAM is compared at frame end (C6).
- Each CPU context: registers (main and alternate sets, IX, IY, SP, PC, I, R, IFF1/2, IM, halt), cycle counter, own 64 KB address map: ROM image (loaded from `ref/<set>/` at run time, never compiled in), shared RAM 0x8000-0x9FFF, I/O handlers (latches 0x6800-0x6830, 06xx 0x7000-0x7100, starfield 0xA000-0xA007, DSW 0x6800-0x6807 reads, WSG 0x6800-0x681F writes).
- Instruction timing: documented Z80 T-states including taken/not-taken branch and repeat variants, interrupt acknowledge (IM 1: 13 T, NMI: 11 T), `halt` consuming cycles to the next event.

### 4.3 Generated register-level C (`tooling/z80/cgen.py`, C14)

- One C file per D51 module (`build/<set>/c/<cpu>/<chip>_<name>.c`); entry function `run_<module>(ctx)` executes from `ctx->pc` until the PC leaves the module range or the slice budget is used; an outer dispatcher selects the module by PC range.
- Control flow kept at Z80 level (C9): `switch (pc)` with a `case` per instruction address; `call`/`rst` push the real return address to the Z80 stack in RAM, `ret` pops it, `jp (hl)` / `jp (ix)` set `pc`; so stack manipulation, inline data after calls, and computed jumps behave as on the Z80. Labels from the hints appear as `case` comments / enum names.
- Flags (C11): exact F byte including undocumented bits 3 and 5 (they reach RAM through `push af`), from per-instruction helper functions and precomputed tables; helpers tested against `asez80`-assembled test programs run under MAME (extension of `selftest_dis.py`).
- Data stays in the ROM image; generated code reads it through the CPU memory map, so self-test ROM checksums and table reads match.
- Undocumented forms already decoded by `z80dis.py` (D35 index halves) are emitted; anything undecodable is a generator error.

### 4.4 Hardware models in the core

- 06xx: command/control register state machine as in `namco06.cpp` (NMI generation, chip select, read/write strobes).
- 51xx (C10): (a) LLE: MB8843 interpreter running `51xx.bin` loaded at run time from `$ROMDIR` (MAME device zip `namco51.zip`, present in `~/roms` on this machine 2026-12-09; read-only, never committed; `namco54.zip` absent, not needed headless), timing as MAME; (b) HLE: protocol model of the 51xx commands (mode, credits, coin counting, switch reads). Proposed (a) for the baseline (equivalence on credit and input RAM), (b) optional later for a frontend without the device ROM.
- 54xx, 05xx, WSG: register writes recorded for the frontend; not modeled in the headless core.

### 4.5 Equivalence harness (C12)

- MAME side: `trace.lua` mode `ramdump`: after each frame (VBLANK callback, same point as the core frame end) write 0x8000-0x9FFF of CPU0's map (shared RAM) to `build/<set>/trace/<inputs>.ram` (8 KB per frame); same input scripts (`trace/*.inputs`).
- Core side: `ctest` runner with the same input script writes the same format.
- `tooling/cport/ramcmp.py`: first differing frame, address, both values, RAM name from `ram.inc`, and (from a MAME watch rerun on that address) the writing routine label.
- Tolerances recorded per address range when justified (e.g. RAM test residue before the first write, uninitialized RAM at power-on: both sides start with MAME's power-on RAM content, dumped at frame 0).
- C12 proposed: compare at frame end only (not per slice); finer comparison only for diagnosis.

### 4.6 Design decisions (accepted 2026-12-09)

| ID | Topic | Decision |
|---|---|---|
| C9 | Control-flow form of the generated baseline | `switch (pc)` with one `case` per instruction, Z80 stack in RAM (exact for computed jumps, inline data, interrupts between any two instructions); structured C only in lifted modules |
| C10 | 51xx model | LLE MB8843 interpreter with `51xx.bin` from `$ROMDIR` at run time |
| C11 | Flag exactness | Full F byte including undocumented bits 3/5; validated by MAME-run test programs |
| C12 | Comparison point | Shared RAM 0x8000-0x9FFF at each frame end; power-on RAM taken from MAME frame 0 |
| C13 | Equivalence criterion for the merged single game loop | Open (CO2) |
| C14 | C emitter and work area (user, 2026-12-09) | `tooling/z80/cgen.py` imports the `gen.py` model (decoded instructions, labels, typed data, hints) and emits C; `gen.py` gets no C output mode (was `gen.py --c`). Refactoring for maintainability: the C emitter changes independently of the machine RE tooling (`gen.py`, `machine.mk`, `trace.lua`), which other machines (dkong) change in parallel. Work on branch `cport` in the sibling worktree `~/Documents/recomp-retro/retro_recomp-cport`, one session; `src/shared`, `hints/`, `src/inc` read-only there (Galaga fixes go to `master` as items, then `master` is merged into `cport`); `cport` merged to `master` by the user per plan step (C7 end state unchanged) |

## 5. Plan

1. Equivalence harness: MAME RAM dump per frame (`trace.lua` mode `ramdump`), core runner, `ramcmp.py` first-difference report.
2. Core skeleton: CPU contexts, memory maps, scheduler (4.2), 06xx, 51xx (C10); Z80 flag helpers and their MAME-run validation (C11).
3. Generated baseline (`cgen.py`, 4.3) for CPU2 (smallest, sound only), then CPU1, then CPU0; harness green per step (CPUs not yet generated run from an interim interpreter or are compared on their own RAM only; decided at that step).
4. Lifting per module (D51 order), each step harness-verified.
5. SDL2 frontend (C4).

## 6. Risks

- Interleave sensitivity: busy-wait loops (CPU0 main loop, CPU1/CPU2 boot handshakes, 06xx NMI I/O) may require cycle-level agreement with MAME's scheduler; mitigation: cycle counts in the generated baseline, compare at frame boundaries only.
- Namco 06xx/51xx/05xx custom chips: input (51xx), starfield (05xx) are hardware behavior outside the Z80 code; the core needs minimal models of their register interface (MAME `namco06.cpp`, `namco51.cpp`, `starfield_05xx.cpp`).
- Self-test paths (RAM/ROM tests) read hardware/ROM: the core supplies ROM images from `ref/` (git-ignored) at run time.
- Reference reproducibility (observed 2026-12-09): 5 MAME runs of `make ramdump INPUTS=play SECS=40`; runs 2-5 byte-identical (2425 frames), run 1 diverged from frame 1202: the coin press (frames 1200-1205) was not registered (`IO51_BUF`, `GAME_MODE` unchanged; no game started). Cause not established (51xx LLE input sampling vs. the Lua frame notifier is a candidate). Open item CO1.
- Reference timing with different taps (observed 2026-12-09, galaga SPEC.md change log `mcmd_f2_spawn`): the same `transform` input script gave the transform spawns at frames 3295/3305 (watch runs, few taps), 8733/8743 (watch run with all of 0x9100-0x91EF tapped) and a transform at 3187 (`ramdump`). Cause not established (tap side effects or CO1-type divergence). Consequence for the harness: reference dumps must come from one tool configuration (`ramdump`, `CHECK=1`), not be compared across trace modes.

## 7. Change Log

- 2026-12-09: Draft (decisions C1-C8 proposed).
- 2026-12-09: C1-C8 accepted as proposed (user).
- 2026-12-09: Section 4 detailed design draft: MAME timing reference, execution model, generated C form, hardware models, harness; C9-C12 proposed.
- 2026-12-09: C9-C12 accepted as proposed (user).
- 2026-12-09: Plan step 1 (harness, MAME side): `trace.lua` / `trace.py` mode `ramdump` (SPEC-trace.md T12), `machine.py` `RAMDUMP` (cpu0 0x8000-0x9FFF), `make ramdump [INPUTS=] [SECS=]`, `tooling/cport/ramcmp.py` (first differing frame/addresses with `ram.inc` names). Check: 40 s `play` run = 2425 contiguous frames (0-2424), 8 KB each. Run-to-run observation: CO1.
- 2026-12-09: Section 6: reference timing differs between trace modes (galaga `mcmd_f2_spawn` trace).
- 2026-12-09: Section 1: long-term goal (timing-accurate HLL port on another machine or FPGA; user, R2).
- 2026-12-09: Section 8: CO2 (C13 open): equivalence criterion for the merged single game loop (user). Re-added (first edit lost from the working tree before commit).
- 2026-12-09: C14 (user): C emitter `tooling/z80/cgen.py` (4.3 and plan step 3 no longer `gen.py --c`); branch `cport` in sibling worktree `retro_recomp-cport`; nested `machine/galaga/c/CLAUDE.md` with the C port routine. Repository CLAUDE.md write rule extended to the worktree.

## 8. Open Items

- CO1: MAME reference run-to-run divergence (section 6): 1 of 5 runs with the same input script did not register the coin press. Mitigation (user decision 2026-12-09): `make ramdump CHECK=1` (`trace.py ramdump --check`) runs MAME twice and writes the reference only if both dumps are identical (else keeps `.run1` / `.run2`, exit 1); every reference for the C core is produced with `CHECK=1`. Cause analysis (watch trace on the 06xx/51xx exchange) when a check fails.
- CO2 (C13, open; recorded 2026-12-09, user): equivalence criterion for the merged single game loop (C5 option b, after lifting). Removing the three-CPU interleave, VBLANK IRQ task dispatch and cross-CPU handshakes (e.g. `SPR_COPY_BUSY0/1`) can change RAM where results depend on intra-frame CPU timing. To decide when lifting reaches that point: allowed deviation from per-frame RAM equality (none / per-address tolerances / behavior-level checks), how each deviation is justified and recorded. Relevant to the long-term single-CPU or FPGA target (section 1).
- 2026-12-09: CO1 mitigation (user-selected option 1): `make ramdump CHECK=1`; tested: `play` 40 s two runs identical; failure path tested with stubbed runs (first differing frame reported, `.run1` / `.run2` kept, no reference).
