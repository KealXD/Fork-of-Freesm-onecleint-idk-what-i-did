#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Paints the BRTHRHD Cosmetics textures (all original art) from wearables.json.

Wearables: every cube's six faces are painted where Minecraft's box UV layout puts them, in the cube's
two colours and style. Capes: 64x32 textures in the vanilla cape layout. Run after editing wearables.json:

    python3 paint.py
"""
import json
import math
import os
import random

from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
ASSETS = os.path.join(HERE, "common", "resources", "assets", "brthrhd_cosmetics")


def rgb(h):
    h = h.lstrip("#")
    return tuple(int(h[i : i + 2], 16) for i in (0, 2, 4))


def mix(a, b, t):
    t = max(0.0, min(1.0, t))
    return tuple(int(round(a[i] + (b[i] - a[i]) * t)) for i in range(3))


def shade(c, f):
    return tuple(max(0, min(255, int(c[i] * f))) for i in range(3))


def face_rects(u, v, w, h, d):
    """Minecraft box UV layout: (name, x, y, width, height)."""
    w, h, d = (int(math.ceil(x)) for x in (w, h, d))
    return [
        ("top", u + d, v, w, d),
        ("bottom", u + d + w, v, w, d),
        ("right", u, v + d, d, h),
        ("front", u + d, v + d, w, h),
        ("left", u + d + w, v + d, d, h),
        ("back", u + d + w + d, v + d, w, h),
    ]


def paint_face(img, rect, a, b, style, rng):
    name, x0, y0, fw, fh = rect
    lit = {"top": 1.12, "bottom": 0.7, "front": 1.0, "back": 0.92, "left": 0.85, "right": 0.85}[name]
    for y in range(fh):
        for x in range(fw):
            tx = x / max(1, fw - 1)
            ty = y / max(1, fh - 1)
            if style == "solid":
                c = a if (x + y) % 5 else mix(a, b, 0.25)
            elif style == "vertical":
                c = mix(b, a, ty)
            elif style == "metal":
                c = mix(a, b, 0.5 + 0.5 * math.sin((tx + ty) * 4.0))
                if (x + 2 * y) % 7 == 0:
                    c = mix(c, (255, 255, 255), 0.35)
            elif style == "gem":
                c = b if (x + y) % 3 == 0 else a
            elif style == "stripes":
                c = a if ((x + y) // 2) % 2 == 0 else b
            elif style == "band":
                c = b if name in ("top", "front", "back") and 0 < y < fh - 1 else a
            elif style == "ear":
                # dark fur with a pink inner ear on the front
                inner = name == "front" and 0 < x < fw - 1 and y > 0
                c = b if inner else a
            elif style == "feather":
                rows = (y + (x // 3)) % 3
                c = mix(a, b, rows / 2.0 * 0.8 + 0.2 * ty)
                if x % 3 == 0:
                    c = shade(c, 0.93)
            elif style == "bat":
                vein = (x % 4 == 0) or (y == 0)
                c = shade(b, 1.15) if vein else mix(a, b, 0.25 + 0.3 * ty)
            elif style == "butterfly":
                cx, cy = (fw - 1) / 2, (fh - 1) / 2
                r = math.hypot((x - cx) / max(1, cx), (y - cy) / max(1, cy))
                c = mix(b, a, r)
                if 0.78 < r < 1.0:
                    c = (24, 20, 28)
                if ((x * 7 + y * 3) % 11) == 0 and r < 0.7:
                    c = (255, 255, 255)
            else:
                c = a
            img.putpixel((x0 + x, y0 + y), (*shade(c, lit), 255))


def paint_wearable(kind, key, spec):
    size = spec.get("texture", 64)
    img = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    rng = random.Random(key)
    used = {}
    for part in spec["parts"]:
        for cube in part["cubes"]:
            u, v = cube["uv"]
            _, _, _, w, h, d = cube["box"]
            a, b = (rgb(c) for c in cube["paint"])
            for rect in face_rects(u, v, w, h, d):
                _, x0, y0, fw, fh = rect
                if x0 + fw > size or y0 + fh > size:
                    raise SystemExit(f"{kind}/{key}: cube at uv {cube['uv']} doesn't fit the {size}px texture")
                sig = (tuple(cube["uv"]), tuple(cube["box"][3:]))
                for yy in range(y0, y0 + fh):
                    for xx in range(x0, x0 + fw):
                        if used.get((xx, yy), sig) != sig:
                            raise SystemExit(f"{kind}/{key}: cube at uv {cube['uv']} overlaps another cube's texture")
                        used[(xx, yy)] = sig
                paint_face(img, rect, a, b, cube.get("style", "solid"), rng)
    out = os.path.join(ASSETS, "textures", kind, key + ".png")
    os.makedirs(os.path.dirname(out), exist_ok=True)
    img.save(out)


# ---------------------------------------------------------------------------------------------- capes

def cape_pixel(key, x, y, rng, W=10, H=16):
    """Colour of the cape's outer face at (x, y), 0..W-1, 0..H-1 (y=0 is the shoulders)."""
    tx, ty = x / (W - 1), y / (H - 1)
    if key == "brthrhd":
        base = mix(rgb("#3b1f8a"), rgb("#8a5cff"), ty)
        if (x + y) % 6 in (0, 1):
            base = mix(base, rgb("#c7b0ff"), 0.45)
        # a pixel "B" monogram
        B = ["111.", "1..1", "111.", "1..1", "111."]
        bx, by = x - 3, y - 5
        if 0 <= by < 5 and 0 <= bx < 4 and B[by][bx] == "1":
            base = (255, 255, 255)
        return base
    if key == "tungsten":
        base = mix(rgb("#16274f"), rgb("#4d79c7"), 0.5 + 0.5 * math.sin(tx * 3 + ty * 5))
        # a little cube
        if 6 <= y <= 9 and 3 <= x <= 6:
            base = rgb("#cfe0ff") if (x in (3, 6) or y in (6, 9)) else rgb("#8fb2f0")
        return base
    if key == "platinum":
        base = mix(rgb("#050506"), rgb("#1c1c22"), ty)
        if (x - y) % 7 == 0:
            base = mix(base, rgb("#bfc3cc"), 0.35)
        V = ["1....1", ".1..1.", "..11.."]
        vx, vy = x - 2, y - 6
        if 0 <= vy < 3 and 0 <= vx < 6 and V[vy][vx] == "1":
            base = rgb("#e9ebf0")
        return base
    if key == "ember":
        heat = 1 - ty + 0.25 * math.sin(x * 1.7 + y * 0.6)
        base = mix(rgb("#ffd23f"), rgb("#7a0f05"), heat)
        if rng.random() < 0.05 and ty > 0.4:
            base = rgb("#fff2b0")
        return base
    if key == "aurora":
        w = 0.5 + 0.5 * math.sin(tx * 4 + ty * 6)
        base = mix(rgb("#0b1530"), mix(rgb("#2fd2a8"), rgb("#9a5cff"), ty), 0.35 + 0.65 * w * (1 - abs(ty - 0.4)))
        return base
    if key == "galaxy":
        base = mix(rgb("#0d0620"), rgb("#3d1a6e"), 0.5 + 0.5 * math.sin(tx * 2.5 - ty * 3.5))
        if rng.random() < 0.08:
            base = rgb("#ffffff") if rng.random() < 0.6 else rgb("#9fd3ff")
        return base
    if key == "sakura":
        base = mix(rgb("#ffe3ee"), rgb("#ff9ac8"), ty)
        if (x * 3 + y * 5) % 9 == 0:
            base = rgb("#ff5fa2")
        if y == 0 or (x * 7 + y) % 13 == 0:
            base = mix(base, rgb("#6b3b2a"), 0.4)
        return base
    if key == "ocean":
        wave = math.sin(x * 1.2 + y * 0.9)
        base = mix(rgb("#08305e"), rgb("#2fa8e0"), 0.5 + 0.35 * wave - 0.3 * ty)
        if wave > 0.9:
            base = rgb("#d8f4ff")
        return base
    if key == "forest":
        base = mix(rgb("#123d1c"), rgb("#3f8f3a"), 0.5 + 0.5 * math.sin(x * 2.1 + y * 1.3))
        if (x + y * 2) % 5 == 0:
            base = mix(base, rgb("#a8e063"), 0.5)
        return base
    if key == "void":
        edge = min(x, W - 1 - x, H - 1 - y)
        base = rgb("#050308")
        if edge == 0:
            base = rgb("#9a5cff")
        elif edge == 1:
            base = rgb("#3d1a6e")
        return base
    if key == "sunset":
        return mix(mix(rgb("#ffb35c"), rgb("#ff4f7a"), ty * 1.6), rgb("#3b1f6e"), max(0.0, ty - 0.55) * 2.2)
    if key == "checker":
        return rgb("#f1f1f4") if ((x // 2) + (y // 2)) % 2 == 0 else rgb("#18161c")
    raise SystemExit("unknown cape " + key)


def paint_cape(key):
    img = Image.new("RGBA", (64, 32), (0, 0, 0, 0))
    rng = random.Random(key)
    W, H = 10, 16
    outer = [[cape_pixel(key, x, y, rng) for x in range(W)] for y in range(H)]
    edge = shade(outer[0][0], 0.6)
    # vanilla layout (box 10x16x1 at 0,0): outer face at (1,1), inner face at (12,1), edges around
    for y in range(H):
        for x in range(W):
            img.putpixel((1 + x, 1 + y), (*outer[y][x], 255))
            img.putpixel((12 + x, 1 + y), (*shade(outer[y][W - 1 - x], 0.7), 255))
        img.putpixel((0, 1 + y), (*shade(outer[y][0], 0.75), 255))
        img.putpixel((11, 1 + y), (*shade(outer[y][W - 1], 0.75), 255))
    for x in range(W):
        img.putpixel((1 + x, 0), (*shade(outer[0][x], 0.8), 255))
        img.putpixel((11 + x, 0), (*shade(outer[H - 1][x], 0.8), 255))
    # elytra use the same texture: paint its region (22,0)-(46,22) from the cape design too
    for y in range(22):
        for x in range(24):
            c = outer[min(H - 1, y * H // 22)][min(W - 1, (x % 12) * W // 12)]
            img.putpixel((22 + x, y), (*c, 255))
    del edge
    out = os.path.join(ASSETS, "textures", "cape", key + ".png")
    os.makedirs(os.path.dirname(out), exist_ok=True)
    img.save(out)


def main():
    spec = json.load(open(os.path.join(ASSETS, "wearables.json")))
    n = 0
    for kind in ("head", "back"):
        for key, w in spec[kind].items():
            paint_wearable(kind, key, w)
            n += 1
    for key in spec["capes"]:
        paint_cape(key)
        n += 1
    print(f"painted {n} textures")


if __name__ == "__main__":
    main()
