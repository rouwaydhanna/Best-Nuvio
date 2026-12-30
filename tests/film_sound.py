#!/usr/bin/env python3
"""TrueHD films and what became of them, for tests/film_mat.sh.
  film_sound.py make THD... OUT.mkv     the recordings one after the other, with a picture track
  film_sound.py check MAT THD...        unpacks MAT: every unit there, in order, in its place
"""
import sys
import film_mux as mux

def units(path):
    b, o, out = open(path, "rb").read(), 0, []
    while o + 4 <= len(b):
        n = (int.from_bytes(b[o:o + 2], "big") & 0xfff) * 2
        if not n or o + n > len(b): break
        out.append(b[o:o + n]); o += n
    return out

if sys.argv[1] == "make":
    all_units = [u for f in sys.argv[2:-1] for u in units(f)]
    clusters = []
    for c in range(0, len(all_units), 1200):
        body = mux.simple(1, 0, True, b"\0\0\0\2\x26\1")
        for i, u in enumerate(all_units[c:c + 1200]):
            body += mux.simple(2, round(i / 1.2), u[4:7] == b"\xf8\x72\x6f", u)
        clusters.append((c * 1000 // 1200, mux.cluster(c * 1000 // 1200, body), True))
    tracks = [mux.video(1, b"V_MPEGH/ISO/HEVC", bytes(30), 1920, 1080, 41708333), mux.audio(2, b"A_TRUEHD", b"", 48000, 6)]
    open(sys.argv[-1], "wb").write(mux.film(tracks, clusters, len(all_units) / 1200))
    sys.exit()

b, want = open(sys.argv[2], "rb").read(), [u for f in sys.argv[3:] for u in units(f)]
data, place = bytearray(), []          # what is between the marks, and where it was
for k in range(0, len(b), 61440):
    assert b[k:k + 8] == bytes.fromhex("f8724e1f0016eff0") and b[k + 61432:k + 61440] == bytes(8), "burst %d" % (k // 61440)
    f = b[k + 8:k + 8 + 61424]
    assert f[:4] == b"\x07\x9e\0\3" and f[30708:30712] == b"\xc3\xc1\x42\x49" and f[-16:-12] == b"\xc3\xc2\xc0\xc4", "marks"
    for a, e in ((20, 30708), (30720, 61408)): place.append((len(data), k + 8 + a)); data += f[a:e]
o = n = 0
off, start, seen = [], None, None
for u in want:
    at = data.find(u[:64], o, o + 2 * 61440)
    if at < 0 or data[at:at + len(u)] != u[:len(data) - at]: break
    if any(data[o:at]): break                       # only empty room between them
    where = next(w + at - d for d, w in reversed(place) if d <= at)
    stamp = int.from_bytes(u[2:4], "big") * 64      # 2560 bytes for 40 samples
    if seen is not None: off.append((where - start) - (stamp - seen) % (65536 * 64))
    start, seen = where, stamp
    o = at + len(u); n += 1
whole = n >= len(want) - 30                         # the last burst is not full and stays behind
steady = sum(abs(x) > 64 for x in off)
joins = len(sys.argv) - 4
print("%s %d of %d units, %d out of place" % ("ok  " if whole and steady <= joins else "FAIL", n, len(want), steady))
sys.exit(not (whole and steady <= joins))
