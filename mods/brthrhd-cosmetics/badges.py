#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""
Draws the badges shown next to the names of players on the BRTHRHD Client: the three-pointed star of the crest, and the
V of the premium look with or without its ring of stars. White with black, so they sit next to a name in any colour.

They are tiny (8 to 10 of the game's pixels), so each size is drawn for itself rather than shrunk from one picture: the
small ones have fewer stripes, wider gaps and bolder ring stars. The mod shows the size that fits the screen (Badges.java
has the same list of sizes). Run after changing this; build.sh does.
"""
import math
import os

from PIL import Image, ImageChops, ImageDraw, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "common/resources/assets/brthrhd_cosmetics/textures/badge")
SIZES = [8, 12, 16, 20, 24, 32, 40, 48, 56, 64, 96, 128]
KINDS = ["star", "v", "v_stars"]
C = 1536  # everything is drawn this big, then averaged down: a multiple of nearly every size


def points(cx, cy, outer, inner, tips, turn):
    out = []
    for i in range(tips * 2):
        a = math.radians(turn + 180 / tips * i)
        r = outer if i % 2 == 0 else inner
        out.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return out


def poly(pts):
    m = Image.new("L", (C, C), 0)
    ImageDraw.Draw(m).polygon([(x * C, y * C) for x, y in pts], fill=255)
    return m


def line(m, a, b, width):
    ImageDraw.Draw(m).line([(a[0] * C, a[1] * C), (b[0] * C, b[1] * C)], fill=255, width=max(1, round(width * C)))


def grow(m, by):
    """The shape, `by` wider all round (a fraction of the picture)."""
    small = m.resize((C // 4, C // 4), Image.BOX)
    k = max(1, round(by * C / 4))
    for _ in range(k // 4):
        small = small.filter(ImageFilter.MaxFilter(9 if _ % 2 else 7))
    for _ in range(k % 4):
        small = small.filter(ImageFilter.MaxFilter(3))
    return small.resize((C, C), Image.BICUBIC)


def star(size):
    """The crest's star: a three-pointed star standing in front of the same one upside down."""
    gap = 0.052 if size <= 16 else 0.045 if size <= 32 else 0.036
    outer, inner = 0.485, 0.15
    front = points(0.5, 0.5, outer, inner, 3, -90)
    back = points(0.5, 0.5, outer, inner, 3, 90)
    f = poly(front)
    white = ImageChops.lighter(ImageChops.subtract(poly(back), grow(f, gap)), f)
    if size >= 48:
        # the ridges between its faces, as on the crest
        seams = Image.new("L", (C, C), 0)
        for p in front:
            line(seams, (0.5, 0.5), p, 0.011)
        white = ImageChops.subtract(white, seams)
    return white, ImageChops.lighter(poly(front), poly(back))


def vee(x, y, h, size):
    """The V, h tall around (x, y): one arm solid, the other in stripes."""
    k = h / 277  # the emblem's V is 223 x 277

    def at(px, py):
        return (x + (px - 959.5) * k, y + (py - 600.5) * k)

    solid = poly([at(*p) for p in [(896, 644), (957, 644), (1002, 462), (1071, 462), (1002, 739), (919, 739)]])
    stripes = Image.new("L", (C, C), 0)
    seen = size * h  # how tall it comes out
    n, duty = (2, 0.55) if seen < 34 else (3, 0.52) if seen < 44 else (4, 0.5) if seen < 58 else (5, 0.46) if seen < 80 else (7, 0.4) if seen < 110 else (8, 0.36)
    pitch = 65 / (n - 1 + duty)
    d = ImageDraw.Draw(stripes)
    for i in range(n):
        a, w = 847 + i * pitch, pitch * duty
        d.polygon([(px * C, py * C) for px, py in [at(a, 462), at(a + w, 462), at(a + w + 48.5, 646), at(a + 48.5, 646)]], fill=255)
    whole = poly([at(*p) for p in [(847, 462), (912, 462), (957, 644), (1002, 462), (1071, 462), (1002, 739), (919, 739)]])
    # too small for stripes: a plain V reads better than two fingers
    return whole if seen < 14.5 else ImageChops.lighter(solid, stripes), whole


def dots(size):
    """The ring for the small sizes: twelve square dots of whole pixels, the same on all four sides."""
    d = 2  # even like the sizes, so it can sit in the middle
    r = (size - d) / 2
    m = Image.new("L", (C, C), 0)
    for i in range(12):
        a = math.radians(30 * i)
        x, y = (round(size / 2 + math.copysign(math.floor(abs(r * f(a)) * 0.965 + 0.5 if abs(f(a)) < 0.99 else r), f(a)) - d / 2) if abs(f(a)) > 0.01
                else round((size - d) / 2) for f in (math.cos, math.sin))
        ImageDraw.Draw(m).rectangle([x * C / size, y * C / size, (x + d) * C / size - 1, (y + d) * C / size - 1], fill=255)
    return m


def premium(size, stars):
    if not stars or size < 12:  # eight pixels can't hold a ring
        return vee(0.5, 0.5, 0.95, size)
    white, whole = vee(0.5, 0.505, 0.56 if size <= 24 else 0.54, size)
    if 16 <= size <= 24:
        m = dots(size)
        return ImageChops.lighter(white, m), ImageChops.lighter(whole, m)
    ring, r = (0.42, 0.074) if size > 12 else (0.44, 0.06)
    for i in range(12):
        a = math.radians(-90 + 30 * i)
        cx, cy = 0.5 + ring * math.cos(a), 0.5 + ring * math.sin(a)
        s = points(cx, cy, r, r * (0.42 if size >= 48 else 0.58), 6, -90 if i % 2 == 0 else 0)
        m = poly(s)
        whole = ImageChops.lighter(whole, m)
        if i % 6 == 0 and size >= 96:
            # the top and bottom ones are only outlined
            hollow = Image.new("L", (C, C), 0)
            for p, q in zip(s, s[1:] + s[:1]):
                line(hollow, p, q, 0.006)
            for p in s[::2]:
                line(hollow, (cx, cy), p, 0.005)
            m = hollow
        white = ImageChops.lighter(white, m)
    return white, whole


def draw(kind, size):
    white, whole = star(size) if kind == "star" else premium(size, kind == "v_stars")
    # the black: what's between the white parts, and a thin edge that keeps it readable on snow and sky
    edge = grow(whole, (0.45 if kind == "v_stars" and 12 <= size <= 24 else 0.6) / size if size < 48 else 0.0125)
    alpha = ImageChops.lighter(white, edge.point(lambda v: v * 200 // 255))
    # average white and black by how much of a pixel each covers
    lum = white.resize((size, size), Image.BOX)
    cover = alpha.resize((size, size), Image.BOX)
    out = Image.new("RGBA", (size, size))
    for y in range(size):
        for x in range(size):
            a, l = cover.getpixel((x, y)), lum.getpixel((x, y))
            g = min(255, round(255 * l / a)) if a else 0
            out.putpixel((x, y), (g, g, g, a))
    return out


def main():
    os.makedirs(OUT, exist_ok=True)
    for kind in KINDS:
        for size in SIZES:
            draw(kind, size).save(os.path.join(OUT, f"{kind}_{size}.png"), optimize=True)
    print(f"drew {len(KINDS)} badges in {len(SIZES)} sizes")


if __name__ == "__main__":
    main()
