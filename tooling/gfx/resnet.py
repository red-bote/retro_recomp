# license:BSD-3-Clause
# copyright-holders:Couriersud
"""Resistor network weights for palette PROM decoding.

Python port of compute_resistor_weights() and combine_weights() from MAME
src/emu/video/resnet.cpp / resnet.h (BSD-3-Clause, Couriersud). Used for
display colors only; has no effect on built ROM images.
"""


def compute_resistor_weights(minval, maxval, scaler, nets):
    """nets: list of (resistances, pulldown, pullup), 1-3 entries.
    Returns one weight list per net, scaled as MAME does (scaler < 0:
    autoscale to the network with the greatest maximum output)."""
    assert minval < maxval and 1 <= len(nets) <= 3
    w = []
    for res, pd, pu in nets:
        wn = []
        for n in range(len(res)):
            r0 = 1.0 / 1e12 if pd == 0 else 1.0 / pd
            r1 = 1.0 / 1e12 if pu == 0 else 1.0 / pu
            for j, rj in enumerate(res):
                if rj == 0:
                    continue
                if j == n:
                    r1 += 1.0 / rj
                else:
                    r0 += 1.0 / rj
            r0, r1 = 1.0 / r0, 1.0 / r1
            vout = (maxval - minval) * r0 / (r1 + r0) + minval
            wn.append(min(max(vout, float(minval)), float(maxval)))
        w.append(wn)
    max_out = [sum(wn) for wn in w]
    scale = maxval / max(max_out) if scaler < 0.0 else scaler
    return [[x * scale for x in wn] for wn in w]


def combine_weights(tab, bits):
    """sum(tab[i] * bits[i]) rounded as MAME (int(x + 0.5))."""
    return int(sum(t * b for t, b in zip(tab, bits)) + 0.5)
