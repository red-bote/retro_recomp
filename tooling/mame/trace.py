#!/usr/bin/env python3
"""MAME runtime tracing driver (tooling/mame/SPEC-trace.md).

  trace.py watch <set> <file.watch> [--secs N] [--inp FILE] [--inputs FILE] [--mame BIN]
  trace.py cov   <set>              [--secs N] [--inp FILE] [--inputs FILE] [--mame BIN]
  trace.py ramdump <set>            [--secs N] [--inputs FILE] [--mame BIN] [--check]   (T12)
            --check: run MAME twice; reference rejected (exit 1) unless both dumps are identical
  all modes: [--stage DIR] [--outdir DIR]   (T13)
            --stage: MAME rompath holding <set>/ (default build/<set>/mame, `make stage`)
            --outdir: output, cfg/nvram and MAME working dir (default build/<set>/trace)

Runs MAME headless on the staged set (build/<set>/mame, `make stage`; --stage) with
trace.lua, then post-processes into build/<set>/trace/ (--outdir):
  watch: <topic>.log (annotated accesses), summary on stdout
  cov:   cov.txt (fetch/read coverage vs. gen.py classification), summary on stdout
  ramdump: <inputs>.ram (per frame [frame u32 LE][machine.py RAMDUMP range]), T12

Watch file lines (T2):  <cpu> r|w|rw <start> [<end>] [=<value>]   [# comment]
                        after <frame>   (log only from this frame on, e.g. after boot tests)
<start>/<end> are hex or EQUATE_FILES names (e.g. TASKEN_STARFIELD).

Inputs file lines (T7; frames counted by the screen):
  press <frame> <frames> <port> <mask>
  every <period> <from> <to> <frames> <port> <mask>
  poke <frame> <cpu> <addr> <byte> [<byte> ...]   (T9: memory write at that frame)
  read <frame> <frames> <cpu> <addr> <and> <or> [<toggle>]
      (T11: reads of <addr> return ((data & and) | or), XOR <toggle> on every second read,
       for frames [frame, frame+frames); active lines apply in file order)
e.g. "press 300 5 IN1 0x10" (coin). Port tags and masks from the MAME driver. Machine from
MACHINE_DIR (machine.py: CPUS tags, chips).
"""
import bisect, glob, os, re, shutil, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "common"))
sys.path.insert(0, os.path.join(HERE, "..", "z80"))
import machine_loader, romset
m = machine_loader.load()


def equates():
    eq = {}
    for inc in m.EQUATE_FILES:
        for line in open(os.path.join(m.ROOT, inc)):
            mt = re.match(r"\s*([A-Za-z_]\w*)\s*=\s*(0x[0-9A-Fa-f]+)", line)
            if mt:
                eq[mt.group(1)] = int(mt.group(2), 16)
    return eq


def labels(setname, cpu):
    """[(addr, name)] sorted, from the linked listings build/<set>/<cpu>/*.rst."""
    out = []
    for p in [os.path.join(m.ROOT, "build", setname, cpu, x[1] + ".rst")
              for x in romset.modules(m, setname, cpu)]:   # current modules only (D51)
        if not os.path.exists(p):
            continue
        for line in open(p, errors="replace"):
            mt = re.match(r"^\s*([0-9A-F]{6})\s+\d+\s+([A-Za-z_]\w*):", line)
            if mt:
                out.append((int(mt.group(1), 16), mt.group(2)))
    return sorted(out)


class Names:
    def __init__(self, setname):
        self.lab = {c: labels(setname, c) for c in m.CPUS}
        self.keys = {c: [a for a, _ in v] for c, v in self.lab.items()}
        self.ram = {v: k for k, v in equates().items() if v >= 0x100}

    def code(self, cpu, a):
        i = bisect.bisect_right(self.keys[cpu], a) - 1
        if i < 0:
            return "%04x" % a
        base, name = self.lab[cpu][i]
        return "%04x %s%s" % (a, name, "+%d" % (a - base) if a != base else "")

    def data(self, a):
        return "%04x %s" % (a, self.ram[a]) if a in self.ram else "%04x" % a


def rom_range(cpu, setname):
    ch = m.chips(setname, cpu)
    return min(c[3] for c in ch), max(c[3] + c[4] - 1 for c in ch)


def addr_of(t):
    return int(t, 16) if t.lower().startswith("0x") else equates()[t]


def parse_watch(path):
    eq = equates()
    val = lambda t: int(t, 16) if t.lower().startswith("0x") else eq[t]

    class Watch(list):
        after = 0
    ws = Watch()
    for n, line in enumerate(open(path), 1):
        f = line.split("#", 1)[0].split()
        if not f:
            continue
        if f[0] == "after":
            ws.after = int(f[1], 0)
            continue
        try:
            cpu, rw = f[0], f[1]
            if cpu not in m.CPUS or rw not in ("r", "w", "rw"):
                raise ValueError("expected <cpu> r|w|rw")
            rest = f[2:]
            v = None
            if rest and rest[-1].startswith("="):
                v = int(rest.pop()[1:], 0)
            s = val(rest[0])
            e = val(rest[1]) if len(rest) > 1 else s
            ws.append((cpu, rw, s, e, v))
        except (ValueError, IndexError, KeyError) as x:
            sys.exit("%s:%d: %s: %s" % (path, n, x, line.rstrip()))
    return ws


def parse_inputs(path):
    ev = []
    for n, line in enumerate(open(path), 1):
        f = line.split("#", 1)[0].split()
        if not f:
            continue
        try:
            if f[0] == "press" and len(f) == 5:
                on, dur = int(f[1], 0), int(f[2], 0)
                ev.append((f[3], int(f[4], 0), on, on + dur))
            elif f[0] == "every" and len(f) == 7:
                per, a, b, dur = (int(x, 0) for x in f[1:5])
                ev += [(f[5], int(f[6], 0), t, t + dur) for t in range(a, b, per)]
            elif f[0] == "poke" and len(f) >= 5:
                if f[2] not in m.CPUS:
                    raise ValueError("unknown cpu " + f[2])
                ev.append(("poke", f[2], addr_of(f[3]), [int(x, 0) for x in f[4:]], int(f[1], 0)))
            elif f[0] == "read" and len(f) in (7, 8):
                if f[3] not in m.CPUS:
                    raise ValueError("unknown cpu " + f[3])
                on, dur = int(f[1], 0), int(f[2], 0)
                ev.append(("read", f[3], addr_of(f[4]), int(f[5], 0), int(f[6], 0),
                           int(f[7], 0) if len(f) == 8 else 0, on, on + dur))
            else:
                raise ValueError("expected press/every/poke/read")
        except ValueError as x:
            sys.exit("%s:%d: %s: %s" % (path, n, x, line.rstrip()))
    return ev


def run_mame(setname, mode, outdir, logpath, opts, watch=(), ram=""):
    cfgp = os.path.join(outdir, "config.lua")
    # Z80 CPUs, plus any CPU named by a watch / poke / read override (a non-Z80
    # CPU's chip addresses may lie outside its program space, dkong SPEC.md DK2)
    evs0 = parse_inputs(opts["inputs"]) if opts.get("inputs") else []
    named = {w[0] for w in watch} | {e[1] for e in evs0 if e[0] in ("poke", "read")}
    used = [c for c in m.CPUS if m.CPUS[c].get("isa", "z80") == "z80" or c in named]
    cpus = ",\n".join('  {name="%s", tag="%s", rom={0x%04x,0x%04x}}'
                      % ((c, ":" + m.CPUS[c]["tag"]) + rom_range(c, setname)) for c in used)
    ws = ",\n".join('  {cpu="%s", rw="%s", s=0x%04x, e=0x%04x, v=%s}'
                    % (c, rw, s, e, "nil" if v is None else "0x%02x" % v) for c, rw, s, e, v in watch)
    evs = parse_inputs(opts["inputs"]) if opts.get("inputs") else []
    ins = ",\n".join('  {port=":%s", mask=0x%02x, on=%d, off=%d}' % e for e in evs if e[0] not in ("poke", "read"))
    ovr = ",\n".join('  {cpu="%s", a=0x%04x, andm=0x%02x, orm=0x%02x, tog=0x%02x, on=%d, off=%d}' % e[1:]
                      for e in evs if e[0] == "read")
    pokes = ",\n".join('  {cpu="%s", a=0x%04x, d={%s}, at=%d}' % (c, a, ",".join("0x%02x" % b for b in d), fr)
                        for _, c, a, d, fr in (e for e in evs if e[0] == "poke"))
    with open(cfgp, "w") as f:
        f.write('return {\n after=%d, mode="%s", out="%s",%s\n cpus={\n%s\n },\n watch={\n%s\n },\n inputs={\n%s\n },\n pokes={\n%s\n },\n reads={\n%s\n }\n}\n'
                % (getattr(watch, "after", 0), mode, logpath, ram, cpus, ws, ins, pokes, ovr))
    stage = opts["stage"]
    if not os.path.isdir(stage):
        sys.exit("no staging dir %s: run make stage" % stage)
    cmd = [opts["mame"], setname, "-rompath", stage, "-noreadconfig",
           "-video", "none", "-sound", "none", "-nothrottle", "-skip_gameinfo",
           "-seconds_to_run", str(opts["secs"]),
           "-cfg_directory", os.path.join(outdir, "cfg"),
           "-nvram_directory", os.path.join(outdir, "nvram"),
           "-autoboot_script", os.path.join(HERE, "trace.lua")]
    if opts.get("inp"):
        inp = os.path.abspath(opts["inp"])
        cmd += ["-input_directory", os.path.dirname(inp), "-playback", os.path.basename(inp)]
    # T10: no state carried between runs (MAME saves toggled inputs and DIP state in cfg/)
    for d in ("cfg", "nvram"):
        shutil.rmtree(os.path.join(outdir, d), ignore_errors=True)
    env = dict(os.environ, TRACE_CONFIG=cfgp)
    print("run: %s" % " ".join(cmd), file=sys.stderr)
    # cwd = outdir: MAME's relative defaults (snap/, history/, sta/) stay in the trace dir
    r = subprocess.run(cmd, env=env, cwd=outdir, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if not os.path.exists(logpath):
        sys.exit("MAME produced no trace (exit %d):\n%s" % (r.returncode, r.stdout[-2000:]))


def do_watch(setname, path, opts, outdir):
    topic = os.path.splitext(os.path.basename(path))[0]
    raw = os.path.join(outdir, topic + ".raw")
    run_mame(setname, "watch", outdir, raw, opts, parse_watch(path))
    nm = Names(setname)
    groups = {}
    with open(os.path.join(outdir, topic + ".log"), "w") as log:
        for line in open(raw):
            if line.startswith("P "):       # T9 poke marker
                _, fr, addr, n = line.split()
                log.write("%6s POKE %s, %s bytes (altered run)\n" % (fr, nm.data(int(addr, 16)), n))
                print("note: poke at frame %s, %s (%s bytes); results describe the poked run" % (fr, nm.data(int(addr, 16)), n))
                continue
            if line.startswith("O "):       # T11 read override marker
                _, cpu, addr, n = line.split()
                log.write("     - READ OVERRIDE %s %s, %s rules (altered run)\n" % (cpu, nm.data(int(addr, 16)), n))
                print("note: read override %s %s (%s rules); results describe the altered run" % (cpu, nm.data(int(addr, 16)), n))
                continue
            _, fr, cpu, pc, kind, addr, data = line.split()
            fr, pc, addr = int(fr), int(pc, 16), int(addr, 16)
            log.write("%6d %s %-28s %s %-22s %s\n" % (fr, cpu, nm.code(cpu, pc), kind, nm.data(addr), data))
            k = (cpu, pc, kind, addr, data)
            g = groups.setdefault(k, [0, fr, fr])
            g[0] += 1
            g[2] = fr
    print("%s: %d distinct (cpu, pc, access, address, data); log %s"
          % (topic, len(groups), os.path.relpath(os.path.join(outdir, topic + ".log"), m.ROOT)))
    print("%-5s %-28s %-2s %-22s %-4s %7s %7s %7s" % ("cpu", "pc", "rw", "address", "data", "count", "first", "last"))
    for (cpu, pc, kind, addr, data), (n, f0, f1) in sorted(groups.items(), key=lambda kv: kv[1][1]):
        print("%-5s %-28s %-2s %-22s %-4s %7d %7d %7d" % (cpu, nm.code(cpu, pc), kind, nm.data(addr), data, n, f0, f1))
    return 0


def do_ramdump(setname, opts, outdir):
    """T12: per-frame RAM snapshots for the C port equivalence harness."""
    cpu, s, e = m.RAMDUMP
    name = os.path.splitext(os.path.basename(opts["inputs"]))[0] if opts.get("inputs") else "attract"
    path = os.path.join(outdir, name + ".ram")
    ram = '\n ram={cpu="%s", s=0x%04x, e=0x%04x},' % (cpu, s, e)
    run_mame(setname, "ramdump", outdir, path, opts, ram=ram)
    n = e - s + 1
    if opts.get("check"):
        # galaga SPEC-cport.md CO1: a reference run can diverge; require two identical runs
        first = path + ".run1"
        os.replace(path, first)
        run_mame(setname, "ramdump", outdir, path, opts, ram=ram)
        a, b = open(first, "rb").read(), open(path, "rb").read()
        if a != b:
            rec = n + 4
            fr = next((i // rec for i in range(0, min(len(a), len(b)), rec) if a[i:i + rec] != b[i:i + rec]),
                      min(len(a), len(b)) // rec)
            os.replace(path, path + ".run2")
            sys.exit("ramdump check failed: runs differ from frame %d; kept %s.run1 / .run2, no reference written"
                     % (fr, os.path.relpath(path, m.ROOT)))
        os.remove(first)
        print("check: two runs identical")
    size = os.path.getsize(path)
    if size % (n + 4):
        sys.exit("%s: size %d not a multiple of %d" % (path, size, n + 4))
    for line in open(path + ".txt"):
        if line.startswith(("P ", "O ")):
            print("note: altered run (%s)" % line.strip())
    print("%s: %d frames x 0x%04x bytes (%s 0x%04x-0x%04x)"
          % (os.path.relpath(path, m.ROOT), size // (n + 4), n, cpu, s, e))
    return 0


def ranges(addrs):
    out, s, p = [], None, None
    for a in sorted(addrs):
        if s is None:
            s = p = a
        elif a == p + 1:
            p = a
        else:
            out.append((s, p))
            s = p = a
    if s is not None:
        out.append((s, p))
    return out


def do_cov(setname, opts, outdir):
    import gen
    raw = os.path.join(outdir, "cov.raw")
    run_mame(setname, "cov", outdir, raw, opts)
    nm = Names(setname)
    fetch = {c: set() for c in m.CPUS}
    reads = {c: {} for c in m.CPUS}       # (addr, pc) -> count
    cand = {c: set() for c in m.CPUS}     # (addr, pc) within 4 bytes of pc
    for line in open(raw):
        f = line.split()
        if f[0] == "P":
            print("note: poke at frame %s (T9); coverage describes the poked run" % f[1])
            continue
        if f[0] == "O":
            print("note: read override %s %s (T11); coverage describes the altered run" % (f[1], f[2]))
            continue
        if f[0] == "X":
            cand[f[1]].add((int(f[2], 16), int(f[3], 16)))
        else:
            reads[f[1]][(int(f[2], 16), int(f[3], 16))] = int(f[4])
    rep, summ = [], []
    for cpu in m.CPUS:
        g = gen.Cpu(setname, cpu)
        g.run()
        cls = g.cls
        # T4: fetch if inside the instruction decoded at pc, else data read
        def span_end(pc):
            # CURPC can point past a DD/FD/CB/ED prefix: use the static
            # instruction covering pc, else decode at pc
            if g.mem[pc] in (0xDD, 0xFD) and gen.decode(g.mem, pc).mnem is None:
                # undocumented DD/FD xx (IXH/IXL forms): prefix + next opcode
                return pc + 1 + gen.decode(g.mem, pc + 1).size
            for h in (pc, pc - 1, pc - 2, pc - 3):
                if h in g.insn and h + g.insn[h].size > pc:
                    return h + g.insn[h].size
            return pc + gen.decode(g.mem, pc).size
        for a, pc in cand[cpu]:
            if a < span_end(pc):
                fetch[cpu].add(a)
            else:
                reads[cpu][(a, pc)] = reads[cpu].get((a, pc), 0) + 1
        code = lambda a: cls[a] in (gen.HEAD, gen.TAIL)
        lo, hi = rom_range(cpu, setname)
        x_bad = [a for a in fetch[cpu] if not code(a)]
        never = [a for a in range(lo, hi + 1) if code(a) and a not in fetch[cpu]]
        byp = {}
        for (a, pc), n in reads[cpu].items():
            byp.setdefault(pc, set()).add(a)
        # T6: a PC reading >= 90% of the CPU's ROM is a ROM sum loop; excluded
        sumpc = sorted(pc for pc, v in byp.items() if len(v) >= 0.9 * (hi - lo + 1))
        rd_code, rd_unk = {}, {}
        for pc, v in byp.items():
            if pc in sumpc:
                continue
            c_ = {a for a in v if code(a)}
            u_ = {a for a in v if cls[a] == gen.UNK}
            if c_:
                rd_code[pc] = c_
            if u_:
                rd_unk[pc] = u_
        ncode = sum(1 for a in range(lo, hi + 1) if code(a))
        summ.append("%s: executed %d of %d static code bytes; fetched non-code %d; code read as data by %d PCs; "
                    "unclassified read by %d PCs; ROM sum loops excluded: %s"
                    % (cpu, ncode - len(never), ncode, len(x_bad), len(rd_code), len(rd_unk),
                       ", ".join(nm.code(cpu, p) for p in sumpc) or "none"))
        rep.append("== %s" % cpu)
        rep.append("-- fetched but not classified code (gen.py data/unknown):")
        rep += ["   %s .. %04x" % (nm.code(cpu, s), e) for s, e in ranges(x_bad)]
        rep.append("-- code bytes read as data, by reading PC:")
        rep += ["   pc %-28s %s" % (nm.code(cpu, pc), " ".join("%04x-%04x" % r for r in ranges(v)))
                for pc, v in sorted(rd_code.items())]
        rep.append("-- unclassified bytes read as data, by reading PC:")
        rep += ["   pc %-28s %s" % (nm.code(cpu, pc), " ".join("%04x-%04x" % r for r in ranges(v)))
                for pc, v in sorted(rd_unk.items())]
        rep.append("-- static code never executed in this run:")
        rep += ["   %s .. %04x (%d)" % (nm.code(cpu, s), e, e - s + 1) for s, e in ranges(never)]
    path = os.path.join(outdir, "cov.txt")
    with open(path, "w") as f:
        f.write("\n".join(summ + [""] + rep) + "\n")
    print("\n".join(summ))
    print("report %s" % os.path.relpath(path, m.ROOT))
    return 0


def main(argv):
    if len(argv) < 2 or argv[0] not in ("watch", "cov", "ramdump"):
        sys.exit(__doc__)
    mode, setname = argv[0], argv[1]
    rest = argv[2:]
    opts = {"secs": 60, "mame": "mame"}
    pos = []
    it = iter(rest)
    for x in it:
        if x in ("--secs", "--inp", "--inputs", "--mame", "--stage", "--outdir"):
            opts[x[2:]] = next(it)
        elif x == "--check":
            opts["check"] = True
        else:
            pos.append(x)
    # T13: absolute paths; MAME runs with cwd = outdir
    opts["stage"] = os.path.abspath(opts.get("stage") or os.path.join(m.ROOT, "build", setname, "mame"))
    outdir = os.path.abspath(opts.get("outdir") or os.path.join(m.ROOT, "build", setname, "trace"))
    os.makedirs(outdir, exist_ok=True)
    if mode == "watch":
        if not pos:
            sys.exit(__doc__)
        return do_watch(setname, pos[0], opts, outdir)
    if mode == "ramdump":
        return do_ramdump(setname, opts, outdir)
    return do_cov(setname, opts, outdir)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
