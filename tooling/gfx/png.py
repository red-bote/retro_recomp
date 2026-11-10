"""Indexed PNG read/write, Python stdlib only (tooling/gfx/SPEC.md X9).

write(path, width, height, rows, plte): rows = list of bytes-like of palette
indices (one byte per pixel); plte = list of (r, g, b), <= 256 entries.
read(path) -> (width, height, rows, plte): accepts color type 3, bit depth
1/2/4/8, non-interlaced, filters 0-4; rows returned as one byte per pixel.
"""
import struct, zlib

SIG = b"\x89PNG\r\n\x1a\n"


def _chunk(typ, data):
    return (struct.pack(">I", len(data)) + typ + data
            + struct.pack(">I", zlib.crc32(typ + data) & 0xFFFFFFFF))


def write(path, width, height, rows, plte):
    if not 1 <= len(plte) <= 256:
        raise ValueError("PLTE needs 1-256 entries")
    raw = b"".join(b"\x00" + bytes(r) for r in rows)
    data = (SIG
            + _chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 3, 0, 0, 0))
            + _chunk(b"PLTE", b"".join(bytes(c) for c in plte))
            + _chunk(b"IDAT", zlib.compress(raw, 9))
            + _chunk(b"IEND", b""))
    with open(path, "wb") as f:
        f.write(data)


def _chunks(buf, path):
    if buf[:8] != SIG:
        raise ValueError("%s: not a PNG file" % path)
    pos = 8
    while pos < len(buf):
        n, typ = struct.unpack(">I4s", buf[pos:pos + 8])
        data = buf[pos + 8:pos + 8 + n]
        crc = struct.unpack(">I", buf[pos + 8 + n:pos + 12 + n])[0]
        if zlib.crc32(typ + data) & 0xFFFFFFFF != crc:
            raise ValueError("%s: bad CRC in %s chunk" % (path, typ.decode("latin-1")))
        yield typ, data
        pos += 12 + n


def _paeth(a, b, c):
    p = a + b - c
    pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
    if pa <= pb and pa <= pc:
        return a
    return b if pb <= pc else c


def read(path):
    with open(path, "rb") as f:
        buf = f.read()
    ihdr, plte, idat = None, [], []
    for typ, data in _chunks(buf, path):
        if typ == b"IHDR":
            ihdr = struct.unpack(">IIBBBBB", data)
        elif typ == b"PLTE":
            plte = [tuple(data[i:i + 3]) for i in range(0, len(data), 3)]
        elif typ == b"IDAT":
            idat.append(data)
    if ihdr is None:
        raise ValueError("%s: missing IHDR" % path)
    w, h, depth, ctype, _, _, interlace = ihdr
    if ctype != 3 or depth not in (1, 2, 4, 8) or interlace != 0:
        raise ValueError("%s: need indexed (palette) color, bit depth 1/2/4/8, "
                         "non-interlaced; got color type %d, depth %d, interlace %d"
                         % (path, ctype, depth, interlace))
    raw = zlib.decompress(b"".join(idat))
    stride = (w * depth + 7) // 8
    rows, prev, pos = [], bytearray(stride), 0
    for _ in range(h):
        ft, line = raw[pos], bytearray(raw[pos + 1:pos + 1 + stride])
        pos += 1 + stride
        for i in range(stride):
            a = line[i - 1] if i >= 1 else 0      # bpp = 1 byte for indexed
            b, c = prev[i], (prev[i - 1] if i >= 1 else 0)
            if ft == 1:
                line[i] = (line[i] + a) & 0xFF
            elif ft == 2:
                line[i] = (line[i] + b) & 0xFF
            elif ft == 3:
                line[i] = (line[i] + ((a + b) >> 1)) & 0xFF
            elif ft == 4:
                line[i] = (line[i] + _paeth(a, b, c)) & 0xFF
            elif ft != 0:
                raise ValueError("%s: bad filter type %d" % (path, ft))
        prev = line
        if depth == 8:
            rows.append(bytes(line[:w]))
        else:
            per, mask = 8 // depth, (1 << depth) - 1
            px = bytearray(w)
            for x in range(w):
                px[x] = (line[x // per] >> (8 - depth * (x % per + 1))) & mask
            rows.append(bytes(px))
    return w, h, rows, plte
