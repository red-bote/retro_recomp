# Galaga C Port (P5) Specification

Status: 2026-12-11. Decisions C1-C8 accepted by the user (as proposed); detailed design (section 4) and C9-C12 accepted by the user; C13 open (CO2); C14 accepted; C15-C18 accepted (user 2026-12-10); plan step 2a (scaffold) implemented 2026-12-11. Parent spec: `SPEC.md` (P1-P4, D1-D51). Plan step 2b design (4.7, C19-C24) accepted by the user 2026-12-11; `master` items M1, M2 merged 2026-12-30; C24 feasibility run passed 2026-12-30 (4.7 Feasibility result).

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

Scaffold (plan step 2a, C15-C18): the core is built and exercised before any instruction executes. Per-CPU contexts exist with PC=0. Implemented in this item: the 99 x 512-cycle scheduler; the event schedule (VBLANK IRQ at cycle 43,008 gate-opened, CPU2 NMI at 12,288 / 36,864, 06xx/51xx register stubs); the ROM/RAM/IO bus including the four shared RAM banks and the read-0x00 / write-ignored holes 0x8C00-0x8FFF, 0x9400-0x97FF, 0x9C00-0x9FFF (observed in the MAME reference dumps 2026-12-10); `.inputs` parsing to IN0/IN1 bit state; and the per-frame dump writer (same record format as `trace.py ramdump`). `ctest --seed <mame.ram>` initializes shared RAM from MAME frame 0, so the core's first dump must match the reference byte-for-byte (plumbing check); divergence from frame 1 is expected until instruction execution is added in 2b/plan step 3. Machine constants (chips, RAM banks, dump range, IO ranges) are generated from `machine.py` / `hw.inc` (C16), not copied into C.

Scaffold implementation details (2026-12-11):

- Bus (MAME `galaga.cpp` `galaga_map`): ROM 0x0000-0x3FFF per CPU from a 64 KB region image, zero-filled beyond the chips (MAME `romload.cpp`: regions up to 4 MB are cleared), writes ignored; unmapped addresses and RAM holes read 0x00 (address space unmap value; the driver sets no `unmap_value_high`).
- Power-on (MAME `74259.cpp` `device_reset`: outputs cleared from 0xFF, so every callback fires): IRQ enables 0, CPU2 NMI enabled (Q2 = 0, `nmion_w` inverted), CPU1/CPU2 held in reset (Q3 = 0). Latch callbacks act on change only.
- DIP switches: `machine.py` `DIP_DEFAULTS` (MAME `INPUT_PORTS_START(galaga)` defaults, galaga and galagao, unused active-low switches 1: DSWA 0xF7, DSWB 0x97), emitted by `machine_c.py` as `GALAGA_DSWA_DEFAULT` / `GALAGA_DSWB_DEFAULT` (CO3).
- Inputs: `tooling/cport/machine_c.py --inputs` parses `trace/<name>.inputs` with `tooling/mame/trace.py` `parse_inputs`, the parser of the MAME reference run, and writes an event list (`press`, `poke`) for `ctest`. Refactoring for maintainability: one parser for both sides instead of a second one in C; equate names in `poke` addresses resolve identically. Read overrides (T11) are rejected until the I/O model exists. Per frame: dump, presses, pokes (T12 order).
- Frame count: `--frames`, else `--secs` as MAME records it (`floor(secs x 3,072,000 / 50,688) + 1`: 40 s = 2425, 5 s = 304 records), else the seed's frame count. `ctest` refuses a `--set` other than the one its generated header was built for.
- `make -C machine/galaga/c ctest` runs `ramcmp.py` when the reference exists; in the scaffold a difference is reported, not failing (C18); to become failing when instruction execution arrives.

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
| C15 | Build and work area (plan step 2a) | A self-contained `machine/galaga/c/Makefile` (owned here) builds the core and the `ctest` runner: `make -C machine/galaga/c cport` (core), `make -C machine/galaga/c ctest INPUTS=<script> [SET=] [SECS=] [SEED=]`, `clean`. Outputs go to `machine/galaga/build/<set>/c/` (git-ignored, same per-set tree as the MAME trace). `ROMDIR`/`MAME` come from the repository-root `local.mk`. This amends C7/C14: the C targets are not added to the shared `tooling/machine.mk` (master-owned), keeping all cport edits in owned paths |
| C16 | Machine constants source (2a) | `tooling/cport/machine_c.py` (owned) imports `machine.py` via `machine_loader` and emits `build/<set>/c/galaga_machine.h`: per-CPU chip table (module, romfile, base, size), shared RAM banks, `RAMDUMP` range, IO ranges, and scalar equates read from `src/inc/hw.inc`. One source of truth; no galaga facts hand-copied into C. The `Makefile` re-runs it when `machine.py` / `hw.inc` change |
| C17 | Shared-RAM model and startup (2a) | One flat 0x8000-0x9FFF buffer. Only the mapped banks (0x8000-0x87FF, 0x8800-0x8BFF, 0x9000-0x93FF, 0x9800-0x9BFF) read/write; the holes (0x8C00-0x8FFF, 0x9400-0x97FF, 0x9C00-0x9FFF) read 0x00 and ignore writes, matching the MAME dumps. `ctest --seed <mame.ram>` loads the reference's frame-0 record into RAM before the loop, so dump frame 0 must be byte-identical and the first expected difference is frame 1 until code executes. Standalone runs (no `--seed`) start at 0x00 |
| C18 | Scaffold execution scope (2a) | CPU contexts are created (registers zeroed, PC=0, per-CPU 64 KB ROM image, reset/interrupt line state) but execute no instructions in this item. The scheduler advances each CPU's cycle counter through 99 x 512-cycle quanta and applies events at the configured cycles; instruction execution, flag helpers (C11) and the generated baseline arrive in 2b / plan step 3. Verification is the frame-0 dump match and a clean end-to-end `ramcmp` run, not gameplay equivalence |

### 4.7 Flag helpers and their validation (plan step 2b; C19-C24 accepted by the user 2026-12-11)

Scope from the Galaga source (`src/shared`, all three CPUs; counts 2026-12-11): 8-bit ALU `add` 219, `and` 345, `cp` 209, `xor` 178, `sub` 63, `or` 40, `adc` 19 (`sbc a` 0); `inc` 520 / `dec` 213 (8 and 16 bit); `rlca` 82, `rrca` 45, `rra` 28, `rla` 9; CB `srl` 29, `rl` 22, `rr` 19, `sla` 17, `rrc` 14, `rlc` 4, `sra` 3; `bit` 87 (64 on registers, 12 on `(hl)`, 11 on `(ix+d)`); `neg` 31, `cpl` 26, `daa` 11, `ccf` 8, `scf` 4; `rld` 5, `rrd` 2; `ldir` 41, `ldi` 17, `lddr` 9, `ldd` 3, `cpi` 2 (no `cpir`/`cpdr`, no `in`/`out`); 16-bit `add hl` 19, `adc hl` 10, `sbc hl` 2, `add ix/iy` 3; 55 undocumented index-half forms (`.db 0xdd/0xfd,...`, D35: `ld`, `add`, `sub`, `xor`, `inc`, `dec` on IXH/IXL/IYH/IYL); `ld a,r` 2 (random numbers, `gg1_2_motion_start`).

Reference behavior: MAME 0.242, the binary the harness compares against (C1), not silicon documentation. The MAME source clone (newer than 0.242) models MEMPTR (WZ; bits 3/5 of `bit n,(hl)`) and the Q latch (bits 3/5 of `scf`/`ccf` depend on whether the previous instruction changed F). Whether 0.242 does the same is established by the test run (tests `wz`, `q`), not assumed.

Test method: one test table generates both sides. Per test case the Z80 program executes the instruction under test with defined inputs (A, operand, F-in, and for `bit n,(hl)` / `scf` / `ccf` a defined preceding instruction), captures result and F (`push af` / `pop`), and folds them into a per-test digest (two 16-bit running sums, s1 += byte, s2 += s1; 32 bits per test). Only the digest table and a done marker are written to shared RAM, so the run is independent of frame timing and the trace stays small. The C side runs the same enumeration through the helpers and computes the same digests. A digest mismatch names the test; a diagnosis build of that single test writes every case to a watched address (full per-case log, only for that test).

Enumeration (per test, maximum 65,536 cases): 8-bit ALU A x operand (`adc`/`sbc`: both carry-in values, 131,072 cases split into two tests); `inc`/`dec` r: value x F-in (256 x 256); accumulator rotates, `daa`, `cpl`, `neg`, `scf`, `ccf`: A x F-in; CB rotates/shifts and `bit n,r`: value x F-in (C and preserved flags); `bit n,(hl)` / `bit n,(ix+d)`: value x bit x the address / preceding WZ-setting instruction; `rld`/`rrd`: A x (HL); block `ldi`/`ldd`/`cpi`: A x (HL) for BC = 1 and BC = 2 (P/V); 16-bit `add`/`adc`/`sbc`: high bytes exhaustive x a fixed set of low bytes covering half-carry and carry boundaries (sampled, recorded per test); index-half forms: encoding and register selection only (they use the 8-bit helpers); `ld a,r`: P/V = IFF2 with interrupts off and on.

Environment: the test program replaces the CPU0 ROM (0x0000-0x3FFF, the four `galagao` CPU0 chips) in a separate staging directory; CPU1 and CPU2 remain held in reset (LATCH_RESET never written), interrupts stay disabled (LATCH_IRQ1 not set), the watchdog is written inside every test loop. Run by `trace.py watch` on the digest table. Run time to be measured (estimate: about 40 tests x 65,536 cases x 300-500 cycles = 0.8-1.3 x 10^9 cycles, 4-7 emulated minutes).

| ID | Topic | Proposal |
|---|---|---|
Feasibility result (C24, 2026-12-30): `make -C machine/galaga/c flagtest` (target per C23, generator `tooling/cport/flagtest.py`, table with the single test `and e`, 65,536 cases). Staging per C22: copy of `build/galagao/mame`, CPU0 chips overwritten by `romtool.py split` of the test ROM (bytes outside the program 0xFF). MAME 0.242 (package, `/usr/games/mame`) ran the set under `-skip_gameinfo` with wrong CPU0 CRCs; the warning screen did not block execution. The watch log (`--stage` / `--outdir`, T13) captured the digest table (0x8800-0x8803) and the done marker (0x8BF0 = 0xA5) at frame 209, about 3.5 s emulated for 65,536 cases (about 160 T-states per case incl. digest; estimate for 40 tests of this size: about 140 s emulated, `FT_SECS` to be raised accordingly). Digest `2a40 5b40` equal to the Python model of the MAME `and` rule (`flagtest.py` `model`, decode check only; the C helpers replace it as comparison side in 2b). PC annotations in `flagtest.log` use the `galagao` labels and are meaningless for the test ROM; `check` reads `flagtest.raw`.

| C19 | Helper form | `c/core/z80flags.h` (static inline helpers per instruction class, MAME naming of flag bits) and `z80flags.c` (SZ, SZP, inc/dec lookup tables, built once at init); C99, no dependencies. Context gains `wz` and `q` (`Z80Ctx`) only if tests `wz` / `q` show that 0.242 uses them |
| C20 | Reference | MAME 0.242 behavior as observed by the test run; the clone source is a design aid only; any difference between clone and binary is recorded in section 6 |
| C21 | Single test source | `tooling/cport/flagtest.py` holds the test table and generates the Z80 test program (`build/<set>/c/flagtest/flagtest.s`, assembled with `asez80` / `aslink`) and the C test descriptors (`build/<set>/c/flagtest/flagtest_cases.h`); runner `c/test/flagtest.c` computes the C digests and compares with the MAME log. Refactoring for maintainability: one table instead of a hand-written assembly program and a hand-written C mirror |
| C22 | MAME execution | Staging `build/<set>/c/flagtest/mame/<set>/`: the `galagao` stage with the CPU0 chips replaced by the test ROM split into chip images. Needs two `master` items: M1 move the ASxxxx invocation macros (`ASXV`, `asx_check`, `asx_obj`, `asx_ihx`, `asx_area`) from `tooling/machine.mk` into `tooling/asx.mk`, included by `machine.mk` and `c/Makefile` (refactoring; no behavior change; Galaga and dkong rebuild check); M2 `trace.py` option `--stage <dir>` (default unchanged `build/<set>/mame`) and `--outdir <dir>` |
| C23 | Exit criterion for 2b | All test digests equal between MAME 0.242 and the C helpers; tests `wz` and `q` resolved into C19 context fields; diagnosis build demonstrated on one test; `make -C machine/galaga/c flagtest` reports per-test pass/fail. Targets: `make -C machine/galaga/c flagtest` (generate, assemble, stage, MAME run, compare) and `flagtest-c` (C side only) |
| C24 | First step (feasibility) | Before the full table: a minimal test ROM (one ALU test, `and`) run through M1/M2 to confirm that MAME 0.242 runs a set with replaced CPU0 chips under `-skip_gameinfo` (wrong-checksum warning screen not blocking execution) and that the watch log captures the digest table; result recorded before the remaining tests are written |

## 5. Plan

1. Equivalence harness: MAME RAM dump per frame (`trace.lua` mode `ramdump`), core runner, `ramcmp.py` first-difference report.
2. Core skeleton, in two items:
   - 2a (scaffold, C15-C18): build/work area (`machine/galaga/c/Makefile`), generated machine constants (`tooling/cport/machine_c.py`), shared-RAM model with `--seed` from MAME frame 0, CPU contexts, scheduler and event stubs (VBLANK IRQ, CPU2 NMI, 06xx/51xx register stubs), `.inputs` parser, per-frame dump writer, `ctest` runner. No instruction execution yet; verification is a clean build, core dump frame 0 identical to the seeded reference, and a clean end-to-end `ramcmp` run (first difference expected at frame 1).
   - 2b (flags): Z80 exact F-byte helpers including undocumented bits 3/5, validated against `asez80` test programs run under MAME (C11); design 4.7, C19-C24 (accepted 2026-12-11). Order: `master` items M1, M2 (user merges into `cport`); C24 feasibility run; test table and helpers by instruction class in order of use count; `wz` / `q` tests; exit per C23.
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
- 2026-12-10: Plan step 2a scaffold proposed (awaiting user acceptance): C15 build/work area (`machine/galaga/c/Makefile`, `make -C machine/galaga/c ctest`, outputs in `machine/galaga/build/<set>/c/`), C16 machine-constant generator `tooling/cport/machine_c.py`, C17 shared-RAM model + `--seed` from MAME frame 0, C18 scaffold scope (CPU contexts execute nothing; scheduler/event/dump plumbing; frame-0 match check). Section 4.2 scaffold note; plan step 2 split into 2a (scaffold) / 2b (flags). RAM-hole behavior (0x8C00-0x8FFF, 0x9400-0x97FF, 0x9C00-0x9FFF read 0x00) confirmed from `build/galagao/trace/play.ram`.
- 2026-12-10: C15-C18 accepted by the user (plan step 2a).
- 2026-12-11: Plan step 2a implemented. `machine/galaga/c/Makefile` (C15); `tooling/cport/machine_c.py` generating `build/<set>/c/galaga_machine.{h,c}` from `machine.py` + `hw.inc` (C16); `c/core/` (`machine.h`, `bus.c`, `sched.c`, `inputs.c`, `ramdump.c`) with the flat shared-RAM model and 0x00 holes (C17); `c/test/ctest.c`; nested `c/CLAUDE.md` build section. C18 scope: no instruction execution. Verification (`make -C machine/galaga/c ctest`, `ramdump` reference `play` 304 frames): build clean with `-Wall -Wextra`; seeded dump frame 0 identical to MAME; first difference frame 1 (303/304 frames differ), as expected before execution; `galaga` (rev B) ROM-load smoke also clean. DSW defaults 0xF7/0x97 taken from MAME `INPUT_PORTS` (to be confirmed once CPU0 executes in 2b/step 3).
- 2026-12-11: 2a rework after two sessions wrote in this worktree concurrently (user: this session continues). `machine_c.py` and `bus.c` from the other session were overwritten by this session and rewritten against its `machine.h` interface; `inputs.c` (deleted by the other session) rewritten; this session's `core.h` / `core.c` removed. Changes: `.inputs` event list through `trace.py` `parse_inputs` (pokes supported, read overrides rejected); `--secs` frame count as MAME; `--set` check; `ramcmp` run in `ctest`; `Makefile` includes root `local.mk`, `python3 -I`, header dependencies, `.DELETE_ON_ERROR`. Section 4.2 scaffold implementation details. Check: `-std=c99 -O2 -DNDEBUG -Wall -Wextra` without warnings; `play` (304-frame reference): frame 0 identical, first difference frame 1 (472 addresses), 303 of 304 differing; `boss_dive` (105 pokes) runs; `keypad` rejected (read overrides); `SET=galaga` builds and runs. CO3 added.
- 2026-12-11: CO3 decided (user): DIP defaults move to `machine.py` `DIP_DEFAULTS` via a `master` item; `cport` follow-up after the merge.
- 2026-12-11: CO3 closed: `machine_c.py` emits `GALAGA_DSWA_DEFAULT` / `GALAGA_DSWB_DEFAULT` from `machine.py` `DIP_DEFAULTS` (merged from `master`), `bus.c` constants removed. Check: build without warnings; `play` ctest unchanged (frame 0 identical, first difference frame 1, 472 addresses).
- 2026-12-11: Plan step 2b proposed (section 4.7, C19-C24; awaiting user acceptance): flag helpers in `c/core/z80flags.{h,c}`, MAME 0.242 as reference, test table `tooling/cport/flagtest.py` generating the Z80 test program and C descriptors, digest per test, test ROM in a separate stage; `master` items M1 (`tooling/asx.mk`) and M2 (`trace.py --stage/--outdir`); feasibility run first (C24). Instruction counts from `src/shared`. CO4 added.
- 2026-12-11: C19-C24 and `master` items M1, M2 accepted (user).
- 2026-12-30: M1 (`tooling/asx.mk`) and M2 (`trace.py --stage/--outdir`, SPEC-trace T13) merged from `master`. C24 feasibility: `tooling/cport/flagtest.py` (test table with `and` only; `gen` writes `flagtest.s` and `flagtest.watch`, `check` decodes the MAME raw log), `c/Makefile` includes `tooling/asx.mk` and adds target `flagtest` (generate, assemble, link, stage copy with CPU0 chips replaced, MAME watch run, check). Result in 4.7 Feasibility result: passed. Next: full test table by instruction class (4.7 order) and the C side (`c/core/z80flags.{h,c}`, `c/test/flagtest.c`).

## 8. Open Items

- CO1: MAME reference run-to-run divergence (section 6): 1 of 5 runs with the same input script did not register the coin press. Mitigation (user decision 2026-12-09): `make ramdump CHECK=1` (`trace.py ramdump --check`) runs MAME twice and writes the reference only if both dumps are identical (else keeps `.run1` / `.run2`, exit 1); every reference for the C core is produced with `CHECK=1`. Cause analysis (watch trace on the 06xx/51xx exchange) when a check fails.
- CO2 (C13, open; recorded 2026-12-09, user): equivalence criterion for the merged single game loop (C5 option b, after lifting). Removing the three-CPU interleave, VBLANK IRQ task dispatch and cross-CPU handshakes (e.g. `SPR_COPY_BUSY0/1`) can change RAM where results depend on intra-frame CPU timing. To decide when lifting reaches that point: allowed deviation from per-frame RAM equality (none / per-address tolerances / behavior-level checks), how each deviation is justified and recorded. Relevant to the long-term single-CPU or FPGA target (section 1).
- CO3 (closed 2026-12-11): DIP switch defaults (DSWA 0xF7, DSWB 0x97) are written in `c/core/bus.c` from MAME `INPUT_PORTS_START(galaga)`, against C16 (no machine facts hand-copied into C). Decision (user, 2026-12-11): `machine.py` entry `DIP_DEFAULTS = {"DSWA": 0xF7, "DSWB": 0x97}` (MAME port tags, values from `INPUT_PORTS_START(galaga)`, applies to both sets) added on `master` as a `master` item; after the user merges `master` into `cport`, `machine_c.py` emits `GALAGA_DSWA_DEFAULT` / `GALAGA_DSWB_DEFAULT` and `bus.c` drops its constants. Done: `master` 57732dc merged into `cport` (5b5e856); `machine_c.py` emits the defaults (fails without `DIP_DEFAULTS`), `bus.c` constants removed.
- CO4 (open, 2026-12-11): R register exactness. `ld a,r` in `gg1_2_motion_start` feeds random numbers into RAM, so C1 needs R as MAME increments it (per M1 cycle, prefixed instructions twice, bit 7 kept). Not part of 2b (no flags); to be specified with the generated baseline (plan step 3, 4.3), with a MAME-run test of the same kind as 4.7.
- 2026-12-09: CO1 mitigation (user-selected option 1): `make ramdump CHECK=1`; tested: `play` 40 s two runs identical; failure path tested with stubbed runs (first differing frame reported, `.run1` / `.run2` kept, no reference).
