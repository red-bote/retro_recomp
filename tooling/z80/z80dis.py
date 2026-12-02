"""Z80 instruction decoder emitting ASxxxx (asez80 .z80 mode) syntax.

decode(mem, addr) -> Insn. Operands that carry an address are returned as
Ref objects so the emitter can substitute symbols. Encodings that asez80
would not reproduce byte-identically (undocumented forms, redundant
prefixes, ED alternate encodings) are returned with mnem=None so the
emitter writes them as .db.
"""

R = ["b", "c", "d", "e", "h", "l", "(hl)", "a"]
RP = ["bc", "de", "hl", "sp"]
RP2 = ["bc", "de", "hl", "af"]
CC = ["nz", "z", "nc", "c", "po", "pe", "p", "m"]
ALU = ["add a,", "adc a,", "sub ", "sbc a,", "and ", "xor ", "or ", "cp "]
ROT = ["rlc", "rrc", "rl", "rr", "sla", "sra", None, "srl"]  # sll undocumented
X0Z7 = ["rlca", "rrca", "rla", "rra", "daa", "cpl", "scf", "ccf"]
BLI = {(4, 0): "ldi", (4, 1): "cpi", (4, 2): "ini", (4, 3): "outi",
       (5, 0): "ldd", (5, 1): "cpd", (5, 2): "ind", (5, 3): "outd",
       (6, 0): "ldir", (6, 1): "cpir", (6, 2): "inir", (6, 3): "otir",
       (7, 0): "lddr", (7, 1): "cpdr", (7, 2): "indr", (7, 3): "otdr"}


def h8(v):
    return "#0x%02x" % v


class Ref:
    """Address-valued operand. fmt contains '{}' for the symbol/number."""
    __slots__ = ("value", "fmt", "kind")

    def __init__(self, value, fmt, kind):
        self.value = value & 0xFFFF
        self.fmt = fmt      # e.g. "{}", "#{}", "({})"
        self.kind = kind    # "jump", "call", "rel", "imm16", "mem"

    def text(self, sym=None):
        return self.fmt.format(sym if sym else "0x%04x" % self.value)


class Insn:
    __slots__ = ("addr", "size", "mnem", "ops", "flow", "target", "cond", "note")

    def __init__(self, addr, size, mnem, ops=(), flow="next", target=None, cond=False, note=None):
        self.addr = addr
        self.size = size
        self.mnem = mnem      # None -> emit as .db
        self.ops = list(ops)  # str or Ref
        # flow: "next" (falls through), "jump" (uncond, no fall), "call",
        #       "ret" (no fall), "stop" (indirect jump, no fall)
        self.flow = flow
        self.target = target  # branch/call target or None
        self.cond = cond      # conditional branch/ret (falls through)
        self.note = note      # comment for .db-emitted instructions

    def text(self, symfn=lambda v: None):
        if self.mnem is None:
            return None
        parts = []
        for o in self.ops:
            parts.append(o.text(symfn(o.value)) if isinstance(o, Ref) else o)
        return self.mnem + ("\t" + ",".join(parts) if parts else "")


def _s8(b):
    return b - 256 if b >= 128 else b


def _idx(reg, d):
    return "(%s%+d)" % (reg, d) if d else "(%s+0)" % reg


def decode(mem, addr):
    """mem: bytes-like indexed by absolute address (len 0x10000)."""
    def b(i):
        return mem[(addr + i) & 0xFFFF]

    def w(i):
        return b(i) | (b(i + 1) << 8)

    op = b(0)
    if op == 0xCB:
        return _cb(addr, b(1), 2, None, None)
    if op == 0xED:
        return _ed(addr, b, w)
    if op in (0xDD, 0xFD):
        return _ix(addr, b, w, "ix" if op == 0xDD else "iy")
    return _main(addr, op, b, w, 0, None)


def _main(addr, op, b, w, pre, ixr):
    """Unprefixed opcode at offset pre (pre=1 when DD/FD consumed).
    ixr: None, or index register name when called from _ix with substitution
    already validated."""
    x, y, z = op >> 6, (op >> 3) & 7, op & 7
    p, q = y >> 1, y & 1
    o = pre + 1  # offset of first operand byte
    I = lambda m, ops=(), sz=0, **k: Insn(addr, o + sz, m, ops, **k)
    if x == 0:
        if z == 0:
            if y == 0:
                return I("nop")
            if y == 1:
                return I("ex", ["af", "af'"])
            t = (addr + o + 1 + _s8(b(o))) & 0xFFFF
            if y == 2:
                return I("djnz", [Ref(t, "{}", "rel")], 1, flow="next", target=t, cond=True)
            if y == 3:
                return I("jr", [Ref(t, "{}", "rel")], 1, flow="jump", target=t)
            return I("jr", [CC[y - 4], Ref(t, "{}", "rel")], 1, target=t, cond=True)
        if z == 1:
            if q == 0:
                return I("ld", [RP[p], Ref(w(o), "#{}", "imm16")], 2)
            return I("add", ["hl", RP[p]])
        if z == 2:
            if q == 0:
                return [I("ld", ["(bc)", "a"]), I("ld", ["(de)", "a"]),
                        I("ld", [Ref(w(o), "({})", "mem"), "hl"], 2),
                        I("ld", [Ref(w(o), "({})", "mem"), "a"], 2)][p]
            return [I("ld", ["a", "(bc)"]), I("ld", ["a", "(de)"]),
                    I("ld", ["hl", Ref(w(o), "({})", "mem")], 2),
                    I("ld", ["a", Ref(w(o), "({})", "mem")], 2)][p]
        if z == 3:
            return I("inc" if q == 0 else "dec", [RP[p]])
        if z == 4:
            return I("inc", [R[y]])
        if z == 5:
            return I("dec", [R[y]])
        if z == 6:
            return I("ld", [R[y], h8(b(o))], 1)
        return I(X0Z7[y])
    if x == 1:
        if op == 0x76:
            return I("halt")
        if y == z and y < 4:
            # ld b,b / ld c,c / ld d,d / ld e,e: eZ80 mode-suffix opcodes, rejected by asez80
            return Insn(addr, 1, None, note="ld %s,%s" % (R[y], R[z]))
        return I("ld", [R[y], R[z]])
    if x == 2:
        m = ALU[y].rstrip(",").rstrip()
        if ALU[y].endswith(","):
            return I(ALU[y].split()[0], ["a", R[z]])
        return I(m, [R[z]])
    # x == 3
    if z == 0:
        return I("ret", [CC[y]], flow="next", cond=True)
    if z == 1:
        if q == 0:
            return I("pop", [RP2[p]])
        return [I("ret", flow="ret"), I("exx"), I("jp", ["(hl)"], flow="stop"),
                I("ld", ["sp", "hl"])][p]
    if z == 2:
        t = w(o)
        return I("jp", [CC[y], Ref(t, "{}", "jump")], 2, target=t, cond=True)
    if z == 3:
        if y == 0:
            t = w(o)
            return I("jp", [Ref(t, "{}", "jump")], 2, flow="jump", target=t)
        if y == 2:
            return I("out", ["(%s)" % h8(b(o)), "a"], 1)
        if y == 3:
            return I("in", ["a", "(%s)" % h8(b(o))], 1)
        return [None, None, None, None, I("ex", ["(sp)", "hl"]), I("ex", ["de", "hl"]),
                I("di"), I("ei")][y]
    if z == 4:
        t = w(o)
        return I("call", [CC[y], Ref(t, "{}", "call")], 2, flow="call", target=t, cond=True)
    if z == 5:
        if q == 0:
            return I("push", [RP2[p]])
        t = w(o)
        return I("call", [Ref(t, "{}", "call")], 2, flow="call", target=t)
    if z == 6:
        if ALU[y].endswith(","):
            return I(ALU[y].split()[0], ["a", h8(b(o))], 1)
        return I(ALU[y].strip(), [h8(b(o))], 1)
    return I("rst", ["0x%02x" % (y * 8)], flow="call", target=y * 8)


def _cb(addr, op, size, ixr, d):
    x, y, z = op >> 6, (op >> 3) & 7, op & 7
    if ixr is not None:
        if z != 6:
            return Insn(addr, size, None)  # undocumented DDCB copy-to-reg
        reg = _idx(ixr, d)
    else:
        reg = R[z]
    if x == 0:
        if ROT[y] is None:
            return Insn(addr, size, None)
        return Insn(addr, size, ROT[y], [reg])
    return Insn(addr, size, ["", "bit", "res", "set"][x], [str(y), reg])


def _ed(addr, b, w):
    op = b(1)
    x, y, z = op >> 6, (op >> 3) & 7, op & 7
    p, q = y >> 1, y & 1
    I = lambda m, ops=(), sz=0, **k: Insn(addr, 2 + sz, m, ops, **k)
    bad = Insn(addr, 2, None)
    if x == 1:
        if z == 0:
            return bad if y == 6 else I("in", [R[y], "(c)"])
        if z == 1:
            return bad if y == 6 else I("out", ["(c)", R[y]])
        if z == 2:
            return I("sbc" if q == 0 else "adc", ["hl", RP[p]])
        if z == 3:
            if p == 2:
                return Insn(addr, 4, None)  # ED alt of 22/2A
            if q == 0:
                return I("ld", [Ref(w(2), "({})", "mem"), RP[p]], 2)
            return I("ld", [RP[p], Ref(w(2), "({})", "mem")], 2)
        if z == 4:
            return I("neg") if y == 0 else bad
        if z == 5:
            if y == 0:
                return I("retn", flow="ret")
            if y == 1:
                return I("reti", flow="ret")
            return bad
        if z == 6:
            return {0: I("im", ["0"]), 2: I("im", ["1"]), 3: I("im", ["2"])}.get(y, bad)
        return [I("ld", ["i", "a"]), I("ld", ["r", "a"]), I("ld", ["a", "i"]),
                I("ld", ["a", "r"]), I("rrd"), I("rld"), bad, bad][y]
    if x == 2 and (y, z) in BLI:
        return I(BLI[(y, z)])
    return bad


def _ix(addr, b, w, ixr):
    op = b(1)
    bad = Insn(addr, 1, None)  # emit prefix alone as .db
    if op in (0xDD, 0xFD, 0xED):
        return bad
    if op == 0xCB:
        return _cb(addr, b(3), 4, ixr, _s8(b(2)))
    x, y, z = op >> 6, (op >> 3) & 7, op & 7
    p, q = y >> 1, y & 1
    I = lambda m, ops=(), sz=0, **k: Insn(addr, 2 + sz, m, ops, **k)
    d = _s8(b(2))
    m = _idx(ixr, d)
    # 16-bit HL forms
    if op == 0x21:
        return I("ld", [ixr, Ref(w(2), "#{}", "imm16")], 2)
    if op == 0x22:
        return I("ld", [Ref(w(2), "({})", "mem"), ixr], 2)
    if op == 0x2A:
        return I("ld", [ixr, Ref(w(2), "({})", "mem")], 2)
    if op == 0x23:
        return I("inc", [ixr])
    if op == 0x2B:
        return I("dec", [ixr])
    if x == 0 and z == 1 and q == 1:
        return I("add", [ixr, ixr if p == 2 else RP[p]])
    if op == 0xE1:
        return I("pop", [ixr])
    if op == 0xE5:
        return I("push", [ixr])
    if op == 0xE3:
        return I("ex", ["(sp)", ixr])
    if op == 0xE9:
        return I("jp", ["(%s)" % ixr], flow="stop")
    if op == 0xF9:
        return I("ld", ["sp", ixr])
    # (HL) memory forms
    if op == 0x34:
        return I("inc", [m], 1)
    if op == 0x35:
        return I("dec", [m], 1)
    if op == 0x36:
        return I("ld", [m, h8(b(3))], 2)
    if x == 1 and op != 0x76:
        if z == 6 and y != 6:
            return I("ld", [R[y], m], 1)
        if y == 6 and z != 6:
            return I("ld", [m, R[z]], 1)
        return _ix_half(addr, op, b, ixr) or bad
    if x == 2 and z == 6:
        if ALU[y].endswith(","):
            return I(ALU[y].split()[0], ["a", m], 1)
        return I(ALU[y].strip(), [m], 1)
    und = _ix_half(addr, op, b, ixr)
    return und if und else bad


def _ix_half(addr, op, b, ixr):
    """Undocumented DD/FD forms on the index register halves (H -> ixh,
    L -> ixl): returned as .db (mnem None) with the mnemonic as note, since
    asez80 does not assemble them (galaga SPEC D35)."""
    x, y, z = op >> 6, (op >> 3) & 7, op & 7
    half = lambda r: {4: ixr + "h", 5: ixr + "l"}.get(r, R[r])
    U = lambda size, text: Insn(addr, size, None, note=text)
    if x == 0 and y in (4, 5):
        if z == 4:
            return U(2, "inc %s" % half(y))
        if z == 5:
            return U(2, "dec %s" % half(y))
        if z == 6:
            return U(3, "ld %s,%s" % (half(y), h8(b(2))))
    if x == 1 and 6 not in (y, z) and (y in (4, 5) or z in (4, 5)):
        return U(2, "ld %s,%s" % (half(y), half(z)))
    if x == 2 and z in (4, 5):
        a = ALU[y]
        return U(2, (a + half(z)) if a.endswith(",") else (a.strip() + " " + half(z)))
    return None
