#!/usr/bin/env python3
"""Reads the film of a walk (NV_PROBE_FILM, see probe.c) and finds the motion
that an eye would trip over. Run through walk.py --film; needs numpy.

The film has a clock of exactly 60 frames per second, so nothing here is about
a slow computer: a jump in the film is a jump on the fastest TV too.

  jump     a thing is somewhere else in the next frame, with no way in between
  blink    a thing goes away and is back a moment later, or shows for an instant
  flicker  a thing gets fainter and stronger again with nobody pressing anything
  wobble   a thing goes one way, then back
  stall    a movement stops for some frames and then goes on
  flash    part of the picture is something else for 1 to 3 frames, then as before
  cut      part of the picture is another picture from one frame to the next
  shift    a thing at rest moves by itself, long after the last key

Everything is checked against the pictures too: what is hidden, off the screen
or too faint to see is not reported.
"""
import collections, json, os, re, subprocess, sys, zlib, struct
import numpy as np

DRAWN = np.dtype([("who", "u4"), ("tex", "u4"), ("r", "f4", 4), ("c", "f4", 4), ("clip", "i2", 4), ("mode", "u2"), ("u4", "u2")])
W, H = 1920.0, 1080.0
GFX_COLOR, GFX_SNAP = 2 * 2 + 2, 2 * 8 + 2    # the GL program of each mode of gfx.h: they are made in order, two names each
TILE = 8                      # tiles of the small picture, in its own pixels


class Film:
    def __init__(self, path):
        b = open(path, "rb").read(); at, self.chains = 0, {}
        self.keys, self.draws, self.pics, self.moved = [], [], [], []
        pic = None
        while at + 4 <= len(b):
            kind = b[at]
            if kind == ord("C"):
                _, h, n = struct.unpack_from("<III", b, at)
                if at + 12 + 4 * n > len(b): break
                self.chains[h] = struct.unpack_from("<%dI" % n, b, at + 12); at += 12 + 4 * n
            elif kind == ord("F"):
                if at + 28 > len(b): break
                _, no, keys, n, moved, sw, sh = struct.unpack_from("<7I", b, at); at += 28
                size = n * DRAWN.itemsize + (sw * sh * 3 if moved else 0)
                if at + size > len(b): break       # the app was stopped while writing
                d = np.frombuffer(b, DRAWN, n, at); at += n * DRAWN.itemsize
                if moved: pic = np.frombuffer(b, "u1", sw * sh * 3, at).reshape(sh, sw, 3); at += sw * sh * 3
                self.keys.append(keys); self.draws.append(d); self.pics.append(pic); self.moved.append(moved)
            else: raise ValueError("not a film at byte %d" % at)
        self.n = len(self.keys)
        # Frame of the last key before each frame.
        self.since = []; last, k0 = 0, 0
        for t, k in enumerate(self.keys):
            if k != k0: last, k0 = t, k
            self.since.append(t - last)
        self.sh, self.sw = pic.shape[:2] if pic is not None else (180, 320)

    def region(self, t, r):
        """The picture of frame t inside the layout rectangle r (x0 y0 x1 y1), or None."""
        x0, x1 = max(0, int(r[0] * self.sw / W)), min(self.sw, int(np.ceil(r[2] * self.sw / W)))
        y0, y1 = max(0, int(r[1] * self.sh / H)), min(self.sh, int(np.ceil(r[3] * self.sh / H)))
        return self.pics[t][y0:y1, x0:x1].astype("i2") if x1 > x0 and y1 > y0 else None

    def change(self, a, b, r):
        """How different two frames look inside r: mean of the strongest tenth, 0-255."""
        if a < 0 or b >= self.n or self.pics[a] is self.pics[b]: return 0.0
        p, q = self.region(a, r), self.region(b, r)
        if p is None: return 0.0
        d = np.sort(np.abs(p - q).max(axis=2).ravel()); n = max(1, len(d) // 10)
        return float(d[-n:].mean())


class Track:
    __slots__ = ("who", "tex", "mode", "t0", "box", "a", "vis", "swaps", "end")
    def __init__(self, who, tex, mode, t0):
        self.who, self.tex, self.mode, self.t0 = who, tex, mode, t0
        self.box, self.a, self.vis, self.swaps = [], [], [], []


def tracks(f):
    """Follows each thing drawn from frame to frame."""
    done, live, before = [], [], None
    for t in range(f.n):
        d = f.draws[t]; n = len(d)
        box = np.empty((n, 4), "f4")
        box[:, :2] = d["r"][:, :2]; box[:, 2:] = d["r"][:, :2] + d["r"][:, 2:]
        clip = d["clip"].astype("f4"); vis = np.empty((n, 4), "f4")
        vis[:, 0] = np.maximum(np.maximum(box[:, 0], clip[:, 0]), 0); vis[:, 1] = np.maximum(np.maximum(box[:, 1], clip[:, 1]), 0)
        vis[:, 2] = np.minimum(np.minimum(box[:, 2], clip[:, 0] + clip[:, 2]), W)
        vis[:, 3] = np.minimum(np.minimum(box[:, 3], clip[:, 1] + clip[:, 3]), H)
        alpha = np.clip(d["c"][:, 3], 0, 1.5)
        # What a photograph of the last screen (or a plain colour) lies over is
        # only seen as far as that lets it through: a page settles under it.
        for j in np.nonzero(((d["mode"] == GFX_SNAP) | (d["mode"] == GFX_COLOR)) & (alpha > 0.02) & ((vis[:, 2] - vis[:, 0]) * (vis[:, 3] - vis[:, 1]) > 0.2 * W * H))[0]:
            v, c = vis[j], vis[:j]
            under = (c[:, 0] >= v[0] - 40) & (c[:, 1] >= v[1] - 40) & (c[:, 2] <= v[2] + 40) & (c[:, 3] <= v[3] + 40)
            alpha[:j][under] *= max(0.0, 1.0 - float(alpha[j]))
        who, tex, mode = d["who"].tolist(), d["tex"].tolist(), d["mode"].tolist()
        now = [None] * n
        old = collections.defaultdict(list)
        for tr in live: old[(tr.who, tr.tex)].append(tr)
        new = collections.defaultdict(list)
        for i in range(n): new[(who[i], tex[i])].append(i)
        left_new = []
        for key, idx in new.items():
            trs = old.pop(key, None)
            if not trs: left_new += idx; continue
            # The same function drawing the same picture several times is a list
            # (cards, badges): each goes on as the nearest one of the last frame.
            # "4K" on one card and "4K" on another are the same picture, not the
            # same thing, so small ones that end up far away count as new.
            p = np.array([x.box[-1] for x in trs]); q = box[idx]
            far = np.abs(p[:, None] - q[None]).max(axis=2); one = len(trs) == 1 and len(idx) == 1
            used, hit = set(), set()
            for a, b in zip(*np.unravel_index(np.argsort(far, axis=None), far.shape)):
                if a in hit or b in used: continue
                r = box[idx[b]]; big = r[3] - r[1] >= 90 and r[2] - r[0] >= 90
                if far[a, b] > (4000 if one and big else 300 if one and not tex[idx[b]] else 120): continue
                hit.add(a); used.add(b); now[idx[b]] = trs[a]
            left_new += [v for b, v in enumerate(idx) if b not in used]
            rest = [x for a, x in enumerate(trs) if a not in hit]
            if rest: old[key] = rest
        lost = [x for v in old.values() for x in v]
        if lost and left_new:
            # Drawn by another function now, or with another picture in the same place.
            bytex = collections.defaultdict(list)
            for x in lost:
                if x.tex: bytex[x.tex].append(x)
            still = []
            for i in left_new:
                c = bytex.get(tex[i]) if tex[i] else None
                if c and len(c) == 1 and np.abs(c[0].box[-1] - box[i]).max() < 250 and near_size(c[0].box[-1], box[i]): now[i] = c.pop(); lost.remove(now[i]); now[i].who = who[i]
                else: still.append(i)
            byw = collections.defaultdict(list)
            for x in lost: byw[x.who].append(x)
            for i in still:
                c = [(float(np.abs(x.box[-1] - box[i]).max()), j, x) for j, x in enumerate(byw.get(who[i], ()))]
                if c:
                    m = min(c, key=lambda v: v[:2])
                    if m[0] < 10 or (tex[i] == 0 and m[0] < 90):
                        x = m[2]; byw[who[i]].remove(x); lost.remove(x); now[i] = x
                        if x.tex != tex[i]: x.swaps.append(t); x.tex = tex[i]
        for x in lost: x.end = t; done.append(x)
        for i in range(n):
            if now[i] is None: now[i] = Track(who[i], tex[i], mode[i], t)
            x = now[i]; x.box.append(box[i]); x.a.append(float(alpha[i])); x.vis.append(vis[i])
        live = now
    for x in live: x.end = f.n; done.append(x)
    for x in done: x.box = np.array(x.box); x.a = np.array(x.a); x.vis = np.array(x.vis)
    return done


def near_size(a, b):
    w, v = (a[2] - a[0] + 1) / (b[2] - b[0] + 1), (a[3] - a[1] + 1) / (b[3] - b[1] + 1)
    return 0.6 < w < 1.7 and 0.6 < v < 1.7


def area(v): return max(0.0, float(v[2] - v[0])) * max(0.0, float(v[3] - v[1]))
def union(a, b): return (min(a[0], b[0]), min(a[1], b[1]), max(a[2], b[2]), max(a[3], b[3]))


def find(f):
    """[{kind, t, size, box, who, note}] for one film, biggest first."""
    out, trs = [], tracks(f)
    def add(kind, t, size, box, x, note, until=None):
        out.append(dict(kind=kind, t=t, size=float(size), box=[float(v) for v in box], who=x.who if x else 0, mode=x.mode if x else 0,
                        note=note, until=until or t + 1, after=f.since[t], key=f.keys[t]))
    def seen(x, i): return x.a[i] > 0.12 and area(x.vis[i]) > 250
    starts = collections.defaultdict(list)
    for x in trs: starts[x.t0].append(x)
    for x in trs:
        n = len(x.box)
        # ---- shows for an instant / goes and comes back
        if 1 <= n <= 9 and x.t0 > 2 and x.end < f.n and x.a.max() > 0.3 and area(x.vis[n // 2]) > 900:
            m = x.t0 + int(np.argmax(x.a)); r = x.vis[m - x.t0]
            c1, c2, c3 = f.change(x.t0 - 1, m, r), f.change(m, min(f.n - 1, x.end), r), f.change(x.t0 - 1, min(f.n - 1, x.end), r)
            if min(c1, c2) > 25 and c3 < 0.4 * min(c1, c2):
                add("blink", x.t0, min(c1, c2), r, x, "shows for %d frames only" % n, x.end)
        if n >= 4 and x.end < f.n and x.a[-1] > 0.3 and area(x.vis[-1]) > 900:
            for k in range(1, 16):
                back = [y for y in starts.get(x.end + k, ()) if (y.who == x.who or (x.tex and y.tex == x.tex)) and len(y.box) >= 4 and y.a[0] > 0.3 and
                        np.abs(y.box[0] - x.box[-1]).max() < 12]
                if not back: continue
                r = x.vis[-1]; m = x.end + k // 2
                c1, c2, c3 = f.change(x.end - 1, m, r), f.change(m, x.end + k, r), f.change(x.end - 1, x.end + k, r)
                if min(c1, c2) > 20 and c3 < 0.4 * min(c1, c2):
                    add("blink", x.end, min(c1, c2), r, x, "goes away for %d frames and comes back" % k, x.end + k)
                break
        if n < 4: continue
        step = np.diff(x.box, axis=0); D = np.abs(step).max(axis=1); vis = x.a > 0.12
        ar = np.maximum(0, x.vis[:, 2] - x.vis[:, 0]) * np.maximum(0, x.vis[:, 3] - x.vis[:, 1])
        vis &= ar > 250
        # ---- jump
        if D.max() >= 12:
            pad = np.concatenate([[0], D, [0]])
            for i in np.nonzero(D >= 12)[0]:
                if pad[i] > 0.25 * D[i] or pad[i + 2] > 0.25 * D[i] or not (vis[i] and vis[i + 1]): continue
                if i < 1 or i + 2 >= n: continue
                t = x.t0 + int(i) + 1; r = union(x.vis[i], x.vis[i + 1])
                c = max(f.change(t - 1, t, x.vis[i]), f.change(t - 1, t, x.vis[i + 1]))
                if c > 18: add("jump", t, D[i], r, x, "moves %s in one frame" % vec(step[i]))
        # ---- wobble and stall, side by side for x, y, width, height
        moving = D > 0.4
        if moving.any():
            size = np.stack([x.box[:, 0], x.box[:, 1], x.box[:, 2] - x.box[:, 0], x.box[:, 3] - x.box[:, 1]], 1)
            for ax, name in enumerate(("sideways", "up and down", "in width", "in height")):
                p = size[:, ax]; v = np.diff(p); b = np.nonzero(np.abs(v) > 0.5)[0]
                for i, j in zip(b[:-1], b[1:]):
                    t = x.t0 + int(j) + 1
                    if not (vis[j] and vis[i]) or f.keys[min(f.n - 1, t)] != f.keys[max(0, x.t0 + int(i) - 14)]: continue
                    if v[i] * v[j] < 0 and j - i <= 12:
                        lo, hi = max(0, i - 10), min(len(p) - 1, j + 11)
                        there, here = abs(p[i + 1] - p[lo]), abs(p[hi] - p[j])
                        if min(there, here) >= 3 and f.change(t - 1, t, x.vis[j]) > 8:
                            add("wobble", t, min(there, here), x.vis[j], x, "goes %.0f px one way and %.0f back, %s" % (there, here, name), x.t0 + int(hi)); break
                    elif 3 <= j - i <= 12 and abs(v[i]) > 3 and abs(v[j]) > 3 and v[i] * v[j] > 0:
                        if i > 0 and abs(v[i - 1]) > 2 and f.change(t - 1, t, x.vis[j]) > 8:
                            add("stall", x.t0 + int(i) + 1, min(abs(v[i]), abs(v[j])) * (j - i), x.vis[j], x, "stops for %d frames in the middle of moving %s" % (j - i - 1, name), t + 2); break
            # ---- moves by itself
            for i in np.nonzero(D >= 1.5)[0]:
                t = x.t0 + int(i) + 1
                if i >= 12 and f.since[t] > 45 and D[max(0, i - 12):i].max() < 0.05 and vis[i]:
                    hi = min(n - 1, i + 40); far = np.abs(x.box[hi] - x.box[i]).max()
                    if far >= 12 and max(f.change(t - 1, min(f.n - 1, t + 10), x.vis[i]), 0) > 18:
                        add("shift", t, far, union(x.vis[i], x.vis[hi]), x, "moves %s by itself" % vec(x.box[hi] - x.box[i]), x.t0 + hi); break
        # ---- flicker
        a = np.minimum(x.a, 1)
        if a.max() - a.min() > 0.25:
            for i in range(1, n - 1):
                if a[i] < a[i - 1] - 0.004 and a[i] <= a[i + 1]:
                    lo, hi = max(0, i - 14), min(n, i + 15)
                    dip = min(a[lo:i].max(), a[i + 1:hi].max()) - a[i]
                    t = x.t0 + i
                    if dip > 0.25 and ar[i] > 900 and f.keys[t] == f.keys[max(0, t - 14)] and f.keys[min(f.n - 1, t + 14)] == f.keys[t]:
                        r = x.vis[i]; pk = x.t0 + lo + int(np.argmax(a[lo:i])); pk2 = t + 1 + int(np.argmax(a[i + 1:hi]))
                        if min(f.change(pk, t, r), f.change(t, pk2, r)) > 18:
                            add("flicker", t, dip * 100, r, x, "fades to %d%% and back" % round(a[i] * 100), pk2); break
    out += cuts(f, trs)
    return group(out)


def vec(s):
    dx, dy = float(s[0]), float(s[1]); dw, dh = float(s[2] - s[0]), float(s[3] - s[1])
    p = []
    if abs(dx) >= 1: p.append("%.0f px %s" % (abs(dx), "right" if dx > 0 else "left"))
    if abs(dy) >= 1: p.append("%.0f px %s" % (abs(dy), "down" if dy > 0 else "up"))
    if abs(dw) >= 1 or abs(dh) >= 1: p.append("size %+.0fx%+.0f" % (dw, dh))
    return ", ".join(p) or "%.1f px" % max(abs(dx), abs(dy))


def cuts(f, trs):
    """Parts of the picture that change at once, quiet before and quiet after."""
    ty, tx = f.sh // TILE, f.sw // TILE; diff = np.zeros((f.n, ty, tx), "f4")
    def apart(a, b):
        d = np.abs(f.pics[a][:ty * TILE, :tx * TILE].astype("i2") - f.pics[b][:ty * TILE, :tx * TILE]).max(axis=2)
        return d.reshape(ty, TILE, tx, TILE).mean(axis=(1, 3))
    for t in range(1, f.n):
        if f.pics[t] is not f.pics[t - 1]: diff[t] = apart(t, t - 1)
    out = []
    def found(kind, t, until, hot, weight, note):
        for box, n, strength in blobs(hot, weight):
            if n < 0.012 * ty * tx: continue
            r = [box[0] * TILE * W / f.sw, box[1] * TILE * H / f.sh, box[2] * TILE * W / f.sw, box[3] * TILE * H / f.sh]
            x = culprit(t, r); share = n / (ty * tx) * 100
            out.append(dict(kind=kind, t=t, size=float(strength * share), box=r, who=x.who if x else 0, mode=x.mode if x else 0, until=until,
                            note=note % share, after=f.since[t], key=f.keys[t]))
    def culprit(t, r):
        """The thing that began, ended, moved or changed picture right there."""
        best = (0, None)
        for x in trs:
            i = t - x.t0
            if i == 0: b, a = x.vis[0], x.a[0]
            elif x.end == t: b, a = x.vis[-1], x.a[-1]
            elif t in x.swaps: b, a = x.vis[i], x.a[i]
            elif 0 < i < len(x.a) and (abs(x.a[i] - x.a[i - 1]) > 0.2 or np.abs(x.box[i] - x.box[i - 1]).max() > 8): b, a = x.vis[i], abs(x.a[i] - x.a[i - 1]) + 0.3
            else: continue
            inter = area((max(b[0], r[0]), max(b[1], r[1]), min(b[2], r[2]), min(b[3], r[3]))); u = area(b) + area(r) - inter
            if u > 0 and inter / u * min(1, a) > best[0]: best = (inter / u * min(1, a), x)
        return best[1]
    # There and back again: both sides change as much, so only the frames before
    # and after it, which agree with each other, tell it from a movement.
    for t in range(2, f.n - 3):
        if diff[t].max() <= 10: continue
        for k in (1, 2, 3):
            away = np.minimum(diff[t], diff[t + k])
            if (away > 10).sum() < 0.012 * ty * tx: continue
            hot = (away > 10) & (apart(t - 1, t + k) < 0.2 * away)
            if hot.sum() < 0.012 * ty * tx: continue
            found("flash", t, t + k, hot, away, "%%.0f%%%% of the screen is something else for %d frame%s" % (k, "s" if k > 1 else "")); break
    for t in range(3, f.n - 2):
        if f.pics[t] is f.pics[t - 1]: continue
        near = np.maximum(np.maximum(diff[t - 1], diff[t - 2]), np.maximum(diff[t + 1], diff[t + 2]))
        hot = (diff[t] > 14) & (near < 0.25 * diff[t])
        if hot.sum() < 0.012 * ty * tx: continue
        found("cut", t, t + 1, hot, diff[t], "%.0f%% of the screen changes from one frame to the next")
    return out


def blobs(hot, weight):
    left = {(int(y), int(x)) for y, x in zip(*np.nonzero(hot))}
    while left:
        todo = [left.pop()]; got = list(todo)
        while todo:
            y, x = todo.pop()
            for dy in (-1, 0, 1):
                for dx in (-1, 0, 1):
                    q = (y + dy, x + dx)
                    if q in left: left.remove(q); todo.append(q); got.append(q)
        ys, xs = [g[0] for g in got], [g[1] for g in got]
        yield (min(xs), min(ys), max(xs) + 1, max(ys) + 1), len(got), float(np.mean([weight[g] for g in got]))


def group(out):
    """Twenty things that jump together are one finding: the biggest speaks for all."""
    seen = {}
    order = {"jump": 0, "blink": 1, "flash": 1.5, "flicker": 2, "wobble": 3, "stall": 4, "cut": 5, "shift": 6}
    for x in sorted(out, key=lambda x: (order[x["kind"]], -(x["box"][2] - x["box"][0]) * (x["box"][3] - x["box"][1]))):
        k = next((q for q in seen if q[0] == x["kind"] and abs(q[1] - x["t"]) <= 2), None)
        if k: seen[k]["also"] += 1
        else: x["also"] = 0; seen[(x["kind"], x["t"])] = x
    keep = list(seen.values())
    # A cut in the frame of a jump or a blink is the same event told twice.
    told = {t for x in keep if x["kind"] in ("jump", "blink", "flash") for t in (x["t"], x["until"])}
    twice = {t for x in keep if x["kind"] == "blink" for t in range(x["t"] - 1, x["until"] + 2)}
    return [x for x in keep if not (x["kind"] == "cut" and x["t"] in told) and not (x["kind"] == "flash" and x["t"] in twice)]


def names(binary, chains):
    """hash -> "drawPill < drawButtons < detail_draw" with the line of the deepest."""
    want = sorted({pc for c in chains.values() for pc in c})
    if not want: return {}
    r = subprocess.run(["addr2line", "-f", "-i", "-a", "-e", binary] + ["0x%x" % (pc - 1) for pc in want], capture_output=True, text=True).stdout.split("\n")
    at, pc = {}, None
    i = 0
    while i < len(r) - 1:
        if r[i].startswith("0x"): pc = int(r[i], 16) + 1; at[pc] = []; i += 1; continue
        at[pc].append((r[i], os.path.basename(r[i + 1]).split(" ")[0])); i += 2
    dull = ("gfx_", "txt_", "main", "__wrap", "_start", "app_draw", "drawScreens")
    out = {}
    for h, c in chains.items():
        fs = [x for pc in c for x in at.get(pc, [])]
        good = [x for x in fs if not x[0].startswith(dull)] or fs
        out[h] = " < ".join([" ".join(good[0])] + [x[0] for x in good[1:4]]) if good else "?"
    return out


def strip(f, x, path):
    """Evidence: the frames around it, side by side, the place framed in red."""
    ts = [x["t"] - 2, x["t"] - 1, x["t"], x["t"] + 1]
    ts.append(min(f.n - 1, x["until"] if x["until"] > x["t"] + 1 else x["t"] + 6))
    rows = []
    for t in ts:
        p = f.pics[max(0, min(f.n - 1, t))].copy(); b = x["box"]
        x0, x1 = [max(0, min(f.sw - 1, int(v * f.sw / W))) for v in (b[0], b[2])]; y0, y1 = [max(0, min(f.sh - 1, int(v * f.sh / H))) for v in (b[1], b[3])]
        p[y0, x0:x1 + 1] = p[y1, x0:x1 + 1] = (255, 60, 60); p[y0:y1 + 1, x0] = p[y0:y1 + 1, x1] = (255, 60, 60)
        rows.append(np.concatenate([p, np.zeros((f.sh, 4, 3), "u1") + 90], axis=1))
    img = np.concatenate(rows, axis=1); h, w = img.shape[:2]
    raw = b"".join(b"\0" + img[y].tobytes() for y in range(h))
    def chunk(t, b): return struct.pack(">I", len(b)) + t + b + struct.pack(">I", zlib.crc32(t + b))
    open(path, "wb").write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
                           chunk(b"IDAT", zlib.compress(raw, 1)) + chunk(b"IEND", b""))


def report(path, binary, keys, where, outdir):
    """What walk.py calls: findings of one walk with names, keys and pictures."""
    f = Film(path); found = find(f); who = names(binary, {h: f.chains[h] for h in {x["who"] for x in found} if h in f.chains})
    ok = [l.split("|")[0].split() for l in open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "motion-ok.txt")) if l.split("#")[0].strip()]
    found = [x for x in found if not any(k in (x["kind"], "*") and re.search(r"\b%s\b" % fn, who.get(x["who"], "")) for k, fn in ok)]
    for i, x in enumerate(sorted(found, key=lambda x: x["t"])):
        k = x["key"]; x["who"] = who.get(x["who"], "?")
        x["pressed"] = " ".join(keys[max(0, k - 3):k]) or "start"; x["where"] = where.get(k, where.get(k - 1, "?"))
        x["pic"] = "%s/%s-%d-frame%d.png" % (outdir, x["kind"], i, x["t"]); strip(f, x, x["pic"])
    return found, f.n


if __name__ == "__main__":   # motion.py FILM BINARY OUTDIR < {"keys": [...], "where": {...}}
    told = json.load(sys.stdin)
    json.dump(report(sys.argv[1], sys.argv[2], told["keys"], {int(k): v for k, v in told["where"].items()}, sys.argv[3]), sys.stdout, default=lambda v: v.item())
