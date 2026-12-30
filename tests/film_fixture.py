#!/usr/bin/env python3
# A film of random bytes for tests/film_read.sh, written the ways real ones are: frames
# laced together in each of the three ways, bytes left out of every frame, blocks in groups,
# clusters without a size, fonts of megabytes in front, the keyframes listed at the end.
#   film_fixture.py OUT.mkv WANT.txt
# WANT.txt gets a line a frame as tests/film_read.c prints them.
import random, sys, zlib
from film_mux import audio, cluster as whole, dolby, el, film, num, size, video

R = random.Random(7)
STRIP = b"\x0b\x77"
def lace(kind, frames):
    if len(frames) == 1: return 0, b""
    head = bytes([len(frames) - 1])
    if kind == 1:
        for f in frames[:-1]: head += b"\xff" * (len(f) // 255) + bytes([len(f) % 255])
    if kind == 3:
        head += size(len(frames[0]))
        for a, b in zip(frames, frames[1:-1]):
            d, w = len(b) - len(a), 1
            while not -(1 << (7 * w - 1)) + 1 <= d <= (1 << (7 * w - 1)) - 1: w += 1
            head += size(d + (1 << (7 * w - 1)) - 1, w)
    return kind, head
def block(track, rel, key, kind, frames, simple):
    kind, head = lace(kind, frames)
    b = size(track) + rel.to_bytes(2, "big", signed=True) + bytes([(0x80 if key and simple else 0) | kind << 1]) + head + b"".join(frames)
    if simple: return el(0xA3, b)
    return el(0xA0, el(0xA1, b) + num(0x9B, 32) + (b"" if key else el(0xFB, b"\xd8")))

tracks = [
    video(1, b"V_MPEGH/ISO/HEVC", bytes(30), 3840, 2160, 41708333, dolby(7, 1, 6)),
    audio(2, b"A_AC3", b"", 48000, 6, b"swe", 32000000, "Förklaring") + num(0x55AF, 1) + num(0x88, 0)
    + el(0x6D80, el(0x6240, el(0x5034, num(0x4254, 3) + el(0x4255, STRIP)))),
    num(0xD7, 300) + num(0x83, 17) + el(0x86, b"S_HDMV/PGS"),
]
want = []
def cluster(t0, unknown):
    body = b""
    key = True
    for k in range(24):
        t = t0 + round(k * 41.708333)
        f = R.randbytes(R.choice((900, 20000, 70000)) if k else 200000)
        body += block(1, t - t0, key, 0, [f], R.random() < .5)
        want.append((0, t * 10**6, f, key))
        key = False
        if k % 6 == 0:
            n, kind = R.choice((1, 4, 8)), R.choice((1, 2, 3))
            same = R.randrange(100, 900)
            frames = [R.randbytes(same if kind == 2 else R.randrange(1, 1500)) for _ in range(n)]
            body += block(2, t - t0, True, kind, frames, R.random() < .5)
            for i, f in enumerate(frames): want.append((1, (t + 32 * i) * 10**6, STRIP + f, True))
        if k % 9 == 0:
            f = R.randbytes(4000)
            body += block(300, t - t0, True, 0, [f], False)
            want.append((2, t * 10**6, f, True))
        if k == 11: body += el(0xEC, bytes(3000))
    return t0, whole(t0, body, unknown), True

# The tracks stand behind the fonts, so that they are only found through the list of places.
fonts = el(0x1941A469, el(0x61A7, R.randbytes(9_000_000)))
with open(sys.argv[1], "wb") as f:
    f.write(film(tracks, [cluster(c * 1001, c % 3 == 1) for c in range(12)], 12.012, fonts, True, True))
with open(sys.argv[2], "w") as f:
    for t, ns, b, key in want: f.write("%d|%d|%d|%d|%08x\n" % (t, ns, len(b), key, zlib.crc32(b)))
