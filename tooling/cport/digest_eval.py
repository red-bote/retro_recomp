#!/usr/bin/env python3
"""Digest strength check for the Z80 flag test (galaga SPEC-cport.md 4.7).

  digest_eval.py <dir>      <dir>/case_<test>.txt: per-case listing of each test
                            (`flagtest <name>` output, "D E A F" hex per line)

Applies structured mutations to every test's (A, F) sequence (one bit of A or F
flipped in the cases selected by a pattern: all, D = E, odd cases, D bit i,
E bit j, D_i XOR E_j, D_i AND E_j, three random halves) and counts mutations each
digest candidate leaves undetected. The flag test uses per-block CRC-16 + byte
sum (row "blkcrc+sum16"); rerun after adding tests or changing the digest.
Analysis tool: needs numpy (not used by the build or the test run).
"""
import glob, os, sys
import numpy as np

D = sys.argv[1]
tests = {os.path.basename(p)[5:-4]: p for p in sorted(glob.glob(os.path.join(D, "case_*.txt")))}
c = np.arange(65536)
d, e = c >> 8, c & 0xFF
pats = {"all": np.ones(65536, bool), "d==e": d == e, "odd": (c & 1) == 1}
for i in range(8):
    pats["d%d" % i] = ((d >> i) & 1) == 1
    pats["e%d" % i] = ((e >> i) & 1) == 1
    for j in range(8):
        pats["d%d^e%d" % (i, j)] = (((d >> i) ^ (e >> j)) & 1) == 1
        pats["d%d&e%d" % (i, j)] = (((d >> i) & (e >> j)) & 1) == 1
rng = np.random.default_rng(1)
for s in range(3):
    pats["rnd%d" % s] = rng.random(65536) < 0.5

T = []
for i in range(256):
    x = i << 8
    for _ in range(8):
        x = ((x << 1) ^ (0x1021 if x & 0x8000 else 0)) & 0xFFFF
    T.append(x)


def crc_err(err, block):
    """CRC (init 0) of the error byte stream; per block of `block` cases if given.
    Returns True if detected (any nonzero)."""
    crc = 0
    for n, b in enumerate(err):
        crc = ((crc << 8) ^ T[(crc >> 8) ^ b]) & 0xFFFF
        if block and (n + 1) % (2 * block) == 0:
            if crc:
                return True
            crc = 0
    return crc != 0


# CRC detection depends only on the error pattern (linear): one pass per pattern/bit
crc_full, crc_blk = {}, {}
for pn, pm in pats.items():
    for k in range(16):
        err = np.zeros(131072, np.uint8)
        err[(2 * c + (0 if k < 8 else 1))[pm]] = 1 << (k & 7)
        eb = err.tobytes()
        crc_full[pn, k] = crc_err(eb, 0)
        crc_blk[pn, k] = crc_err(eb, 256)
print("CRC full: undetected patterns %d of %d" % (sum(not v for v in crc_full.values()), len(crc_full)))
print("CRC per block: undetected patterns %d of %d" % (sum(not v for v in crc_blk.values()), len(crc_blk)))

N = 65536
wt = (N - c).astype(np.int64)
res = {"crc+sum16": 0, "blkcrc+sum16": 0, "fletcher32": 0, "crc+fletcher32": 0}
tot = 0
for tn, p in tests.items():
    a = np.loadtxt(p, dtype=str, usecols=(2, 3))
    A = np.array([int(x, 16) for x in a[:, 0]], np.int64)
    F = np.array([int(x, 16) for x in a[:, 1]], np.int64)

    def sums(A, F):
        w = A * 256 + F
        return int((A + F).sum() % 65536), (int(w.sum() % 65535), int((w * wt).sum() % 65535))
    s0, f0 = sums(A, F)
    for pn, pm in pats.items():
        for k in range(16):
            A2, F2 = A.copy(), F.copy()
            if k < 8:
                A2[pm] ^= 1 << k
            else:
                F2[pm] ^= 1 << (k - 8)
            s1, f1 = sums(A2, F2)
            tot += 1
            res["crc+sum16"] += (not crc_full[pn, k]) and s1 == s0
            res["blkcrc+sum16"] += (not crc_blk[pn, k]) and s1 == s0
            res["fletcher32"] += f1 == f0
            res["crc+fletcher32"] += (not crc_full[pn, k]) and f1 == f0
print("mutations: %d (%d tests x %d patterns x 16 bits)" % (tot, len(tests), len(pats)))
for k, v in res.items():
    print("%-16s undetected %d" % (k, v))
