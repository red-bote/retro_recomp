#!/usr/bin/env python3
"""Decoder self-test: decode every opcode form, assemble with asez80,
compare bytes. Exit 1 on any mismatch."""
import os, subprocess, sys, tempfile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from z80dis import decode

ASEZ80 = os.environ.get("ASEZ80", "/usr/local/bin/asez80")
TAIL = [0x34, 0x12, 0x56, 0x78]

seqs = []
for op in range(256):
    if op in (0xCB, 0xED, 0xDD, 0xFD):
        continue
    seqs.append([op] + TAIL)
for op in range(256):
    seqs.append([0xCB, op] + TAIL)
    seqs.append([0xED, op] + TAIL)
    for pfx in (0xDD, 0xFD):
        seqs.append([pfx, op] + TAIL)
        seqs.append([pfx, 0xCB, 0x05, op] + TAIL)
        seqs.append([pfx, 0xCB, 0xFB, op] + TAIL)

cases = []
for s in seqs:
    base = 0x1000
    mem = bytearray(0x10000)
    mem[base:base + len(s)] = bytes(s)
    ins = decode(mem, base)
    if ins.mnem is None:
        continue
    # Relative branches: numeric absolute targets are not encoded as
    # absolute by asez80 in this test context; use '.'-relative form.
    rel = [o for o in ins.ops if getattr(o, "kind", None) == "rel"]
    txt = ins.text((lambda v: ".+%d" % (v - base)) if rel else (lambda v: None))
    cases.append((base, bytes(s[:ins.size]), txt))

with tempfile.TemporaryDirectory() as td:
    src = os.path.join(td, "t.s")
    with open(src, "w") as f:
        f.write("\t.z80\n\t.area\tT\t(ABS)\n")
        for base, _, txt in cases:
            f.write("\t.org\t0x%04x\n\t%s\n" % (base, txt))
    r = subprocess.run([ASEZ80, "-l", "-o", "-c", src], capture_output=True, text=True)
    errs = [l for l in (r.stdout + r.stderr).splitlines() if l.startswith("?")]
    srclines = open(src).read().splitlines()
    errs = ["%s  [%s]" % (e, srclines[int(e.split(" in line ")[1].split()[0]) - 1].strip())
            for e in errs]
    lst = open(os.path.join(td, "t.lst")).read().splitlines()

# Parse listing: each instruction line follows its .org line.
import re
LST_RE = re.compile(r"^\s*[0-9A-F]{6}((?: [0-9A-F]{2})+)")
got = []
for l in lst:
    m = LST_RE.match(l)
    if m:
        got.append(bytes(int(t, 16) for t in m.group(1).split()))

bad = 0
if errs:
    print("assembler errors:", *errs[:20], sep="\n  ")
    bad += len(errs)
if len(got) != len(cases):
    print("listing parse count %d != cases %d" % (len(got), len(cases)))
    bad += 1
for (base, exp, txt), g in zip(cases, got):
    if exp != g:
        bad += 1
        if bad <= 40:
            print("MISMATCH %-28s exp %s got %s" % (txt, exp.hex(), g.hex()))
print("%d forms tested, %d failures" % (len(cases), bad))
sys.exit(1 if bad else 0)
