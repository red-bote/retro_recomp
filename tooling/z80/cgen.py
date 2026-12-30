#!/usr/bin/env python3
"""Z80 to C generator: register-level C per D51 module (galaga SPEC-cport.md
4.3, 4.10 C36-C41).

  cgen.py <set> --cpus cpu2[,cpu1...] --z80c <z80.c> --out <dir>
  cgen.py <set> --draft <cpu>:<label> --z80c <z80.c>

Run with MACHINE_DIR (or cwd) at the machine directory, as gen.py.

Input: the gen.py model (instruction heads, labels, module ranges; gen.py
unchanged, C14). C bodies come from the ROM bytes through an opcode-field
decoder that mirrors c/core/z80.c (x / y / z / p / q); each head's decoded
length and branch target are checked against z80dis (Insn.size, Insn.target),
a mismatch is an error. Cycle constants come from the MAME 0.242 tables in
z80.c (parsed, one source).

Output, per CPU <cpu>:
  <cpu>_<module>.c   int <cpu>_<module>(Z80 *z): switch (pc), one case per head;
                     returns 0 for a PC that is not a head
  <cpu>_gen.c        <cpu>_exec_insn (dispatch by module range), <cpu>_execute
                     (execute_run contract: boundary, HALT, fallback, C38 / C39),
                     head table (cgtest, C40)
and for all CPUs gen_cpus.c with the CpuGen table (c/core/cpugen.h, C41),
gen_all.c, which includes every generated file (one translation unit), and
<cpu>_labels.h for every CPU of the machine: `#define C<n>_<label> 0x....u` for
the gen.py labels of the set (ROM addresses for lifted code, 4.12 C44).

--draft (lifting aid, 4.12): the routine from <label> (code reachable without
following calls; a jump to another call / rst target is a tail jump) as basic
blocks in address order, each with its L_STEP(address, cycles, M1)
(address as nearest label + offset, and as offset from the routine entry) and the ASxxxx
text per instruction with cycles and the taken extra. Writing aid only; the
lifted C is verified by ltest.

Per case: R += M1 fetches; icount -= the summed cycle-table entries; PC = next
instruction; body; taken branches set PC and charge cc_ex after the action, as
z80.c. Opcode and operand bytes are constants (no fetch reads).
"""
import os, re, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import gen  # noqa: E402  (loads machine.py via machine_loader)

CC_NAMES = ("op", "cb", "ed", "xy", "xycb", "ex")


def load_tables(path):
    src = open(path).read()
    t = {}
    for n in CC_NAMES:
        m = re.search(r"const uint8_t z80_cc_%s\[256\] = \{(.*?)\};" % n, src, re.S)
        if not m:
            sys.exit("cgen: table z80_cc_%s not found in %s" % (n, path))
        vals = [eval(v) for v in m.group(1).replace("\n", " ").split(",") if v.strip()]
        if len(vals) != 256:
            sys.exit("cgen: z80_cc_%s has %d entries" % (n, len(vals)))
        t[n] = vals
    return t


CONDS = ["!(z->f & Z80_ZF)", "(z->f & Z80_ZF)", "!(z->f & Z80_CF)", "(z->f & Z80_CF)",
         "!(z->f & Z80_PF)", "(z->f & Z80_PF)", "!(z->f & Z80_SF)", "(z->f & Z80_SF)"]
ALU = ["z80_add8", "z80_adc8", "z80_sub8", "z80_sbc8", "z80_and8", "z80_xor8", "z80_or8", "z80_cp8"]
ROT = ["z80_rlc", "z80_rrc", "z80_rl", "z80_rr", "z80_sla", "z80_sra", "z80_sll", "z80_srl"]
ACC = ["z->a = z80_rlca(z->a, &z->f);", "z->a = z80_rrca(z->a, &z->f);",
       "z->a = z80_rla(z->a, &z->f);", "z->a = z80_rra(z->a, &z->f);",
       "z->a = z80_daa(z->a, &z->f);", "z->a = z80_cpl(z->a, &z->f);",
       "z80_scf(z->a, &z->f);", "z80_ccf(z->a, &z->f);"]


def h16(v):
    return "0x%04x" % (v & 0xFFFF)


class Insn:
    """One decoded instruction: length, M1 count, pre-charged cycles, body."""

    def __init__(self, mem, addr, cc):
        self.mem, self.addr, self.cc = mem, addr, cc
        self.p = addr
        self.m1 = 0
        self.cyc = 0
        self.body = []
        self.target = None       # static branch / call target (z80dis check)
        self.declared = set()

    # fetch
    def fetch_m1(self):
        v = self.mem[self.p & 0xFFFF]
        self.p += 1
        self.m1 += 1
        return v

    def arg8(self):
        v = self.mem[self.p & 0xFFFF]
        self.p += 1
        return v

    def arg16(self):
        lo = self.arg8()
        return lo | self.arg8() << 8

    @property
    def next(self):
        return self.p & 0xFFFF

    def emit(self, line):
        self.body.append(line)

    # register access; xy: 0 HL, 1 IX, 2 IY
    @staticmethod
    def hl_names(xy):
        return {0: ("z->h", "z->l"), 1: ("z->ixh", "z->ixl"), 2: ("z->iyh", "z->iyl")}[xy]

    @staticmethod
    def idx16(xy):
        return {0: "Z80_HL(z)", 1: "Z80_IX(z)", 2: "Z80_IY(z)"}[xy]

    def idx_set(self, xy, expr):
        h, l = self.hl_names(xy)
        return "Z80_SET16(%s, %s, %s);" % (h, l, expr)

    def r8(self, i, xy, hl_real=False):
        if i in (4, 5) and not hl_real:
            return self.hl_names(xy)[i - 4]
        return ["z->b", "z->c", "z->d", "z->e", "z->h", "z->l", None, "z->a"][i]

    def rp_get(self, p, xy):
        return ["Z80_BC(z)", "Z80_DE(z)", self.idx16(xy), "z->sp"][p]

    def rp_set(self, p, xy, expr):
        if p == 0:
            return "Z80_SET16(z->b, z->c, %s);" % expr
        if p == 1:
            return "Z80_SET16(z->d, z->e, %s);" % expr
        if p == 2:
            return self.idx_set(xy, expr)
        return "z->sp = (uint16_t)(%s);" % expr

    def rp2_get(self, p, xy):
        return "Z80_AF(z)" if p == 3 else self.rp_get(p, xy)

    def rp2_set(self, p, xy, expr):
        return "Z80_SET16(z->a, z->f, %s);" % expr if p == 3 else self.rp_set(p, xy, expr)

    def mem_ea(self, xy):
        """(HL) or (IX+d): declares `ea`; WZ = EA for the index form."""
        if xy == 0:
            self.emit("uint16_t ea = Z80_HL(z);")
        else:
            d = self.arg8()
            d = d - 256 if d >= 128 else d
            self.emit("uint16_t ea = (uint16_t)(%s + %d);" % (self.idx16(xy), d))
            self.emit("z->wz = ea;")
        return "ea"

    # decode, mirroring z80.c
    def decode(self):
        op = self.fetch_m1()
        self.cyc += self.cc["op"][op]
        self.main(op, 0)
        return self

    def main(self, op, xy):
        x, y, zz = op >> 6, (op >> 3) & 7, op & 7
        p, q = y >> 1, y & 1
        e = self.emit
        if x == 0:
            if zz == 0:
                if y == 0:
                    pass
                elif y == 1:
                    e("{ uint8_t t = z->a; z->a = z->a2; z->a2 = t; t = z->f; z->f = z->f2; z->f2 = t; }")
                elif y == 2:
                    d = self.arg8()
                    t = (self.next + (d - 256 if d >= 128 else d)) & 0xFFFF
                    self.target = t
                    e("if (--z->b) {")
                    e("    z->pc = %s; z->wz = %s;" % (h16(t), h16(t)))
                    if self.cc["ex"][op]:
                        e("    Z80_CC(z, %d);" % self.cc["ex"][op])
                    e("}")
                elif y == 3:
                    d = self.arg8()
                    t = (self.next + (d - 256 if d >= 128 else d)) & 0xFFFF
                    self.target = t
                    e("z->pc = %s; z->wz = %s;" % (h16(t), h16(t)))
                else:
                    d = self.arg8()
                    t = (self.next + (d - 256 if d >= 128 else d)) & 0xFFFF
                    self.target = t
                    e("if (%s) {" % CONDS[y - 4])
                    e("    z->pc = %s; z->wz = %s;" % (h16(t), h16(t)))
                    if self.cc["ex"][op]:
                        e("    Z80_CC(z, %d);" % self.cc["ex"][op])
                    e("}")
            elif zz == 1:
                if not q:
                    e(self.rp_set(p, xy, h16(self.arg16())))
                else:
                    e("{ uint16_t d = %s; z->wz = (uint16_t)(d + 1); %s }"
                      % (self.idx16(xy), self.idx_set(xy, "z80_add16(d, %s, &z->f)" % self.rp_get(p, xy))))
            elif zz == 2:
                if y == 0:
                    e("Z80_WR(z, Z80_BC(z), z->a); z->wz = (uint16_t)((z->a << 8) | ((Z80_BC(z) + 1) & 0xFF));")
                elif y == 1:
                    e("z->a = Z80_RD(z, Z80_BC(z)); z->wz = (uint16_t)(Z80_BC(z) + 1);")
                elif y == 2:
                    e("Z80_WR(z, Z80_DE(z), z->a); z->wz = (uint16_t)((z->a << 8) | ((Z80_DE(z) + 1) & 0xFF));")
                elif y == 3:
                    e("z->a = Z80_RD(z, Z80_DE(z)); z->wz = (uint16_t)(Z80_DE(z) + 1);")
                else:
                    nn = self.arg16()
                    if y == 4:
                        e("z80_wr16(z, %s, %s); z->wz = %s;" % (h16(nn), self.idx16(xy), h16(nn + 1)))
                    elif y == 5:
                        e("%s z->wz = %s;" % (self.idx_set(xy, "z80_rd16(z, %s)" % h16(nn)), h16(nn + 1)))
                    elif y == 6:
                        e("Z80_WR(z, %s, z->a); z->wz = (uint16_t)((z->a << 8) | 0x%02x);" % (h16(nn), (nn + 1) & 0xFF))
                    else:
                        e("z->a = Z80_RD(z, %s); z->wz = %s;" % (h16(nn), h16(nn + 1)))
            elif zz == 3:
                e(self.rp_set(p, xy, "%s %s 1" % (self.rp_get(p, xy), "-" if q else "+")))
            elif zz in (4, 5):
                fn = "z80_inc8" if zz == 4 else "z80_dec8"
                if y == 6:
                    ea = self.mem_ea(xy)
                    e("Z80_WR(z, %s, %s(Z80_RD(z, %s), &z->f));" % (ea, fn, ea))
                else:
                    r = self.r8(y, xy)
                    e("%s = %s(%s, &z->f);" % (r, fn, r))
            elif zz == 6:
                if y == 6:
                    ea = self.mem_ea(xy)
                    e("Z80_WR(z, %s, 0x%02x);" % (ea, self.arg8()))
                else:
                    e("%s = 0x%02x;" % (self.r8(y, xy), self.arg8()))
            else:
                e(ACC[y])
        elif x == 1:
            if y == 6 and zz == 6:
                e("z->halted = 1;")
            elif zz == 6:
                ea = self.mem_ea(xy)
                e("%s = Z80_RD(z, %s);" % (self.r8(y, xy, True), ea))
            elif y == 6:
                ea = self.mem_ea(xy)
                e("Z80_WR(z, %s, %s);" % (ea, self.r8(zz, xy, True)))
            else:
                e("%s = %s;" % (self.r8(y, xy), self.r8(zz, xy)))
        elif x == 2:
            if zz == 6:
                ea = self.mem_ea(xy)
                v = "Z80_RD(z, %s)" % ea
            else:
                v = self.r8(zz, xy)
            self.alu(y, v)
        else:
            if zz == 0:
                e("if (%s) {" % CONDS[y])
                e("    z->pc = z80_pop(z); z->wz = z->pc;")
                if self.cc["ex"][op]:
                    e("    Z80_CC(z, %d);" % self.cc["ex"][op])
                e("}")
            elif zz == 1:
                if not q:
                    e(self.rp2_set(p, xy, "z80_pop(z)"))
                elif p == 0:
                    e("z->pc = z80_pop(z); z->wz = z->pc;")
                elif p == 1:
                    e("{ uint8_t t; t = z->b; z->b = z->b2; z->b2 = t; t = z->c; z->c = z->c2; z->c2 = t;")
                    e("  t = z->d; z->d = z->d2; z->d2 = t; t = z->e; z->e = z->e2; z->e2 = t;")
                    e("  t = z->h; z->h = z->h2; z->h2 = t; t = z->l; z->l = z->l2; z->l2 = t; }")
                elif p == 2:
                    e("z->pc = %s;" % self.idx16(xy))
                else:
                    e("z->sp = %s;" % self.idx16(xy))
            elif zz == 2:
                nn = self.arg16()
                self.target = nn
                e("z->wz = %s;" % h16(nn))
                e("if (%s)" % CONDS[y])
                e("    z->pc = %s;" % h16(nn))
            elif zz == 3:
                if y == 0:
                    nn = self.arg16()
                    self.target = nn
                    e("z->pc = %s; z->wz = %s;" % (h16(nn), h16(nn)))
                elif y == 1:
                    self.cb(xy)
                elif y == 2:
                    n = self.arg8()
                    e("Z80_OUT(z, (uint16_t)(0x%02x | z->a << 8), z->a); z->wz = (uint16_t)((z->a << 8) | 0x%02x);"
                      % (n, (n + 1) & 0xFF))
                elif y == 3:
                    n = self.arg8()
                    e("{ uint16_t port = (uint16_t)(0x%02x | z->a << 8); z->a = Z80_IN(z, port); z->wz = (uint16_t)(port + 1); }" % n)
                elif y == 4:
                    e("{ uint16_t t = z80_rd16(z, z->sp); z80_wr16(z, z->sp, %s); %s z->wz = t; }"
                      % (self.idx16(xy), self.idx_set(xy, "t")))
                elif y == 5:
                    e("{ uint8_t t = z->d; z->d = z->h; z->h = t; t = z->e; z->e = z->l; z->l = t; }")
                elif y == 6:
                    e("z->iff1 = z->iff2 = 0;")
                else:
                    e("z->iff1 = z->iff2 = 1; z->after_ei = 1;")
            elif zz == 4:
                nn = self.arg16()
                self.target = nn
                e("z->wz = %s;" % h16(nn))
                e("if (%s) {" % CONDS[y])
                e("    z80_push(z, %s); z->pc = %s;" % (h16(self.next), h16(nn)))
                if self.cc["ex"][op]:
                    e("    Z80_CC(z, %d);" % self.cc["ex"][op])
                e("}")
            elif zz == 5:
                if not q:
                    e("z80_push(z, %s);" % self.rp2_get(p, xy))
                elif p == 0:
                    nn = self.arg16()
                    self.target = nn
                    e("z->wz = %s; z80_push(z, %s); z->pc = %s;" % (h16(nn), h16(self.next), h16(nn)))
                elif p in (1, 3):
                    op2 = self.fetch_m1()
                    self.cyc += self.cc["xy"][op2]
                    self.main(op2, 1 if p == 1 else 2)
                else:
                    self.ed()
            elif zz == 6:
                self.alu(y, "0x%02x" % self.arg8())
            else:
                self.target = y * 8
                e("z80_push(z, %s); z->pc = 0x%04x; z->wz = 0x%04x;" % (h16(self.next), y * 8, y * 8))

    def alu(self, y, v):
        if y == 7:
            self.emit("(void)z80_cp8(z->a, %s, &z->f);" % v)
        else:
            self.emit("z->a = %s(z->a, %s, &z->f);" % (ALU[y], v))

    def cb(self, xy):
        e = self.emit
        ea = self.mem_ea(xy) if xy else None
        op = self.arg8() if xy else self.fetch_m1()
        self.cyc += self.cc["xycb" if xy else "cb"][op]
        cx, y, zz = op >> 6, (op >> 3) & 7, op & 7
        mem = bool(xy) or zz == 6
        if mem and not xy:
            e("uint16_t ea = Z80_HL(z);")
            ea = "ea"
        src = "Z80_RD(z, ea)" if mem else self.r8(zz, 0, True)
        if cx == 1:
            if xy:
                e("z80_bit_mem(%d, %s, (uint8_t)(ea >> 8), &z->f);" % (y, src))
            elif zz == 6:
                e("z80_bit_mem(%d, %s, (uint8_t)(z->wz >> 8), &z->f);" % (y, src))
            else:
                e("z80_bit(%d, %s, &z->f);" % (y, src))
            return
        if cx == 0:
            val = "%s(%s, &z->f)" % (ROT[y], src)
        elif cx == 2:
            val = "(uint8_t)(%s & 0x%02x)" % (src, ~(1 << y) & 0xFF)
        else:
            val = "(uint8_t)(%s | 0x%02x)" % (src, 1 << y)
        if mem:
            e("{ uint8_t r = %s; Z80_WR(z, ea, r);%s }"
              % (val, (" %s = r;" % self.r8(zz, 0, True)) if xy and zz != 6 else ""))
        else:
            e("%s = %s;" % (self.r8(zz, 0, True), val))

    def ed(self):
        e = self.emit
        op = self.fetch_m1()
        self.cyc += self.cc["ed"][op]
        x, y, zz = op >> 6, (op >> 3) & 7, op & 7
        p, q = y >> 1, y & 1
        if x == 1:
            if zz == 0:
                e("{ uint8_t v = Z80_IN(z, Z80_BC(z)); z->wz = (uint16_t)(Z80_BC(z) + 1);")
                e("  z->f = (uint8_t)((z->f & Z80_CF) | z80_SZP[v]);%s }"
                  % ("" if y == 6 else " %s = v;" % self.r8(y, 0, True)))
            elif zz == 1:
                e("Z80_OUT(z, Z80_BC(z), %s); z->wz = (uint16_t)(Z80_BC(z) + 1);"
                  % ("0" if y == 6 else self.r8(y, 0, True)))
            elif zz == 2:
                fn = "z80_adc16" if q else "z80_sbc16"
                e("{ uint16_t v = %s, h16 = Z80_HL(z); z->wz = (uint16_t)(h16 + 1); Z80_SET16(z->h, z->l, %s(h16, v, &z->f)); }"
                  % (self.rp_get(p, 0), fn))
            elif zz == 3:
                nn = self.arg16()
                if q:
                    e("%s z->wz = %s;" % (self.rp_set(p, 0, "z80_rd16(z, %s)" % h16(nn)), h16(nn + 1)))
                else:
                    e("z80_wr16(z, %s, %s); z->wz = %s;" % (h16(nn), self.rp_get(p, 0), h16(nn + 1)))
            elif zz == 4:
                e("z->a = z80_neg(z->a, &z->f);")
            elif zz == 5:
                e("z->pc = z80_pop(z); z->wz = z->pc; z->iff1 = z->iff2;")
            elif zz == 6:
                e("z->im = %d;" % (0 if (y & 3) in (0, 1) else (y & 3) - 1))
            else:
                if y == 0:
                    e("z->i = z->a;")
                elif y == 1:
                    e("z->r = z->a;")
                elif y in (2, 3):
                    e("z->a = %s; z->f = (uint8_t)((z->f & Z80_CF) | z80_SZ[z->a] | (z->iff2 ? Z80_PF : 0));"
                      % ("z->i" if y == 2 else "z->r"))
                elif y in (4, 5):
                    fn = "z80_rrd" if y == 4 else "z80_rld"
                    e("{ uint8_t m = Z80_RD(z, Z80_HL(z)); z->wz = (uint16_t)(Z80_HL(z) + 1);")
                    e("  z->a = %s(z->a, &m, &z->f); Z80_WR(z, Z80_HL(z), m); }" % fn)
            return
        if x == 2 and zz <= 3 and y >= 4:
            d = -1 if y & 1 else 1
            fn = ["z80_block_ld", "z80_block_cp", "z80_block_in", "z80_block_out"][zz]
            e("%s(z, %d);" % (fn, d))
            if y >= 6:
                again = ["Z80_BC(z) != 0", "Z80_BC(z) != 0 && !(z->f & Z80_ZF)", "z->b != 0", "z->b != 0"][zz]
                e("if (%s) {" % again)
                e("    z->pc = %s;%s" % (h16(self.next - 2), (" z->wz = %s;" % h16(self.next - 1)) if zz <= 1 else ""))
                if self.cc["ex"][op]:
                    e("    Z80_CC(z, %d);" % self.cc["ex"][op])
                e("}")
            return
        # undefined ED: NOP

    def c_lines(self):
        out = []
        if self.m1:
            out.append("z80_r_add(z, %d);" % self.m1)
        if self.cyc:
            out.append("Z80_CC(z, %d);" % self.cyc)
        out.append("z->pc = %s;" % h16(self.next))
        out.extend(self.body)
        return out


def cident(s):
    return re.sub(r"[^A-Za-z0-9_]", "_", s)


def gen_cpu(setname, cpu, cc, out, c=None):
    c = c or model(setname, cpu)
    for w in c.warn:
        print("WARN %s: %s" % (cpu, w), file=sys.stderr)
    heads = sorted(c.insn)
    mods = []
    errors = []
    for _, name, start, end in c.mods:
        mh = [a for a in heads if start <= a < end]
        if not mh:
            continue
        fn = "%s_%s" % (cpu, cident(name))
        lines = ["/* Generated by tooling/z80/cgen.py from %s %s module %s (SPEC-cport.md 4.10)." % (setname, cpu, name),
                 " * Do not edit; ROM-derived, not committed (C37). */",
                 '#include "z80core.h"', '#include "%s_gen.h"' % cpu, "",
                 "int %s(Z80 *z)" % fn, "{", "    switch (z->pc) {"]
        for a in mh:
            zi = c.insn[a]
            ins = Insn(c.mem, a, cc).decode()
            if (a + zi.size) & 0xFFFF != ins.next:
                errors.append("0x%04x: length %d, z80dis %d" % (a, ins.next - a, zi.size))
            if zi.target is not None and ins.target is not None and zi.target != ins.target:
                errors.append("0x%04x: target 0x%04x, z80dis 0x%04x" % (a, ins.target, zi.target))
            txt = zi.text(lambda v: c.labels.get(v)) or ("db " + ",".join("0x%02x" % c.mem[a + i] for i in range(zi.size)))
            if a in c.labels:
                lines.append("    /* %s: */" % c.labels[a])
            lines.append("    case 0x%04x: { /* %s */" % (a, txt.replace("\t", " ").replace("*/", "* /")))
            for l in ins.c_lines():
                lines.append("        " + l)
            lines.append("        return 1;")
            lines.append("    }")
        lines += ["    default:", "        return 0;", "    }", "}", ""]
        with open(os.path.join(out, fn + ".c"), "w") as f:
            f.write("\n".join(lines))
        mods.append((fn, start, end, len(mh)))
    if errors:
        sys.exit("cgen %s %s: decoder disagrees with z80dis:\n  %s" % (setname, cpu, "\n  ".join(errors)))
    # header and dispatch
    h = ["/* Generated by tooling/z80/cgen.py (%s %s). Do not edit. */" % (setname, cpu),
         "#ifndef GEN_%s_H" % cpu.upper(), "#define GEN_%s_H" % cpu.upper(), '#include "z80.h"', ""]
    h += ["int %s(Z80 *z);" % fn for fn, _, _, _ in mods]
    h += ["int %s_exec_insn(Z80 *z);   /* one instruction at PC; 0: PC not a head */" % cpu,
          "void %s_execute(Z80 *z);    /* execute_run contract (C38) */" % cpu,
          "extern const uint16_t %s_heads[];" % cpu, "extern const unsigned %s_nheads;" % cpu, "", "#endif", ""]
    with open(os.path.join(out, cpu + "_gen.h"), "w") as f:
        f.write("\n".join(h))
    g = ["/* Generated by tooling/z80/cgen.py (%s %s). Do not edit. */" % (setname, cpu),
         '#include "z80core.h"', '#include "%s_gen.h"' % cpu, "",
         "int %s_exec_insn(Z80 *z)" % cpu, "{", "    uint16_t pc = z->pc;"]
    for fn, start, end, _ in mods:
        g.append("    if (pc >= 0x%04x && pc < 0x%04x)" % (start, end) if start else "    if (pc < 0x%04x)" % end)
        g.append("        return %s(z);" % fn)
    g += ["    return 0;", "}", "",
          "void %s_execute(Z80 *z)" % cpu, "{", "    do {", "        z80_boundary(z);",
          "        if (z->halted)", "            z80_halt_cycle(z);",
          "        else if (!z80_lift_try(z) && !%s_exec_insn(z)) {" % cpu,
          "            z80_note_fallback(z);", "            z80_exec_insn(z);", "        }",
          "    } while (z->icount > 0);", "}", "",
          "const uint16_t %s_heads[] = {" % cpu]
    allh = [a for fn, s, e, _ in mods for a in heads if s <= a < e]
    for i in range(0, len(allh), 10):
        g.append("    " + ", ".join("0x%04x" % a for a in allh[i:i + 10]) + ",")
    g += ["};", "const unsigned %s_nheads = %d;" % (cpu, len(allh)), ""]
    with open(os.path.join(out, cpu + "_gen.c"), "w") as f:
        f.write("\n".join(g))
    return [fn for fn, _, _, _ in mods], len(allh)


def labels_header(setname, cpu, c, out):
    n = list(gen.sets.CPUS).index(cpu)
    h = ["/* Generated by tooling/z80/cgen.py (%s %s): gen.py labels as addresses. Do not edit. */" % (setname, cpu),
         "#ifndef GEN_%s_LABELS_H" % cpu.upper(), "#define GEN_%s_LABELS_H" % cpu.upper()]
    for a in sorted(c.labels):
        h.append("#define C%d_%s 0x%04xu" % (n, cident(c.labels[a]), a))
    h += ["#endif", ""]
    with open(os.path.join(out, cpu + "_labels.h"), "w") as f:
        f.write("\n".join(h))


def model(setname, cpu):
    c = gen.Cpu(setname, cpu)
    c.run()
    c.finish_labels()
    return c


def draft(setname, spec, cc):
    cpu, label = spec.split(":")
    c = model(setname, cpu)
    byname = {v: k for k, v in c.labels.items()}
    if label not in byname:
        sys.exit("draft: no label %s in %s" % (label, cpu))
    entries = set()
    for a, zi in c.insn.items():
        if zi.flow == "call" and zi.target is not None:
            entries.add(zi.target)
    entry = byname[label]
    seen, work, ins = set(), [entry], {}
    while work:
        a = work.pop()
        if a in seen or a not in c.insn:
            continue
        seen.add(a)
        zi = c.insn[a]
        d = Insn(c.mem, a, cc).decode()
        ins[a] = (zi, d)
        nxt = (a + zi.size) & 0xFFFF
        if zi.flow == "jump":
            if zi.target is not None and (zi.target not in entries or zi.target == entry):
                work.append(zi.target)
            continue
        if zi.flow in ("ret", "stop"):
            if zi.cond:
                work.append(nxt)
            continue
        if zi.target is not None and zi.flow != "call" and zi.target not in entries:
            work.append(zi.target)
        work.append(nxt)
    def is_rep(a):      # ED block repeat (ldir ...): own line L_LDIR, not in a block sum
        return c.mem[a] == 0xED and c.mem[(a + 1) & 0xFFFF] in (0xB0, 0xB1, 0xB8, 0xB9)

    leaders = {entry}
    for a, (zi, d) in ins.items():
        nxt = (a + zi.size) & 0xFFFF
        if is_rep(a):
            leaders.add(a)
            leaders.add(nxt)
        if zi.target is not None and zi.flow != "call" and zi.target in ins:
            leaders.add(zi.target)
        if zi.flow != "next" or zi.cond or zi.flow == "call":
            leaders.add(nxt)
    order = sorted(ins)
    out, block = [], []
    n = list(gen.sets.CPUS).index(cpu)

    def sym(a):         # nearest label at or below a: set-independent spelling (C44)
        b = max(x for x in c.labels if x <= a)
        return "C%d_%s" % (n, cident(c.labels[b])) + ("+%d" % (a - b) if a != b else "")

    def flush():
        if not block:
            return
        if is_rep(block[0][0]):
            a = block[0][0]
            if c.mem[a + 1] != 0xB0:
                sys.exit("draft: only ldir is supported (0x%04x)" % a)
            out.append("/* 0x%04x */ L_LDIR(%s);   /* ldir: 16 T + 5 T per repeat, M1 2 each */" % (a, sym(a)))
            del block[:]
            return
        cyc = sum(d.cyc for _, (_, d) in block)
        m1 = sum(d.m1 for _, (_, d) in block)
        a0 = block[0][0]
        out.append("/* 0x%04x%s */ L_STEP(%s, %d, %d);   /* %s+0x%x */"
                   % (a0, (" " + c.labels[a0]) if a0 in c.labels else "", sym(a0), cyc, m1, label, a0 - entry))
        for a, (zi, d) in block:
            txt = (zi.text(lambda v: c.labels.get(v)) or "db").replace("\t", " ")
            op = c.mem[a] if c.mem[a] not in (0xDD, 0xFD, 0xED, 0xCB) else c.mem[a + 1]
            ex = ""
            if zi.cond or txt.startswith("djnz"):
                n = cc["ex"][op]
                ex = "  taken +%d" % n if n else ""
            tail = ""
            if zi.target is not None and zi.target in entries and zi.flow in ("jump",) and zi.target != entry:
                tail = "  (tail jump)"
            out.append("    0x%04x  %-32s [%2d T, M1 %d]%s%s  next %s" % (a, txt, d.cyc, d.m1, ex, tail, sym(d.next)))
        del block[:]

    prev = None
    for a in order:
        if a in leaders or (prev is not None and (prev + ins[prev][0].size) & 0xFFFF != a):
            flush()
        block.append((a, ins[a]))
        prev = a
    flush()
    print("\n".join(out))
    return 0


def main(argv):
    import argparse
    ap = argparse.ArgumentParser()
    ap.add_argument("set")
    ap.add_argument("--cpus")
    ap.add_argument("--draft")
    ap.add_argument("--z80c", required=True)
    ap.add_argument("--out")
    a = ap.parse_args(argv)
    cc = load_tables(a.z80c)
    if a.draft:
        return draft(a.set, a.draft, cc)
    if a.cpus is None or not a.out:
        sys.exit("cgen: --cpus and --out required")
    os.makedirs(a.out, exist_ok=True)
    cpus = [c for c in a.cpus.split(",") if c]
    ncpu = len(gen.sets.CPUS)
    counts, files = {}, []
    for cpu in cpus:
        if cpu not in gen.sets.CPUS:
            sys.exit("cgen: unknown CPU %s" % cpu)
    for cpu in gen.sets.CPUS:
        c = model(a.set, cpu)
        labels_header(a.set, cpu, c, a.out)
        if cpu not in cpus:
            continue
        mods, n = gen_cpu(a.set, cpu, cc, a.out, c)
        counts[cpu] = n
        files += [m + ".c" for m in mods] + [cpu + "_gen.c"]
        print("cgen: %s %s: %d heads in %s" % (a.set, cpu, n, ", ".join(mods)))
    t = ["/* Generated by tooling/z80/cgen.py (%s). Do not edit. */" % a.set, '#include "cpugen.h"']
    t += ['#include "%s_gen.h"' % c for c in cpus]
    t += ["", "const CpuGen galaga_cpugen[%d] = {" % ncpu]
    for c in gen.sets.CPUS:
        if c in cpus:
            t.append("    { %s_execute, %s_exec_insn, %s_heads, %d }," % (c, c, c, counts[c]))
        else:
            t.append("    { 0, 0, 0, 0 },")
    t += ["};", ""]
    with open(os.path.join(a.out, "gen_cpus.c"), "w") as f:
        f.write("\n".join(t))
    # one translation unit for the build (module file names vary per set)
    u = ["/* Generated by tooling/z80/cgen.py (%s). Do not edit. */" % a.set]
    u += ['#include "%s"' % n for n in files + ["gen_cpus.c"]]
    with open(os.path.join(a.out, "gen_all.c"), "w") as f:
        f.write("\n".join(u) + "\n")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
