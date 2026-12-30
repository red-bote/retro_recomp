#!/usr/bin/env python3
"""Z80 flag test table (galaga SPEC-cport.md 4.7, C21-C24).

  flagtest.py gen --out-dir <dir>
        -> <dir>/flagtest.s (Z80 test program), <dir>/flagtest.watch (MAME watch),
           <dir>/flagtest_cases.h (C test descriptors for c/test/flagtest.c)
  flagtest.py check <dir>/flagtest.raw <dir>/flagtest_c.txt
        -> per-test, per-block MAME digests (watch log) vs. C digests (flagtest.c
           output); exit 1 if the run did not finish or any block differs
  flagtest.py gen --out-dir <dir> --diag <name>
        diagnosis build (4.7, C23): the single test <name>; every captured byte of
        every case is also written to DIAG (watched)
  flagtest.py checkdiag <dir>/flagtest.raw <listing> <name>
        -> per-case MAME bytes vs. `flagtest <name>` listing; first differing case
  flagtest.py checkraw <dir>/flagtest.raw <dir>/flagtest_z80.raw
        -> per-test, per-block MAME digests vs. the interpreter run of the same
           program (c/test/flagtest_z80.c, SPEC-cport.md C26); all tests incl. `noc`

One table (TESTS) is the single source of both sides (C21). Per test the Z80
program runs 65,536 cases, D (outer) and E (inner) each 0x00-0xFF, and folds the
captured bytes after the instruction into a 32-bit digest per D block (256
cases): CRC-16/CCITT (polynomial 0x1021, init 0xFFFF, table-driven, tables in
the test ROM at CRC_PAGE) and a 16-bit byte sum, both reset per block; each
block's digest is written to the test's 4-byte slot, so the watch log holds 256
digests per test (user decision 2026-12-30; tooling/cport/digest_eval.py).

Per case (batch 2 layout, 2026-12-30): registers are loaded from the loop word
LOOPW (D, E) by the kind's setup, the instruction under test runs, HL, BC, IX,
IY and AF are saved to RAM (flag-neutral stores), and the test's capture list is
folded byte by byte (fold1). Loop counters, CRC and sum live in RAM, so every
register is free for the instruction under test.

Kinds (setup before the instruction; C side in c/test/flagtest.c):
  alu    A = D, operand E, F = SZP(A) with C = cin (`or a` [+ `scf`])
  af     A = D, F = E (`push de` / `pop af`)
  afincb A = D, F = E, B = E, then `inc b` (F written by the previous instruction, test `q`)
  bithl  (VAL) = D, WZ = E << 8 (`ex (sp),hl`), HL = VAL, `xor a` (A = 0, F = 0x44)
  bitix  IX = IXTAB[E] - 5, (IX+5) = D, `xor a`; EA = IXTAB[E] (RAM only)
  rxd    (VAL) = E, HL = VAL, A = D, F = SZP(A) | C
  blk    (VAL) = E, HL = VAL, DE = DST, BC = param, A = D, F = SZP(A) | C
  w16    HL (or IX) = D:lo_h, DE = E:lo_d, A = 0, F = 0xFE | cin
  idx    IX (or IY) = E:~E, A = D, F = SZP(A)
  ldar   R = D (`ld r,a`), `djnz` E times (E = 0: 256), then the instruction
         (C27; R not modeled by flagtest.c: `noc`, compared MAME vs. interpreter)

Program environment (4.7): replaces the CPU0 ROM; interrupts disabled, CPU1 and
CPU2 left in reset (LATCH_RESET and LATCH_IRQ1 never written), watchdog written
once per case. Hardware addresses from src/inc/hw.inc. Machine from MACHINE_DIR.
"""
import os, sys
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "common"))
import machine_loader
m = machine_loader.load()
sys.path.insert(0, HERE)
from machine_c import hw_equates

DIGEST = 0x8800                 # shared RAM bank 0x8800-0x8BFF (SPEC-cport.md C17)
DONE = 0x8BF0                   # done marker, DONE_VALUE after the last test
DONE_VALUE = 0xA5
STACK = 0x8C00                  # top of the 0x8800 bank, grows down below DONE
VARS = {"CRC": 0x8B00, "SUM": 0x8B02, "LOOPW": 0x8B04,
        "SV_AF": 0x8B10, "SV_HL": 0x8B12, "SV_BC": 0x8B14, "SV_IX": 0x8B16, "SV_IY": 0x8B18,
        "VAL": 0x8B20, "DST": 0x8B21, "DIAG": 0x8B30}
CRC_PAGE = 0x3E                 # CRC table high bytes at 0x3E00, low bytes at 0x3F00
CRC_INIT = 0xFFFF
IXTAB = 0x3C00                  # 256 x 16-bit EA for `bitix` (0x3C00-0x3DFF)
IX_DISP = 5
# EA pages for `bitix`: shared RAM outside the digest slots (0x88xx-0x89xx) and
# the variables / stack page (0x8Bxx)
IX_PAGES = list(range(0x80, 0x88)) + [0x8A] + list(range(0x90, 0x94)) + list(range(0x98, 0x9C))
CAP = {"A": "SV_AF+1", "F": "SV_AF", "H": "SV_HL+1", "L": "SV_HL", "C": "SV_BC",
       "IXH": "SV_IX+1", "IXL": "SV_IX", "IYH": "SV_IY+1", "IYL": "SV_IY", "VAL": "VAL", "DST": "DST"}


def T(name, kind, instr, op, param=0, cin=0, lo=(0, 0), cap=("A", "F"), iy=0, noc=0):
    return {"name": name, "kind": kind, "instr": instr, "op": op, "param": param,
            "cin": cin, "lo": lo, "cap": cap, "iy": iy, "noc": noc}


# Batch 1 (2026-12-30): 8-bit ALU, inc/dec, rotates/shifts, daa/cpl/neg/scf/ccf, bit n,r
TESTS = [T("%s_c%d" % (n, c) if n in ("adc", "sbc") else n, "alu", [asm], op, cin=c)
         for n, asm, op in (("add", "add a,e", "ADD"), ("adc", "adc a,e", "ADC"),
                            ("sub", "sub e", "SUB"), ("sbc", "sbc a,e", "SBC"),
                            ("and", "and e", "AND"), ("xor", "xor e", "XOR"),
                            ("or", "or e", "OR"), ("cp", "cp e", "CP"))
         for c in ((0, 1) if n in ("adc", "sbc") else (0,))]
TESTS += [T(n, "af", [asm], op)
          for n, asm, op in (("inc", "inc a", "INC"), ("dec", "dec a", "DEC"),
                             ("rlca", "rlca", "RLCA"), ("rrca", "rrca", "RRCA"),
                             ("rla", "rla", "RLA"), ("rra", "rra", "RRA"),
                             ("rlc", "rlc a", "RLC"), ("rrc", "rrc a", "RRC"),
                             ("rl", "rl a", "RL"), ("rr", "rr a", "RR"),
                             ("sla", "sla a", "SLA"), ("sra", "sra a", "SRA"),
                             ("srl", "srl a", "SRL"),
                             ("daa", "daa", "DAA"), ("cpl", "cpl", "CPL"), ("neg", "neg", "NEG"),
                             ("scf", "scf", "SCF"), ("ccf", "ccf", "CCF"))]
TESTS += [T("bit%d" % n, "af", ["bit %d,a" % n], "BIT", param=n) for n in range(8)]

# Batch 2 (2026-12-30)
# test `q`: scf / ccf after an instruction that does not write F (nop) and one that does (inc b)
TESTS += [T("scf_nop", "af", ["nop", "scf"], "SCF"), T("ccf_nop", "af", ["nop", "ccf"], "CCF"),
          T("scf_q", "afincb", ["inc b", "scf"], "SCF"), T("ccf_q", "afincb", ["inc b", "ccf"], "CCF")]
# test `wz`: bit n,(hl) after WZ = E << 8; bit n,(ix+d) for EA pages in RAM
TESTS += [T("bithl%d" % n, "bithl", ["bit %d,(hl)" % n], "BITHL", param=n) for n in range(8)]
TESTS += [T("bitix%d" % n, "bitix", ["bit %d,%d(ix)" % (n, IX_DISP)], "BITIX", param=n) for n in range(8)]
TESTS += [T("rld", "rxd", ["rld"], "RLD", cin=1, cap=("A", "F", "VAL")),
          T("rrd", "rxd", ["rrd"], "RRD", cin=1, cap=("A", "F", "VAL"))]
TESTS += [T("%s_bc%d" % (n, bc), "blk", [n], n.upper(), param=bc, cin=1,
            cap=("A", "F", "C") + (("DST",) if n != "cpi" else ()))
          for n in ("ldi", "ldd", "cpi") for bc in (1, 2)]
W16_LO = ((0x00, 0x00), (0xFF, 0x01), (0x80, 0x80))
TESTS += [T("add16_%02x%02x" % lo, "w16", ["add hl,de"], "ADD16", lo=lo, cap=("A", "F", "H", "L"))
          for lo in W16_LO]
TESTS += [T("%s16_c%d_%02x%02x" % ((n, c) + lo), "w16", ["%s hl,de" % n], n.upper() + "16", cin=c, lo=lo,
            cap=("A", "F", "H", "L"))
          for n in ("adc", "sbc") for c in (0, 1) for lo in W16_LO]
TESTS += [T("addix16_ff01", "w16", ["add ix,de"], "ADDIX16", lo=(0xFF, 0x01), cap=("A", "F", "IXH", "IXL"))]
# undocumented index-half forms used by Galaga (D35): encoding and register selection
IDX = (("add_ixh", 0x84, "ADD", "H"), ("add_ixl", 0x85, "ADD", "L"), ("sub_ixh", 0x94, "SUB", "H"),
       ("sub_ixl", 0x95, "SUB", "L"), ("xor_ixh", 0xAC, "XOR", "H"), ("inc_ixl", 0x2C, "INCL", "L"),
       ("dec_ixl", 0x2D, "DECL", "L"), ("ld_a_ixh", 0x7C, "LDA", "H"), ("ld_a_ixl", 0x7D, "LDA", "L"),
       ("ld_ixh_a", 0x67, "LDXA", "H"), ("ld_ixl_a", 0x6F, "LDXA", "L"))
TESTS += [T(n, "idx", [".db 0xDD,0x%02X" % b], op, param=1 if hl == "H" else 0,
            cap=("A", "F", "IXH", "IXL")) for n, b, op, hl in IDX]
TESTS += [T(n, "idx", [".db 0xFD,0x%02X" % b], "LDA", param=p, cap=("A", "F", "IYH", "IYL"), iy=1)
          for n, b, p in (("ld_a_iyh", 0x7C, 1), ("ld_a_iyl", 0x7D, 0))]
# Plan step 3a (C27): R and P/V = IFF2; MAME vs. interpreter only
TESTS += [T("ldar_di", "ldar", ["ld a,r"], "LDAR", noc=1),
          T("ldar_ei", "ldar", ["ei", "ld a,r", "di"], "LDAR", param=1, noc=1)]


def crc_table():
    t = []
    for i in range(256):
        c = i << 8
        for _ in range(8):
            c = ((c << 1) ^ (0x1021 if c & 0x8000 else 0)) & 0xFFFF
        t.append(c)
    return t


def ix_table():
    return [(IX_PAGES[k % len(IX_PAGES)] << 8) | ((k * 37 + 3) & 0xFF) for k in range(256)]


def setup(t):
    k, cin = t["kind"], t["cin"]
    s = ["ld de,(LOOPW)"]
    if k == "alu":
        return s + ["ld a,d", "or a"] + (["scf"] if cin else [])
    if k == "af":
        return s + ["push de", "pop af"]
    if k == "afincb":
        return s + ["ld b,e", "push de", "pop af"]
    if k == "bithl":
        return s + ["ld a,d", "ld (VAL),a", "ld h,e", "ld l,#0x00", "push hl",
                    "ex (sp),hl", "pop hl", "ld hl,#VAL", "xor a"]
    if k == "bitix":
        return s + ["ld l,e", "ld h,#0x00", "add hl,hl", "ld bc,#IXTAB", "add hl,bc",
                    "ld a,(hl)", "inc hl", "ld h,(hl)", "ld l,a", "ld bc,#-%d" % IX_DISP, "add hl,bc",
                    "push hl", "pop ix", "ld a,d", "ld %d(ix),a" % IX_DISP, "xor a"]
    if k == "rxd":
        return s + ["ld a,e", "ld (VAL),a", "ld hl,#VAL", "ld a,d", "or a"] + (["scf"] if cin else [])
    if k == "blk":
        return s + ["ld a,e", "ld (VAL),a", "ld hl,#VAL", "ld bc,#0x%04X" % t["param"], "ld a,d",
                    "ld de,#DST", "or a"] + (["scf"] if cin else [])
    if k == "w16":
        lh, ld_ = t["lo"]
        r = s + ["ld h,d", "ld l,#0x%02X" % lh, "ld d,e", "ld e,#0x%02X" % ld_]
        if t["op"] == "ADDIX16":
            r += ["push hl", "pop ix"]
        return r + ["ld bc,#0x%04X" % (0xFE | cin), "push bc", "pop af"]
    if k == "ldar":
        return s + ["ld a,d", "ld r,a", "ld b,e", "1$:", "djnz 1$"]
    if k == "idx":
        return s + ["ld a,e", "cpl", "ld l,a", "ld h,e", "push hl", "pop %s" % ("iy" if t["iy"] else "ix"),
                    "ld a,d", "or a"]
    raise ValueError(k)


def ins(x):
    return x if x.endswith(":") else "\t" + x.replace(" ", "\t", 1)


def gen(outdir, diag=None):
    tests = [t for t in TESTS if diag is None or t["name"] == diag]
    if not tests:
        sys.exit("flagtest: no test %s" % diag)
    hw = {n: v for n, v, _ in hw_equates()}
    os.makedirs(outdir, exist_ok=True)
    s = ["; Generated by tooling/cport/flagtest.py (SPEC-cport.md C21). Do not edit.",
         "WATCHDOG = 0x%04X" % hw["WATCHDOG"],
         "DIGEST = 0x%04X" % DIGEST,
         "DONE = 0x%04X" % DONE,
         "IXTAB = 0x%04X" % IXTAB]
    s += ["%s = 0x%04X" % kv for kv in VARS.items()]
    s += ["",
          "\t.area\tFLAGTEST (ABS,OVR)",
          "\t.org\t0x0000",
          "\tdi",
          "\tld\tsp,#0x%04X" % STACK,
          "\tjp\tstart",
          "; fold1: fold A into CRC (CRC-16/CCITT, table at 0x%02X00/0x%02X00) and SUM" % (CRC_PAGE, CRC_PAGE + 1),
          "fold1:",
          "\tld\tc,a",
          "\tld\thl,(SUM)",
          "\tld\tb,#0x00",
          "\tadd\thl,bc",
          "\tld\t(SUM),hl",
          "\tld\thl,(CRC)",
          "\tld\ta,h",
          "\txor\tc",
          "\tld\te,a\t\t\t; index (CRC >> 8) ^ byte",
          "\tld\td,#0x%02X" % CRC_PAGE,
          "\tld\ta,(de)",
          "\txor\tl",
          "\tld\th,a\t\t\t; CRC high = CRC low ^ T_hi",
          "\tinc\td",
          "\tld\ta,(de)",
          "\tld\tl,a\t\t\t; CRC low = T_lo",
          "\tld\t(CRC),hl",
          "\tret",
          "start:"]
    for i, t in enumerate(tests):
        L = "t%d" % i
        s += ["; test %d: %s" % (i, t["name"]),
              "\tld\thl,#0x0000",
              "\tld\t(LOOPW),hl\t\t; D outer (block), E inner",
              "%s_block:" % L,
              "\tld\thl,#0x%04X" % CRC_INIT,
              "\tld\t(CRC),hl",
              "\tld\thl,#0x0000",
              "\tld\t(SUM),hl",
              "%s_loop:" % L]
        s += [ins(x) for x in setup(t)]
        s += [ins(x) for x in t["instr"]]
        s += ["\tld\t(SV_HL),hl", "\tld\t(SV_BC),bc", "\tld\t(SV_IX),ix", "\tld\t(SV_IY),iy",
              "\tpush\taf", "\tpop\thl", "\tld\t(SV_AF),hl\t\t; SV_AF = F, SV_AF+1 = A"]
        for c in t["cap"]:
            s += ["\tld\ta,(%s)" % CAP[c]] + (["\tld\t(DIAG),a"] if diag else []) + ["\tcall\tfold1"]
        s += ["\tld\t(WATCHDOG),a",
              "\tld\thl,(LOOPW)",
              "\tinc\tl",
              "\tld\t(LOOPW),hl",
              "\tjp\tnz,%s_loop" % L,
              "\tld\thl,(CRC)",
              "\tld\t(DIGEST+%d),hl\t\t; block digest" % (4 * i),
              "\tld\thl,(SUM)",
              "\tld\t(DIGEST+%d),hl" % (4 * i + 2),
              "\tld\thl,(LOOPW)",
              "\tinc\th",
              "\tld\t(LOOPW),hl",
              "\tjp\tnz,%s_block" % L]
    s += ["\tld\ta,#0x%02X" % DONE_VALUE,
          "\tld\t(DONE),a",
          "idle:",
          "\tld\t(WATCHDOG),a",
          "\tjr\tidle",
          "; Tables (page-aligned). A program reaching past IXTAB overlaps them;",
          "; romtool.py split rejects overlaps.",
          "\t.org\t0x%04X" % IXTAB]
    ixt = ix_table()
    for k in range(0, 256, 8):
        s.append("\t.dw\t" + ",".join("0x%04X" % v for v in ixt[k:k + 8]))
    s.append("\t.org\t0x%04X" % (CRC_PAGE << 8))
    ct = crc_table()
    for half in (lambda v: v >> 8, lambda v: v & 0xFF):
        for k in range(0, 256, 16):
            s.append("\t.db\t" + ",".join("0x%02X" % half(v) for v in ct[k:k + 16]))
    s.append("")
    with open(os.path.join(outdir, "flagtest.s"), "w") as f:
        f.write("\n".join(s))
    with open(os.path.join(outdir, "flagtest.watch"), "w") as f:
        f.write("# Generated by tooling/cport/flagtest.py. Digest table and done marker.\n"
                "cpu0 w 0x%04X 0x%04X\ncpu0 w 0x%04X\n" % (DIGEST, DIGEST + 4 * len(tests) - 1, DONE)
                + ("cpu0 w 0x%04X\n" % VARS["DIAG"] if diag else ""))
    if diag:
        print("flagtest: diagnosis build of %s -> %s" % (diag, outdir))
        return 0
    kinds = ["alu", "af", "afincb", "bithl", "bitix", "rxd", "blk", "w16", "idx", "ldar"]
    ops = sorted({t["op"] for t in TESTS})
    caps = list(CAP)
    h = ["/* Generated by tooling/cport/flagtest.py (SPEC-cport.md C21). Do not edit. */",
         "enum { %s };" % ", ".join("FT_K_%s" % k.upper() for k in kinds),
         "enum { %s };" % ", ".join("FT_%s" % o for o in ops),
         "enum { %s };" % ", ".join("FT_C_%s" % c for c in caps),
         "typedef struct { const char *name; int kind, op, param, cin, lo_h, lo_d, iy, noc, ncap; int cap[4]; } FtCase;",
         "static const FtCase ft_cases[] = {"]
    for t in TESTS:
        cap = ["FT_C_%s" % c for c in t["cap"]] + ["0"] * (4 - len(t["cap"]))
        h.append('    {"%s", FT_K_%s, FT_%s, %d, %d, 0x%02X, 0x%02X, %d, %d, %d, {%s}},'
                 % (t["name"], t["kind"].upper(), t["op"], t["param"], t["cin"], t["lo"][0], t["lo"][1],
                    t["iy"], t["noc"], len(t["cap"]), ", ".join(cap)))
    h += ["};", "#define FT_NCASES %d" % len(TESTS),
          "#define FT_IX_DISP %d" % IX_DISP,
          "static const uint16_t ft_ixtab[256] = {"]
    h += ["    " + ", ".join("0x%04X" % v for v in ixt[k:k + 8]) + "," for k in range(0, 256, 8)]
    h += ["};", ""]
    with open(os.path.join(outdir, "flagtest_cases.h"), "w") as f:
        f.write("\n".join(h))
    print("flagtest: %d tests -> %s" % (len(TESTS), outdir))
    return 0


def read_raw(raw):
    """Block digests per test from a raw watch log: ({test: [(crc, sum)]}, done frame or None)."""
    seq, done = {}, None
    for line in open(raw):
        f = line.split()
        if f[0] != "W" or f[4] != "w":
            continue
        a, v = int(f[5], 16), int(f[6], 16)
        if a == DONE and v == DONE_VALUE:
            done = int(f[1])
        else:
            seq.setdefault(a, []).append(v)
    dig = {}
    for i, t in enumerate(TESTS):
        w = [seq.get(DIGEST + 4 * i + k, []) for k in range(4)]
        if all(len(x) == 256 for x in w):
            dig[t["name"]] = [(w[0][b] | w[1][b] << 8, w[2][b] | w[3][b] << 8) for b in range(256)]
    return dig, done


def compare(a, b, la, lb, tests):
    bad = 0
    for t in tests:
        name = t["name"]
        if name not in a or name not in b:
            print("FAIL %-16s block digests missing (%s)" % (name, la if name not in a else lb))
            bad += 1
            continue
        diff = [k for k in range(256) if a[name][k] != b[name][k]]
        if diff:
            bad += 1
            k = diff[0]
            print("DIFF %-16s %d of 256 blocks, first D=0x%02x: %s crc %04x sum %04x, %s crc %04x sum %04x"
                  % ((name, len(diff), k, la) + a[name][k] + (lb,) + b[name][k]))
        else:
            print("OK   %-16s 256 blocks" % name)
    print("flagtest: %d/%d OK (%s vs. %s)" % (len(tests) - bad, len(tests), la, lb))
    return 1 if bad else 0


def check(raw, ctxt):
    mame, done = read_raw(raw)
    if done is None:
        print("flagtest: done marker 0x%04X not written: run incomplete (raise FT_SECS)" % DONE)
        return 1
    cdig = {}
    for line in open(ctxt):
        n, blk, crc, sm = line.split()
        cdig.setdefault(n, []).append((int(crc, 16), int(sm, 16)))
    print("flagtest: MAME done at frame %d" % done)
    tests = [t for t in TESTS if not t["noc"]]
    skipped = [t["name"] for t in TESTS if t["noc"]]
    if skipped:
        print("flagtest: not on the C side (noc): %s" % " ".join(skipped))
    return compare(mame, cdig, "MAME", "C", tests)


def checkraw(raw_a, raw_b):
    a, da = read_raw(raw_a)
    b, db = read_raw(raw_b)
    if da is None or db is None:
        print("flagtest: done marker missing in %s" % (raw_a if da is None else raw_b))
        return 1
    print("flagtest: MAME done at frame %d, interpreter at frame %d" % (da, db))
    return compare(a, b, "MAME", "Z80", TESTS)


def checkdiag(raw, listing, name):
    mame, done = [], None
    for line in open(raw):
        f = line.split()
        if f[0] != "W" or f[4] != "w":
            continue
        a, v = int(f[5], 16), int(f[6], 16)
        if a == VARS["DIAG"]:
            mame.append(v)
        elif a == DONE and v == DONE_VALUE:
            done = int(f[1])
    if done is None:
        print("flagtest: done marker not written: run incomplete (raise FT_SECS)")
        return 1
    rows = [l.split() for l in open(listing)]
    n = len(rows[0]) - 2
    if len(mame) != n * len(rows):
        print("flagtest %s: MAME wrote %d bytes, expected %d" % (name, len(mame), n * len(rows)))
        return 1
    bad = 0
    for i, r in enumerate(rows):
        cb = [int(x, 16) for x in r[2:]]
        mb = mame[i * n:(i + 1) * n]
        if cb != mb:
            if not bad:
                print("flagtest %s: first difference D=%s E=%s: MAME %s, C %s (capture order %s)"
                      % (name, r[0], r[1], " ".join("%02x" % b for b in mb), " ".join("%02x" % b for b in cb),
                         "/".join(next(t["cap"] for t in TESTS if t["name"] == name))))
            bad += 1
    print("flagtest %s: %d of %d cases differ" % (name, bad, len(rows)))
    return 1 if bad else 0


def main(argv):
    if len(argv) == 3 and argv[0] == "gen" and argv[1] == "--out-dir":
        return gen(argv[2])
    if len(argv) == 5 and argv[0] == "gen" and argv[1] == "--out-dir" and argv[3] == "--diag":
        return gen(argv[2], argv[4])
    if len(argv) == 3 and argv[0] == "checkraw":
        return checkraw(argv[1], argv[2])
    if len(argv) == 4 and argv[0] == "checkdiag":
        return checkdiag(argv[1], argv[2], argv[3])
    if len(argv) == 3 and argv[0] == "check":
        return check(argv[1], argv[2])
    sys.exit(__doc__)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
