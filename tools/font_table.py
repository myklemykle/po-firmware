#!/usr/bin/env python3
"""Generate src/font_table.h from fonts/3x4bit.ttf: printable ASCII as 3x4 pixel glyphs.

Reads the TrueType outlines directly (standard library only) and samples each pixel at its
centre. Each glyph is a uint16_t, row by row from the top, 3 bits a row with the leftmost
pixel in the highest bit: row r, column c is bit (11 - 3r - c).
"""
import os
import struct
import sys

FONT = os.path.join(os.path.dirname(__file__), "..", "fonts", "3x4bit.ttf")
COLS, ROWS = 3, 4
FIRST, LAST = 32, 126


def tables(d):
    count = struct.unpack(">H", d[4:6])[0]
    out = {}
    for i in range(count):
        tag, _, off, length = struct.unpack(">4sIII", d[12 + 16 * i:28 + 16 * i])
        out[tag.decode()] = d[off:off + length]
    return out


def char_map(cmap):
    """Format 4 subtable: code point -> glyph index."""
    count = struct.unpack(">H", cmap[2:4])[0]
    for i in range(count):
        _, _, off = struct.unpack(">HHI", cmap[4 + 8 * i:12 + 8 * i])
        if struct.unpack(">H", cmap[off:off + 2])[0] == 4:
            break
    else:
        sys.exit("no format 4 cmap")
    t = cmap[off:]
    segs = struct.unpack(">H", t[6:8])[0] // 2
    ends = struct.unpack(">%dH" % segs, t[14:14 + 2 * segs])
    p = 16 + 2 * segs
    starts = struct.unpack(">%dH" % segs, t[p:p + 2 * segs])
    deltas = struct.unpack(">%dh" % segs, t[p + 2 * segs:p + 4 * segs])
    range_at = p + 4 * segs
    ranges = struct.unpack(">%dH" % segs, t[range_at:range_at + 2 * segs])
    out = {}
    for s in range(segs):
        for c in range(starts[s], ends[s] + 1):
            if c == 0xFFFF:
                continue
            if ranges[s] == 0:
                g = (c + deltas[s]) & 0xFFFF
            else:
                at = range_at + 2 * s + ranges[s] + 2 * (c - starts[s])
                g = struct.unpack(">H", t[at:at + 2])[0]
                g = (g + deltas[s]) & 0xFFFF if g else 0
            out[c] = g
    return out


def contours(glyf, loca, long_loca, g):
    """A simple glyph's contours as lists of on-curve points (pixel fonts have no curves)."""
    if long_loca:
        start, end = struct.unpack(">II", loca[4 * g:4 * g + 8])
    else:
        start, end = (2 * v for v in struct.unpack(">HH", loca[2 * g:2 * g + 4]))
    if start == end:
        return []
    t = glyf[start:end]
    n = struct.unpack(">h", t[0:2])[0]
    assert n >= 0, "composite glyphs aren't supported"
    end_pts = struct.unpack(">%dH" % n, t[10:10 + 2 * n])
    points = end_pts[-1] + 1
    p = 10 + 2 * n
    p += 2 + struct.unpack(">H", t[p:p + 2])[0]  # skip instructions
    flags = []
    while len(flags) < points:
        f = t[p]
        p += 1
        flags.append(f)
        if f & 8:
            flags.extend([f] * t[p])
            p += 1
    coords = []
    for short, same in ((2, 16), (4, 32)):
        v, vals = 0, []
        for f in flags:
            if f & short:
                d = t[p]
                p += 1
                v += d if f & same else -d
            elif not f & same:
                v += struct.unpack(">h", t[p:p + 2])[0]
                p += 2
            vals.append(v)
        coords.append(vals)
    out, first = [], 0
    for last in end_pts:
        out.append(list(zip(coords[0][first:last + 1], coords[1][first:last + 1])))
        first = last + 1
    return out


def inside(x, y, polys):
    """Nonzero winding."""
    wind = 0
    for poly in polys:
        for (x0, y0), (x1, y1) in zip(poly, poly[1:] + poly[:1]):
            if (y0 <= y) != (y1 <= y):
                cross = x0 + (y - y0) * (x1 - x0) / (y1 - y0)
                if cross > x:
                    wind += 1 if y1 > y0 else -1
    return wind != 0


def main():
    d = open(FONT, "rb").read()
    t = tables(d)
    em = struct.unpack(">H", t["head"][18:20])[0]
    long_loca = struct.unpack(">h", t["head"][50:52])[0] == 1
    cmap = char_map(t["cmap"])
    # Pixel size from the font's advance for "0", which is one column wider than the glyph.
    hmetrics = struct.unpack(">H", t["hhea"][34:36])[0]
    g0 = cmap[ord("0")]
    advance = struct.unpack(">H", t["hmtx"][4 * min(g0, hmetrics - 1):4 * min(g0, hmetrics - 1) + 2])[0]
    pixel = advance / (COLS + 1)
    # The baseline is the bottom of the glyph box: find the lowest pixel row "A" uses.
    polys_a = contours(t["glyf"], t["loca"], long_loca, cmap[ord("A")])
    base = min(y for poly in polys_a for _, y in poly)

    glyphs, preview = [], []
    for c in range(FIRST, LAST + 1):
        polys = contours(t["glyf"], t["loca"], long_loca, cmap.get(c, 0))
        bits = 0
        rows = []
        for r in range(ROWS):
            row = ""
            for col in range(COLS):
                x = (col + 0.5) * pixel
                y = base + (ROWS - r - 0.5) * pixel
                on = inside(x, y, polys)
                bits |= on << (11 - 3 * r - col)
                row += "#" if on else "."
            rows.append(row)
        glyphs.append(bits)
        preview.append((chr(c), rows))

    lines = ["/* Generated by tools/font_table.py from fonts/3x4bit.ttf (%d units/em). ASCII %d-%d as 3x4"
             % (em, FIRST, LAST),
             " * glyphs, rows from the top, 3 bits each, leftmost pixel highest: bit (11 - 3 row - col). */",
             "#define FONT_FIRST %d" % FIRST,
             "#define FONT_LAST %d" % LAST,
             "static const uint16_t font_3x4[%d] = {" % (LAST - FIRST + 1)]
    for i in range(0, len(glyphs), 12):
        lines.append("  " + ", ".join("0x%03x" % g for g in glyphs[i:i + 12]) + ",")
    lines.append("};")
    if "--preview" in sys.argv:
        for i in range(0, len(preview), 16):
            chunk = preview[i:i + 16]
            print("  ".join(" %s " % ch for ch, _ in chunk))
            for r in range(ROWS):
                print("  ".join(rows[r] for _, rows in chunk))
            print()
    else:
        print("\n".join(lines))


if __name__ == "__main__":
    main()
