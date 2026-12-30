#!/usr/bin/env python3
"""Digest strength check for the Z80 flag test (galaga SPEC-cport.md 4.7).

  digest_eval.py <dir>      <dir>/case_<test>.txt: per-case listing of each test
                            (`flagtest <name>` output: "D E <captured bytes>" hex)

Applies structured mutations to every test's captured bytes (one bit of one
captured byte flipped in the cases selected by a pattern: all, D = E, odd cases,
D bit i, E bit j, D_i XOR E_j, D_i AND E_j, three random halves) and counts the
mutations the flag test digest leaves undetected: per D block (256 cases)
CRC-16/CCITT (init 0xFFFF) and 16-bit byte sum, a mutation is detected if any
block's CRC or sum changes. Rerun after adding tests or changing the digest.

CRC part in closed form: the CRC is linear, a flipped bit with n bits after it
in the block changes the CRC by x^(n+16) mod G; per block the changes XOR.
Analysis tool: needs numpy (not used by the build or the test run).
"""
import glob, os, sys
import numpy as np

POLY = 0x11021


def patterns():
    c = np.arange(65536)
    d, e = c >> 8, c & 0xFF
    p = {"all": np.ones(65536, bool), "d==e": d == e, "odd": (c & 1) == 1}
    for i in range(8):
        p["d%d" % i] = ((d >> i) & 1) == 1
        p["e%d" % i] = ((e >> i) & 1) == 1
        for j in range(8):
            p["d%d^e%d" % (i, j)] = (((d >> i) ^ (e >> j)) & 1) == 1
            p["d%d&e%d" % (i, j)] = (((d >> i) & (e >> j)) & 1) == 1
    rng = np.random.default_rng(1)
    for s in range(3):
        p["rnd%d" % s] = rng.random(65536) < 0.5
    return {k: v.reshape(256, 256) for k, v in p.items()}


def contrib(ncap):
    """C[e, j, k]: CRC change for bit k of captured byte j of case e in a block."""
    nbits = 256 * ncap * 8
    pw = np.zeros(nbits, np.int64)
    r = 0x1021                                   # x^16 mod G
    for n in range(nbits):
        pw[n] = r
        r <<= 1
        if r & 0x10000:
            r ^= POLY
    C = np.zeros((256, ncap, 8), np.int64)
    for e in range(256):
        for j in range(ncap):
            for k in range(8):
                p = (e * ncap + j) * 8 + (7 - k)  # MSB first
                C[e, j, k] = pw[nbits - 1 - p]
    return C


def main(argv):
    if len(argv) != 1:
        sys.exit(__doc__)
    files = sorted(glob.glob(os.path.join(argv[0], "case_*.txt")))
    pats = patterns()
    cache, tot, und = {}, 0, []
    for path in files:
        name = os.path.basename(path)[5:-4]
        rows = [l.split() for l in open(path)]
        V = np.array([[int(x, 16) for x in r[2:]] for r in rows], np.int64).reshape(256, 256, -1)
        ncap = V.shape[2]
        if ncap not in cache:
            cache[ncap] = contrib(ncap)
        C = cache[ncap]
        for j in range(ncap):
            for k in range(8):
                bits = [((C[:, j, k] >> b) & 1) for b in range(16)]
                sign = np.where((V[:, :, j] >> k) & 1, -1, 1) << k
                for pn, M in pats.items():
                    Mi = M.astype(np.int64)
                    crc_chg = np.zeros(256, bool)
                    for b in range(16):
                        crc_chg |= (Mi @ bits[b]) % 2 == 1
                    sum_chg = (Mi * sign).sum(axis=1) % 65536 != 0
                    tot += 1
                    if not (crc_chg | sum_chg).any():
                        und.append((name, j, k, pn))
    print("tests %d, mutations %d, undetected %d" % (len(files), tot, len(und)))
    for u in und[:20]:
        print("undetected: %s byte %d bit %d pattern %s" % u)
    return 1 if und else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
