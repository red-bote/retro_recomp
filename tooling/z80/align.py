"""Address alignment between two ROM sets of one machine (galaga SPEC D25).

amap(m, set_a, set_b, cpu) -> {addr_a: addr_b} from difflib.SequenceMatcher
over the CPU's concatenated program chips (no autojunk). Equal blocks and
same-length replace blocks (changed absolute address bytes) are mapped;
inserts, deletes and unequal-length replaces are not.
"""
import difflib


def cpu_image(m, setname, cpu):
    chips = m.chips(setname, cpu)
    base = chips[0][3]
    img = bytearray()
    for _, mod, romfile, b, size in chips:
        assert b == base + len(img), "non-contiguous chips for %s %s" % (setname, cpu)
        with open(m.ref_path(m.ROOT, setname, romfile), "rb") as f:
            img += f.read()
    return base, bytes(img)


def amap(m, set_a, set_b, cpu):
    base_a, a = cpu_image(m, set_a, cpu)
    base_b, b = cpu_image(m, set_b, cpu)
    sm = difflib.SequenceMatcher(None, a, b, autojunk=False)
    out = {}
    for tag, i1, i2, j1, j2 in sm.get_opcodes():
        if tag == "equal" or (tag == "replace" and i2 - i1 == j2 - j1):
            for k in range(i2 - i1):
                out[base_a + i1 + k] = base_b + j1 + k
    return out
