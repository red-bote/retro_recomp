# SPEC: MAME runtime tracing (T-series)

Status: T1-T8 implemented 2026-12-02; T9-T11 2026-12-03; T12 2026-12-09; T13 2026-12-30. Machine-agnostic tool; first user: `machine/galaga` (SPEC.md P4 open items).

## 1. Objective

Observe the program at run time in MAME to (a) resolve roles of code and RAM that static analysis leaves open, and (b) check the static code/data classification (`gen.py`) against executed and read addresses.

## 2. Constraints

- MAME binary 0.242 or newer (approved, execute only; make variable `MAME`; package or source build per machine, path in `local.mk`, version checked by `make mamecheck`: >= 0.242; warning for versions not in `MAME_VERIFIED`, galaga SPEC D44). Lua API of 0.242 (0.220 fails at `manager.machine`; 0.285 verified 2026-12-08, Ubuntu 26.04 package; other versions not tested); the MAME clone (`~/Documents/recomp-retro/mame`, read-only) is newer and is a reference only (`docs/source/luascript/`).
- Runs against the isolated staging dir (`make stage`): built ROMs, no `~/roms` on the rompath. `-noreadconfig`; cfg/nvram directories under the trace output dir.
- Headless: `-video none -sound none -nothrottle -seconds_to_run N`; no user interaction required.
- Outputs under `machine/<name>/build/<set>/trace/` (git-ignored): run data from ROM execution, not committed. Watch and input scripts (`machine/<name>/trace/`) are committed.
- Python 3.10 stdlib for post-processing.

## 3. Decisions

| ID | Decision | Rationale |
|---|---|---|
| T1 | Memory taps (`install_read_tap` / `install_write_tap`) from an `-autoboot_script` Lua script (`trace.lua`); no debugger | Scriptable, headless |
| T2 | Watch file `machine/<name>/trace/<topic>.watch`: `<cpu> r\|w\|rw <start> [<end>] [=<value>]`, addresses hex or `EQUATE_FILES` names; `trace.py` writes a Lua config (`TRACE_CONFIG`) | Per-question watch files, reviewable in git |
| T3 | Raw log `W <frame> <cpu> <pc> <r\|w> <addr> <data>` (frame decimal, rest hex); PC = MAME state `CURPC` (instruction start). `trace.py` annotates PC with the nearest label from `build/<set>/<cpu>/*.rst` and addresses with equate names, and prints a summary per (cpu, pc, access, address, data) with count and first/last frame | PC -> source routine without manual lookup |
| T4 | Coverage: ROM read taps on every CPU. Reads within 4 bytes of `CURPC` are fetch candidates; `trace.py` counts a fetch only inside the instruction covering `CURPC` (static decode; `CURPC` can point past a DD/FD/CB/ED prefix; undocumented DD/FD xx forms = prefix + next opcode). Other reads are data reads | Verified in 0.242: taps see opcode and operand fetches; a fixed 4-byte window misclassified `ldir` source bytes and prefixed opcodes |
| T5 | Inputs: attract mode by default; `-playback <inp>` for recorded games (`--inp`) | Reproducible runs |
| T6 | A PC whose data reads cover >= 90% of a CPU's ROM is a ROM sum loop and is excluded from the coverage findings (listed in the summary) | Boot ROM tests read all ROM |
| T7 | Scripted inputs file `trace/<name>.inputs`: `press <frame> <frames> <port> <mask>`, `every <period> <from> <to> <frames> <port> <mask>`; fields set with `field:set_value(1)` / `clear_value()` per frame (frame notifier) | Gameplay coverage without a recorded `.inp` |
| T8 | Watch directive `after <frame>`: log only from that frame on | Boot RAM tests write every RAM address |
| T10 | `cfg/` and `nvram/` under the trace dir are deleted before each run | MAME stores toggled inputs (e.g. the service switch) in `cfg/<set>.cfg`; a later run started in test mode |
| T9 | Inputs directive `poke <frame> <cpu> <addr> <byte> [<byte> ...]`: writes bytes to the CPU's program space at that frame (frame notifier, `write_u8`). Address hex or equate name. Altered runs are marked in the log header | Reaches states that scripted play does not (e.g. high score entry needs a score above the table); changes program state, so results describe the poked run only |
| T11 | Inputs directive `read <frame> <frames> <cpu> <addr> <and> <or> [<toggle>]`: read tap returning `((data & and) \| or)`, XOR `toggle` on every second read, for frames [frame, frame+frames). Active lines for one address apply in file order (base line, then key-press lines). Installed before the watch taps. Log marker `O <cpu> <addr> <rules>`; altered runs are marked | Drives hardware MAME does not emulate (galaga: CPU1 keypad at 0x1000, DIP SWB:3) and DIP bits per CPU; uses the 0.242 tap return value (`docs/source/luascript/ref-mem.rst`) |

| T12 | Mode `ramdump` (galaga `SPEC-cport.md` C6, C12): at every frame notifier, first the RAM range (machine `RAMDUMP`: CPU, start, end) is read from the CPU's program space and appended to `build/<set>/trace/<inputs>.ram` as a record `[frame u32 LE][bytes]`, then T7/T9 inputs and pokes for that frame are applied; the first record is the power-on state for the C core. `trace.py ramdump <set> [--check]`; `make ramdump [INPUTS=name] [SECS=n] [CHECK=1]`; `--check`: two MAME runs, reference written only if identical (galaga SPEC-cport.md CO1) | Reference data for the C port equivalence harness |
| T13 | Options `--stage <dir>` (MAME rompath holding `<set>/`; default `build/<set>/mame`) and `--outdir <dir>` (outputs, `config.lua`, `cfg/` / `nvram/` (T10), MAME working directory; default `build/<set>/trace`), all modes; relative paths taken from the caller's working directory. Make targets unchanged (defaults). Master item M2 for galaga `SPEC-cport.md` C22 | C port flag test ROM runs from its own stage and output directory (`build/<set>/c/flagtest/`) without touching the `make stage` / trace outputs |

## 4. Deliverables (done)

- `tooling/mame/trace.lua`, `tooling/mame/trace.py` (`watch`, `cov`, `ramdump` T12; `--stage`, `--outdir` T13).
- Makefile targets: `make trace WATCH=<topic> [SECS=n] [INP=file] [INPUTS=name]`, `make tracecov [SECS=n] [INP=file] [INPUTS=name]`.
- Coverage report `build/<set>/trace/cov.txt`: fetched non-code, code read as data (by PC), unclassified bytes read (by PC), static code never executed.

## 5. Open items

- TO1: resolved: taps see Z80 opcode/operand fetches (cache path); `CURPC` available in callbacks.
- TO2: resolved by T6 (sum loops) and T8 (RAM tests).
- TO3: MAME 0.242 dumped core at exit when taps were left installed; taps are removed in the stop notifier.
- TO4: open: a Lua error in `trace.lua` (e.g. MAME 0.220) is not detected; `trace.py` reports success with an empty log. Proposed: fail on `[LUA ERROR]` in MAME output (not yet confirmed by the user).

## 6. Change log

- 2026-12-02: Draft; T1-T8 implemented; first galaga results in `machine/galaga/SPEC.md` 6a.
- 2026-12-03: T9 `poke` directive (galaga high score entry trace).
- 2026-12-03: T11 `read` override directive (galaga CPU1 keypad monitor trace).
- 2026-12-03: T10: per-run cfg/nvram reset (a test-mode run left the service switch on for the next run).
- 2026-12-04: MAME binary: 0.242 source build replaces package 0.220 (incompatible Lua API); TO4 recorded.
- 2026-12-09: T12 `ramdump` mode (C port equivalence harness reference).
- 2026-12-09: MAME taps only for Z80 CPUs plus CPUs named by a watch / poke / read override (dkong: MCS-48 sound CPU, 12-bit program space; dkong SPEC.md T-K4).
- 2026-12-30: T13 `--stage` / `--outdir` (master item M2, galaga SPEC-cport.md C22). Verified on galagao: `cov` (10 s) report identical between default dirs and `--stage` copy + `--outdir`; `watch tasks` run with the default stage absent read the `--stage` dir; default `make tracecov` / `make trace` unchanged.
