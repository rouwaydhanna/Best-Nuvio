#!/usr/bin/env python3
"""Makes deploy/app/art/sound/truehd-test.gz, the clip of Settings > TrueHD sound test.

    python3 tools/truehd/make-clip.py [OUT]        (needs ffmpeg and numpy)

A bell from each speaker in turn, the bass alone, then notes that walk around the room:
20.48 seconds of 5.1 sound, made here, encoded as TrueHD and packed the way HDMI carries
it (IEC 61937, one MAT frame every 20 ms), so that the TV only has to pass it on. The
order and the times are also in src/truehd_card.c (SLOT_S, SPEAKERS).

WHY 20.48 SECONDS: the time stamp in TrueHD counts samples in 16 bits and a MAT frame has
960 of them, so after 983 040 samples both are back where they began and the packed
clip can start over without the soundbar noticing. It is encoded three times in a row and
the middle one is kept; the script stops if that one is not equal to the next.

THE HIGH BYTE OF EACH WORD COMES FIRST (spdif_flags be), though the sink is told S16LE:
Kodi and Native Jelly both hand LG's sink the stream that way round. FFmpeg's own order is
the other one. With that the TV still says that it passes TrueHD on, and the soundbar,
which never sees a burst begin, stays silent (2.7.2, on a C4 with a Sonos Arc Ultra).
"""
import gzip, os, subprocess, sys, tempfile
import numpy as np

RATE, N = 48000, 983040
SLOT = N // 8                       # 2.56 s; the walk around the room takes two
FL, FR, C, LFE, SL, SR = range(6)   # FFmpeg's 5.1(side)
FRAME = 61440
START = bytes.fromhex("f8724e1f0016eff0")   # what every burst begins with: sync, TrueHD, its length


def bell(freq, seconds, amp, fall):
    n = int(seconds * RATE)
    t = np.arange(n) / RATE
    tone = sum(a * np.sin(2 * np.pi * freq * k * t) * np.exp(-t * k ** 0.7 / fall)
               for k, a in ((1, 1), (2, 0.35), (3, 0.12)))
    return amp * tone * np.minimum(t / 0.006, 1) * np.minimum((n - np.arange(n)) / (0.12 * RATE), 1)


def sound():
    pcm = np.zeros((N, 6))

    def put(channel, at, x, gain=1.0):
        pcm[at:at + len(x), channel] += gain * x

    for i, (channel, freq) in enumerate(((FL, 523.25), (C, 587.33), (FR, 659.26), (SR, 783.99), (SL, 440.0))):
        for j, up in enumerate((1, 1.5, 2)):
            put(channel, i * SLOT + int(j * 0.45 * RATE), bell(freq * up, 1.55, 0.16, 0.55))
    t = np.arange(int(2.3 * RATE)) / RATE
    put(LFE, 5 * SLOT, 0.30 * np.sin(2 * np.pi * 48 * t) * np.sin(np.pi * t / 2.3) ** 2)
    ring = (FL, C, FR, SR, SL)
    for j in range(16):
        place = j / 16 * 10 % 5     # twice around
        a, part = int(place), place % 1
        x = bell((261.63, 329.63, 392.0, 523.25)[j % 4] * (2 if j // 4 % 2 else 1), 1.1, 0.15, 0.6)
        put(ring[a], 6 * SLOT + int(j * 0.25 * RATE), x, np.cos(part * np.pi / 2))
        put(ring[(a + 1) % 5], 6 * SLOT + int(j * 0.25 * RATE), x, np.sin(part * np.pi / 2))
    return np.round(pcm * 32767).astype("<i2")


def ffmpeg(*args):
    subprocess.run(("ffmpeg", "-v", "error", "-y") + args, check=True)


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(
        os.path.dirname(os.path.abspath(__file__)), "../../deploy/app/art/sound/truehd-test.gz")
    with tempfile.TemporaryDirectory() as d:
        pcm = np.tile(sound(), (3, 1)).tobytes()
        with open(d + "/a.pcm", "wb") as f:
            f.write(pcm)
        ffmpeg("-f", "s16le", "-ar", str(RATE), "-ac", "6", "-channel_layout", "5.1(side)", "-i", d + "/a.pcm",
               "-c:a", "truehd", "-strict", "-2", "-f", "truehd", d + "/a.thd")
        ffmpeg("-i", d + "/a.thd", "-f", "s16le", d + "/b.pcm")
        with open(d + "/b.pcm", "rb") as f:
            assert f.read() == pcm, "TrueHD did not give the same sound back"
        ffmpeg("-i", d + "/a.thd", "-c", "copy", "-f", "spdif", "-spdif_flags", "be", d + "/a.spdif")
        with open(d + "/a.spdif", "rb") as f:
            packed = f.read()
    n = N // 960 * FRAME
    clip, after = packed[n:2 * n], packed[2 * n:]
    assert all(clip[i:i + 8] == START for i in range(0, n, FRAME)), "the bytes are the wrong way round"
    assert len(after) > n // 2 and clip[:len(after)] == after, "the clip would not start over cleanly"
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    with open(out, "wb") as f, gzip.GzipFile(filename="", mode="wb", fileobj=f, compresslevel=9, mtime=0) as z:
        z.write(clip)
    print("%s: %d kB, %d MAT frames" % (os.path.normpath(out), os.path.getsize(out) // 1000, n // FRAME))


main()
