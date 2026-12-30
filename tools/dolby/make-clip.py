#!/usr/bin/env python3
"""Makes deploy/app/art/video/dolby-test.bin, the picture of Settings > Dolby Vision test.

    python3 tools/dolby/make-clip.py [OUT]     (needs ffmpeg with libx265, numpy, cargo)

20.48 seconds of 4K at 25 pictures a second, drawn here: a light for each speaker, which
flares when the bell of the TrueHD clip (tools/truehd/make-clip.py) rings from it, over
slow northern lights. 512 pictures last exactly as long as that clip, so both start over
together for ever, and light and bell together show whether picture and sound keep time.

It is Dolby Vision profile 8.1, what 4K releases carry: an HDR10 picture (HEVC, 10 bit)
with Dolby's data as one more NAL unit, number 62, at the end of each picture
(tools/dolby/rpu). Blu-ray copies have two layers and become this on their way.

THE FILE: "RFV1", the number of pictures, then for each in the order it is decoded: its
length, its place in the order shown, its bytes (Annex B). Numbers are 32 bits, low byte
first. No container, so the test needs no reader for one.
"""
import json, os, struct, subprocess, sys, tempfile
from multiprocessing import Pool
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
FPS, FRAMES, SHOT = 25, 512, 64            # a shot is a slot of the sound clip
W, H = 1920, 1080                          # drawn at this size, encoded at twice it
SLOT = SHOT / FPS
#           x     y     light in BT.2020, linear
LIGHTS = ((0.22, 0.25, (0.10, 0.28, 1.00)),   # front left
          (0.50, 0.25, (1.00, 0.80, 0.52)),   # center
          (0.78, 0.25, (1.00, 0.12, 0.55)),   # front right
          (0.90, 0.60, (0.12, 1.00, 0.35)),   # right
          (0.10, 0.60, (1.00, 0.42, 0.06)))   # left
RING = (0, 1, 2, 3, 4)
y, x = np.mgrid[0:H, 0:W].astype(np.float32)
x, y = (x + 0.5) / W, (y + 0.5) / H


def spot(cx, cy, size):
    return np.exp(-(((x - cx) * W / H) ** 2 + (y - cy) ** 2) / (2 * size * size))


def pq(nits):
    v = np.power(np.maximum(nits, 0) / 10000.0, 0.1593017578125)
    return np.power((0.8359375 + 18.8515625 * v) / (1 + 18.6875 * v), 78.84375)


def flare(t):   # a bell struck t seconds ago
    return 0.0 if t < 0 else min(t / 0.03, 1.0) * np.exp(-t / 0.32)


def levels(t):
    """How bright each light is at second t of the clip, and the bass."""
    on, bass = [0.0] * 5, 0.0
    for i in range(5):
        on[i] += sum(flare(t - i * SLOT - j * 0.45) for j in range(3))
    b = t - 5 * SLOT
    if 0 <= b < 2.3:
        bass = np.sin(np.pi * b / 2.3) ** 2
    for j in range(16):
        place = j / 16 * 10 % 5
        a, part = int(place), place % 1
        f = 0.9 * flare(t - 6 * SLOT - j * 0.25)
        on[RING[a]] += f * np.cos(part * np.pi / 2)
        on[RING[(a + 1) % 5]] += f * np.sin(part * np.pi / 2)
    return [min(v, 1.0) for v in on], bass


CORE = [spot(cx, cy, 0.017) for cx, cy, _ in LIGHTS]
HALO = [spot(cx, cy, 0.10) for cx, cy, _ in LIGHTS]
BASS = np.exp(-(((x - 0.5) / 0.30) ** 2 + ((y - 0.25) / 0.10) ** 2))
SKY = np.clip(1.15 - np.abs(y - 0.52) * 2.1, 0, 1) ** 2


def frame(n):
    t, turn = n / FPS, 2 * np.pi * n / FRAMES
    rgb = np.zeros((H, W, 3), np.float32) + np.float32([0.004, 0.006, 0.012])
    fold = 0.055 * np.sin(9 * x + turn) + 0.03 * np.sin(17 * x - 2 * turn)
    for k, (color, at, wide) in enumerate((((0.02, 1.0, 0.42), 0.50, 0.075), ((0.10, 0.45, 1.0), 0.60, 0.10),
                                           ((0.75, 0.08, 0.9), 0.43, 0.05))):
        ray = 0.55 + 0.45 * np.sin((23 + 9 * k) * x + 3 * np.sin(5 * x + turn) + (k + 1) * turn)
        band = np.exp(-((y - at - fold * (1 + 0.4 * k)) / wide) ** 2) * ray * SKY
        rgb += (band * (14, 7, 8)[k])[..., None] * np.float32(color)
    on, bass = levels(t)
    for i, (_, _, color) in enumerate(LIGHTS):
        c = np.float32(color)
        rest = 6 * CORE[i]                                  # it can be seen while it is silent
        rgb += (rest + on[i] * 26 * HALO[i])[..., None] * c
        rgb += (on[i] * 960 * CORE[i])[..., None] * (0.55 * c + 0.45 * np.float32([1, 1, 1]))
    rgb += (bass * 70 * BASS)[..., None] * np.float32([1.0, 0.10, 0.03])
    v = pq(np.minimum(rgb, 1000))
    most = v.max(axis=2)
    light = (float(most.min()), float(most.max()), float(most.mean()))
    grain = np.random.default_rng(n).uniform(-0.6, 0.6, (H, W, 1)).astype(np.float32) / 1023
    return (np.clip(v + grain, 0, 1) * 65535 + 0.5).astype("<u2").tobytes(), light


def nals(data):
    """Splits Annex B into pictures at the access unit delimiters (type 35)."""
    at, starts = 0, []
    while (at := data.find(b"\0\0\1", at)) >= 0:
        if (data[at + 3] >> 1) & 0x3F == 35:
            starts.append(at - 1 if at and data[at - 1] == 0 else at)
        at += 3
    return [data[a:b] for a, b in zip(starts, starts[1:] + [len(data)])]


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, "../../deploy/app/art/video/dolby-test.bin")
    subprocess.run(("cargo", "build", "--release", "-q", "--manifest-path", HERE + "/rpu/Cargo.toml",
                    "--target-dir", "/tmp/rpu-target"), check=True)
    with tempfile.TemporaryDirectory() as d:
        x265 = ("keyint=32:min-keyint=32:scenecut=0:open-gop=0:bframes=3:aud=1:repeat-headers=1:hdr10=1:"
                "level-idc=5.0:vbv-maxrate=20000:vbv-bufsize=20000:aq-mode=3:log-level=error:"
                "colorprim=bt2020:transfer=smpte2084:colormatrix=bt2020nc:range=limited:max-cll=1000,100:"
                "master-display=G(13250,34500)B(7500,3000)R(34000,16000)WP(15635,16450)L(10000000,1)")
        p = subprocess.Popen(("ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgb48le", "-s", "%dx%d" % (W, H),
                              "-r", str(FPS), "-i", "-", "-vf",
                              "scale=%d:%d:flags=lanczos+accurate_rnd:out_color_matrix=bt2020:out_range=tv,format=yuv420p10le" % (2 * W, 2 * H),
                              "-c:v", "libx265", "-preset", "slow", "-crf", "17", "-x265-params", x265, d + "/a.mkv"),
                             stdin=subprocess.PIPE)
        lights = []
        with Pool() as pool:
            for data, light in pool.imap(frame, range(FRAMES), chunksize=2):
                p.stdin.write(data)
                lights.append(light)
        p.stdin.close()
        assert p.wait() == 0, "ffmpeg failed"
        with open(d + "/shots", "w") as f:
            for s in range(0, FRAMES, SHOT):
                shot = lights[s:s + SHOT]
                f.write("%d %d %d %d\n" % (SHOT, min(a for a, _, _ in shot) * 4095, max(b for _, b, _ in shot) * 4095,
                                           max(c for _, _, c in shot) * 4095))
        subprocess.run(("/tmp/rpu-target/release/rpu", d + "/shots", d + "/rpu"), check=True)
        with open(d + "/rpu", "rb") as f:
            raw, rpu, at = f.read(), [], 0
        while at < len(raw):
            n = struct.unpack_from("<I", raw, at)[0]
            rpu.append(raw[at + 4:at + 4 + n])
            at += 4 + n
        packets = json.loads(subprocess.run(("ffprobe", "-v", "error", "-show_entries", "packet=pts_time", "-of", "json", d + "/a.mkv"),
                                            check=True, stdout=subprocess.PIPE).stdout)["packets"]
        first = min(float(q["pts_time"]) for q in packets)
        shown = [round((float(q["pts_time"]) - first) * FPS) for q in packets]
        subprocess.run(("ffmpeg", "-v", "error", "-y", "-i", d + "/a.mkv", "-c", "copy", "-bsf:v", "hevc_mp4toannexb", "-f", "hevc",
                        d + "/a.hevc"), check=True)
        with open(d + "/a.hevc", "rb") as f:
            pictures = nals(f.read())
    assert len(pictures) == len(shown) == len(rpu) == FRAMES and sorted(shown) == list(range(FRAMES)), "pictures went missing"
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    with open(out, "wb") as f:
        f.write(b"RFV1" + struct.pack("<I", FRAMES))
        for n, data in zip(shown, pictures):
            data += b"\0\0\0\1" + rpu[n]
            f.write(struct.pack("<II", len(data), n) + data)
    print("%s: %d kB, %d pictures" % (os.path.normpath(out), os.path.getsize(out) // 1000, FRAMES))


if __name__ == "__main__":
    main()
