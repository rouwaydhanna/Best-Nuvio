"""Writing and reading MKV films in small, for the film player's tests."""
import struct

VIDEO, AUDIO, SUBTITLE = 1, 2, 17

def size(n, w=0):
    if not w:
        w = 1
        while n >= (1 << (7 * w)) - 1: w += 1
    return (n | 1 << (7 * w)).to_bytes(w, "big")
def el(i, body): return i.to_bytes((i.bit_length() + 7) // 8, "big") + size(len(body)) + body
def num(i, v): return el(i, v.to_bytes(max(1, (v.bit_length() + 7) // 8), "big"))
def f64(v): return struct.pack(">d", v)

def dolby(profile, second, compat):
    """The element that says a track has Dolby Vision."""
    box = bytes([1, 0, profile << 1, 6 << 3 | 4 | second << 1 | 1, compat << 4]) + bytes(19)
    return el(0x41E4, num(0x41E7, 0x64766343) + el(0x41ED, box))
def video(number, codec, private, w, h, every, more=b""):
    return num(0xD7, number) + num(0x83, VIDEO) + num(0x23E383, every) + el(0x86, codec) + el(0x63A2, private) \
        + el(0xE0, num(0xB0, w) + num(0xBA, h) + el(0x55B0, num(0x55BA, 16))) + more
def audio(number, codec, private, rate, channels, lang=b"eng", every=0, name=""):
    return num(0xD7, number) + num(0x83, AUDIO) + el(0x86, codec) + el(0x22B59C, lang) + (el(0x63A2, private) if private else b"") \
        + (num(0x23E383, every) if every else b"") + (el(0x536E, name.encode()) if name else b"") \
        + el(0xE1, el(0xB5, f64(rate)) + num(0x9F, channels))
def subtitle(number, codec, lang=b"eng", name=""):
    return num(0xD7, number) + num(0x83, SUBTITLE) + el(0x86, codec) + el(0x22B59C, lang) + (el(0x536E, name.encode()) if name else b"")

def simple(track, rel, key, data, lacing=b"", kind=0):
    return el(0xA3, size(track) + rel.to_bytes(2, "big", signed=True) + bytes([(0x80 if key else 0) | kind << 1]) + lacing + data)

def film(tracks, clusters, seconds, between=b"", tracks_last=False, more_cues=None):
    """`clusters`: (time in ms, body, is it a keyframe) each. Returns the file."""
    front = el(0x1549A966, num(0x2AD7B1, 1000000) + el(0x4489, f64(seconds * 1000)))
    entries = el(0x1654AE6B, b"".join(el(0xAE, t) for t in tracks))
    seek = lambda places: el(0x114D9B74, b"".join(
        el(0x4DBB, el(0x53AB, i.to_bytes(4, "big")) + el(0x53AC, p.to_bytes(8, "big"))) for i, p in places))
    room = len(seek([(0x1549A966, 0), (0x1654AE6B, 0), (0x1C53BB6B, 0)]))
    middle = between + entries if tracks_last else entries + between
    at = room + len(front) + len(middle)
    body, points = [], []
    for t, c, key in clusters:
        if key: points.append((t, at))
        body.append(c); at += len(c)
    cues = el(0x1C53BB6B, b"".join(
        el(0xBB, num(0xB3, t) + (el(0xB7, num(0xF7, 2) + num(0xF1, 5)) if more_cues else b"") + el(0xB7, num(0xF7, 1) + num(0xF1, p))) for t, p in points))
    places = seek([(0x1549A966, room), (0x1654AE6B, room + len(front) + (len(between) if tracks_last else 0)), (0x1C53BB6B, at)])
    segment = places + front + middle + b"".join(body) + cues + el(0x1254C367, bytes(5000))
    return el(0x1A45DFA3, el(0x4282, b"matroska")) + b"\x18\x53\x80\x67" + size(len(segment), 8) + segment
def cluster(t0, body, unknown=False):
    body = num(0xE7, t0) + body
    return b"\x1f\x43\xb6\x75" + (b"\x01" + b"\xff" * 7 if unknown else size(len(body))) + body

def _number(b, o, keep):
    w = 9 - b[o].bit_length()
    v = int.from_bytes(b[o:o + w], "big")
    return (v if keep else v & (1 << (7 * w)) - 1), o + w
def elements(b, o, end):
    while o < end:
        i, o = _number(b, o, True)
        n, o = _number(b, o, False)
        yield i, o, o + n
        o += n
def read(path):
    """(CodecPrivate of the first track, [(ms, key, data)] of that track)."""
    b = open(path, "rb").read()
    private, out = b"", []
    for i, o, e in elements(b, 0, len(b)):
        if i != 0x18538067: continue
        for i, o, e in elements(b, o, e):
            if i == 0x1654AE6B and not private:
                for i, o, e in elements(b, *next((o, e) for i, o, e in elements(b, o, e) if i == 0xAE)):
                    if i == 0x63A2: private = b[o:e]
            if i != 0x1F43B675: continue
            t0 = 0
            for i, o, e in elements(b, o, e):
                key = None
                if i == 0xE7: t0 = int.from_bytes(b[o:e], "big")
                if i == 0xA0:
                    parts = list(elements(b, o, e))
                    key = not any(i == 0xFB for i, _, _ in parts)
                    _, o, e = next(p for p in parts if p[0] == 0xA1)
                    i = 0xA3
                if i == 0xA3 and b[o] == 0x81:
                    rel = int.from_bytes(b[o + 1:o + 3], "big", signed=True)
                    out.append((t0 + rel, bool(b[o + 3] & 0x80) if key is None else key, b[o + 4:e]))
    return private, out
