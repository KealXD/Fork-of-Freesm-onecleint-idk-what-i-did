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


LIT = {"top": 1.12, "bottom": 0.7, "front": 1.0, "back": 0.92, "left": 0.85, "right": 0.85}


def hash01(*v):
    """A repeatable pseudo-random number in [0, 1) for a grid cell."""
    h = 2166136261
    for x in v:
        h = ((h ^ (int(x) & 0xFFFFFFFF)) * 16777619) & 0xFFFFFFFF
    return (h % 10007) / 10007.0


def classic(style, name, x, y, fw, fh, a, b):
    """The original blocky styles, by whole texture pixel."""
    tx = x / max(1, fw - 1)
    ty = y / max(1, fh - 1)
    if style == "solid":
        return a if (x + y) % 5 else mix(a, b, 0.25)
    if style == "vertical":
        return mix(b, a, ty)
    if style == "metal":
        c = mix(a, b, 0.5 + 0.5 * math.sin((tx + ty) * 4.0))
        return mix(c, (255, 255, 255), 0.35) if (x + 2 * y) % 7 == 0 else c
    if style == "gem":
        return b if (x + y) % 3 == 0 else a
    if style == "stripes":
        return a if ((x + y) // 2) % 2 == 0 else b
    if style == "band":
        return b if name in ("top", "front", "back") and 0 < y < fh - 1 else a
    if style == "ear":
        inner = name == "front" and (0 < x < fw - 1 or fw <= 2) and y > 0
        return b if inner else a
    if style == "feather":
        c = mix(a, b, ((y + (x // 3)) % 3) / 2.0 * 0.8 + 0.2 * ty)
        return shade(c, 0.93) if x % 3 == 0 else c
    if style == "bat":
        return shade(b, 1.15) if (x % 4 == 0) or (y == 0) else mix(a, b, 0.25 + 0.3 * ty)
    if style == "butterfly":
        cx, cy = (fw - 1) / 2, (fh - 1) / 2
        r = math.hypot((x - cx) / max(1, cx), (y - cy) / max(1, cy))
        c = mix(b, a, r)
        if 0.78 < r < 1.0:
            c = (24, 20, 28)
        if ((x * 7 + y * 3) % 11) == 0 and r < 0.7:
            c = (255, 255, 255)
        return c
    return None


def sheet(style, o, ty, px, py, W, H, a, b, args):
    """Cut-out sheets (feathers, skin, glass). o: 0 at the inner end, 1 at the outer end; ty: 0 top, 1 bottom.
    W, H: the sheet's size in model units. Returns a colour, or None where the sheet is see-through."""
    if style == "quill":
        return quill(o, ty, a, b, args)
    if style == "scales":
        return scales(o, ty, a, b, args)
    if style == "coverts":
        rows, n = args.get("rows", 2), args.get("n", 5)
        r = min(rows - 1, int(ty * rows))
        v = ty * rows - r
        s = (o * n + 0.5 * r) % 1.0
        lim = 1.0 - 0.38 * (2 * s - 1) ** 2 if r == rows - 1 else 1.0
        if v > lim:
            return None
        c = mix(a, b, 0.15 + 0.55 * v + 0.2 * r / rows)
        if v > lim - 0.16:
            c = shade(c, 0.8)
        if abs(s - 0.5) > 0.47:
            c = shade(c, 0.88)
        return c
    if style == "secondaries":
        n = args.get("n", 7)
        k = min(n - 1, int(o * n))
        s = o * n - k
        L = 0.8 + 0.2 * k / max(1, n - 1)
        lim = L - 0.12 * (1 - math.sqrt(max(0.0, 1 - (2 * s - 1) ** 2)))
        if ty > lim:
            return None
        c = mix(a, b, 0.15 + 0.85 * ty / L)
        if abs(s - 0.5) < 0.05 and ty < lim - 0.05:
            c = mix(c, (255, 255, 255), 0.25)
        if s < 0.07 or s > 0.93 or ty > lim - 0.04:
            c = shade(c, 0.78)
        return c
    if style == "primaries":
        n = args.get("n", 8)
        q = o - 0.2 * ty  # the tips sweep outwards
        if q < 0 or q >= 1:
            return None
        k = int(q * n)
        s = q * n - k
        L = 0.45 + 0.55 * ((k + 1) / n) ** 0.9
        lim = L - 0.16 * abs(2 * s - 1)
        if ty > lim:
            return None
        c = mix(a, b, 0.1 + 0.9 * ty / L)
        if args.get("glow"):
            # flickering flame tips
            c = mix(c, (255, 250, 200), max(0.0, 0.6 - ty) * 0.6)
            if ty > lim - 0.12:
                c = mix(c, (120, 10, 0), 0.5)
        if abs(s - 0.5) < 0.045 and ty < lim - 0.06:
            c = mix(c, (255, 255, 255), 0.3)
        if s < 0.06 or s > 0.94 or ty > lim - 0.035:
            c = shade(c, 0.75)
        return c
    if style == "membrane":
        if args.get("kind") == "wedge":
            spread, nxt = args["spread"], args.get("next", 0.9)
            dist, down = o * W, ty * H
            theta = math.degrees(math.atan2(down, max(1e-6, dist)))
            if theta > spread:
                return None
            f = theta / spread
            rlim = W * ((1 - f) + f * nxt) - 0.24 * W * math.sin(math.pi * f)
            r = math.hypot(dist, down)
            if r > rlim:
                return None
            edge = rlim - r
        else:
            cut = args.get("cut", 0.6)
            t = o if args.get("taper") == "outer" else 1 - o
            lim = 1 - cut * t ** 1.5 - 0.05 * math.sin(o * 9) ** 2
            if ty > lim:
                return None
            edge = (lim - ty) * H
            f = ty
        c = mix(a, b, 0.25 + 0.6 * ty)
        if (px + py) % 9 == 0 or (abs(math.sin((o * 3 + ty) * 5)) < 0.06):
            c = shade(c, 0.8)  # veins
        if edge < 0.45:
            c = shade(c, 0.7)
        return c
    if style == "crystal":
        up = args.get("tip") == "up"
        v = 1 - ty if up else ty  # 0 at the end the tip points to
        # a teardrop: fat near the body, pointed at the outer tip
        width = math.sin(math.pi * min(1.0, o * 1.02)) ** 0.75 * (1 - 0.45 * o)
        centre = 0.62 - 0.32 * o
        d = abs(v - centre) / max(1e-6, 0.5 * width + 1e-3)
        if d > 1 or o > 0.99:
            return None
        cell = int(o * 6 + v * 4) + int(v * 7 - o * 3)
        c = mix(a, b, 0.25 + 0.5 * (cell % 3) / 2 + 0.25 * o)
        if d > 0.86:
            c = mix(c, (255, 255, 255), 0.75)  # bright rim
        elif hash01(px // 3, py // 3, 7) > 0.93:
            c = mix(c, (255, 255, 255), 0.6)  # sparkle
        return c
    return None


def quill(o, ty, a, b, args):
    """One flight feather drawn pixel by pixel: quill, shaft, two vanes of barbs, a round or pointed tip.
    o runs across the feather (1 = the side facing the wing tip), ty from the root (0) to the tip (1)."""
    dx, dy = args["_dx"], args["_dy"]
    sp = 0.6  # the shaft sits towards the leading edge, so the outer vane is the narrow one
    t0 = 0.7 if args.get("tip") == "point" else 0.8
    if ty < 0.07:  # bare quill at the root
        return mix(a, b, 0.35) if abs(o - sp) < 1.3 * dx else None
    f = min(1.0, 0.45 + (ty - 0.07) / 0.1 * 0.55)
    if ty > t0:
        u = (ty - t0) / (1 - t0)
        f *= math.sqrt(max(0.0, 1 - u ** 1.4)) * (1 - 0.55 * u) if args.get("tip") == "point" else math.sqrt(max(0.0, 1 - u * u))
    outer = o >= sp
    half = (1 - sp) if outer else sp
    dist = abs(o - sp) / half
    if dist > f:
        return None
    pxs, pys = abs(o - sp) / dx, ty / dy
    # one split in the trailing vane, where the barbs have come apart
    if not outer and dist > 0.45:
        at = (0.35 + 0.4 * hash01(args.get("seed", 0), 5)) / dy
        if abs(pys - pxs * 0.6 - at) < 0.6:
            return None
    # four flat tones, like hand-made pixel art: light, mid, shadow and the outline
    light, mid, dark, line = a, mix(a, b, 0.3), mix(a, b, 0.7), b
    if pxs < 0.9:
        return mix(a, (255, 255, 255), 0.5) if ty < 0.75 else light  # the shaft
    edge_px = (f - dist) * half / dx
    if (not outer and edge_px < 1.0) or (ty > t0 and (1 - ty) / dy < 1.2):
        return line  # outline along the trailing edge and the tip
    if outer:
        return light if ty < 0.8 else mid
    if dist > 0.8 or ty > 0.9:
        return dark
    return mid if dist > 0.5 or ty > 0.7 else light


def scales(o, ty, a, b, args):
    """Rows of small rounded covert feathers, each row lapping over the one below; the last row is scalloped."""
    rows, n = args.get("rows", 3), args.get("n", 5)
    dy = args["_dy"]
    r = min(rows - 1, int(ty * rows))
    v = ty * rows - r
    s = (o * n + 0.5 * r) % 1.0
    lim = 1.0 - 0.42 * (2 * s - 1) ** 2
    if v > lim:
        if r == rows - 1:
            return None
        r, v = r + 1, v - 1  # the top of the next row shows through between the scallops
        s = (o * n + 0.5 * r) % 1.0
        lim = 1.0 - 0.42 * (2 * s - 1) ** 2
    light, mid, dark = a, mix(a, b, 0.3), mix(a, b, 0.8)
    if (lim - v) / (rows * dy) < 1.0:
        return dark  # rim of each scale
    if v < 0.2 and r > 0:
        return mid  # shadow cast by the row above
    if abs(s - 0.5) < 0.05 and v < lim - 0.3:
        return mix(a, (255, 255, 255), 0.6)  # tiny shaft
    return light if v < 0.6 else mid


def solid(style, name, tx, ty, px, py, a, b, args):
    """Painted boxes at full resolution."""
    if style == "bone":
        return mix(a, b, abs(ty - 0.35) * 1.4)
    if style == "claw":
        return mix(a, b, abs(ty - 0.35) * 1.4) if tx > 0.15 or name not in ("front", "back", "top", "bottom") else (230, 225, 210)
    if style == "plate":
        c = mix(a, b, ty)
        return shade(c, 0.75) if px % 6 == 0 or py % 6 == 0 else c
    if style == "blade":
        c = mix(a, shade(a, 0.55), ty)
        if 0.62 < ty < 0.82 and name in ("front", "back"):
            c = b  # glowing strip
        if int(tx * 6) != int((tx + 0.03) * 6):
            c = shade(c, 0.6)  # panel lines
        return c
    if style == "brim":
        return mix(a, b, 0.3 + 0.3 * math.sin(tx * 9) * math.sin(ty * 7))
    if style == "cloth":
        c = mix(a, b, ty * 0.8)
        return shade(c, 0.9) if (px + 2 * py) % 7 == 0 else c
    if style == "starry":
        c = mix(a, b, ty)
        h = hash01(px // 2, py // 2, ord(name[0]))
        if h > 0.975:
            return (255, 236, 150)
        if h > 0.94:
            return mix(c, (200, 210, 255), 0.6)
        return c
    if style == "starband":
        return b if (px // 2 + py // 2) % 4 == 0 else a
    if style == "knit":
        stripe = int(ty * 6) % 3 == 1
        c = b if stripe else a
        return shade(c, 0.86) if (px + (py % 2)) % 2 == 0 else c
    if style == "rib":
        return shade(a, 0.85) if px % 2 == 0 else a
    if style == "fluffy":
        return mix(a, b, hash01(px, py, 3) * 0.7)
    if style == "rivets":
        return mix(a, (255, 230, 170), 0.5) if px % 4 == 1 and py % 2 == 0 else mix(a, b, ty)
    if style == "leaves":
        return b if hash01(px, py, 5) > 0.6 else a
    if style == "flower":
        return b if name == "top" and 0.3 < tx < 0.7 and 0.3 < ty < 0.7 else a
    if style == "segments":
        return a if int(tx * 4 + (0 if name in ("front", "back") else 2)) % 2 == 0 else b
    if style == "propeller":
        return a if tx < 0.5 else b
    # armour
    if style == "armour":
        return armour(name, px, py, a, b, args)
    if style == "visor":
        return visor(name, px, py, a, b, args)
    if style == "circuit":
        return circuit(name, px, py, a, b, args)
    if style == "ribbed":
        # rubber or cooling fins: ridges across, lit from above
        ridge = py % 3 if name not in ("top", "bottom") else 1
        c = mix(a, b, 0.25 + 0.5 * ty)
        return mix(c, (255, 255, 255), 0.14) if ridge == 0 else shade(c, 0.55) if ridge == 2 else c
    if style == "optic":
        # a lens: a hot centre in rings, with a dark rim
        if name not in ("front", "top"):
            return b
        r = math.hypot(tx - 0.5, ty - 0.5) * 2
        if r > 1.02:
            return shade(b, 0.28)
        if r < 0.3:
            return mix(a, (255, 255, 255), 0.75)
        return a if r < 0.5 else shade(b, 0.62) if r < 0.62 else b if r < 0.86 else shade(b, 0.5)
    # cyberware
    if style == "carbon":
        weave = ((px // 2) + (py // 2)) % 2
        c = mix(a, b, 0.35 + 0.4 * weave + 0.15 * ty)
        return shade(c, 1.25) if (px + py) % 9 == 0 else c
    if style == "chrome":
        # polished metal: a bright reflection band high up, a dark one below it, seams every few pixels
        c = mix(a, b, 0.15 + 0.7 * ty)
        if 0.18 < ty < 0.3:
            c = mix(c, (255, 255, 255), 0.55)
        elif 0.55 < ty < 0.62:
            c = shade(c, 0.7)
        if name in ("front", "back", "left", "right") and px % 12 == 0:
            c = shade(c, 0.8)
        return c
    if style == "neon":
        edge = min(tx, 1 - tx, ty, 1 - ty)
        return mix(b, a, min(1.0, edge * 5)) if edge < 0.2 else mix(a, (255, 255, 255), 0.35)
    if style == "edge":
        # a blade: bright steel with a coloured sheen toward the cutting edge and a fuller groove down the middle
        c = mix(a, b, tx * 0.8)
        if name in ("left", "right") and 0.42 < tx < 0.5:
            c = shade(c, 0.72)
        if name in ("left", "right") and 0.5 < tx < 0.56:
            c = mix(c, (255, 255, 255), 0.5)
        return c
    return None


# ---- armour: painted plate with bevels, panel lines, bolts and stencilled lettering ----

FONT = {
    "T": ("###", ".#.", ".#.", ".#.", ".#."), "R": ("##.", "#.#", "##.", "#.#", "#.#"), "A": (".#.", "#.#", "###", "#.#", "#.#"),
    "U": ("#.#", "#.#", "#.#", "#.#", "###"), "M": ("#...#", "##.##", "#.#.#", "#...#", "#...#"), "X": ("#.#", "#.#", ".#.", "#.#", "#.#"),
    "C": ("###", "#..", "#..", "#..", "###"), "0": ("###", "#.#", "#.#", "#.#", "###"), "7": ("###", "..#", ".#.", ".#.", ".#."),
    "+": (".##.", "####", "####", ".##."),
}


def lettering(text, W, H, big):
    """The pixels of a face its lettering covers: in the middle, as large as asked for."""
    rows = max(len(FONT[ch]) for ch in text)
    lines = [".".join(FONT[ch][r] if r < len(FONT[ch]) else "." * len(FONT[ch][0]) for ch in text) for r in range(rows)]
    k = 1
    while big and (k + 1) * len(lines[0]) <= W * 0.62 and (k + 1) * rows <= H * 0.62:
        k += 1
    w, h = len(lines[0]) * k, rows * k
    if w > W or h > H:
        raise SystemExit(f"{text!r} ({w}x{h}) doesn't fit a {W}x{H} px face")
    x0, y0 = (W - w) // 2, (H - h) // 2
    return {(x0 + x, y0 + y) for y in range(h) for x in range(w) if lines[y // k][x // k] == "#"}, (x0, y0, w, h)


def armour(name, px, py, a, b, args):
    W, H = args["_w"], args["_h"]
    ty = (py + 0.5) / H
    side = name in ("front", "back", "left", "right")
    c = mix(a, b, 0.04 + 0.34 * ty) if side else mix(a, b, 0.05)
    if args.get("tank"):  # round: light down the middle, dark at the edges
        r = abs((px + 0.5) / W - 0.42) * 2
        c = mix(shade(a, 1.12), b, min(1.0, r * r * 1.1))
    edge = min(px, py, W - 1 - px, H - 1 - py)
    if min(W, H) >= 4:
        if py == 0 or px == 0:
            c = mix(c, (255, 255, 255), 0.34)  # the light catches the upper edges
        elif py == H - 1 or px == W - 1:
            c = shade(c, 0.62)
    mark = args.get("mark", {}).get(name)
    letters, area = lettering(mark, W, H, args.get("big")) if mark else ((), None)
    if args.get("low") and mark:
        letters, area = {(x, y + H // 5) for x, y in letters}, (area[0], area[1] + H // 5, area[2], area[3])
    clear = area and area[0] - 2 <= px < area[0] + area[2] + 2 and area[1] - 2 <= py < area[1] + area[3] + 2
    if args.get("panel") and side and min(W, H) >= 10 and not clear:
        # an inset panel: a dark groove with a lit lower lip, its corners cut, and a bolt in each
        n = 2
        corner = min(px, W - 1 - px) + min(py, H - 1 - py)
        inside = edge > n and corner > 2 * n + 2
        if (edge == n and corner >= 2 * n + 2) or (edge >= n and corner == 2 * n + 2):
            c = shade(c, 0.58)
        elif edge == n + 1 and inside and (py > H // 2 or px > W // 2):
            c = mix(c, (255, 255, 255), 0.16)
        elif edge == 1 and corner == 2:
            c = shade(c, 0.5)
        if W >= 24 and px == W // 2 and inside and not mark and H >= 12:
            c = shade(c, 0.66)  # a seam down the middle
    if args.get("vents") == name and H >= 12 and W >= 20:
        if W * 0.28 < px < W * 0.72 and H * 0.42 < py < H * 0.82:
            c = shade(b, 0.35) if (py - int(H * 0.42)) % 3 != 1 else mix(a, b, 0.5)
    if args.get("grille") and name == "front":
        if W * 0.32 < px < W * 0.68 and 2 <= py < H - 2:
            c = shade(b, 0.3) if px % 2 else mix(a, b, 0.7)
    if args.get("flap") and side:
        fold = max(2, round(H * 0.4))
        if py == fold:
            c = shade(c, 0.5)
        elif py == fold + 1:
            c = mix(c, (255, 255, 255), 0.12)
        if abs(px - (W - 1) / 2) < 1.1 and fold - 2 <= py < fold + 1:
            c = mix(a, (255, 255, 255), 0.35)  # the popper
    if args.get("stripe") and side and not args.get("tank") and hash01(px, py, 11) > 0.96:
        c = shade(c, 0.78)  # scuffs
    elif edge <= 1 and min(W, H) >= 8 and hash01(px, py, ord(name[0])) > 0.93:
        c = mix(c, (150, 152, 158), 0.55)  # chipped along the edges
    if (px, py) in letters:
        c = rgb(args["ink"])
    return c


def heartbeat(t):
    """Height (0 to 1) of a heart trace at t from 0 to 1."""
    points = ((0, 0.5), (0.34, 0.5), (0.4, 0.62), (0.45, 0.5), (0.5, 0.08), (0.56, 0.95), (0.61, 0.42), (0.66, 0.5), (0.74, 0.36), (0.8, 0.5), (1, 0.5))
    for (x0, y0), (x1, y1) in zip(points, points[1:]):
        if t <= x1:
            return y0 + (y1 - y0) * (t - x0) / (x1 - x0)
    return 0.5


def visor(name, px, py, a, b, args):
    """Dark glass with a lit rim, a slanted reflection and, if asked for, a heart trace."""
    W, H = args["_w"], args["_h"]
    line = rgb(args["line"])
    c = mix(b, a, (py + 0.5) / H)
    if name in ("top", "bottom"):
        return shade(c, 0.8)
    if (px + py) % (W + 7) in (6, 7, 8, 10):
        c = mix(c, (190, 255, 230), 0.16)
    if py % 3 == 0:
        c = mix(c, line, 0.06)
    if py in (0, H - 1):
        c = mix(c, line, 0.45)
    if args.get("show") == "pulse" and name in ("front", "right", "left") and W >= 10:
        at, was = (heartbeat(max(0.0, (px + d) / W)) for d in (0.5, -0.5))
        lo, hi = sorted((1.5 + at * (H - 4), 1.5 + was * (H - 4)))
        d = lo - py if py < lo else py - hi if py > hi else 0
        if d < 0.6:
            c = mix(line, (255, 255, 255), 0.25)
        elif d < 1.7:
            c = mix(c, line, 0.32)
    return c


def circuit(name, px, py, a, b, args):
    """A board: traces running in lanes with a pad where they end."""
    if name != "top":
        return mix(a, b, 0.6)
    line = rgb(args["line"])
    lane, along = (px, py) if (px // 14 + py // 14) % 2 else (py, px)
    if lane % 3 == 1:
        run = hash01(lane, along // 9, 3)
        if run > 0.3:
            return mix(line, (255, 255, 255), 0.4) if along % 9 == 0 else mix(a, line, 0.75)
    return mix(a, b, 0.5 * hash01(px // 2, py // 2, 1))


def paint_face(img, rect, a, b, style, cube, res):
    name, x0, y0, fw, fh = rect
    if fw <= 0 or fh <= 0:
        return
    lit = LIT[name]
    args = cube.get("args", {})
    W, H = cube["box"][3], cube["box"][4]
    flat = cube["box"][5] == 0
    for py in range(fh * res):
        for px in range(fw * res):
            tx = (px + 0.5) / (fw * res)
            ty = (py + 0.5) / (fh * res)
            c = classic(style, name, px // res, py // res, fw, fh, a, b)
            if c is None and flat:
                # front faces run from the box's -x side; back faces are mirrored
                xw = tx if name == "front" else 1 - tx
                o = 1 - xw if args.get("outer", "min") == "min" else xw
                c = sheet(style, o, ty, px, py, W, H, a, b, dict(args, _dx=1 / (fw * res), _dy=1 / (fh * res)))
                if c is None:
                    if style in ("coverts", "secondaries", "primaries", "membrane", "crystal", "quill", "scales"):
                        continue  # see-through
                    c = a
            elif c is None:
                c = solid(style, name, tx, ty, px, py, a, b, dict(args, _w=fw * res, _h=fh * res)) or a
            img.putpixel((x0 * res + px, y0 * res + py), (*shade(c, lit), 255))


def paint_wearable(kind, key, spec):
    size = spec.get("texture", 64)
    res = spec.get("res", 1)
    img = Image.new("RGBA", (size * res, size * res), (0, 0, 0, 0))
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
                paint_face(img, rect, a, b, cube.get("style", "solid"), cube, res)
    out = os.path.join(ASSETS, "textures", kind, key + ".png")
    os.makedirs(os.path.dirname(out), exist_ok=True)
    img.save(out)


# ---------------------------------------------------------------------------------------------- capes

def cape_pixel(key, x, y, rng, W=10, H=16):
    """Colour of the cape's outer face at (x, y), 0..W-1, 0..H-1 (y=0 is the shoulders)."""
    tx, ty = x / (W - 1), y / (H - 1)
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


# which pixels vanilla's elytra is made of, a row each; bit 0 is x = 22 (CapeElytra.java has the same)
ELYTRA = [
    0x03fe00, 0x000c00, 0x0ff000, 0x1ff000, 0x3fe000, 0x3fe000, 0x3fe000, 0x7fe000,
    0x7fe000, 0x7fe000, 0x7fe000, 0xffc001, 0xffc001, 0xffc001, 0xffc001, 0xffc001,
    0xff8001, 0xff8001, 0xff8001, 0xff0001, 0xff0001, 0xfe0001,
]


def paint_cape(key):
    img = Image.new("RGBA", (64, 32), (0, 0, 0, 0))
    rng = random.Random(key)
    W, H = 10, 16
    outer = [[cape_pixel(key, x, y, rng) for x in range(W)] for y in range(H)]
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
    # elytra use the same texture, and only look like wings where vanilla's elytra has pixels (22,0)-(46,22)
    for y in range(22):
        for x in range(24):
            if not ELYTRA[y] >> x & 1:
                continue
            row = outer[max(0, y - 2) * H // 20]
            if x >= 14 and y >= 2:
                c = row[x - 14]  # the outward face
            else:
                c = shade(row[(x - 2) % W if y < 2 else W - 1 if x < 2 else 0], 0.75)
            img.putpixel((22 + x, y), (*c, 255))
    out = os.path.join(ASSETS, "textures", "cape", key + ".png")
    os.makedirs(os.path.dirname(out), exist_ok=True)
    img.save(out)


def main():
    spec = json.load(open(os.path.join(ASSETS, "wearables.json")))
    n = 0
    for kind in ("head", "back", "arms", "legs", "neural"):
        for key, w in spec[kind].items():
            paint_wearable(kind, key, w)
            n += 1
    for key in spec["capes"]:
        paint_cape(key)
        n += 1
    print(f"painted {n} textures")


if __name__ == "__main__":
    main()
