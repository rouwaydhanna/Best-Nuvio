#!/usr/bin/env python3
"""Writes a small Blu-ray PGS (.sup) file for the PGS tests.

Usage: pgs_fixture.py out.sup [--long]

Two subtitles on a 1920x1080 canvas, each followed by an empty composition
that clears it, as real Blu-ray subtitles do:
  2.0 s .. 4.0 s  "FIRST PGS LINE" (white text, black outline)
  6.0 s .. 8.5 s  "SECOND LINE" (yellow text, black outline)
Text is drawn with PIL when available; otherwise a solid bar stands in.
"""
import struct
import sys

W, H = 1920, 1080


def segment(pts, kind, data):
    return b"PG" + struct.pack(">IIBH", pts, 0, kind, len(data)) + data


def rgb_to_ycrcb(r, g, b):
    # BT.709 limited range, what the decoder inverts for heights >= 720.
    y = 16 + (0.2126 * r + 0.7152 * g + 0.0722 * b) * 219 / 255
    cb = 128 + (-0.1146 * r - 0.3854 * g + 0.5 * b) * 224 / 255
    cr = 128 + (0.5 * r - 0.4542 * g - 0.0458 * b) * 224 / 255
    return [max(0, min(255, round(v))) for v in (y, cr, cb)]


def bitmap(text, w, h):
    """Indexes: 0 transparent, 1 fill, 2 outline."""
    try:
        from PIL import Image, ImageDraw, ImageFont
        img = Image.new("L", (w, h), 0)
        d = ImageDraw.Draw(img)
        try:
            font = ImageFont.truetype("DejaVuSans-Bold.ttf", 72)
        except OSError:
            font = ImageFont.load_default()
        x0 = 20
        for dx in range(-4, 5):
            for dy in range(-4, 5):
                if dx * dx + dy * dy <= 16:
                    d.text((x0 + dx, 10 + dy), text, fill=2, font=font)
        d.text((x0, 10), text, fill=1, font=font)
        px = img.load()
        return [[px[x, y] for x in range(w)] for y in range(h)]
    except ImportError:
        return [[1 if 10 < y < h - 10 else 2 for x in range(w)] for y in range(h)]


def rle(rows):
    out = bytearray()
    for row in rows:
        x = 0
        while x < len(row):
            c = row[x]
            run = 1
            while x + run < len(row) and row[x + run] == c and run < 16383:
                run += 1
            if c != 0 and run < 3:
                out += bytes([c]) * run
            elif c == 0:
                out += bytes([0, run]) if run < 64 else bytes([0, 0x40 | run >> 8, run & 0xFF])
            else:
                out += bytes([0, 0x80 | run, c]) if run < 64 else bytes([0, 0xC0 | run >> 8, run & 0xFF, c])
            x += run
        out += b"\x00\x00"
    return bytes(out)


def display_set(pts, comp, text, color, x, y):
    w, h = 900, 110
    pcs = struct.pack(">HHBHBBBB", W, H, 0x10, comp, 0x80, 0, 0, 1)
    pcs += struct.pack(">HBBHH", 0, 0, 0, x, y)
    wds = struct.pack(">BBHHHH", 1, 0, x, y, w, h)
    fill = rgb_to_ycrcb(*color)
    outline = rgb_to_ycrcb(0, 0, 0)
    pds = bytes([0, 0]) + bytes([0, 16, 128, 128, 0]) + bytes([1] + fill + [255]) + bytes([2] + outline + [255])
    data = rle(bitmap(text, w, h))
    ods = struct.pack(">HBB", 0, 0, 0xC0) + struct.pack(">I", len(data) + 4)[1:] + struct.pack(">HH", w, h) + data
    return (segment(pts, 0x16, pcs) + segment(pts, 0x17, wds) + segment(pts, 0x14, pds) +
            segment(pts, 0x15, ods) + segment(pts, 0x80, b""))


def clear(pts, comp, x, y, state=0x00):
    pcs = struct.pack(">HHBHBBBB", W, H, 0x10, comp, state, 0, 0, 0)
    wds = struct.pack(">BBHHHH", 1, 0, x, y, 900, 110)
    return segment(pts, 0x16, pcs) + segment(pts, 0x17, wds) + segment(pts, 0x80, b"")


def main():
    t = lambda s: int(s * 90000)
    if "--long" in sys.argv:   # screenshots: one line on screen from 1 s to 9 min
        out = (clear(0, 0, 510, 900, 0x80) + display_set(t(1.0), 0, "FIRST PGS LINE", (255, 255, 255), 510, 900) +
               clear(t(540.0), 1, 510, 900))
        with open(sys.argv[1], "wb") as f:
            f.write(out)
        return
    # An empty epoch at 0 s keeps muxers from shifting the stream to start at 0.
    out = (clear(0, 0, 510, 900, 0x80) + display_set(t(2.0), 0, "FIRST PGS LINE", (255, 255, 255), 510, 900) + clear(t(4.0), 1, 510, 900) +
           display_set(t(6.0), 2, "SECOND LINE", (255, 230, 0), 510, 900) + clear(t(8.5), 3, 510, 900))
    with open(sys.argv[1], "wb") as f:
        f.write(out)


if __name__ == "__main__":
    main()
