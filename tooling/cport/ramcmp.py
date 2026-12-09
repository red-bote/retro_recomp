#!/usr/bin/env python3
"""Per-frame RAM comparison (galaga SPEC-cport.md C6, C12; tooling/mame/SPEC-trace.md T12).

  ramcmp.py <a.ram> <b.ram> [--max N]

Files: records [frame u32 LE][RAM bytes of machine.py RAMDUMP range], as written
by `trace.py ramdump` (MAME reference) and by the C core runner. Reports the first
differing frame with up to N differing addresses (names from EQUATE_FILES), then
the number of differing frames. Exit 0 if identical over the common frame range,
1 otherwise. Machine from MACHINE_DIR.
"""
import bisect, os, re, struct, sys
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "common"))
import machine_loader
m = machine_loader.load()


def equates():
    """value -> name for RAM equates (nearest name below for offsets)."""
    eq = {}
    for inc in getattr(m, "EQUATE_FILES", []):
        for line in open(os.path.join(m.ROOT, inc)):
            mt = re.match(r"^\s*([A-Z_][A-Z0-9_]*)\s*=\s*(0x[0-9A-Fa-f]+)", line)
            if mt:
                eq.setdefault(int(mt.group(2), 16), mt.group(1))
    return eq


class Names:
    def __init__(self):
        e = {v: k for v, k in equates().items() if v >= 0x100}
        self.keys = sorted(e)
        self.e = e

    def __call__(self, a):
        i = bisect.bisect_right(self.keys, a) - 1
        if i < 0 or a - self.keys[i] > 0xFF:
            return "0x%04x" % a
        b = self.keys[i]
        return self.e[b] if a == b else "%s+0x%02X" % (self.e[b], a - b)


def frames(path, n):
    d = open(path, "rb").read()
    rec = n + 4
    if len(d) % rec:
        sys.exit("%s: size %d not a multiple of %d" % (path, len(d), rec))
    return {struct.unpack_from("<I", d, i)[0]: d[i + 4:i + rec] for i in range(0, len(d), rec)}


def main(argv):
    if len(argv) < 2:
        sys.exit(__doc__)
    mx = int(argv[argv.index("--max") + 1]) if "--max" in argv else 16
    _, s, e = m.RAMDUMP
    n = e - s + 1
    fa, fb = frames(argv[0], n), frames(argv[1], n)
    common = sorted(set(fa) & set(fb))
    if not common:
        sys.exit("no common frames")
    nm = Names()
    bad = [f for f in common if fa[f] != fb[f]]
    print("frames: a %d, b %d, common %d-%d" % (len(fa), len(fb), common[0], common[-1]))
    if not bad:
        print("identical over %d common frames" % len(common))
        return 0
    f = bad[0]
    diff = [i for i in range(n) if fa[f][i] != fb[f][i]]
    print("first difference: frame %d, %d addresses" % (f, len(diff)))
    for i in diff[:mx]:
        print("  %04x %-26s a %02x  b %02x" % (s + i, nm(s + i), fa[f][i], fb[f][i]))
    print("frames differing: %d of %d (first %d, last %d)" % (len(bad), len(common), bad[0], bad[-1]))
    return 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
