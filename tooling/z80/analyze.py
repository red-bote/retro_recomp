#!/usr/bin/env python3
"""P2 analysis aid: lists items that need hints.

  analyze.py <set> <cpu> [--ctx N]

Sections:
  INDIRECT  jp (hl)/(ix)/(iy) sites with preceding instructions
  TABLEREF  16-bit immediates / memory operands pointing into unknown ROM
  UNKNOWN   unclassified ranges, with first bytes and a trial decode
"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gen
from z80dis import decode, Ref


def main(argv):
    setname, cpu = argv[0], argv[1]
    ctx = int(argv[argv.index("--ctx") + 1]) if "--ctx" in argv else 8
    c = gen.Cpu(setname, cpu)
    c.run()
    c.finish_labels()
    if "--list" in argv:
        # analyze.py <set> <cpu> --list <start> <end>: current classification
        i = argv.index("--list")
        a, e = int(argv[i + 1], 0), int(argv[i + 2], 0)
        while a <= e:
            lab = c.labels.get(a)
            if lab:
                print("%s:" % lab)
            if c.cls[a] == gen.HEAD:
                ins = c.insn[a]
                print("   %04x  %-12s %s" % (a, c.mem[a:a + ins.size].hex(" "), c.ins_text(ins) if ins.mnem else ".db"))
                a += ins.size
            else:
                tag = "data" if c.cls[a] == gen.DATA else "?"
                print("   %04x  %02x           %s" % (a, c.mem[a], tag))
                a += 1
        return
    addrs = sorted(c.insn)
    idx = {a: i for i, a in enumerate(addrs)}
    print("== INDIRECT")
    for a in addrs:
        ins = c.insn[a]
        if ins.flow == "stop":
            callers = sorted(c.xref.get(a, ()))
            print("-- 0x%04x  callers: %s" % (a, " ".join("0x%04x" % x for x in callers) or "-"))
            for b in addrs[max(0, idx[a] - ctx):idx[a] + 1]:
                print("   %04x  %s" % (b, c.insn[b].text()))
    print("== TABLEREF")
    for a in addrs:
        for o in c.insn[a].ops:
            if isinstance(o, Ref) and o.kind in ("imm16", "mem") and c.rom[o.value] \
                    and c.cls[o.value] == gen.UNK:
                print("   %04x  %-28s -> 0x%04x unknown" % (a, c.insn[a].text(), o.value))
    print("== UNKNOWN")
    for line in c.coverage():
        if "unknown 0x" in line:
            s = int(line.split("unknown ")[1].split("-")[0], 16)
            e = int(line.split("-0x")[1].split()[0], 16)
            raw = c.mem[s:min(e + 1, s + 12)].hex(" ")
            trial = []
            x = s
            for _ in range(3):
                if x > e:
                    break
                ins = decode(c.mem, x)
                trial.append(ins.text() or ".db?")
                x += ins.size
            print("%s  [%s]  %s" % (line.strip(), raw, " | ".join(trial)))
    for w in c.warn:
        print("WARN", w)


if __name__ == "__main__":
    main(sys.argv[1:])
