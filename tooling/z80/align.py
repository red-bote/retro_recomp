"""Address alignment between two ROM sets of one machine (galaga SPEC D25, D33).

amap(m, set_a, set_b, cpu) -> {addr_a: addr_b} from difflib.SequenceMatcher
over the CPU's concatenated program chips (no autojunk); chips with address gaps
(dkong sound CPU) form separate runs, aligned run by run (both sets need the same
number of runs). Equal blocks and
same-length replace blocks (changed absolute address bytes) are mapped;
inserts, deletes and unequal-length replaces are not.

Anchors (hand-written, optional): hints/<set_b>/<cpu>.anchors, lines
    anchor <a_start> <a_end> <b_start>   [# comment]
map set_a range a_start..a_end to set_b from b_start, overriding difflib.
Used where byte alignment is ambiguous, e.g. pointer tables whose entries
all shifted (only the high bytes match).
"""
import difflib
import os


def cpu_runs(m, setname, cpu):
    """[(base, bytes)] per run of address-contiguous chips, in chip order."""
    runs = []
    for _, mod, romfile, b, size in m.chips(setname, cpu):
        with open(m.ref_path(m.ROOT, setname, romfile), "rb") as f:
            data = f.read()
        if runs and runs[-1][0] + len(runs[-1][1]) == b:
            runs[-1][1].extend(data)
        else:
            runs.append((b, bytearray(data)))
    return [(b, bytes(d)) for b, d in runs]


def anchors(m, set_b, cpu):
    """-> [(a_start, a_end, b_start)] from hints/<set_b>/<cpu>.anchors."""
    path = os.path.join(m.ROOT, "hints", set_b, cpu + ".anchors")
    out = []
    if not os.path.exists(path):
        return out
    for n, line in enumerate(open(path), 1):
        f = line.split("#", 1)[0].split()
        if not f:
            continue
        if f[0] != "anchor" or len(f) != 4:
            raise SystemExit("%s:%d: expected 'anchor <a_start> <a_end> <b_start>'" % (path, n))
        a, e, b = (int(x, 0) for x in f[1:])
        if e < a:
            raise SystemExit("%s:%d: empty range" % (path, n))
        out.append((a, e, b))
    return out


def amap(m, set_a, set_b, cpu):
    ra, rb = cpu_runs(m, set_a, cpu), cpu_runs(m, set_b, cpu)
    if len(ra) != len(rb):
        raise SystemExit("%s / %s %s: different number of contiguous chip runs" % (set_a, set_b, cpu))
    out = {}
    for (base_a, a), (base_b, b) in zip(ra, rb):
        sm = difflib.SequenceMatcher(None, a, b, autojunk=False)
        for tag, i1, i2, j1, j2 in sm.get_opcodes():
            if tag == "equal" or (tag == "replace" and i2 - i1 == j2 - j1):
                for k in range(i2 - i1):
                    out[base_a + i1 + k] = base_b + j1 + k
    for a0, a1, b0 in anchors(m, set_b, cpu):
        targets = set(range(b0, b0 + a1 - a0 + 1))
        out = {k: v for k, v in out.items() if v not in targets}
        for k in range(a1 - a0 + 1):
            out[a0 + k] = b0 + k
    return out
