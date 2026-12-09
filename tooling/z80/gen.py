#!/usr/bin/env python3
"""Bootstrap generator: ROM + hints -> ASxxxx source, one module per chip.

  gen.py <set> [--bytes] [cpu ...]  write src/<set>/<cpu>/<module>.s
  gen.py <set> --coverage [cpu]     print code/data/unknown byte counts

  --bytes  append opcode bytes to instruction comments ("; 0000 3e 10");
           default is address only ("; 0000")

Used during spec phases P1-P2 only (SPEC.md D6).
"""
import os, re, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "common"))
import machine_loader, romset
sets = machine_loader.load()
from z80dis import decode, Ref

ROOT = sets.ROOT

UNK, HEAD, TAIL, DATA = 0, 1, 2, 3

HW = {}  # value -> first equate name defined for it (addresses >= 0x100, no STACK_*)
EQU = {}  # name -> value, all equates (for hint 'addr')
STACKS = {}  # value -> STACK_* name (only for 'ld sp,#nn', galaga SPEC D31)
NO_AUTO = set(getattr(sets, "EQU_NO_AUTO", ()))  # equates never substituted by value (expression bases)
TILE_XY = getattr(sets, "tile_xy", None)          # hint 'txy': value -> coordinate expression (galaga SPEC D43)
for inc in sets.EQUATE_FILES:
    for line in open(os.path.join(ROOT, inc)):
        m = re.match(r"^\s*([A-Za-z_]\w*)\s*=\s*(0x[0-9A-Fa-f]+)", line)
        if m:
            v, nm = int(m.group(2), 16), m.group(1)
            EQU.setdefault(nm, v)
            if nm.startswith("STACK_"):
                STACKS.setdefault(v, nm)
            elif v >= 0x100 and nm not in NO_AUTO:  # addresses only, not small constants
                HW.setdefault(v, nm)
IO_RANGES = sets.IO_RANGES
RAM_RANGES = getattr(sets, "RAM_RANGES", [])
# RST vectors that dispatch through an inline jump table following the rst (dkong: 0x28)
RST_JTAB = set(getattr(sets, "RST_JTAB", ()))
# string terminator for hint 'str <addr> term' (dkong: 0x3F)
STR_TERM = getattr(sets, "STR_TERM", None)   # galaga SPEC D31

# Symbol files (galaga SPEC D23), e.g. src/inc/gfx.inc: SYMS name -> value;
# SHEETSYM sheet -> {value: name} from ";; <sheet> (region ..." sections;
# the ";; color sets" section gives sheets colorsets_<sheet> from each entry's
# "; <sheet>: ..." comment (hint dbsym, galaga SPEC O10).
SYMS, SHEETSYM = {}, {}
for inc in getattr(sets, "SYMBOL_FILES", []):
    sheet = None
    csets = False
    for line in open(os.path.join(ROOT, inc)):
        h = re.match(r"^;;\s+(\w+)\s+\(region", line)
        if h:
            sheet = h.group(1)
            continue
        if line.startswith(";;"):
            csets = "color sets" in line or (csets and not line.startswith(";;="))
            sheet = None if "color sets" in line else sheet
            continue
        m = re.match(r"^\s*([A-Za-z_]\w*)\s*=\s*(0x[0-9A-Fa-f]+)", line)
        if m:
            v = int(m.group(2), 16)
            SYMS[m.group(1)] = v
            if sheet:
                SHEETSYM.setdefault(sheet, {}).setdefault(v, m.group(1))
            elif csets:
                c = re.match(r"[^;]*;\s*(\w+):", line)
                if c:
                    SHEETSYM.setdefault("colorsets_" + c.group(1), {}).setdefault(v, m.group(1))
TEXT_SHEET = getattr(sets, "TEXT_SHEET", None)


def in_io(v):
    return any(a <= v < b for a, b in IO_RANGES)


def in_ram(v):
    return any(a <= v < b for a, b in RAM_RANGES)


class Hints:
    def __init__(self, path):
        self.code, self.labels, self.data = [], {}, []
        self.comments, self.eol, self.nofall = {}, {}, set()
        self.sym, self.dbsheet, self.strs = {}, {}, []
        self.sym16, self.recspec = {}, {}
        self.addr = {}             # hint 'addr': 16-bit operand name override
        self.txy = set()           # hint 'txy': tile RAM operand as coordinate expression (machine tile_xy)
        self.txy_ranges = []       # hint 'txy <a> <end>': data words in range (SPEC D43)
        self.refs = {}             # hint 'ref': operand as ROM label +/- offset (SPEC D33)
        self.num = set()           # hint 'num': 16-bit immediate kept numeric (galaga SPEC D47)
        self.irec = []             # hint 'irec': (lo, hi, prefix) index displacements as field equates (galaga SPEC D52)
        self.scripts = []          # (entry, kind) for hint 'script'
        if not os.path.exists(path):
            return
        for n, line in enumerate(open(path), 1):
            line = line.split("#", 1)[0].strip() if not line.lstrip().startswith(("comment", "eol")) else line.strip()
            if not line:
                continue
            f = line.split(None, 2)
            d = f[0]
            try:
                if d == "code":
                    self.code.append(int(f[1], 0))
                elif d == "label":
                    self.labels[int(f[1], 0)] = f[2].strip()
                elif d in ("byte", "word", "ptr", "jtab", "text", "ascii"):
                    a = int(f[1], 0)
                    e = f[2].split()[0]
                    b = None if e == "auto" else int(e, 0)
                    if b is None and d != "jtab":
                        raise ValueError("'auto' end only valid for jtab")
                    self.data.append((d, a, b))
                elif d == "comment":
                    self.comments.setdefault(int(f[1], 0), []).append(f[2] if len(f) > 2 else "")
                elif d == "eol":
                    self.eol[int(f[1], 0)] = f[2]
                elif d == "nofall":
                    self.nofall.add(int(f[1], 0))
                elif d == "sym":
                    name = f[2].split()[0]
                    for t in name.split("|"):
                        if t not in SYMS and t not in EQU and not re.fullmatch(r"0x[0-9a-fA-F]+", t):
                            raise ValueError("symbol %s not in SYMBOL_FILES or EQUATE_FILES" % t)
                    self.sym[int(f[1], 0)] = name
                elif d == "sym16":
                    parts = f[2].split()
                    lo = parts[0]
                    hi = parts[1] if len(parts) > 1 and not parts[1].startswith("#") else None
                    for nm in [lo] + ([hi] if hi and not hi.startswith("0x") else []):
                        if nm not in SYMS:
                            raise ValueError("symbol %s not in SYMBOL_FILES" % nm)
                    self.sym16[int(f[1], 0)] = (lo, hi)
                elif d == "rec":
                    a = int(f[1], 0)
                    e, spec = f[2].split()[:2]
                    fields = []
                    for fld in spec.split(","):
                        q = fld.split(":")
                        if q[0] in ("b", "w") and len(q) == 1:
                            fields.append((q[0], None, None))
                        elif q[0] == "s" and len(q) in (2, 3):
                            if q[1] not in SHEETSYM:
                                raise ValueError("no symbols for sheet %s" % q[1])
                            fields.append(("s", q[1], int(q[2], 0) if len(q) == 3 else 0xFF))
                        else:
                            raise ValueError("bad rec field %r" % fld)
                    size = sum(2 if t == "w" else 1 for t, _, _ in fields)
                    if (int(e, 0) - a + 1) % size:
                        raise ValueError("rec range not a multiple of record size %d" % size)
                    self.data.append(("rec", a, int(e, 0)))
                    self.recspec[a] = fields
                elif d == "txy":
                    if TILE_XY is None:
                        raise ValueError("txy: machine.py defines no tile_xy")
                    rest = f[2].split() if len(f) > 2 else []
                    if rest:
                        self.txy_ranges.append((int(f[1], 0), int(rest[0], 0)))
                    else:
                        self.txy.add(int(f[1], 0))
                elif d == "addr":
                    # NAME[+TERM...], TERM = number or equate (slot offsets, SPEC D31)
                    expr = f[2].split()[0]
                    terms = expr.split("+")
                    if not all(re.match(r"^((cpu[0-9]+:)?[A-Za-z_][A-Za-z0-9_]*|0x[0-9A-Fa-f]+|[0-9]+"
                                        r"|[0-9]+\*[A-Za-z_][A-Za-z0-9_]*)$", t)
                               for t in terms) or not re.match(r"^[A-Za-z_]", terms[0]):
                        raise ValueError("expected 'addr <addr> <equate>[+<offset>|+<equate>|+<n>*<equate>...]'")
                    for t in terms:
                        nm = t.split("*")[-1]
                        if re.match(r"^[A-Za-z_]", nm) and ":" not in nm and nm not in EQU:
                            raise ValueError("equate %s not in EQUATE_FILES" % nm)
                    self.addr[int(f[1], 0)] = expr
                elif d == "num":
                    self.num.add(int(f[1], 0))
                elif d == "irec":
                    rest = f[2].split() if len(f) > 2 else []
                    if len(rest) < 2 or not any(n.startswith(rest[1]) for n in EQU):
                        raise ValueError("expected 'irec <lo> <hi> <field equate prefix>'")
                    self.irec.append((int(f[1], 0), int(rest[0], 0), rest[1]))
                elif d == "module":
                    pass                   # read by romset.modules (galaga SPEC D51)
                elif d == "ref":
                    mt = re.match(r"^((?:cpu[0-9]+:)?[A-Za-z_][A-Za-z0-9_]*)(?:([+-])(0x[0-9A-Fa-f]+|[0-9]+))?$", f[2].split()[0])
                    if not mt:
                        raise ValueError("expected 'ref <addr> <label>[+|-<offset>]'")
                    off = int(mt.group(3), 0) * (-1 if mt.group(2) == "-" else 1) if mt.group(2) else 0
                    self.refs[int(f[1], 0)] = (mt.group(1), off)
                elif d == "script":
                    kind = f[2].split()[0]
                    if kind not in getattr(sets, "BYTECODE", {}):
                        raise ValueError("bytecode kind %s not in machine.py BYTECODE" % kind)
                    self.scripts.append((int(f[1], 0), kind))
                elif d == "dbsym":
                    a = int(f[1], 0)
                    e, sheet = f[2].split()[:2]
                    if sheet not in SHEETSYM:
                        raise ValueError("no symbols for sheet %s" % sheet)
                    self.data.append(("dbsym", a, int(e, 0)))
                    self.dbsheet[a] = sheet
                elif d == "str":
                    fmt = f[2].split()[0]
                    if fmt not in ("plain", "color", "term"):
                        raise ValueError("str format must be plain, color or term")
                    if fmt == "term" and STR_TERM is None:
                        raise ValueError("str term needs machine.py STR_TERM")
                    self.strs.append((int(f[1], 0), fmt))
                else:
                    raise ValueError("unknown directive")
            except (ValueError, IndexError) as e:
                sys.exit("%s:%d: %s: %s" % (path, n, e, line))


class Cpu:
    def __init__(self, setname, cpu, show_bytes=False, labelmap=None, show_addr=False):
        self.setname, self.cpu = setname, cpu
        # address (and opcode byte) comments only on request (galaga SPEC D32)
        self.show_addr = show_addr or show_bytes
        # --labelmap <set>: auto labels named by the address in <set> (SPEC D25)
        self.lmap = {}
        if labelmap:
            import align
            self.lmap = {b: a for a, b in align.amap(sets, labelmap, setname, cpu).items()}
        self.show_bytes = show_bytes   # opcode bytes in instruction comments
        self.chips = sets.chips(setname, cpu)
        self.mods = romset.modules(sets, setname, cpu)   # (chip, name, start, end), galaga SPEC D51
        self.mem = bytearray(0x10000)
        self.rom = bytearray(0x10000)  # 1 where ROM present
        for _, mod, romfile, base, size in self.chips:
            d = open(sets.ref_path(ROOT, setname, romfile), "rb").read()
            assert len(d) == size, romfile
            self.mem[base:base + size] = d
            self.rom[base:base + size] = b"\x01" * size
        self.hints = Hints(os.path.join(ROOT, "hints", setname, cpu + ".hints"))
        self.cls = bytearray(0x10000)
        self.dtype = {}            # addr -> (kind, start, end) for hinted data
        self.insn = {}
        self.labels = {}           # addr -> name
        self.label_kind = {}       # addr -> 'code'|'data'
        self.warn = []
        self.pending_jtab = []     # inline jump table starts after RST_JTAB vectors
        self.xref = {}             # target addr -> set of referencing addrs
        self.xhints = {}           # cpu -> Hints of another CPU (cross-CPU symbols, galaga SPEC D48)

    def module_of(self, a):
        for _, name, start, end in self.mods:
            if start <= a < end:
                return name
        return None

    def add_label(self, a, kind):
        if a not in self.labels:
            pre = "l" if kind == "code" else "d"
            if self.hints.labels.get(a):
                name = self.hints.labels[a]
            elif not self.lmap:
                name = "%s_%04x" % (pre, a)
            elif a in self.lmap:
                name = "%s_%04x" % (pre, self.lmap[a])
            else:
                name = "%s_%04x_b" % (pre, a)        # no counterpart in the labelmap set
            self.labels[a] = name
            self.label_kind[a] = kind

    def run(self):
        h = self.hints
        # checksum adjust byte of each chip is data (romset.csum_addr)
        self.csum = set()
        for chip in self.chips:
            ca = romset.csum_addr(sets, self.setname, chip)
            if ca is not None:
                self.csum.add(ca)
                self.mark_data("byte", ca, ca)
        # CPU without a Z80 decoder (machine.py CPUS "isa" other than "z80"): all
        # chip bytes are typed data, code hints are errors (dkong SPEC.md K3, K5)
        if sets.CPUS[self.cpu].get("isa", "z80") != "z80":
            if h.code:
                sys.exit("%s: code hints for CPU %s (isa %s)" % (self.setname, self.cpu, sets.CPUS[self.cpu]["isa"]))
            for chip in self.chips:
                self.mark_data("byte", chip[3], chip[3] + chip[4] - 1)
        # resolve "jtab <start> auto": entries continue up to the lowest
        # target that lies after the table start (table immediately precedes
        # its first handler), stopping at any non-ROM target.
        resolved = []
        for kind, a, b in h.data:
            if b is None:
                b = self.jtab_auto_end(a)
            resolved.append((kind, a, b))
        h.data = resolved
        # string records: [addr lo][addr hi][len][color if 'color'] chars;
        # 'term': [addr lo][addr hi] chars [STR_TERM] (dkong SPEC.md T-K7)
        self.strfmt = {}
        for a, fmt in h.strs:
            if fmt == "term":
                end = a + 2
                while self.mem[end] != STR_TERM:
                    end += 1
            else:
                end = a + (3 if fmt == "plain" else 4) + self.mem[a + 2] - 1
            h.data.append(("str", a, end))
            self.strfmt[a] = fmt
        for kind, a, b in h.data:
            self.mark_data(kind, a, b)
        self.walk_scripts()
        work = list(h.code)
        for kind, a, b in h.data:
            if kind in ("ptr", "jtab"):
                for p in range(a, b + 1, 2):
                    t = self.mem[p] | (self.mem[p + 1] << 8)
                    if self.rom[t]:
                        self.add_label(t, "code" if kind == "jtab" else "data")
                        if kind == "jtab":
                            work.append(t)
            self.add_label(a, "data")
        for a in h.code:
            self.add_label(a, "code")
        while work:
            self.trace(work.pop(), work)
            # inline jump tables after machine.py RST_JTAB vectors found by trace (dkong SPEC.md P2)
            while not work and self.pending_jtab:
                a = self.pending_jtab.pop(0)
                if self.cls[a] != UNK:
                    continue
                b = self.jtab_auto_end(a)
                if b < a:
                    self.warn.append("rst jump table at 0x%04x: no entries" % a)
                    continue
                self.mark_data("jtab", a, b)
                self.hints.data.append(("jtab", a, b))   # .globl / emission as for hint jtab
                self.add_label(a, "data")
                for q in range(a, b + 1, 2):
                    t = self.mem[q] | (self.mem[q + 1] << 8)
                    self.add_label(t, "code")
                    work.append(t)
        for a, name in h.labels.items():
            if a not in self.labels:
                self.labels[a] = name
                self.label_kind[a] = "data" if self.cls[a] in (DATA, UNK) else "code"
        # labels must sit on item boundaries
        for a in list(self.labels):
            if self.cls[a] == TAIL:
                self.warn.append("label %s at 0x%04x is inside an instruction; dropped" % (self.labels[a], a))
                del self.labels[a]

    def walk_scripts(self):
        """Hint 'script' (galaga SPEC D24): decode bytecode from entries,
        following goto fields; each instruction becomes a DATA item."""
        self.bcins = {}            # addr -> (kind, mnemonic, length, goto offset)
        work = list(self.hints.scripts)
        for a, kind in work:
            self.add_label(a, "data")
        # optional per-entry header: BYTECODE[kind]["header"] = (mnemonic or function(raw) -> text, length)
        for a, kind in list(work):
            hdr = sets.BYTECODE[kind].get("header")
            if hdr:
                mn, n = hdr
                for x in range(a, a + n):
                    if not self.rom[x] or self.cls[x] != UNK:
                        sys.exit("script %s at 0x%04x: header overlaps 0x%04x" % (kind, a, x))
                self.mark_data("bc", a, a + n - 1)
                self.bcins[a] = (kind, mn, n, None)
                work.remove((a, kind))
                work.append((a + n, kind))
        while work:
            a, kind = work.pop()
            bc = sets.BYTECODE[kind]
            while True:
                if a in self.bcins:
                    break
                op = self.mem[a]
                mn, n, go, cont = bc["cmds"].get(op, bc["default"])
                for x in range(a, a + n):
                    if not self.rom[x] or self.cls[x] != UNK:
                        sys.exit("script %s at 0x%04x: instruction overlaps 0x%04x (class %d)" % (kind, a, x, self.cls[x]))
                self.mark_data("bc", a, a + n - 1)
                self.bcins[a] = (kind, mn, n, go)
                if go is not None:
                    t = self.mem[a + go] | (self.mem[a + go + 1] << 8)
                    if not self.rom[t]:
                        sys.exit("script %s at 0x%04x: target 0x%04x outside ROM" % (kind, a, t))
                    self.add_label(t, "data")
                    work.append((t, kind))
                if not cont:
                    break
                a += n

    def mark_data(self, kind, a, b):
        for x in range(a, b + 1):
            if self.cls[x] in (HEAD, TAIL):
                self.warn.append("data hint 0x%04x-0x%04x overlaps code at 0x%04x" % (a, b, x))
            self.cls[x] = DATA
            self.dtype[x] = (kind, a, b)

    def jtab_auto_end(self, a):
        """Hint "jtab <start> auto" / RST_JTAB table: entries continue up to the lowest
        target that lies after the table start (table immediately precedes its first
        handler), stopping at any non-ROM target or an already classified byte."""
        limit, p = 0x10000, a
        while p + 1 < limit:
            t = self.mem[p] | (self.mem[p + 1] << 8)
            if not self.rom[t] or not self.rom[p + 1] or self.cls[p] != UNK or self.cls[p + 1] != UNK:
                break
            if p != a and self.pending_jtab is not None and p in self.labels:
                break                              # another item starts here (RST_JTAB tables)
            if t > a:
                limit = min(limit, t)
            p += 2
        b = p - 1
        self.warn.append("jtab 0x%04x auto -> 0x%04x (%d entries)" % (a, b, (b - a + 1) // 2))
        return b

    def trace(self, a, work):
        while True:
            if not self.rom[a]:
                return
            c = self.cls[a]
            if c == HEAD:
                return
            if c in (TAIL, DATA):
                self.warn.append("trace into %s at 0x%04x" % ("instruction tail" if c == TAIL else "data", a))
                return
            ins = decode(self.mem, a)
            for i in range(ins.size):
                if not self.rom[a + i] or self.cls[a + i] != UNK:
                    self.warn.append("instruction at 0x%04x overlaps 0x%04x" % (a, a + i))
                    return
            self.cls[a] = HEAD
            for i in range(1, ins.size):
                self.cls[a + i] = TAIL
            self.insn[a] = ins
            t = ins.target
            if t is not None:
                self.xref.setdefault(t, set()).add(a)
                if self.rom[t]:
                    self.add_label(t, "code")
                    work.append(t)
            for o in ins.ops:
                if isinstance(o, Ref) and o.kind == "mem" and self.rom[o.value]:
                    self.xref.setdefault(o.value, set()).add(a)
            if a in self.hints.nofall:
                return
            if ins.mnem == "rst" and t in RST_JTAB:
                self.pending_jtab.append(a + ins.size)   # inline table, no return
                return
            if ins.flow in ("next", "call") or ins.cond:
                a += ins.size
                continue
            return

    def finish_labels(self):
        # data labels for ROM memory operands that land on a data/unknown boundary
        for a, ins in self.insn.items():
            for o in ins.ops:
                if isinstance(o, Ref) and o.kind == "mem" and self.rom[o.value] \
                        and self.cls[o.value] in (DATA, UNK):
                    self.add_label(o.value, "data")

    def sym(self, ref, here):
        v = ref.value
        if ref.kind in ("jump", "call", "rel"):
            if self.rom[v] and v in self.labels:
                return self.labels[v]
            if in_io(v) and v in HW:
                return HW[v]
            return None
        if ref.kind == "mem":
            if self.rom[v] and v in self.labels:
                return self.labels[v]
            if v in HW:
                return HW[v]
            return None
        # imm16: only named hint labels, data labels, or I/O equates; a value
        # below 0x100 is not a code label (counts/offsets equal to rst vectors)
        if self.rom[v] and v in self.labels and (self.label_kind.get(v) == "data"
                                                 or (v in self.hints.labels and v >= 0x100)):
            return self.labels[v]
        if (in_io(v) or in_ram(v)) and v in HW:
            return HW[v]
        return None

    # ---------------------------------------------------------------- emit
    def emit(self, outdir):
        os.makedirs(outdir, exist_ok=True)
        # symbol references per module for .globl
        refs = {x[1]: set() for x in self.mods}
        for a, ins in self.insn.items():
            m = self.module_of(a)
            for o in ins.ops:
                if isinstance(o, Ref) and not (o.kind == "imm16" and a in self.hints.num):
                    s = self.sym(o, a)
                    if s and self.rom[o.value] and self.module_of(o.value) != m:
                        refs[m].add(o.value)
        xnames = {x[1]: set() for x in self.mods}   # cross-CPU symbols per module (D48)
        for a in self.hints.refs:
            la, _, expr = self.ref_target(a)
            if la is None:
                xnames[self.module_of(a)].add(re.split(r"[+-]", expr)[0])
            elif self.module_of(la) != self.module_of(a):
                refs[self.module_of(a)].add(la)
        for a, expr in self.hints.addr.items():
            if ":" in expr and self.rom[a]:
                xnames[self.module_of(a)].update(self.eval_terms(expr)[2])
        for kind, a, b in self.hints.data:
            if kind in ("ptr", "jtab"):
                m = self.module_of(a)
                for p in range(a, b + 1, 2):
                    t = self.mem[p] | (self.mem[p + 1] << 8)
                    if self.rom[t] and t in self.labels and self.module_of(t) != m:
                        refs[m].add(t)
        exported = {}
        for m, targets in refs.items():
            for t in targets:
                exported.setdefault(self.module_of(t), set()).add(t)
        for (_, chipmod, romfile, _, _), mod, start, end in self.mods:
            path = os.path.join(outdir, mod + ".s")
            with open(path, "w") as f:
                self.emit_chip(f, mod, romfile, start, end - start,
                               sorted(refs[mod] | exported.get(mod, set())), sorted(xnames[mod]), chipmod)
            print("wrote %s" % os.path.relpath(path, ROOT))

    def emit_chip(self, f, mod, romfile, base, size, globls, xnames=(), area=None):
        """One source module: address range base..base+size-1 of a chip; area =
        chip module name (all modules of a chip share its area, galaga SPEC D51)."""
        W = f.write
        W(";;=============================================================================\n")
        W(";; %s  %s (%s)  %s  0x%04x-0x%04x\n" % (self.setname, self.cpu,
          sets.CPUS[self.cpu]["tag"], romfile, base, base + size - 1))
        W(";; Generated by tooling/z80/gen.py from ROM + hints/%s/%s.hints\n" % (self.setname, self.cpu))
        W(";;=============================================================================\n")
        W("\t.module\t%s\n\t.z80\n%s\n\n" % (mod, sets.MODULE_INCLUDE))
        for t in globls:
            W("\t.globl\t%s\n" % self.labels[t])
        for nm in xnames:
            W("\t.globl\t%s\n" % nm)
        W("\n\t.area\t%s\t(REL,CON)\n\n" % (area or mod).upper())
        a, end = base, base + size
        while a < end:
            for c in self.hints.comments.get(a, []):
                W(";; %s\n" % c)
            if a in self.labels:
                W("%s:\n" % self.labels[a])
            c = self.cls[a]
            if c == HEAD:
                ins = self.insn[a]
                raw = self.mem[a:a + ins.size]
                if ins.mnem is not None:
                    line = "\t%s" % self.ins_text(ins)
                    if a in self.hints.sym:
                        line = self.subst_imm8(line, ins, self.hints.sym[a])
                    if a in self.hints.sym16:
                        line = self.subst_imm16(line, ins, *self.hints.sym16[a])
                else:
                    line = "\t.db\t%s" % ",".join("0x%02x" % x for x in raw)
                    note = ins.note or "undecodable/undocumented"
                    self.hints.eol.setdefault(a, note)
                W(self.out(line, a, self.hints.eol.get(a, ""), raw if ins.mnem is not None else None))
                a += ins.size
                continue
            # data run: up to next label/code/type boundary
            kind = self.dtype[a][0] if c == DATA else "byte"
            if kind == "str" and a == self.dtype[a][1]:
                a = self.emit_str(W, a, self.dtype[a][2])
                continue
            if kind == "bc" and a in self.bcins:
                a = self.emit_bc(W, a)
                continue
            if kind == "ascii" and a == self.dtype[a][1]:
                a = self.emit_ascii(W, a, self.dtype[a][2])
                continue
            if kind == "rec" and a == self.dtype[a][1]:
                a = self.emit_rec(W, a, self.dtype[a][2])
                continue
            if kind in ("word", "ptr", "jtab") and a + 1 < end and self.cls[a + 1] == DATA \
                    and self.dtype.get(a + 1, (None,))[0] == kind and (a + 1) not in self.labels:
                v = self.mem[a] | (self.mem[a + 1] << 8)
                if kind in ("ptr", "jtab") and v in self.labels and self.rom[v]:
                    sv = self.labels[v]
                else:
                    sv = self.data_word(a, v)
                W(self.out("\t.dw\t%s" % sv, a, self.hints.eol.get(a, "")))
                a += 2
                continue
            n = 1
            while n < 8 and a + n < end and (a + n) not in self.labels \
                    and (a + n) not in self.hints.comments and (a + n) not in self.hints.eol \
                    and self.cls[a + n] == c and (c != DATA or self.dtype[a + n] == self.dtype[a]):
                n += 1
            raw = self.mem[a:a + n]
            tag = "" if c == DATA else ("unused (0xFF)" if all(x == 0xFF for x in raw) else "?")
            if a in self.csum and n == 1:
                tag = "checksum" if a == end - 1 else "checksum adjust"
            names = {}
            if c == DATA and kind == "dbsym":
                names = SHEETSYM[self.hints.dbsheet[self.dtype[a][1]]]
            elif c == DATA and kind == "text" and TEXT_SHEET:
                names = SHEETSYM.get(TEXT_SHEET, {})
            W(self.out("\t.db\t%s" % ",".join(names.get(x, "0x%02x" % x) for x in raw), a,
                       "  ".join(t for t in (tag, self.hints.eol.get(a, "")) if t)))
            a += n

    def out(self, text, a, note="", raw=None, col=40):
        """Source line with comment: address/bytes only with --addr/--bytes,
        then the descriptive note; no comment when both are empty."""
        parts = []
        if self.show_addr:
            parts.append("%04x" % a + ((" " + bytes(raw).hex(" ")) if self.show_bytes and raw else ""))
        if note:
            parts.append(note)
        return (self.pad(text, col) + "; " + "  ".join(parts) + "\n") if parts else text + "\n"

    def subst_imm8(self, line, ins, name):
        """Replace the 8-bit immediate equal to SYMS[name] (hint 'sym'); name may be
        '|'-joined terms (symbols or hex literals), value = OR of the terms."""
        v = 0
        for t in name.split("|"):
            v |= SYMS[t] if t in SYMS else EQU[t] if t in EQU else int(t, 16)
        if "|" in name:
            name = "(" + name + ")"
        imm = "#0x%02x" % v
        hits = [o for o in ins.ops if isinstance(o, str) and o == imm]
        if len(hits) != 1:
            sys.exit("sym 0x%04x %s: instruction '%s' has no unique immediate %s"
                     % (ins.addr, name, line.strip(), imm))
        head, sep, tail = line.rpartition(imm)
        return head + "#" + name + tail

    GLYPH = {"SPACE": " ", "EXCLAIM": "!", "DASH": "-", "PERIOD": ".", "PERCENT": "%",
             "COPYRIGHT": "(c)"}

    def glyph(self, name):
        """Comment text for a char symbol CHR_<x>; '?' if unknown."""
        if not name or not name.startswith("CHR_"):
            return "?"
        t = name[4:]
        return t if len(t) == 1 else self.GLYPH.get(t, "?")

    def subst_imm16(self, line, ins, lo, hi):
        """Hint 'sym16': 16-bit immediate as #(HI<<8)|LO, values checked."""
        refs = [o for o in ins.ops if isinstance(o, Ref) and o.kind == "imm16"]
        if len(refs) != 1:
            sys.exit("sym16 0x%04x: instruction '%s' has no unique 16-bit immediate" % (ins.addr, line.strip()))
        v = refs[0].value
        hv = (v >> 8) if hi is None else (int(hi, 16) if hi.startswith("0x") else SYMS[hi])
        hs = "0x%02x" % (v >> 8) if hi is None else hi
        if SYMS[lo] != (v & 0xFF) or hv != (v >> 8):
            sys.exit("sym16 0x%04x %s %s: value 0x%04x does not match" % (ins.addr, lo, hi or "", v))
        imm = "#0x%04x" % v
        if imm not in line:
            sys.exit("sym16 0x%04x: operand %s not found in '%s'" % (ins.addr, imm, line.strip()))
        return line.replace(imm, "#(%s<<8)|%s" % (hs, lo), 1)

    def emit_ascii(self, W, a, end):
        """Hint 'ascii': printable ASCII as .ascii "..." (32 chars per line)."""
        raw = self.mem[a:end + 1]
        bad = [i for i, v in enumerate(raw) if not 0x20 <= v < 0x7F or v in (0x22, 0x5C)]
        if bad:
            sys.exit("ascii 0x%04x-0x%04x: byte 0x%02x at 0x%04x not printable/quotable"
                     % (a, end, raw[bad[0]], a + bad[0]))
        for i in range(0, len(raw), 32):
            W(self.out('\t.ascii\t"%s"' % raw[i:i + 32].decode("ascii"), a + i, col=48))
        return end + 1

    def emit_bc(self, W, a):
        """One bytecode instruction (hint 'script'); returns next address."""
        kind, mn, n, go = self.bcins[a]
        raw = self.mem[a:a + n]
        desc = sets.BYTECODE[kind].get("describe")
        if callable(mn):                   # header text from the header bytes (machine.py BYTECODE)
            mn = mn(bytes(raw))
        elif desc and mn in (sets.BYTECODE[kind]["default"][0], "demo"):
            mn = desc(bytes(raw))
        parts = []
        if go is None:
            parts.append(("db", list(raw)))
        else:
            parts.append(("db", list(raw[:go])))
            t = raw[go] | (raw[go + 1] << 8)
            parts.append(("dw", [self.labels.get(t, "0x%04x" % t)]))
            if go + 2 < n:
                parts.append(("db", list(raw[go + 2:])))
        first = True
        for d, vals in parts:
            if not vals:
                continue
            txt = "\t.%s\t%s" % (d, ",".join(v if isinstance(v, str) else "0x%02x" % v for v in vals))
            W(self.out(txt, a, mn) if first else txt + "\n")
            first = False
        return a + n

    def emit_rec(self, W, a, end):
        """Hint 'rec': fixed-size records, one line each; returns next address."""
        fields = self.hints.recspec[a]
        while a <= end:
            out, p = [], a
            for t, sheet, mask in fields:
                if t == "w":
                    out.append(("w", self.data_word(p, self.mem[p] | (self.mem[p + 1] << 8))))
                    p += 2
                    continue
                v = self.mem[p]
                p += 1
                if t == "s":
                    base, rest = v & mask, v & ~mask & 0xFF
                    nm = SHEETSYM[sheet].get(base)
                    out.append(("b", (nm + ("|0x%02x" % rest if rest else "")) if nm else "0x%02x" % v))
                else:
                    out.append(("b", "0x%02x" % v))
            # one directive per run of same width
            parts, q = [], 0
            while q < len(out):
                r = q
                while r < len(out) and out[r][0] == out[q][0]:
                    r += 1
                parts.append("\t.%s\t%s" % ("dw" if out[q][0] == "w" else "db", ",".join(x[1] for x in out[q:r])))
                q = r
            for i, txt in enumerate(parts):
                W(self.out(txt, a, self.hints.eol.get(a, "")) if i == 0 else txt + "\n")
            a = p
        return a

    def tile_expr(self, v, what):
        """tile_xy(v) checked against v; None outside tile RAM (SPEC D43)."""
        expr = TILE_XY(v) if TILE_XY else None
        if expr is None:
            return None
        t = eval(re.sub(r"(?<![0-9A-Za-z_])[A-Za-z_]\w*", lambda mm: str(EQU[mm.group(0)]), expr),
                 {"__builtins__": {}})
        if t != v:
            sys.exit("%s: %s = 0x%04x, value 0x%04x" % (what, expr, t, v))
        return expr

    def data_word(self, a, v):
        """Text of a data word at a with value v: hint 'addr', 'txy' range, else hex (SPEC D43)."""
        if a in self.hints.addr:
            t, text, _ = self.eval_terms(self.hints.addr[a])
            if t != v:
                sys.exit("addr 0x%04x %s: 0x%04x, data word 0x%04x" % (a, self.hints.addr[a], t, v))
            return text
        if any(s <= a <= e for s, e in self.hints.txy_ranges):
            expr = self.tile_expr(v, "txy data 0x%04x" % a)
            if expr is not None:
                return expr
        return "0x%04x" % v

    def emit_str(self, W, a, end):
        """String record (hint 'str'); returns next address."""
        fmt = self.strfmt[a]
        n = self.mem[a + 2]
        hdr = {"plain": 3, "color": 4, "term": 2}[fmt]
        dst = self.mem[a] | (self.mem[a + 1] << 8)
        W(self.out("\t.dw\t%s" % (self.tile_expr(dst, "str 0x%04x" % a) or "0x%04x" % dst), a, "tilemap address"))
        if fmt == "term":
            pass
        elif fmt == "plain":
            W(self.out("\t.db\t%d" % n, a + 2, "length"))
        else:
            W(self.out("\t.db\t%d,0x%02x" % (n, self.mem[a + 3]), a + 2, "length, color set"))
        names = SHEETSYM.get(TEXT_SHEET, {})
        chars = self.mem[a + hdr:end + (0 if fmt == "term" else 1)]
        txt = "".join(self.glyph(names.get(x)) for x in chars)
        for i in range(0, len(chars), 8):
            part = chars[i:i + 8]
            W(self.out("\t.db\t%s" % ",".join(names.get(x, "0x%02x" % x) for x in part), a + hdr + i,
                       ("\"%s\"" % txt) if i == 0 else "", col=72))
        if fmt == "term":
            W(self.out("\t.db\t0x%02x" % STR_TERM, end, "end"))
        return end + 1

    def ins_text(self, ins):
        txt = ins.text(lambda v, _ins=ins: self._symfor(_ins, v))
        for lo, hi, pre in self.hints.irec:
            if lo <= ins.addr <= hi:
                txt = re.sub(r"\((i[xy])\+(\d+)\)", lambda m: "(%s+%s)" % (m.group(1), self.field(pre, int(m.group(2)), ins.addr)), txt)
        return txt

    @staticmethod
    def field(pre, d, a):
        """Hint 'irec': the unique equate <pre>* with value d (galaga SPEC D52)."""
        nm = [n for n, v in EQU.items() if n.startswith(pre) and v == d]
        if not nm:                         # high byte of a word field: <field>+1
            nm = [n + "+1" for n, v in EQU.items() if n.startswith(pre) and v == d - 1]
        if len(nm) != 1:
            sys.exit("irec 0x%04x: %d equates %s* with value %d" % (a, len(nm), pre, d))
        return nm[0]

    def xsym(self, term):
        """'cpu<N>:<label>' -> (address in CPU N, emitted symbol c<N>_<label>) (galaga SPEC D48)."""
        cpu, name = term.split(":")
        if cpu == self.cpu or cpu not in sets.CPUS:
            sys.exit("%s: not another CPU of this machine" % term)
        if cpu not in self.xhints:
            self.xhints[cpu] = Hints(os.path.join(ROOT, "hints", self.setname, cpu + ".hints"))
        la = [x for x, n in self.xhints[cpu].labels.items() if n == name]
        if len(la) != 1:
            sys.exit("%s: no unique hint label %s in %s" % (term, name, cpu))
        return la[0], "c%s_%s" % (cpu[3:], name)

    def eval_terms(self, expr):
        """Hint 'addr' expression -> (value, emitted text, cross-CPU symbols)."""
        v, out, xs = 0, [], []
        for t in expr.split("+"):
            if ":" in t:
                x, nm = self.xsym(t)
                v, out = v + x, out + [nm]
                xs.append(nm)
            elif "*" in t:                 # <n>*<equate> (record index, galaga SPEC D52)
                n, nm = t.split("*")
                v, out = v + int(n, 0) * EQU[nm], out + [t]
            else:
                v, out = v + (EQU[t] if t in EQU else int(t, 0)), out + [t]
        return v, "+".join(out), xs

    def ref_target(self, a):
        """Hint 'ref' at instruction a -> (label address or None if cross-CPU, value, expression text)."""
        name, off = self.hints.refs[a]
        if ":" in name:
            x, nm = self.xsym(name)
            return None, x + off, nm + ("%+d" % off if off else "")
        la = [x for x, n in self.hints.labels.items() if n == name]
        if len(la) != 1:
            sys.exit("ref 0x%04x %s: no unique hint label %s" % (a, name, name))
        expr = name + ("%+d" % off if off else "")
        return la[0], la[0] + off, expr

    def _symfor(self, ins, v):
        if ins.addr in self.hints.num:
            if not any(isinstance(o, Ref) and o.kind == "imm16" for o in ins.ops):
                sys.exit("num 0x%04x: instruction has no 16-bit immediate" % ins.addr)
            if any(isinstance(o, Ref) and o.kind == "imm16" and o.value == v for o in ins.ops):
                return None
        if ins.addr in self.hints.refs:
            _, t, expr = self.ref_target(ins.addr)
            if t == v:
                return expr
            if not any(isinstance(o, Ref) and o.value == t for o in ins.ops):
                sys.exit("ref 0x%04x %s: value 0x%04x not an operand of this instruction"
                         % (ins.addr, expr, t))
        if ins.addr in self.hints.txy:
            expr = self.tile_expr(v, "txy 0x%04x" % ins.addr)
            if expr is not None:
                return expr
            if not any(isinstance(o, Ref) and TILE_XY(o.value) for o in ins.ops):
                sys.exit("txy 0x%04x: no tile RAM operand" % ins.addr)
        if ins.addr in self.hints.addr:
            expr = self.hints.addr[ins.addr]
            t, text, _ = self.eval_terms(expr)
            if t == v:
                return text
            if not any(isinstance(o, Ref) and o.value == t for o in ins.ops):
                sys.exit("addr 0x%04x %s: value 0x%04x not an operand of this instruction"
                         % (ins.addr, expr, t))
        if ins.mnem == "ld" and ins.ops and ins.ops[0] == "sp":
            return STACKS.get(v)
        for o in ins.ops:
            if isinstance(o, Ref) and o.value == v:
                return self.sym(o, ins.addr)
        return None

    @staticmethod
    def pad(s, col=40):
        n = len(s.expandtabs(8))
        return s + "\t" * max(1, (col - n + 7) // 8)

    def coverage(self):
        out = []
        for _, mod, romfile, base, size in self.chips:
            cnt = [0, 0, 0, 0]
            for x in range(base, base + size):
                cnt[self.cls[x]] += 1
            unk = []
            x = base
            while x < base + size:
                if self.cls[x] == UNK:
                    y = x
                    while y < base + size and self.cls[y] == UNK:
                        y += 1
                    unk.append((x, y - 1))
                    x = y
                else:
                    x += 1
            out.append("%-6s %-10s code %5d  data %5d  unknown %5d  (%d ranges)" % (
                self.cpu, romfile, cnt[HEAD] + cnt[TAIL], cnt[DATA], cnt[UNK], len(unk)))
            for s, e in unk:
                out.append("        unknown 0x%04x-0x%04x (%d)" % (s, e, e - s + 1))
        return out


def main(argv):
    if not argv:
        sys.exit(__doc__)
    setname = argv[0]
    cov = "--coverage" in argv
    show_bytes = "--bytes" in argv
    show_addr = "--addr" in argv
    opt = {}
    rest = []
    it = iter(argv[1:])
    for x in it:
        if x in ("--labelmap", "--out"):
            opt[x] = next(it)
        elif not x.startswith("--"):
            rest.append(x)
    cpus = rest or list(sets.CPUS)
    rc = 0
    for cpu in cpus:
        c = Cpu(setname, cpu, show_bytes=show_bytes, labelmap=opt.get("--labelmap"), show_addr=show_addr)
        c.run()
        c.finish_labels()
        for w in c.warn:
            print("WARN %s: %s" % (cpu, w), file=sys.stderr)
        if cov:
            print("\n".join(c.coverage()))
        else:
            out = opt.get("--out", os.path.join(ROOT, "src", setname))
            c.emit(os.path.join(out if os.path.isabs(out) else os.path.join(ROOT, out), cpu))
    return rc


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
