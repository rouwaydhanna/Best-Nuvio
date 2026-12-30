#!/usr/bin/env python3
"""A two-layer Dolby Vision film out of a plain one, for tests/film_nal.sh: behind every
picture a second layer (noise) and data of a real one, before some of them HDR10+ notes.
  film_layers.py RPUS IN.mkv OUT.mkv
  film_layers.py check ES COUNT       what came out has one layer, 8.1 data and no HDR10+
"""
import random, struct, sys
import film_mux as mux

def pairs(path):
    b, o, out = open(path, "rb").read(), 0, []
    while o < len(b):
        nals = []
        for _ in range(2):
            n = struct.unpack_from("<H", b, o)[0]
            nals.append(b[o + 2:o + 2 + n]); o += 2 + n
        out.append(nals)
    return out
rpus = [p for p in pairs(sys.argv[1] if sys.argv[1] != "check" else "tests/film_rpu.bin") if p[1]]

if sys.argv[1] == "check":
    b, n = open(sys.argv[2], "rb").read(), int(sys.argv[3])
    units = [u for u in b.split(b"\0\0\0\1")[1:]]
    kinds = [u[0] >> 1 & 63 for u in units]
    data = [u for u, k in zip(units, kinds) if k == 62]
    plus = sum(b"\xb5\0\x3c\0\1\4" in u for u, k in zip(units, kinds) if k == 39)
    other = sum(u.count(b"\x89\x02\x11\x22") for u, k in zip(units, kinds) if k == 39)
    want = [new.rstrip(b"\0") for _, new in rpus]
    good = len(data) == n and all(u == want[i % len(want)] for i, u in enumerate(data)) and 63 not in kinds and not plus and other == n // 5
    print("%s its layers: %d data, %d second, %d HDR10+, %d other notes" % ("ok  " if good else "FAIL", len(data), kinds.count(63), plus, other))
    sys.exit(not good)

R = random.Random(3)
def unit(b): return struct.pack(">I", len(b)) + b
def note(*messages): return unit(b"\x4e\x01" + b"".join(messages) + b"\x80")
PLUS = b"\x04\x0c\xb5\x00\x3c\x00\x01\x04" + b"\x01\x40\x00\x0b\x05\x06"
OTHER = b"\x89\x02\x11\x22"
private, pictures = mux.read(sys.argv[2])
clusters, body, t0, key0 = [], b"", None, False
for i, (t, key, data) in enumerate(pictures):
    if key or t0 is None:
        if body: clusters.append((t0, mux.cluster(t0, body), key0))
        body, t0, key0 = b"", t, key
    notes = note(PLUS, OTHER) if i % 5 == 0 else note(PLUS) if i % 5 == 1 else b""
    second = b"\x7e\x01" + R.randbytes(400).replace(b"\0", b"\1")
    body += mux.simple(1, t - t0, key, notes + data + unit(second) + unit(rpus[i % len(rpus)][0].rstrip(b"\0")))
clusters.append((t0, mux.cluster(t0, body), key0))
tracks = [mux.video(1, b"V_MPEGH/ISO/HEVC", private, 320, 180, 41708333, mux.dolby(7, 1, 6))]
open(sys.argv[3], "wb").write(mux.film(tracks, clusters, pictures[-1][0] / 1000))
