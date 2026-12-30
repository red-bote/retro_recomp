# CLAUDE.md (Galaga C port, P5)

Loaded in addition to the repository `CLAUDE.md` when working under `machine/galaga/c/`. Spec: `machine/galaga/SPEC-cport.md` (decisions C1-C18, plan section 5, open items section 8).

## Work area

- Worktree `~/Documents/recomp-retro/retro_recomp-cport`, branch `cport` (C14). One session works here; machine RE work (`master`, other machines) runs in `~/Documents/recomp-retro/retro_recomp`.
- Owned here: `machine/galaga/c/`, `tooling/cport/` (including `ramcmp.py`), `tooling/z80/cgen.py`, `machine/galaga/SPEC-cport.md`.
- Read-only here: `machine/galaga/src/shared`, `machine/galaga/hints/`, `machine/galaga/src/inc`, `tooling/z80/gen.py` and other shared tooling. A needed change there (label, comment, gen.py model access) is proposed to the user as a `master` item; `cport` then takes `master` in (user merges).
- Git: the user commits, merges and pushes (repository rule). Give commit steps per item.

## Build

- `make -C machine/galaga/c cport` builds the core objects (`cport`/`all` is the default). Objects and generated files go to `machine/galaga/build/<set>/c/` (git-ignored), never into `c/`.
- `tooling/cport/machine_c.py` generates `galaga_machine.{h,c}` there from `machine.py` + `src/inc/hw.inc` (C16); never edit them by hand. It also converts `trace/<name>.inputs` to `build/<set>/c/<name>.ev` with the MAME run's parser (`trace.py` `parse_inputs`); read overrides are rejected. Core sources: `c/core/` (`machine.h`, `bus.c`, `galaga.c` devices and timers, `sched.{h,c}` MAME 0.242 scheduler, `attotime.h`, `z80.{h,c}` interpreter, `z80core.h` shared Z80 primitives, `cpugen.h` generated-code table, `mb88.{h,c}` 51xx / 54xx MCUs, `inputs.c`, `ramdump.c`); drivers `c/test/ctest.c`, `c/test/cgtest.c`, `c/test/ltest.c`.
- `make -C machine/galaga/c flagtest [FT_SECS=n]` (plan step 2b, 4.7): `tooling/cport/flagtest.py` generates the Z80 test ROM from its test table; the target assembles it (`tooling/asx.mk`), stages a copy of `build/<set>/mame` with the CPU0 chips replaced, runs `trace.py watch --stage --outdir` into `build/<set>/c/flagtest/` and compares per-block digests with the C helpers (`c/core/z80flags.{h,c}`, runner `c/test/flagtest.c`). `make -C machine/galaga/c flagtest-c FT_TEST=<name>` lists every case of one test (C side); `make -C machine/galaga/c flagtest-diag FT_TEST=<name>` runs that test alone under MAME with every case logged and reports the first case that differs from C. `make -C machine/galaga/c flagtest-z80` runs the same test ROM on the interpreter (`c/core/z80.c`, 4.8) and compares with the MAME log of the last `flagtest` run. Tests are added to the table only, never as hand-written assembly or C mirrors (C21); after adding tests, rerun `tooling/cport/digest_eval.py` (4.7 Digest evaluation).
- Execution state (plan step 3b, SPEC-cport 4.9): three Z80s and the 51xx / 54xx MB88xx MCUs interpreted on a model of the MAME 0.242 scheduler (reference source `~/Documents/recomp-retro/mame0242`, read-only); runs start from power-on. `ctest` fails on any `ramcmp` difference (C35); frame count defaults to the reference length. `INPUTS=attract` runs without input script (reference `make ramdump INPUTS= CHECK=1`). MCU programs `51xx.bin` / `54xx.bin` are extracted from `$ROMDIR` by `tooling/cport/devrom.py` into `build/<set>/c/devrom/`. Diagnosis: `ctest --watch <file.watch> --log <file>` logs CPU writes in the `trace.lua` raw format for comparison with a `make trace` log of the same ranges. Generated code (3c-3e, SPEC-cport 4.10, 4.11): `tooling/z80/cgen.py` writes register-level C per D51 module for the CPUs in `GEN_CPUS` (default `cpu0 cpu1 cpu2`, 3d / 3e) into `build/<set>/c/gen/` (ROM-derived, never committed; never edit; regenerated when `GEN_CPUS` changes, stamp `gen/cpus.txt`); other CPUs run on the interpreter. `make -C machine/galaga/c cgtest [CPU=cpuN] [CG_TRIALS=n]` compares every generated instruction with the interpreter from random states, for every CPU in `GEN_CPUS` unless `CPU` is given (C40); `make ... ctest INTERP="cpu2"` forces the interpreter for listed CPUs; `ctest` fails on any instruction outside the generated heads (C39). Interpreter and generated code share `c/core/z80core.h`.
- Lifted routines (plan step 4, SPEC-cport 4.12): committed structured C in `c/lift/<cpu>/<module>.c`, one unit `c/lift/lift_all.c` with the registry; runtime `c/core/lift.{h,c}` (speculative run from the generated code at an entry PC, undo log, aborts). ROM addresses only as `C<n>_<label>` from the generated `<cpu>_labels.h`; RAM / hardware names from `galaga_machine.h` (`ram.inc`, `hw.inc`); rev. B differences as `#if GALAGA_REVB`. Writing aid: `cd machine/galaga && python3 -I ../../tooling/z80/cgen.py <set> --draft <cpu>:<label> --z80c c/core/z80.c` (basic blocks with `L_STEP` sums). `make -C machine/galaga/c ltest [LT_TRIALS=n] [LT_NAME=label]` compares each lifted routine with the generated code from random states (C46; about 2 min per set at the default); `build/<set>/c/ltest ... --cover` lists executed PCs. `make ... ctest NOLIFT=1` runs without lifting; `ctest` prints completed / aborted counts per routine.

## Routine per item

1. SPEC-cport first: proposal (decision row or design text) before code; no edits before the user accepts.
2. Implement in `machine/galaga/c/` or `tooling/`.
3. Build in release mode (`-O2 -DNDEBUG`, C99, gcc); debug builds only for diagnosis.
4. Equivalence check (C6, C12) with the input scripts relevant to the change: MAME reference `make ramdump INPUTS=<script> CHECK=1` (CO1), core run `make -C machine/galaga/c ctest [SET=<set>] INPUTS=<script>`, first difference from `tooling/cport/ramcmp.py`. `ctest` runs from power-on and compares from frame 0. Reference dumps come from one tool configuration only (section 6: trace modes shift event timing).
5. `make && make SET=galaga` still 13/13 OK when anything outside `c/` changed.
6. SPEC-cport change log entry; open items updated.
7. Commit steps from the worktree root: `git add ...`, `git commit -m "..."` (no Co-Authored-By), `git status --short`, `git log --oneline -1`, `git push origin cport`.

## Inputs

- ROM images are loaded at run time from `ref/<set>/` (from `$ROMDIR`); never compiled in, never committed (repository rule).
- `51xx.bin` / `54xx.bin` (C10, C34, D-3b-1) extracted by `tooling/cport/devrom.py` from the set / parent zip (fallback `namco51.zip` / `namco54.zip`) in `$ROMDIR`, SHA1-checked, loaded at run time; never committed.
- Galaga facts (RAM roles, task tables, record layouts) come from `src/inc/*.inc`, `src/shared`, `SPEC.md`; do not re-derive them without trace evidence.
