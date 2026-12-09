# CLAUDE.md (Galaga C port, P5)

Loaded in addition to the repository `CLAUDE.md` when working under `machine/galaga/c/`. Spec: `machine/galaga/SPEC-cport.md` (decisions C1-C14, plan section 5, open items section 8).

## Work area

- Worktree `~/Documents/recomp-retro/retro_recomp-cport`, branch `cport` (C14). One session works here; machine RE work (`master`, other machines) runs in `~/Documents/recomp-retro/retro_recomp`.
- Owned here: `machine/galaga/c/`, `tooling/cport/` (including `ramcmp.py`), `tooling/z80/cgen.py`, `machine/galaga/SPEC-cport.md`.
- Read-only here: `machine/galaga/src/shared`, `machine/galaga/hints/`, `machine/galaga/src/inc`, `tooling/z80/gen.py` and other shared tooling. A needed change there (label, comment, gen.py model access) is proposed to the user as a `master` item; `cport` then takes `master` in (user merges).
- Git: the user commits, merges and pushes (repository rule). Give commit steps per item.

## Routine per item

1. SPEC-cport first: proposal (decision row or design text) before code; no edits before the user accepts.
2. Implement in `machine/galaga/c/` or `tooling/`.
3. Build in release mode (`-O2 -DNDEBUG`, C99, gcc); debug builds only for diagnosis.
4. Equivalence check (C6, C12) with the input scripts relevant to the change: MAME reference `make ramdump INPUTS=<script> CHECK=1` (CO1), core run `make ctest INPUTS=<script>`, first difference from `tooling/cport/ramcmp.py`. Reference dumps come from one tool configuration only (section 6: trace modes shift event timing).
5. `make && make SET=galaga` still 13/13 OK when anything outside `c/` changed.
6. SPEC-cport change log entry; open items updated.
7. Commit steps from the worktree root: `git add ...`, `git commit -m "..."` (no Co-Authored-By), `git status --short`, `git log --oneline -1`, `git push origin cport`.

## Inputs

- ROM images are loaded at run time from `ref/<set>/` (from `$ROMDIR`); never compiled in, never committed (repository rule).
- `51xx.bin` (C10) from `$ROMDIR` `namco51.zip` at run time, read-only.
- Galaga facts (RAM roles, task tables, record layouts) come from `src/inc/*.inc`, `src/shared`, `SPEC.md`; do not re-derive them without trace evidence.
