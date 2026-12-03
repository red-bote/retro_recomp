#!/usr/bin/env python3
"""P4 RAM map aid: raw (unnamed) RAM address references in src/shared.

  ramrefs.py <start> <end> [--page]

Scans src/shared/<cpu>/*.s of the machine in MACHINE_DIR (default cwd) for numeric
operands in [start, end] that are not yet equates:
  (0xNNNN)   memory operand: access w if it is the destination of ld, else r
  #0xNNNN    16-bit immediate: access a (address taken, e.g. ld hl,#0x92a8)
Each reference is attributed to the nearest preceding named label (labels l_/d_ are
skipped; an auto label after data is appended as named/l_xxxx) and tagged with the
REVB branch when inside .if REVB / .else.
--page also lists page-base loads (ld h|d|b,#<start>>8), which reach this region through
base + offset and are not visible as full addresses (SPEC.md D31).
Static view only: indexed and computed accesses need traces.
"""
import collections, glob, os, re, sys
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "common"))
import machine_loader
m = machine_loader.load()

LABEL = re.compile(r"^([A-Za-z_][A-Za-z0-9_]*):")
MEM = re.compile(r"\(0x([0-9a-fA-F]{4})\)")
IMM = re.compile(r"#0x([0-9a-fA-F]{4})\b")


def scan(lo, hi, page):
    refs = collections.defaultdict(list)       # addr -> [(cpu, module, routine, kind, rev, line)]
    bases = collections.defaultdict(list)      # (cpu, module, routine) -> [line]
    for path in sorted(glob.glob(os.path.join(m.ROOT, "src", "shared", "*", "*.s"))):
        cpu = os.path.basename(os.path.dirname(path))
        mod = os.path.splitext(os.path.basename(path))[0]
        routine, rev = "?", ""
        named, local, after_data = "", "", False
        for n, raw in enumerate(open(path), 1):
            code = raw.split(";", 1)[0].rstrip()
            lm = LABEL.match(code)
            if lm:
                lab = lm.group(1)
                if not re.match(r"[ld]_[0-9a-f]+$", lab):
                    named, local = lab, ""
                elif after_data or not named:
                    local = lab                # code after data: show the auto label as well
                after_data = False
                routine = named + ("/" + local if local else "")
            if code.strip().startswith((".db", ".dw")):
                after_data = True
            s = code.strip()
            if s.startswith(".if"):
                rev = "REVB" if "REVB" in s else rev
                continue
            if s.startswith(".else"):
                rev = "!REVB" if rev == "REVB" else rev
                continue
            if s.startswith(".endif"):
                rev = ""
                continue
            parts = s.split(None, 1)
            if len(parts) < 2:
                continue
            mnem, ops = parts[0], parts[1]
            for mo in MEM.finditer(ops):
                a = int(mo.group(1), 16)
                if lo <= a <= hi:
                    kind = "w" if (mnem == "ld" and ops.startswith("(")) else "r"
                    refs[a].append((cpu, mod, routine, kind, rev, n))
            for mo in IMM.finditer(ops):
                a = int(mo.group(1), 16)
                if lo <= a <= hi:
                    refs[a].append((cpu, mod, routine, "a", rev, n))
            if page and mnem == "ld" and re.match(r"[hdb],#0x%02x$" % (lo >> 8), ops.replace(" ", "")):
                bases[(cpu, mod, routine)].append(n)
    return refs, bases


def main(argv):
    lo, hi = int(argv[0], 0), int(argv[1], 0)
    refs, bases = scan(lo, hi, "--page" in argv)
    print("raw RAM references 0x%04X-0x%04X: %d addresses, %d sites"
          % (lo, hi, len(refs), sum(len(v) for v in refs.values())))
    for a in sorted(refs):
        v = refs[a]
        kinds = collections.Counter(k for _, _, _, k, _, _ in v)
        cpus = sorted({c for c, _, _, _, _, _ in v})
        print("\n0x%04X  r%d w%d a%d  %s" % (a, kinds["r"], kinds["w"], kinds["a"], ",".join(cpus)))
        seen = collections.OrderedDict()
        for c, mod, rt, k, rev, n in v:
            seen.setdefault((c, mod, rt, rev), []).append("%s:%d" % (k, n))
        for (c, mod, rt, rev), sites in seen.items():
            print("    %-5s %-6s %-28s %s%s" % (c, mod, rt, " ".join(sites), " [%s]" % rev if rev else ""))
    if bases:
        print("\npage-base loads (ld h|d|b,#0x%02X): base + offset accesses not listed above" % (lo >> 8))
        for (c, mod, rt), ns in sorted(bases.items()):
            print("    %-5s %-6s %-28s lines %s" % (c, mod, rt, " ".join(map(str, ns))))


if __name__ == "__main__":
    main(sys.argv[1:])
