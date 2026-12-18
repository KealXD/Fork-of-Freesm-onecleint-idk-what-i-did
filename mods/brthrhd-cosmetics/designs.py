#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Generates the jointed wings and the newer hats into wearables.json (all original designs).

Wings are built for the right side (reaching out along -x) and mirrored for the left. Each wing is a
chain of parts (shoulder -> forearm -> hand / fingers) that flap to the shared beat (WingBeat), the
outer joints lagging a little behind for a natural follow-through. Feather sheets and membranes are
zero-thickness planes whose shapes are cut out by the painter (paint.py), so they can be any outline.

"res" sets how detailed a texture is: 1 keeps the blocky feel of the game, 4 paints four times the pixels.
UV positions are packed automatically. Run, then paint.py (build.sh does both):

    python3 designs.py
"""
import json
import math
import os

HERE = os.path.dirname(os.path.abspath(__file__))
SPEC = os.path.join(HERE, "common", "resources", "assets", "brthrhd_cosmetics", "wearables.json")


def box(x, y, z, w, h, d, paint, style="solid", inflate=0, **args):
    c = {"box": [x, y, z, w, h, d], "paint": list(paint), "style": style}
    if inflate:
        c["inflate"] = inflate
    if args:
        c["args"] = args
    return c


def plane(x, y, z, w, h, paint, style, **args):
    """A flat sheet facing front/back; the painter cuts its outline."""
    return box(x, y, z, w, h, 0, paint, style, **args)


def part(cubes, pivot=(0, 0, 0), rot=(0, 0, 0), parent=None, anim=None):
    p = {"pivot": list(pivot), "rot": list(rot), "cubes": cubes}
    if parent is not None:
        p["parent"] = parent
    if anim is not None:
        p["anim"] = anim
    return p


def flap(x=0, y=0, z=0, lag=0.0):
    a = {"type": "flap"}
    for k, v in (("x", x), ("y", y), ("z", z), ("lag", lag)):
        if v:
            a[k] = v
    return a


def sway(x=0, y=0, z=0, lag=0.0):
    a = flap(x, y, z, lag)
    a["type"] = "sway"
    return a


def mirrored(parts):
    """The right wing's parts, turned into the left wing's (x flipped)."""
    out = []
    for p in parts:
        q = json.loads(json.dumps(p))
        q["pivot"][0] = -q["pivot"][0]
        q["rot"][1] = -q["rot"][1]
        q["rot"][2] = -q["rot"][2]
        if isinstance(q.get("anim"), dict):
            for k in ("y", "z"):
                if k in q["anim"]:
                    q["anim"][k] = -q["anim"][k]
        for c in q["cubes"]:
            b = c["box"]
            b[0] = -(b[0] + b[3])
            args = c.setdefault("args", {})
            args["outer"] = "max" if args.get("outer", "min") == "min" else "min"
        out.append(q)
    return out


def pair(right):
    """Right parts followed by the mirrored left parts, with the left's parent links shifted."""
    left = mirrored(right)
    n = len(right)
    for p in left:
        if "parent" in p:
            p["parent"] += n
    return right + left


# ------------------------------------------------------------------------------------------- wings

def feathered(pal, s=1.0, glow_tips=False):
    """A bird wing: shoulder, forearm and hand, each carrying layered feathers.

    pal: bone, covert, secondary, primary -> (light, dark) colours."""
    L1, L2, L3 = round(5 * s), round(7 * s), round(5 * s)
    P, H2, H3 = round(10 * s), round(9 * s), round(12 * s)
    o = {"outer": "min"}
    shoulder = part(
        [
            box(-L1, -1, -0.5, L1, 1, 1, pal["bone"], "bone"),
            plane(-L1 - 0.5, -0.2, 0.05, L1 + 1, round(5 * s), pal["covert"], "coverts", rows=2, n=4, **o),
        ],
        pivot=(-1.5, 1.5, 2.3),
        rot=(10, 26, 16),
        anim=flap(y=-6, z=17),
    )
    forearm = part(
        [
            box(-L2, -1, -0.5, L2, 1, 1, pal["bone"], "bone"),
            plane(-L2, -0.3, -0.12, L2, round(4 * s), pal["covert"], "coverts", rows=2, n=6, **o),
            plane(-L2 - 0.5, 0.0, 0.12, L2 + 1, H2, pal["secondary"], "secondaries", n=7, **o),
        ],
        pivot=(-L1, 0, 0),
        rot=(4, 10, -6),
        parent=0,
        anim=flap(y=-4, z=8, lag=0.07),
    )
    hand = part(
        [
            box(-L3, -1, -0.5, L3, 1, 1, pal["bone"], "bone"),
            plane(-P, -1.0, 0.22, P, H3, pal["primary"], "primaries", n=8, glow=glow_tips, **o),
        ],
        pivot=(-L2, 0, 0),
        rot=(6, 12, -14),
        parent=1,
        anim=flap(y=-4, z=10, lag=0.14),
    )
    return pair([shoulder, forearm, hand])


def angel_wing(pal, s=1.0):
    """A big, layered bird wing: every flight feather is its own plane, fanned and stacked like a real wing.

    The arm (shoulder -> forearm -> hand) rises from the shoulder blades to a wrist above the head, then the
    hand reaches out and down. Long pointed primaries fan from the hand, rounded secondaries hang from the
    forearm, tertials from the shoulder, and rows of small covert feathers sit over the bones.
    pal: edge, covert, secondary, primary -> (light, shadow) colours."""
    L1, L2, L3 = round(6 * s), round(8 * s), round(7 * s)
    o = {"outer": "min"}
    parts = []

    def add(p):
        parts.append(p)
        return len(parts) - 1

    shoulder = add(part(
        [
            box(-L1, -1, -0.6, L1, 1, 1.2, pal["edge"], "fluffy"),
            plane(-L1 - 0.5, -0.6, 0.62, L1 + 1, 4, pal["covert"], "scales", rows=3, n=4, **o),
        ],
        pivot=(-1.5, 2.0, 2.4), rot=(6, 24, 58), anim=flap(y=-6, z=12),
    ))
    forearm = add(part(
        [
            box(-L2, -1, -0.6, L2, 1, 1.2, pal["edge"], "fluffy"),
            plane(-L2 - 0.5, -0.6, 0.62, L2 + 1, 5, pal["covert"], "scales", rows=3, n=6, **o),
        ],
        pivot=(-L1, 0, 0), rot=(0, 8, -40), parent=shoulder, anim=flap(y=-4, z=8, lag=0.07),
    ))
    hand = add(part(
        [
            box(-L3, -1, -0.6, L3, 1, 1.2, pal["edge"], "fluffy"),
            plane(-L3 - 0.5, -0.6, 0.62, L3 + 1, 4, pal["covert"], "scales", rows=2, n=5, **o),
        ],
        pivot=(-L2, 0, 0), rot=(4, 10, -48), parent=forearm, anim=flap(y=-4, z=10, lag=0.14),
    ))
    # tertials: long soft feathers hanging close to the back
    for i in range(3):
        add(part([plane(-2, 0, 0.45 - 0.08 * i, 4, round((10 + 2 * i) * s), pal["secondary"], "quill", tip="round", seed=i, **o)],
                 pivot=(-1.2 - i * 2, -0.2, 0), rot=(0, 0, -50 + 6 * i), parent=shoulder))
    # secondaries: rounded, hanging from the forearm, a little longer towards the wrist
    for i in range(8):
        t = i / 7
        add(part([plane(-2, 0, 0.4 - 0.05 * i, 4, round((14 + 2 * t) * s), pal["secondary"], "quill", tip="round", seed=10 + i, **o)],
                 pivot=(-0.5 - t * (L2 - 0.5), -0.2, 0), rot=(0, 0, 14 + 10 * t), parent=forearm))
    # primaries: long and pointed, fanning out from the hand so the wing ends in a sweep of tips
    n = 9
    for i in range(n):
        t = i / (n - 1)
        L = round((15 + 6 * math.sin(t * math.pi * 0.62)) * s)
        add(part([plane(-2, 0, 0.3 - 0.05 * i, 4, L, pal["primary"], "quill", tip="point", seed=30 + i, **o)],
                 pivot=(-0.4 - t * (L3 - 0.4), -0.2, 0), rot=(0, 2 * t, 22 + 40 * t), parent=hand,
                 anim=sway(z=2.5, lag=0.1 + 0.03 * i)))
    return pair(parts)


def membrane_wing(pal, s=1.0):
    """A bat or dragon wing: arm bones, three spread fingers and the skin stretched between them."""
    L1, L2 = round(6 * s), round(7 * s)
    fingers = [(round(9 * s), -12, 0.95), (round(10 * s), -40, 0.82), (round(8 * s), -70, 0.0)]
    o = {"outer": "min"}
    parts = [
        part(
            [
                box(-L1, -1, -0.5, L1, 1, 1, pal["bone"], "bone"),
                plane(-L1, -0.4, 0.05, L1, round(8 * s), pal["skin"], "membrane", kind="trail", cut=0.45, taper="inner", **o),
            ],
            pivot=(-1.5, 1.5, 2.3),
            rot=(8, 24, 26),
            anim=flap(y=-8, z=26),
        ),
        part(
            [
                box(-L2, -1, -0.5, L2, 1, 1, pal["bone"], "bone"),
                plane(-L2, -0.4, 0.08, L2, round(10 * s), pal["skin"], "membrane", kind="trail", cut=0.85, taper="outer", **o),
            ],
            pivot=(-L1, 0, 0),
            rot=(0, 10, 14),
            parent=0,
            anim=flap(y=-5, z=12, lag=0.06),
        ),
    ]
    for i, (L, angle, nxt) in enumerate(fingers):
        spread = 28 if i < 2 else 0
        cubes = [box(-L, -0.5, -0.5, L, 1, 1, pal["bone"], "claw" if i == 0 else "bone")]
        if spread:
            import math

            h = max(1, round(L * math.tan(math.radians(spread + 2))))
            cubes.append(plane(-L, 0, 0.1, L, h, pal["skin"], "membrane", kind="wedge", spread=spread, next=nxt, **o))
        parts.append(part(cubes, pivot=(-L2, 0, 0), rot=(0, 6 - 2 * i, angle), parent=1, anim=flap(z=10 + 4 * i, lag=0.12 + 0.03 * i)))
    return pair(parts)


def fairy_wings(pal):
    """Four glassy panes that beat quickly back and forth."""
    o = {"outer": "min"}
    right = [
        part([plane(-14, -13, 0, 14, 14, pal["upper"], "crystal", tip="up", **o)], pivot=(-0.5, 3, 2.4), rot=(0, 8, 8), anim=flap(y=18, z=5)),
        part([plane(-10, -1, 0, 10, 10, pal["lower"], "crystal", tip="down", **o)], pivot=(-0.5, 4.5, 2.45), rot=(0, 6, -10), anim=flap(y=15, z=-3, lag=0.08)),
    ]
    return pair(right)


def mech_wings(pal):
    """A hub on each shoulder blade with five metal blades that fan open and ripple."""
    o = {"outer": "min"}
    hub = part([box(-2, -2, -0.5, 3, 3, 2, pal["hub"], "plate", **o)], pivot=(-1.5, 2.5, 2.2), rot=(0, 20, 0), anim=flap(y=-6, z=8))
    right = [hub]
    for i, (L, z) in enumerate([(13, 38), (14, 22), (14, 6), (12, -10), (10, -26)]):
        right.append(
            part([box(-L, -1, -0.5, L, 2, 1, pal["blade"], "blade", **o)], pivot=(-1.5, -0.5, 0.5), rot=(0, 4 + i * 3, z), parent=0, anim=flap(y=-10, z=6, lag=0.05 * (i + 1)))
        )
    return pair(right)


WHITE = {"bone": ("#f4f4f8", "#c9cbd8"), "covert": ("#ffffff", "#d9def0"), "secondary": ("#fbfcff", "#c3cbe6"), "primary": ("#ffffff", "#aeb8d8")}

ANGEL = {
    "edge": ("#ffffff", "#dfe2ee"),
    "covert": ("#ffffff", "#bcc4dc"),
    "secondary": ("#ffffff", "#b3bcd8"),
    "primary": ("#fdfdff", "#a3aed0"),
}

WINGS = {
    "angel_wings": dict(name="Angel Wings", res=3, beat=1.7, parts=angel_wing(ANGEL)),
    "demon_wings": dict(
        name="Demon Wings",
        res=1,
        beat=1.9,
        parts=membrane_wing({"bone": ("#3a1418", "#1a0709"), "skin": ("#8c1d24", "#3b0a10")}),
    ),
    "dragon_wings": dict(
        name="Dragon Wings",
        res=4,
        beat=2.1,
        parts=membrane_wing({"bone": ("#2f4a2a", "#14240f"), "skin": ("#6fa04a", "#1f4220")}, 1.25),
    ),
    "phoenix_wings": dict(
        name="Phoenix Wings",
        res=4,
        beat=1.3,
        glow=True,
        parts=feathered(
            {"bone": ("#ffcf5c", "#e0601a"), "covert": ("#ffe58a", "#ff9a2e"), "secondary": ("#ffb43b", "#d8341a"), "primary": ("#ffd65a", "#b8160c")},
            1.05,
            glow_tips=True,
        ),
    ),
    "raven_wings": dict(
        name="Raven Wings",
        res=1,
        beat=1.6,
        parts=feathered({"bone": ("#24242c", "#0c0c10"), "covert": ("#2b2f3d", "#111219"), "secondary": ("#262a38", "#0b0c12"), "primary": ("#2f3446", "#08090d")}),
    ),
    "retro_wings": dict(
        name="Pixel Wings",
        res=1,
        beat=1.4,
        parts=feathered({"bone": ("#fff6c8", "#e0c56a"), "covert": ("#ffffff", "#e6e6e6"), "secondary": ("#ffffff", "#cfcfcf"), "primary": ("#ffffff", "#bdbdbd")}, 0.9),
    ),
    "fairy_wings": dict(
        name="Fairy Wings",
        res=4,
        beat=0.45,
        glow=True,
        parts=fairy_wings({"upper": ("#b7f3ff", "#5a8dff"), "lower": ("#ffc6f4", "#a35cff")}),
    ),
    "mech_wings": dict(
        name="Mech Wings",
        res=2,
        beat=2.4,
        parts=mech_wings({"hub": ("#5d6470", "#2a2e36"), "blade": ("#b9c0cc", "#3fd6ff")}),
    ),
}

# -------------------------------------------------------------------------------------------- hats

def witch_hat(pal, star=False):
    band = box(-4.5, -11, -4.5, 9, 2, 9, pal["band"], "starband" if star else "solid", inflate=0.1)
    return [
        part([box(-6, -9, -6, 12, 1, 12, pal["brim"], "brim"), box(-4, -12, -4, 8, 4, 8, pal["cone"], "starry" if star else "cloth"), band]),
        part([box(-3, -3, -3, 6, 3, 6, pal["cone"], "starry" if star else "cloth")], pivot=(0, -12, 0), rot=(-6, 0, 0), parent=0),
        part([box(-2, -3, -2, 4, 3, 4, pal["cone"], "starry" if star else "cloth")], pivot=(0, -3, 0), rot=(-14, 0, 3), parent=1, anim=sway(x=3, z=2)),
        part([box(-1, -3, -1, 2, 3, 2, pal["cone"], "starry" if star else "cloth")], pivot=(0, -3, 0), rot=(-28, 0, 6), parent=2, anim=sway(x=6, z=4, lag=0.15)),
    ]


def horn(side):
    """A curling horn for the viking helmet, built for the right side then mirrored."""
    right = [
        part([box(-3, -1, -1, 3, 2, 2, ("#f3e6c4", "#c8b48a"), "bone")], pivot=(-4.5, -9.5, 0), rot=(0, 0, 18)),
        part([box(-2, -1, -1, 2, 2, 2, ("#efe0b8", "#bfa97c"), "bone")], pivot=(-3, 0, 0), rot=(0, 0, 38), parent=0),
        part([box(-2, -1, -0.5, 2, 1, 1, ("#e6d4a6", "#a8916a"), "bone")], pivot=(-2, 0, 0), rot=(0, 0, 40), parent=1),
    ]
    return right


HATS = {
    "witch_hat": dict(
        name="Witch Hat",
        res=1,
        beat=2.2,
        parts=witch_hat({"brim": ("#2b1d3a", "#160e1f"), "cone": ("#3a2650", "#1d1229"), "band": ("#ff8a2a", "#c95b10")}),
    ),
    "wizard_hat": dict(
        name="Wizard Hat",
        res=4,
        beat=2.6,
        parts=witch_hat({"brim": ("#1f2c6e", "#0e1540"), "cone": ("#2a3c95", "#101a52"), "band": ("#ffd75e", "#b98a1a")}, star=True),
    ),
    "beanie": dict(
        name="Beanie",
        res=2,
        beat=1.1,
        parts=[
            part([box(-4.5, -9.5, -4.5, 9, 4, 9, ("#d6423a", "#f2efe6"), "knit"), box(-4.5, -6.5, -4.5, 9, 1, 9, ("#f2efe6", "#d6423a"), "rib", inflate=0.3)]),
            part([box(-1.5, -3, -1.5, 3, 3, 3, ("#f7f4ea", "#d8d2c0"), "fluffy")], pivot=(0, -9.5, 0), parent=0, anim=sway(x=6, z=5)),
        ],
    ),
    "cowboy_hat": dict(
        name="Cowboy Hat",
        res=1,
        parts=[
            part(
                [
                    box(-7, -9, -7, 14, 1, 14, ("#8a5a2b", "#5e3b19"), "brim"),
                    box(-7, -10, -7, 1, 1, 14, ("#8a5a2b", "#5e3b19"), "solid"),
                    box(6, -10, -7, 1, 1, 14, ("#8a5a2b", "#5e3b19"), "solid"),
                    box(-3.5, -13, -3.5, 7, 4, 7, ("#9c6a35", "#6b4420"), "cloth"),
                    box(-3.5, -10, -3.5, 7, 1, 7, ("#2a1a10", "#4a2e1a"), "solid", inflate=0.12),
                ]
            )
        ],
    ),
    "viking_helmet": dict(
        name="Viking Helmet",
        res=2,
        parts=[
            part(
                [
                    box(-4.5, -10.5, -4.5, 9, 3, 9, ("#b9bec6", "#6d737c"), "metal"),
                    box(-4.5, -8, -4.5, 9, 1, 9, ("#c8913a", "#7a5418"), "rivets", inflate=0.2),
                    box(-0.5, -8, -5, 1, 3, 1, ("#b9bec6", "#6d737c"), "metal"),
                ]
            )
        ]
        + horn("right")
        + [],
    ),
    "flower_crown": dict(
        name="Flower Crown",
        res=1,
        parts=[
            part(
                [
                    box(-4.5, -9, -4.5, 9, 1, 1, ("#4f9a3a", "#2f6b22"), "leaves"),
                    box(-4.5, -9, 3.5, 9, 1, 1, ("#4f9a3a", "#2f6b22"), "leaves"),
                    box(-4.5, -9, -3.5, 1, 1, 7, ("#4f9a3a", "#2f6b22"), "leaves"),
                    box(3.5, -9, -3.5, 1, 1, 7, ("#4f9a3a", "#2f6b22"), "leaves"),
                ]
                + [
                    box(x, -9.5, z, 1, 1, 1, (c, "#ffe36a"), "flower")
                    for (x, z, c) in [
                        (-3.5, -5, "#ff6fa8"),
                        (0.5, -5, "#ffffff"),
                        (2.5, -5, "#9ad0ff"),
                        (4, -1.5, "#ff6fa8"),
                        (4, 2, "#ffd34a"),
                        (1, 4, "#c99bff"),
                        (-2.5, 4, "#ffffff"),
                        (-5, 0.5, "#ffd34a"),
                        (-5, -3, "#9ad0ff"),
                    ]
                ]
            )
        ],
    ),
    "propeller_cap": dict(
        name="Propeller Cap",
        res=1,
        parts=[
            part(
                [
                    box(-4.5, -9.5, -4.5, 9, 2, 9, ("#e8433a", "#2f7de0"), "segments"),
                    box(-4, -8, -7.5, 8, 1, 3, ("#2f7de0", "#1d4f99"), "solid"),
                    box(-0.5, -11.5, -0.5, 1, 2, 1, ("#f5c542", "#b88d1a"), "solid"),
                ]
            ),
            part(
                [box(-5, -1, -1, 10, 1, 2, ("#f5c542", "#e8433a"), "propeller"), box(-1, -1, -5, 2, 1, 10, ("#3fbf5a", "#2f7de0"), "propeller")],
                pivot=(0, -11.5, 0),
                parent=0,
                anim={"type": "spin", "y": 24},
            ),
        ],
    ),
    "bunny_ears": dict(
        name="Bunny Ears",
        res=2,
        beat=1.8,
        parts=[
            part([box(-1, -6, -0.5, 2, 6, 1, ("#f4f2f0", "#ffb3c9"), "ear")], pivot=(-2, -8, 0), rot=(-6, 0, -10), anim="twitch"),
            part([box(-1, -3, -0.5, 2, 3, 1, ("#f4f2f0", "#ffb3c9"), "ear")], pivot=(0, -6, 0), rot=(-22, 0, 0), parent=0, anim=sway(x=8, lag=0.1)),
            part([box(-1, -6, -0.5, 2, 6, 1, ("#f4f2f0", "#ffb3c9"), "ear")], pivot=(2, -8, 0), rot=(-6, 0, 10), anim="twitch"),
            part([box(-1, -3, -0.5, 2, 3, 1, ("#f4f2f0", "#ffb3c9"), "ear")], pivot=(0, -6, 0), rot=(-10, 0, 0), parent=2, anim=sway(x=6, lag=0.35)),
        ],
    ),
}


def finish_viking():
    """Add the mirrored left horn to the viking helmet (parents shift past the right horn)."""
    parts = HATS["viking_helmet"]["parts"]
    right = parts[1:4]
    for p in right:
        if "parent" in p:
            p["parent"] += 1  # the helmet shell is part 0
    left = mirrored(right)
    for p in left:
        if "parent" in p:
            p["parent"] += 3
    parts.extend(left)


finish_viking()


# ------------------------------------------------------------------------------------------ cyberware
# Original chrome inspired by cyberpunk fiction: a spine accelerator, forearm blades and leaping legs.
# Parts can sit on a limb ("attach": right_arm, left_arm, right_leg, left_leg) and so move with it; pivots
# are then relative to that limb's joint (shoulder or hip). Parts marked "glow" are drawn at full brightness.

def limb_pair(right, attach_right, attach_left):
    """Right-limb parts plus the mirrored left-limb parts (x flipped), each root put on its own limb."""
    left = mirrored(right)
    n = len(right)
    for p in right:
        if "parent" not in p:
            p["attach"] = attach_right
    for p in left:
        if "parent" in p:
            p["parent"] += n
        else:
            p["attach"] = attach_left
    return right + left


def glow(p):
    p["glow"] = True
    return p


def chrono_spine(pal):
    """A column of armoured vertebrae from the neck to the waist with heat-sink ribs and glowing nodes."""
    parts = [part([box(-1, 0, 2, 2, 12, 1.2, pal["core"], "carbon")], anim=None)]
    for i in range(6):
        y = 0.4 + i * 1.95
        w = 4.4 - abs(i - 1.5) * 0.35
        parts.append(part([box(-w / 2, y, 2.3, w, 1.2, 1.4, pal["plate"], "chrome")], parent=0))
    nodes = [box(-0.5, 0.8 + i * 1.95, 3.55, 1, 0.8, 0.4, pal["neon"], "neon") for i in range(6)]
    parts.append(glow(part(nodes, parent=0)))
    # heat-sink ribs that lie flat against the back, curving down a little towards the sides; they stay within
    # the body's width and don't move
    for side in (-1, 1):
        for y, ang in [(1.4, 14), (3.3, 10), (5.2, 6)]:
            cubes = [box(0 if side > 0 else -2.9, -0.4, -0.05, 2.9, 0.8, 0.6, pal["plate"], "chrome")]
            parts.append(part(cubes, pivot=(side * 1.0, y, 2.05), rot=(0, 0, side * ang), parent=0, anim=None))
            parts.append(glow(part([box(0 if side > 0 else -0.8, -0.25, 0.05, 0.8, 0.5, 0.6, pal["neon"], "neon")],
                                   pivot=(side * 2.9, 0, 0), parent=len(parts) - 1, anim=None)))
    return parts


def arm_blades(pal):
    """Forearm housings with long blades that fold along the arm and swing out past the hand to fight."""
    housing = part([box(-3.6, 2.5, -1.6, 0.8, 7, 3.2, pal["housing"], "carbon"),
                    box(-3.75, 3.0, -0.4, 0.25, 6, 0.8, pal["neon"], "neon")])
    # the blade hinges at the wrist; folded it lies up the forearm, deployed it points down past the hand
    blade = part(
        [
            box(-0.25, -9, -0.9, 0.5, 7, 1.8, pal["blade"], "edge"),
            box(-0.25, -10.5, -0.6, 0.5, 1.5, 1.2, pal["blade"], "edge"),
            box(-0.25, -11.5, -0.3, 0.5, 1, 0.6, pal["blade"], "edge"),
            box(-0.4, -2, -1.1, 0.8, 2, 2.2, pal["housing"], "chrome"),
        ],
        pivot=(-3.9, 9.2, 0.2),
        rot=(8, 0, 4),
        anim={"type": "blade", "x": 172, "z": 6},
    )
    edge = glow(part([box(-0.3, -10.5, -1.05, 0.6, 8.5, 0.3, pal["neon"], "neon")], parent=1))
    return limb_pair([housing, blade, edge], "right_arm", "left_arm")


def leaper_legs(pal):
    """Reverse-jointed struts on the back of the calves, like a grasshopper's, with pistons that pump as you run."""
    thigh = part([box(-2.6, 1.0, -1.4, 0.6, 5, 2.8, pal["plate"], "chrome"),
                  box(-2.75, 1.6, -0.3, 0.2, 3.8, 0.6, pal["neon"], "neon")])
    knee = part([box(-1.2, -1.0, -0.2, 2.4, 2.0, 1.8, pal["joint"], "carbon")], pivot=(0, 6.2, 2.0))
    strut = part(
        [box(-0.6, 0, -0.5, 1.2, 5, 1.0, pal["plate"], "chrome"), box(-0.35, 0.8, 0.45, 0.7, 3.4, 0.25, pal["neon"], "neon")],
        pivot=(0, 0.6, 1.0),
        rot=(34, 0, 0),
        parent=1,
        anim={"type": "pump", "x": 14},
    )
    spur = part([box(-0.7, 0, -0.5, 1.4, 1.8, 1.0, pal["joint"], "carbon"), box(-1.0, 1.6, -1.4, 2.0, 0.6, 2.4, pal["plate"], "chrome")],
                pivot=(0, 5, 0), rot=(-74, 0, 0), parent=2, anim={"type": "pump", "x": -18})
    piston = part([box(-0.3, 0, -0.3, 0.6, 4.5, 0.6, pal["rod"], "chrome")], pivot=(0, 1.0, 1.6), rot=(14, 0, 0), parent=1,
                  anim={"type": "pump", "x": 8})
    lights = glow(part([box(-0.45, 0.6, 1.25, 0.9, 1.2, 0.2, pal["neon"], "neon")], parent=1))
    return limb_pair([thigh, knee, strut, spur, piston, lights], "right_leg", "left_leg")


def cyber_optics(pal):
    """A chrome frame over the right eye with a glowing lens, wired back to a socket behind the ear."""
    frame = part([box(-3.6, -5.1, -4.4, 3.2, 3.2, 0.35, pal["frame"], "chrome"),
                  box(-4.35, -4.6, -4.2, 0.35, 1.0, 4.2, pal["frame"], "chrome"),
                  box(-4.5, -5.2, -0.6, 0.5, 2.2, 2.2, pal["socket"], "carbon")])
    lens = glow(part([box(-3.1, -4.6, -4.6, 2.2, 2.2, 0.25, pal["lens"], "neon"),
                      box(-4.62, -4.4, 0.2, 0.15, 0.6, 0.6, pal["lens"], "neon")]))
    return [frame, lens]


# Original full-replacement chrome (a jaw plate, cyberarms and cyberlegs), loosely inspired by cyberpunk anime.
# Clean white corporate plating with dark joints and pink light.

def jaw_plate(pal):
    """A metal faceplate over the mouth and jaw with a split, mandible-like seam and hinges by the ears."""
    plate = part([box(-3.2, -3.0, -4.7, 6.4, 3.2, 0.6, pal["plate"], "chrome"),
                  box(-4.6, -3.0, -4.3, 0.6, 2.8, 4.0, pal["plate"], "chrome"),
                  box(4.0, -3.0, -4.3, 0.6, 2.8, 4.0, pal["plate"], "chrome"),
                  box(-2.8, -1.8, -4.85, 2.4, 0.4, 0.2, pal["joint"], "carbon"),
                  box(0.4, -1.8, -4.85, 2.4, 0.4, 0.2, pal["joint"], "carbon"),
                  box(-4.75, -3.3, -1.0, 0.3, 1.0, 1.0, pal["joint"], "carbon"),
                  box(4.45, -3.3, -1.0, 0.3, 1.0, 1.0, pal["joint"], "carbon")])
    seam = glow(part([box(-0.2, -2.8, -4.85, 0.4, 2.6, 0.2, pal["neon"], "neon"),
                      box(-4.62, -2.2, -3.6, 0.15, 0.5, 2.4, pal["neon"], "neon"),
                      box(4.47, -2.2, -3.6, 0.15, 0.5, 2.4, pal["neon"], "neon")]))
    return [plate, seam]


def cyber_arms(pal):
    """Whole replacement arms: shoulder cap, upper arm, elbow, forearm and wrist in plated chrome."""
    shell = part([box(-3.5, -2.5, -2.5, 4.5, 3.0, 5.0, pal["plate"], "chrome"),
                  box(-3.3, 0.5, -2.3, 4.3, 3.5, 4.6, pal["joint"], "carbon"),
                  box(-3.4, 4.0, -2.4, 4.4, 1.4, 4.8, pal["plate"], "chrome"),
                  box(-3.3, 5.4, -2.3, 4.3, 4.0, 4.6, pal["plate"], "chrome"),
                  box(-3.2, 9.4, -2.2, 4.2, 0.9, 4.4, pal["joint"], "carbon")])
    lights = glow(part([box(-3.45, 6.0, -0.3, 0.15, 3.0, 0.6, pal["neon"], "neon"),
                        box(-3.65, -1.8, -0.4, 0.15, 1.6, 0.8, pal["neon"], "neon"),
                        box(-1.5, 4.3, -2.55, 1.0, 0.8, 0.15, pal["neon"], "neon")], parent=0))
    return limb_pair([shell, lights], "right_arm", "left_arm")


def cyber_legs(pal):
    """Whole mechanical legs: thigh and shin shells, a knee joint and cap, a calf piston and ankle collar."""
    shell = part([box(-2.4, 0.5, -2.4, 4.4, 5.0, 4.8, pal["plate"], "chrome"),
                  box(-2.2, 5.5, -2.2, 4.2, 1.7, 4.4, pal["joint"], "carbon"),
                  box(-1.4, 5.2, -2.9, 2.8, 2.2, 0.8, pal["plate"], "chrome"),
                  box(-2.4, 7.2, -2.4, 4.4, 3.8, 4.8, pal["plate"], "chrome"),
                  box(-2.4, 11.0, -2.6, 4.4, 1.0, 5.0, pal["joint"], "carbon"),
                  box(-0.4, 6.8, 2.4, 0.8, 4.0, 0.6, pal["rod"], "chrome")])
    lights = glow(part([box(-0.3, 1.0, -2.55, 0.6, 4.0, 0.15, pal["neon"], "neon"),
                        box(-2.55, 7.6, -0.3, 0.15, 3.0, 0.6, pal["neon"], "neon")], parent=0))
    return limb_pair([shell, lights], "right_leg", "left_leg")


TALIA = {"plate": ("#f4f5f9", "#8d93a3"), "joint": ("#2b2e37", "#101116"), "rod": ("#d7dbe4", "#6d7383"),
         "neon": ("#ffa3e2", "#ff3fb4")}


CYBER_HEAD = {
    "cyber_optics": dict(name="Kiroshi Optics", res=4,
                         parts=cyber_optics({"frame": ("#eef1f6", "#7a8190"), "socket": ("#2b2e37", "#101116"), "lens": ("#ff8a8a", "#ff1f3d")})),
    "jaw_plate": dict(name="Jaw Plate", res=4, parts=jaw_plate(TALIA)),
}

CYBER_BACK = {
    "chrono_spine": dict(name="Sandevistan", res=4, afterimage=True,
                         parts=chrono_spine({"core": ("#2a2d36", "#121318"), "plate": ("#e9edf5", "#7c8494"), "neon": ("#9dffcf", "#21e6a0")})),
}

ARMS = {
    "arm_blades": dict(name="Mantis Blades", res=4,
                       parts=arm_blades({"housing": ("#33363f", "#15161b"), "blade": ("#ffe9f4", "#c43a7a"), "neon": ("#ff7ad9", "#ff2f9a")})),
    "cyber_arms": dict(name="Cyberarms", res=4, parts=cyber_arms(TALIA)),
}

LEGS = {
    "leaper_legs": dict(name="Reinforced Tendons", res=4,
                        parts=leaper_legs({"plate": ("#f1f3f8", "#8a91a0"), "joint": ("#2b2e37", "#101116"), "rod": ("#ffd27a", "#b07a1e"),
                                           "neon": ("#ffd84a", "#ff8a1a")})),
    "cyber_legs": dict(name="Cyberlegs", res=4, parts=cyber_legs(TALIA)),
}

# --------------------------------------------------------------------------------------------- uv

def footprint(c):
    w, h, d = (int(-(-v // 1)) for v in c["box"][3:])
    return 2 * (d + w), d + h


def pack(parts):
    """Shelf-pack every cube's UV layout; returns the smallest square texture size that fits."""
    cubes = [c for p in parts for c in p["cubes"]]
    order = sorted(range(len(cubes)), key=lambda i: -footprint(cubes[i])[1])
    for size in (32, 64, 128):
        x = y = row = 0
        spots = {}
        ok = True
        for i in order:
            fw, fh = footprint(cubes[i])
            if fw > size:
                ok = False
                break
            if x + fw > size:
                x, y, row = 0, y + row, 0
            if y + fh > size:
                ok = False
                break
            spots[i] = (x, y)
            x += fw
            row = max(row, fh)
        if ok:
            for i, (u, v) in spots.items():
                cubes[i]["uv"] = [u, v]
            return size
    raise SystemExit("cubes don't fit in a 128 texture")


def main():
    spec = json.load(open(SPEC))
    for g in ("arms", "legs"):
        spec.setdefault(g, {})
        spec["order"].setdefault(g, [])
    for group, items in (("back", WINGS), ("back", CYBER_BACK), ("head", HATS), ("head", CYBER_HEAD), ("arms", ARMS), ("legs", LEGS)):
        for key, w in items.items():
            entry = {"name": w["name"]}
            entry["texture"] = pack(w["parts"])
            if w.get("res", 1) > 1:
                entry["res"] = w["res"]
            for k in ("beat", "glow", "afterimage"):
                if k in w:
                    entry[k] = w[k]
            entry["parts"] = w["parts"]
            spec[group][key] = entry
            if key not in spec["order"][group]:
                spec["order"][group].append(key)
    spec["order"]["back"] = ["angel_wings", "phoenix_wings", "raven_wings", "retro_wings", "demon_wings", "dragon_wings", "fairy_wings", "butterfly_wings", "mech_wings", "chrono_spine", "backpack"]
    spec["order"]["arms"] = list(ARMS)
    spec["order"]["legs"] = list(LEGS)
    spec["order"]["head"] = ["tophat", "crown", "halo", "witch_hat", "wizard_hat", "beanie", "cowboy_hat", "viking_helmet", "flower_crown", "propeller_cap", "cat_ears", "bunny_ears", "horns", "party_hat", "headphones", "cyber_optics", "jaw_plate"]
    with open(SPEC, "w") as f:
        json.dump(spec, f, indent=2)
        f.write("\n")
    print(f"wrote {len(WINGS)} wings, {len(HATS)} hats and {len(CYBER_BACK) + len(ARMS) + len(LEGS)} cyberware")


if __name__ == "__main__":
    main()
