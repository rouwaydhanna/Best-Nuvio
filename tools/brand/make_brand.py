#!/usr/bin/env python3
"""Generate Best Nuvio's own icon, splash and in-app wordmark.

Run from the repo root:  python3 tools/brand/make_brand.py
Writes deploy/app/icon.png (80), icon-large.png (130), splash.png (1920x1080),
deploy/app/art/marcas/best_nuvio.png (1085x344, symbol + "nuvio", the code
draws "BEST" above it), deploy/app/tizen/icon.png (512) and homebrew/icon.png.
Everything is drawn here with Pillow; the only font is the bundled DM Sans (OFL).
"""
import math
from PIL import Image, ImageDraw, ImageFilter, ImageFont

FONT = "deploy/app/fonts/DMSans-Bold.ttf"
BG = (20, 20, 22)            # appinfo bgColor #141416
TOP = (255, 196, 77)         # amber
BOT = (255, 72, 110)         # coral pink
SS = 4                       # supersampling


def gradient(size, c1, c2):
    """Diagonal gradient, top-left c1 to bottom-right c2."""
    w, h = size
    g = Image.new("RGB", (256, 1))
    for i in range(256):
        t = i / 255
        g.putpixel((i, 0), tuple(round(a + (b - a) * t) for a, b in zip(c1, c2)))
    g = g.resize((w * 2, h * 2), Image.BILINEAR).rotate(-45, resample=Image.BILINEAR)
    return g.crop((w // 2, h // 2, w // 2 + w, h // 2 + h))


def rounded_triangle(draw, cx, cy, r, radius, fill):
    """Play triangle pointing right (vertex distance r from the centroid), with
    corners rounded by `radius`, drawn as one polygon so the outline is clean."""
    ri = r - 2 * radius            # equilateral: insetting edges by d moves vertices 2d
    pts = []
    for i in range(3):
        a = i * 2 * math.pi / 3
        vx, vy = cx + ri * math.cos(a), cy + ri * math.sin(a)
        # the arc spans the outward normals of the two edges meeting here
        for j in range(25):
            t = a - math.pi / 3 + (2 * math.pi / 3) * j / 24
            pts.append((vx + radius * math.cos(t), vy + radius * math.sin(t)))
    draw.polygon(pts, fill=fill)


def sparkle(draw, cx, cy, r, fill):
    """Four-point star."""
    pts = []
    for i in range(8):
        a = i * math.pi / 4 - math.pi / 2
        rr = r if i % 2 == 0 else r * 0.28
        pts.append((cx + rr * math.cos(a), cy + rr * math.sin(a)))
    draw.polygon(pts, fill=fill)


def symbol(px, tile=True):
    """The app symbol at px x px, RGBA. tile=True draws the rounded-square tile."""
    S = px * SS
    out = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    mask = Image.new("L", (S, S), 0)
    md = ImageDraw.Draw(mask)
    md.rounded_rectangle((0, 0, S - 1, S - 1), radius=int(S * 0.235), fill=255)
    grad = gradient((S, S), TOP, BOT).convert("RGBA")
    out.paste(grad, (0, 0), mask)
    out.putalpha(mask)
    # play triangle, a soft shadow under it, then the triangle itself
    sh = Image.new("L", (S, S), 0)
    rounded_triangle(ImageDraw.Draw(sh), S * 0.48, S * 0.53, S * 0.30, S * 0.045, 90)
    sh = sh.filter(ImageFilter.GaussianBlur(S * 0.03))
    dark = Image.new("RGBA", (S, S), (120, 20, 40, 255))
    out = Image.composite(dark, out, Image.composite(sh, Image.new("L", (S, S), 0), mask))
    out.putalpha(mask)
    d = ImageDraw.Draw(out)
    rounded_triangle(d, S * 0.46, S * 0.5, S * 0.30, S * 0.045, (255, 255, 255, 255))
    sparkle(d, S * 0.76, S * 0.25, S * 0.11, (255, 255, 255, 255))
    return out.resize((px, px), Image.LANCZOS)


def flat(img, bg=BG):
    base = Image.new("RGB", img.size, bg)
    base.paste(img, (0, 0), img)
    return base


def wordmark(h_x, color=(255, 255, 255, 255)):
    """'nuvio' in DM Sans Bold, scaled so the x-height is h_x px. Returns RGBA."""
    f = ImageFont.truetype(FONT, 400)
    xb = f.getbbox("x")
    xh = xb[3] - xb[1]
    size = round(400 * h_x / xh)
    f = ImageFont.truetype(FONT, size)
    b = f.getbbox("nuvio")
    img = Image.new("RGBA", (b[2] - b[0] + 4, b[3] - b[1] + 4), (0, 0, 0, 0))
    ImageDraw.Draw(img).text((-b[0] + 2, -b[1] + 2), "nuvio", font=f, fill=color)
    xtop = f.getbbox("x")[1] - b[1] + 2      # where the x-height starts inside img
    return img, xtop


def marca():
    """1085x344 like the old art: symbol on the left, 'nuvio' from x=385.
    The code draws BEST (TXT_CAPTION) at x = 0.355*W, just above the wordmark."""
    W, H = 1085, 344
    out = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    sym = symbol(300)
    out.paste(sym, (8, (H - 300) // 2), sym)
    wm, xtop = wordmark(112)
    if wm.width > W - 385:
        wm = wm.resize((W - 385, round(wm.height * (W - 385) / wm.width)), Image.LANCZOS)
        xtop = round(xtop * (W - 385) / wm.width)
    out.paste(wm, (385, 150 - xtop), wm)   # x-height 150..262, BEST sits above
    return out


def splash():
    W, H = 1920, 1080
    img = Image.new("RGB", (W, H), BG)
    glow = Image.new("RGB", (W, H), BG)
    ImageDraw.Draw(glow).ellipse((W / 2 - 520, H / 2 - 300, W / 2 + 520, H / 2 + 300),
                                 fill=(70, 34, 40))
    img = glow.filter(ImageFilter.GaussianBlur(160))
    m = marca().resize((760, round(344 * 760 / 1085)), Image.LANCZOS)
    x, y = (W - m.width) // 2, (H - m.height) // 2
    img.paste(m, (x, y), m)
    # BEST above the wordmark, same place the app draws it
    f = ImageFont.truetype(FONT, 34)
    cx, cy = x + m.width * 0.355, y + m.height * 0.05
    for ch in "BEST":
        ImageDraw.Draw(img).text((cx, cy), ch, font=f, fill=(252, 249, 246))
        cx += f.getlength(ch) + 15
    return img


if __name__ == "__main__":
    flat(symbol(80)).save("deploy/app/icon.png", optimize=True)
    flat(symbol(130)).save("deploy/app/icon-large.png", optimize=True)
    flat(symbol(130)).save("homebrew/icon.png", optimize=True)
    flat(symbol(512)).save("deploy/app/tizen/icon.png", optimize=True)
    marca().save("deploy/app/art/marcas/best_nuvio.png", optimize=True)
    splash().save("deploy/app/splash.png", optimize=True)
    symbol(1024).save("/tmp/best_nuvio_symbol_1024.png")
    print("ok")
