#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Makes what the loadout screens (the launcher's Cosmetics tab and V Config's page) show about each item:

  textures/loadout/<slot>/<id>.png   a rendered picture of the item on its own
  textures/loadout/trail/*.png       the two afterimage styles and their icon, on a plain figure (V Config's page;
                                     the launcher draws these with your own skin)
  loadout.json                       its type, description and traits, and what each slot is called

Both screens read these same files, so they always agree. Run after designs.py and paint.py (build.sh does):

    python3 loadout.py            everything
    python3 loadout.py crown      only pictures whose id contains "crown" (loadout.json is always written)

The pictures come from a small software renderer: the wearables' own cubes and textures with a depth buffer,
a warm key light, a red rim light from behind, soft contact shading and bloom around the parts that glow.
"""
import json
import math
import os
import sys
from concurrent.futures import ProcessPoolExecutor

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
ASSETS = os.path.join(HERE, "common", "resources", "assets", "brthrhd_cosmetics")
SIZE = 192   # finished picture, px
SS = 4       # supersampling

# ---- words -----------------------------------------------------------------------------------------------------

SLOTS = {
    "head": {"name": "Head", "caption": "Hats, helmets, optics and face plates"},
    "arms": {"name": "Arms", "caption": "Blades, armour and limb replacements"},
    "legs": {"name": "Legs", "caption": "Tendons, armour and limb replacements"},
    "back": {"name": "Back", "caption": "Wings, spine, packs and vests"},
    "cape": {"name": "Cape", "caption": "Capes, yours included"},
    "neural": {"name": "Neural", "caption": "Under the skin. Nobody sees it."},
}

# id: (type, description)
TEXT = {
    "head": {
        "tophat": ("Headwear", "Black felt, violet band. Formal enough for a heist."),
        "crown": ("Headwear", "Solid gold with set stones. Heavy, and worth it."),
        "halo": ("Headwear", "A ring of light that bobs and turns above your head."),
        "witch_hat": ("Headwear", "Wide brim, orange band and a crooked tip that sways."),
        "wizard_hat": ("Headwear", "Midnight velvet dusted with stars, with a drifting tip."),
        "beanie": ("Headwear", "Red and white knit with a pom-pom that bounces."),
        "cowboy_hat": ("Headwear", "Weathered leather with a curled brim."),
        "viking_helmet": ("Headwear", "Riveted iron and two curved horns."),
        "flower_crown": ("Headwear", "A ring of blossoms that never wilts."),
        "propeller_cap": ("Headwear", "The propeller really spins. It does not help you fly."),
        "cat_ears": ("Headwear", "A pair of ears that twitch now and then."),
        "bunny_ears": ("Headwear", "Long, soft and jointed. They sway and twitch."),
        "horns": ("Headwear", "Short, dark and curved. Nobody will ask."),
        "party_hat": ("Headwear", "Stacked tiers of loud colour and a pom-pom. Every day is a birthday."),
        "headphones": ("Headwear", "Over-ear cans for tuning everyone out."),
        "cyber_optics": ("Cyberware", "A lens assembly bolted over one eye. It stays lit in the dark."),
        "jaw_plate": ("Cyberware", "Segmented plating over the lower face, split by a lit seam."),
        "trauma_helmet": ("Armour", "White full-face helmet. The visor runs a heartbeat, hopefully the client's."),
        "maxtac_helmet": ("Armour", "Black full-face helmet with one very large red eye. The last thing a psycho sees."),
    },
    "arms": {
        "arm_blades": ("Cyberware", "Blades folded into both forearms. They snap out when you swing and fold away after."),
        "cyber_arms": ("Cyberware", "Full replacements for both arms: white plating, black joints, lit seams."),
        "trauma_arms": ("Armour", "White pauldrons and gauntlets, with a vitals scanner on each forearm."),
        "maxtac_arms": ("Armour", "Stacked black pauldrons and a twin launcher on each gauntlet. Not loaded."),
    },
    "legs": {
        "leaper_legs": ("Cyberware", "Pistons along both legs that pump in time with your stride."),
        "cyber_legs": ("Cyberware", "Full replacements for both legs: white plating, black joints, lit seams."),
        "trauma_legs": ("Armour", "White plates over a black undersuit, with a med kit strapped to each thigh."),
        "maxtac_legs": ("Armour", "Layered black greaves with ridged knees, holsters and steel toecaps."),
    },
    "back": {
        "angel_wings": ("Wings", "Layered white feathers on fully jointed wings."),
        "phoenix_wings": ("Wings", "Feathers of living flame that burn at full brightness."),
        "raven_wings": ("Wings", "Night-black feathers in the game's own blocky style."),
        "retro_wings": ("Wings", "Chunky pixels from a simpler age."),
        "demon_wings": ("Wings", "Clawed fingers and a torn red membrane."),
        "dragon_wings": ("Wings", "Scaled bones carrying a broad, detailed membrane."),
        "fairy_wings": ("Wings", "Four glowing panes that beat faster than the eye."),
        "butterfly_wings": ("Wings", "Bright patterned wings with a light flutter."),
        "mech_wings": ("Wings", "Steel vanes with cyan strips, fanning out on powered hinges."),
        "chrono_spine": ("Cyberware", "A lit spinal rig. Sprint, and you leave afterimages of yourself behind."),
        "trauma_vest": ("Armour", "A plated vest with a trauma kit and oxygen on the back. The plates tuck under a real chestplate."),
        "maxtac_rig": ("Armour", "A heavy breastplate and a cooled power unit. The plates tuck under a real chestplate."),
        "backpack": ("Pack", "Worn leather with a front pocket. Purely for show."),
    },
    "cape": {
        "ember": ("Cape", "Flames climbing from a white-hot hem."),
        "aurora": ("Cape", "Northern lights over a dark sky."),
        "sakura": ("Cape", "Cherry blossom scattered over pale pink."),
        "ocean": ("Cape", "Deep blue, cut by bands of breaking foam."),
        "forest": ("Cape", "A canopy of leaves in every green."),
        "void": ("Cape", "Nothing at all, framed in violet."),
        "sunset": ("Cape", "The whole evening sky, orange down to violet."),
        "checker": ("Cape", "Black and white. A classic."),
    },
    "neural": {
        "netrunner_implant": ("Cyberware", "Quickhacks every player within 20 blocks: their screens go black for a few seconds. Only works on people who allow it."),
    },
}

# how each picture is taken: yaw and pitch in degrees (0 = from the front, 180 = from behind)
VIEW = {"head": (-32, 16), "arms": (-38, 10), "legs": (-38, 10), "back": (180 - 24, 8), "neural": (-34, 46)}
VIEW_OF = {
    "chrono_spine": (180 - 38, 10), "backpack": (180 - 36, 14), "cyber_optics": (-26, 8), "jaw_plate": (-34, 6),
    "halo": (-24, 24), "arm_blades": (-68, 4), "butterfly_wings": (180 - 16, 6), "fairy_wings": (180 - 16, 6),
    "trauma_helmet": (-32, 8), "maxtac_helmet": (-30, 6), "trauma_vest": (-34, 8), "maxtac_rig": (-34, 8),
    "trauma_arms": (42, 8), "maxtac_arms": (42, 8), "trauma_legs": (42, 8), "maxtac_legs": (42, 8),
    "flower_crown": (-28, 26), "leaper_legs": (-142, 10),
}
# turned in the picture plane, so long thin things lie across the frame
ROLL = {"arm_blades": -38, "leaper_legs": 14}
# one limb of a pair fills the picture better than both side by side
ONE_SIDE = {"arm_blades": "right_arm", "cyber_arms": "right_arm", "cyber_legs": "right_leg", "leaper_legs": "right_leg",
            "trauma_arms": "right_arm", "maxtac_arms": "right_arm", "trauma_legs": "right_leg", "maxtac_legs": "right_leg"}

PIVOT = {"right_arm": (-5, 2, 0), "left_arm": (5, 2, 0), "right_leg": (-1.9, 12, 0), "left_leg": (1.9, 12, 0)}

# ---- geometry (the same boxes, UVs and joints as Wearables.java and CosmeticMesh.cpp) ------------------------------


def rot(axis, deg):
    a = math.radians(deg)
    c, s = math.cos(a), math.sin(a)
    m = np.eye(4)
    i, j = {"x": (1, 2), "y": (2, 0), "z": (0, 1)}[axis]
    m[i, i] = m[j, j] = c
    m[i, j], m[j, i] = -s, s
    return m


def move(v):
    m = np.eye(4)
    m[:3, 3] = v
    return m


def faces(u, v, w, h, d, mn, mx):
    (x0, y0, z0), (x1, y1, z1) = mn, mx
    return [
        (u + d, v + d, w, h, [(x0, y1, z1), (x1, y1, z1), (x1, y0, z1), (x0, y0, z1)]),
        (u + d + w + d, v + d, w, h, [(x1, y1, z0), (x0, y1, z0), (x0, y0, z0), (x1, y0, z0)]),
        (u, v + d, d, h, [(x0, y1, z0), (x0, y1, z1), (x0, y0, z1), (x0, y0, z0)]),
        (u + d + w, v + d, d, h, [(x1, y1, z1), (x1, y1, z0), (x1, y0, z0), (x1, y0, z1)]),
        (u + d, v, w, d, [(x0, y1, z0), (x1, y1, z0), (x1, y1, z1), (x0, y1, z1)]),
        (u + d + w, v, w, d, [(x0, y0, z1), (x1, y0, z1), (x1, y0, z0), (x0, y0, z0)]),
    ]


def wearable_quads(kind, key, w):
    """[(corners 4x3 in our y-up space, texture rect, glow)] with moving parts at a flattering moment."""
    tex = np.asarray(Image.open(os.path.join(ASSETS, "textures", kind, key + ".png")).convert("RGBA"), dtype=np.float32) / 255
    res = max(1, tex.shape[1] // w.get("texture", 64))
    flip = np.diag([1.0, -1.0, -1.0, 1.0])
    chain, attach, out = [], [], []
    for i, p in enumerate(w["parts"]):
        parent = p.get("parent", -1)
        parent = parent if 0 <= parent < i else -1
        at = attach[parent] if parent >= 0 else p.get("attach", "head" if kind == "head" else "body")
        r = np.array(p.get("rot") or [0, 0, 0], dtype=float)
        anim = p.get("anim")
        if isinstance(anim, dict):
            amount = np.array([anim.get("x", 0), anim.get("y", 0), anim.get("z", 0)], dtype=float)
            r = r + amount * {"flap": 0.35, "blade": 1.0}.get(anim.get("type", "flap"), 0)
        m = chain[parent] if parent >= 0 else move(PIVOT.get(at, (0, 0, 0)))
        m = m @ move(p.get("pivot") or [0, 0, 0]) @ rot("z", r[2]) @ rot("y", r[1]) @ rot("x", r[0])
        chain.append(m)
        attach.append(at)
        if key in ONE_SIDE and at != ONE_SIDE[key]:
            continue
        glow = bool(w.get("glow") or p.get("glow"))
        for c in p.get("cubes", []):
            u, v = c["uv"]
            x, y, z, bw, bh, bd = c["box"]
            inf = c.get("inflate", 0)  # one number, or one for each axis
            ix, iy, iz = inf if isinstance(inf, list) else (inf, inf, inf)
            mn = (x - ix, -(y + bh) - iy, -(z + bd) - iz)
            mx = (x + bw + ix, -y + iy, -z + iz)
            for tx, ty, tw, th, corners in faces(u, v, math.ceil(bw), math.ceil(bh), math.ceil(bd), mn, mx):
                if tw <= 0 or th <= 0:
                    continue
                pic = tex[ty * res:(ty + th) * res, tx * res:(tx + tw) * res]
                if pic.size == 0 or pic[..., 3].max() <= 0:
                    continue
                q = np.array([[cx, -cy, -cz, 1] for cx, cy, cz in corners], dtype=float)
                out.append(((flip @ m @ q.T).T[:, :3], pic, glow))
    return out


# ---- renderer ----------------------------------------------------------------------------------------------------


def unit(v):
    v = np.asarray(v, dtype=float)
    return v / np.linalg.norm(v)


KEY, FILL, RIM = unit((-0.55, 0.75, 0.75)), unit((0.6, 0.1, 0.8)), unit((0.95, 0.25, -0.45))


def blur(a, radius):
    """Gaussian blur of a 2D float array, edges extended."""
    r = max(1, int(math.ceil(radius * 3)))
    k = np.exp(-0.5 * (np.arange(-r, r + 1) / radius) ** 2)
    k /= k.sum()
    for axis in (0, 1):
        pad = [(r, r) if i == axis else (0, 0) for i in (0, 1)]
        wide = np.pad(a, pad, mode="edge")
        a = sum(w * np.take(wide, np.arange(i, i + a.shape[axis]), axis) for i, w in enumerate(k))
    return a


def render(quads, yaw, pitch, roll=0, fixed=None):
    """Framed to fill a square, or with fixed = (px per unit, where, target x and y, size), so frames line up."""
    n = SIZE * SS
    if fixed:
        n = max(fixed[3]) * SS
    view = rot("z", roll) @ rot("x", pitch) @ rot("y", yaw)
    pts = [(view[:3, :3] @ q.T).T for q, _, _ in quads]
    cam = 90.0
    centre = (np.concatenate(pts).min(0) + np.concatenate(pts).max(0)) / 2

    def project(p):
        k = cam / (cam - (p[:, 2] - centre[2]))
        return np.stack([(p[:, 0] - centre[0]) * k, -(p[:, 1] - centre[1]) * k], 1), k

    flat = np.concatenate([project(p)[0] for p in pts])
    lo, hi = flat.min(0), flat.max(0)
    scale = n * 0.86 / max(hi - lo)
    shift = n / 2 - (lo + hi) / 2 * scale
    if fixed:
        centre = view[:3, :3] @ np.array([0, -8, 0])  # the waist, a little above the middle
        cam = 100000.0
        scale, shift = fixed[0] * SS, np.array(fixed[1]) * SS
    depth = np.full((n, n), -1e9)
    colour = np.zeros((n, n, 3))
    alpha = np.zeros((n, n))
    light = np.zeros((n, n))
    for p, (_, pic, glow) in zip(pts, quads):
        normal = np.cross(p[3] - p[0], p[1] - p[0])
        mid = (p[0] + p[2]) / 2
        if np.dot(normal, np.array([0, 0, cam]) + centre * [1, 1, 1] - mid) <= 0:
            continue
        nl = np.linalg.norm(normal)
        if nl < 1e-9:
            continue
        normal /= nl
        xy, k = project(p)
        xy = xy * scale + shift
        inv = np.array(k)          # proportional to 1/w
        th, tw = pic.shape[:2]
        uv = np.array([[0, 0], [tw, 0], [tw, th], [0, th]], dtype=float)
        if glow:
            lit = np.array([1.0, 1.0, 1.0]) * (0.80 + 0.16 * max(0, normal @ KEY))
        else:
            lit = (0.46 + 0.72 * max(0, normal @ KEY)) * np.array([1.0, 0.97, 0.93]) + 0.20 * max(0, normal @ FILL) * np.array([0.6, 0.8, 1.0])
            lit = lit + 0.85 * max(0, normal @ RIM) * np.array([1.0, 0.22, 0.18])
        for tri in ((0, 1, 2), (0, 2, 3)):
            a, b, c = xy[list(tri)]
            area = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
            if abs(area) < 1e-6:
                continue
            x0, y0 = np.maximum(np.floor(np.minimum(np.minimum(a, b), c)).astype(int), 0)
            x1, y1 = np.minimum(np.ceil(np.maximum(np.maximum(a, b), c)).astype(int) + 1, n)
            if x0 >= x1 or y0 >= y1:
                continue
            gx, gy = np.meshgrid(np.arange(x0, x1) + 0.5, np.arange(y0, y1) + 0.5)
            wb = ((gx - a[0]) * (c[1] - a[1]) - (gy - a[1]) * (c[0] - a[0])) / area
            wc = ((b[0] - a[0]) * (gy - a[1]) - (b[1] - a[1]) * (gx - a[0])) / area
            wa = 1 - wb - wc
            inside = (wa >= -1e-7) & (wb >= -1e-7) & (wc >= -1e-7)
            if not inside.any():
                continue
            ka, kb, kc = inv[list(tri)]
            iw = wa * ka + wb * kb + wc * kc
            zz = iw  # nearer = bigger
            ta, tb, tc = uv[list(tri)]
            uu = (wa * ka * ta[0] + wb * kb * tb[0] + wc * kc * tc[0]) / iw
            vv = (wa * ka * ta[1] + wb * kb * tb[1] + wc * kc * tc[1]) / iw
            px = pic[np.clip(vv.astype(int), 0, th - 1), np.clip(uu.astype(int), 0, tw - 1)]
            hit = inside & (px[..., 3] > 0.35) & (zz > depth[y0:y1, x0:x1])
            depth[y0:y1, x0:x1][hit] = zz[hit]
            colour[y0:y1, x0:x1][hit] = (px[..., :3] * lit)[hit]
            alpha[y0:y1, x0:x1][hit] = 1
            light[y0:y1, x0:x1][hit] = 1 if glow else 0
    # soft contact shading: darker where something close by is much nearer the camera
    d = np.where(alpha > 0, depth, depth[alpha > 0].min() if alpha.any() else 0)
    coarse = blur(d.reshape(n // 4, 4, n // 4, 4).mean((1, 3)), 5)
    near = np.repeat(np.repeat(coarse, 4, 0), 4, 1)
    occ = np.clip((near - d) * 26, 0, 0.42) * (1 - light)
    colour *= (1 - occ)[..., None]
    # a thin cool edge along silhouettes and steps that face the light, so dark things stand off a dark panel
    s = SS
    behind = np.full_like(d, d[alpha > 0].min() - 1 if alpha.any() else 0)
    behind[s:, s:] = np.where(alpha > 0, depth, behind)[:-s, :-s]
    here = np.where(alpha > 0, depth, -1e9)
    edge = ((here - behind) > 0.012) & (alpha > 0) & (light == 0)
    colour += edge[..., None] * np.array([0.30, 0.31, 0.36])
    rgba = np.dstack([np.clip(colour, 0, 1) * alpha[..., None], alpha])
    size = n // SS
    small = rgba.reshape(size, SS, size, SS, 4).mean((1, 3))
    # bloom around whatever glows
    if light.any():
        g = (np.clip(colour, 0, 1) * (light * alpha)[..., None]).reshape(size, SS, size, SS, 3).mean((1, 3))
        soft = np.zeros_like(g)
        for radius, amount in ((2.2, 0.30), (8, 0.42)):
            for ch in range(3):
                soft[..., ch] += amount * blur(g[..., ch], radius)
        # mostly outside the lit part itself, which keeps its own colours
        soft *= 1 - 0.82 * light.reshape(size, SS, size, SS).mean((1, 3))[..., None]
        small[..., :3] = np.clip(small[..., :3] + soft, 0, 1)
        small[..., 3] = np.clip(np.maximum(small[..., 3], soft.max(-1)), 0, 1)
    a = small[..., 3:4]
    rgb = np.where(a > 0, small[..., :3] / np.maximum(a, 1e-6), 0)
    img = Image.fromarray((np.clip(np.dstack([rgb, a]), 0, 1) * 255 + 0.5).astype(np.uint8), "RGBA")
    return img.crop((0, 0, *fixed[3])) if fixed else img


def cape_picture(tex):
    """A cape hanging from its clasp, with soft folds. The loadout screens draw your own capes the same way."""
    res = tex.width // 64
    cloth = tex.convert("RGBA").crop((res, res, 11 * res, 17 * res))
    n = SIZE * SS
    h = int(n * 0.86)
    w = int(h * 10 / 16)
    cloth = np.asarray(cloth.resize((w, h), Image.NEAREST), dtype=np.float32) / 255
    out = np.zeros((n, n, 4))
    y = (np.arange(h) + 0.5) / h
    for row in range(h):
        # narrower at the clasp, flaring to the hem, with a scalloped hem line
        half = w * (0.42 + 0.10 * y[row])
        xs = np.arange(int(n / 2 - half), int(n / 2 + half))
        t = (xs + 0.5 - (n / 2 - half)) / (2 * half)
        hem = 1 - 0.022 * (1 + np.cos(t * 3 * 2 * np.pi))
        keep = y[row] < hem
        fold = 0.5 + 0.5 * np.cos((t * 3 + 0.08) * 2 * np.pi)
        lit = 0.74 + 0.36 * (fold * (0.35 + 0.65 * y[row])) + 0.10 * (1 - y[row])
        px = cloth[row, np.clip((t * w).astype(int), 0, w - 1)].copy()
        px[:, :3] *= lit[:, None]
        px[:, :3] += np.clip((t - 0.93) / 0.07, 0, 1)[:, None] * np.array([0.45, 0.08, 0.07])
        px[:, 3] = keep
        px[:, :3] *= px[:, 3:4]
        out[row + (n - h) // 2, xs] = np.clip(px, 0, 1)
    small = out.reshape(SIZE, SS, SIZE, SS, 4).mean((1, 3))
    a = small[..., 3:4]
    rgb = np.where(a > 0, small[..., :3] / np.maximum(a, 1e-6), 0)
    return Image.fromarray((np.dstack([rgb, a]) * 255 + 0.5).astype(np.uint8), "RGBA")


def mannequin_quads(phase, spine):
    """A plain dark figure mid-run, wearing the Chrono Spine."""
    def skin(shade):
        # flat panels with a lighter seam, so limbs read apart
        def pic(w, h):
            a = np.ones((h, w, 4), dtype=np.float32)
            a[..., :3] = np.array(shade)
            a[0, :, :3] *= 1.35
            a[:, 0, :3] *= 1.18
            return a
        return pic
    dark, mid, light = skin((0.15, 0.13, 0.16)), skin((0.21, 0.18, 0.21)), skin((0.34, 0.30, 0.33))
    flip = np.diag([1.0, -1.0, -1.0, 1.0])
    swing = math.sin(phase)
    lean = move((0, 12, 0)) @ rot("x", 9) @ move((0, -12, 0))
    parts = [
        ((-4, -8, -4), (8, 8, 8), np.eye(4), light), ((-4, 0, -2), (8, 12, 4), np.eye(4), mid),
        ((-3, -2, -2), (4, 12, 4), move((-5, 2, 0)) @ rot("x", 52 * swing), dark),
        ((-1, -2, -2), (4, 12, 4), move((5, 2, 0)) @ rot("x", -52 * swing), dark),
        ((-2, 0, -2), (4, 12, 4), move((-1.9, 12, 0)) @ rot("x", -48 * swing), dark),
        ((-2, 0, -2), (4, 12, 4), move((1.9, 12, 0)) @ rot("x", 48 * swing), dark),
    ]
    out = []
    for (x, y, z), (w, h, d), m, pic in parts:
        for _, _, tw, th, corners in faces(0, 0, w, h, d, (x, -(y + h), -(z + d)), (x + w, -y, -z)):
            q = np.array([[cx, -cy, -cz, 1] for cx, cy, cz in corners], dtype=float)
            out.append(((flip @ lean @ m @ q.T).T[:, :3], pic(int(tw), int(th)), False))
    if spine:  # a lit visor
        visor = np.ones((1, 1, 4), dtype=np.float32) * np.array([0.37, 0.96, 1.0, 1.0])
        for q in ([(-4.05, -4.9, 4.05), (4.05, -4.9, 4.05), (4.05, -3.4, 4.05), (-4.05, -3.4, 4.05)],
                  [(4.05, -4.9, 4.05), (4.05, -4.9, 1), (4.05, -3.4, 1), (4.05, -3.4, 4.05)]):
            at = np.array([[x, y, -z, 1] for x, y, z in q], dtype=float).T
            out.append(((flip @ lean @ at).T[:, :3], visor, True))
    for q, pic, glow in spine:
        at = flip @ np.hstack([q, np.ones((4, 1))]).T
        out.append(((flip @ lean @ at).T[:, :3], pic, glow))
    return out


def ghost_colour(t):
    """The same rainbow as Afterimages.colour in the mod."""
    import colorsys
    return np.array([0.35 + 0.65 * c for c in colorsys.hsv_to_rgb((t % 0.7) / 0.7, 1, 1)])


def trail_picture(size, spine, ghosts, every, swell, strength, tall, shift):
    """A runner with afterimages behind it, further back and fainter the older they are."""
    w, h = size
    canvas = np.zeros((h, w, 3))
    cover = np.zeros((h, w))
    yaw = 66
    view = rot("x", 5) @ rot("y", yaw)
    scale = h / tall
    back = view[:3, :3] @ np.array([0, 0, -1.0])
    for i in range(ghosts, -1, -1):
        quads = mannequin_quads(1.1 - i * 0.62, spine if i == 0 else [])
        grow = 1 + (swell * i / (ghosts + 1))
        big = render(quads, yaw, 5, fixed=(scale * grow, (w * shift + back[0] * every * i * scale, h * 0.52 - back[1] * every * i * scale), (0, 0), size))
        a = np.asarray(big, dtype=np.float32) / 255
        rgb, al = a[..., :3], a[..., 3]
        if i:
            share = i / (ghosts + 1)
            grey = rgb.mean(-1, keepdims=True)
            rgb = ghost_colour(i * 0.075 + 0.32) * (0.55 + 0.9 * grey)
            al = al * strength * (1 - share) * (1 - share * 0.6)
        canvas = np.clip(rgb, 0, 1) * al[..., None] + canvas * (1 - al[..., None])
        cover = al + cover * (1 - al)
    rgb = np.where(cover[..., None] > 0, canvas / np.maximum(cover[..., None], 1e-6), 0)
    return Image.fromarray((np.clip(np.dstack([rgb, cover]), 0, 1) * 255 + 0.5).astype(np.uint8), "RGBA")


def trail_job(args):
    name, w = args
    spine = wearable_quads("back", "chrono_spine", w)
    img = {
        "classic": lambda: trail_picture((480, 330), spine, 4, 3.0, 0, 0.62, 38, 0.62),
        "surge": lambda: trail_picture((480, 330), spine, 12, 2.6, 0.14, 0.82, 38, 0.74),
        "icon": lambda: trail_picture((192, 192), spine, 4, 4.6, 0, 0.8, 37, 0.66),
    }[name]()
    out = os.path.join(ASSETS, "textures", "loadout", "trail", name + ".png")
    os.makedirs(os.path.dirname(out), exist_ok=True)
    img.save(out, optimize=True)
    return name


# ---- the files ---------------------------------------------------------------------------------------------------


def job(args):
    kind, key, w = args
    if kind == "cape":
        img = cape_picture(Image.open(os.path.join(ASSETS, "textures", "cape", key + ".png")))
    else:
        img = render(wearable_quads(kind, key, w), *VIEW_OF.get(key, VIEW[kind]), ROLL.get(key, 0))
    out = os.path.join(ASSETS, "textures", "loadout", kind, key + ".png")
    os.makedirs(os.path.dirname(out), exist_ok=True)
    img.save(out, optimize=True)
    return key


def traits(kind, w):
    """Only what's really true of the item, read from its model."""
    if kind == "cape":
        return ["Physics"]
    if kind == "neural":
        return ["Quickhack", "Not visible"]
    out = []
    anims = [p.get("anim") for p in w["parts"]]
    kinds = {a.get("type", "flap") if isinstance(a, dict) else a for a in anims if a}
    if "blade" in kinds:
        out.append("Deploys on attack")
    elif kinds:
        out.append("Animated")
    if w.get("afterimage"):
        out.append("Afterimages")
    if w.get("glow") or any(p.get("glow") for p in w["parts"]):
        out.append("Glows")
    if w.get("res", 1) >= 4:
        out.append("HD")
    if kind == "back" and kinds & {"flap", "flutter_right", "flutter_left"}:
        out.append("Replaces elytra")
    return out


def main():
    spec = json.load(open(os.path.join(ASSETS, "wearables.json")))
    want = sys.argv[1] if len(sys.argv) > 1 else ""
    items, jobs = {}, []
    for kind in SLOTS:
        group = "capes" if kind == "cape" else kind
        items[kind] = {}
        for key in spec["order"][group]:
            w = spec[group][key]
            type_, about = TEXT[kind][key]   # a new item needs its words here
            items[kind][key] = {"type": type_, "about": about, "traits": traits(kind, w)}
            if want in key:
                jobs.append((kind, key, w))
    with open(os.path.join(ASSETS, "loadout.json"), "w") as f:
        json.dump({"slots": SLOTS, "items": items}, f, indent=1)
        f.write("\n")
    with ProcessPoolExecutor() as pool:
        trail = pool.map(trail_job, [(n, spec["back"]["chrono_spine"]) for n in ("classic", "surge", "icon") if want in n])
        n = len(list(pool.map(job, jobs))) + len(list(trail))
    print(f"rendered {n} loadout pictures")


if __name__ == "__main__":
    main()
