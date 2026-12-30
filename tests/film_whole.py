#!/usr/bin/env python3
"""A whole film for tests/film_out.sh: a picture out of an MKV, and sound tracks.
  film_whole.py PICTURE.mkv DOLBY(0, 5, 7 or 8) OUT.mkv [thd=FILE] [ac3=FILE] [eac3=FILE] [flac=FILE] ...
The sound files are as ffmpeg writes them raw. `ac3:swe=FILE` gives a language, and
`sub:swe=S_TEXT/UTF8` adds a track of subtitles (the list only, no letters).
"""
import sys
import film_mux as mux

def by_length(b, length):
    o, out = 0, []
    while o + 8 <= len(b):
        n = length(b, o)
        if n < 8 or o + n > len(b): break
        out.append(b[o:o + n]); o += n
    return out
def thd(b): return by_length(b, lambda b, o: (int.from_bytes(b[o:o + 2], "big") & 0xfff) * 2)
def eac3(b): return by_length(b, lambda b, o: ((int.from_bytes(b[o + 2:o + 4], "big") & 0x7ff) + 1) * 2)
def ac3(b):
    starts, o = [], 0
    while (o := b.find(b"\x0b\x77", o)) >= 0:
        starts.append(o); o += 700           # a frame at 640 kbit/s has 2560 bytes, at 192 kbit/s 768
    return [b[a:e] for a, e in zip(starts, starts[1:])]
KIND = {"thd": (b"A_TRUEHD", thd, 1000 / 1200, "TrueHD Atmos 7.1"), "ac3": (b"A_AC3", ac3, 32, ""),
        "eac3": (b"A_EAC3", eac3, 32, ""), "flac": (b"A_FLAC", lambda b: [b[i:i + 3000] for i in range(0, len(b), 3000)], 50, "")}

picture, dolby, out = sys.argv[1:4]
private, pictures = mux.read(picture)
tracks = [mux.video(1, b"V_MPEGH/ISO/HEVC", private, 320, 180, 41708333, mux.dolby(int(dolby), int(dolby == "7"), 6 if dolby == "7" else 1) if dolby != "0" else b"")]
sound = []                                   # (ms, track, key, data)
for i, a in enumerate(sys.argv[4:]):
    name, path = a.split("=")
    kind, _, lang = name.partition(":")
    if kind == "sub":
        tracks.append(mux.subtitle(2 + i, path.encode(), (lang or "eng").encode()))
        continue
    codec, cut, every, title = KIND[kind]
    tracks.append(mux.audio(2 + i, codec, b"", 48000, 6, (lang or "eng").encode(), name=title))
    for k, u in enumerate(cut(open(path, "rb").read())):
        sound.append((round(k * every), 2 + i, kind != "thd" or u[4:7] == b"\xf8\x72\x6f", u))
last = max(t for t, _, _ in pictures) + 42
sound = sorted((s for s in sound if s[0] < last), key=lambda s: s[0])
clusters, body, t0, at = [], b"", None, 0
for i, (t, key, data) in enumerate(pictures):
    if key:
        if body: clusters.append((t0, mux.cluster(t0, body), True))
        body, t0 = b"", t
    body += mux.simple(1, t - t0, key, data)
    # The sound up to the next picture, as a muxer lays them side by side.
    end = max(p[0] for p in pictures[:i + 1]) + 42 if i + 1 < len(pictures) else 1 << 40
    if i + 1 < len(pictures) and pictures[i + 1][1]: end = pictures[i + 1][0]
    while at < len(sound) and sound[at][0] < end:
        ms, track, k, u = sound[at]; at += 1
        body += mux.simple(track, ms - t0, k, u)
clusters.append((t0, mux.cluster(t0, body), True))
open(out, "wb").write(mux.film(tracks, clusters, last / 1000))
