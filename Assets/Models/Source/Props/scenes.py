"""What was left behind in a building nobody looks after now (Game/World/FacilityCondition.cpp, Scenes): a doorway blocked from inside, a camp, the hurt
laid out on a floor, something gone wrong at a bench, what was to be carried out and was not.

  blender --background --factory-startup --python scenes.py -- <scenes.glb> <scenes.blend> [preview.png [model ...]]
"""

import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from mathutils import Vector, noise  # noqa: E402

from parts import *  # noqa: E402,F403
from proplib import Prop, export  # noqa: E402

PALE = (0.82, 0.86, 0.9)
NAVY = (0.45, 0.55, 0.85)
OLIVE = (0.5, 0.56, 0.4)
BLOOD = (0.16, 0.012, 0.01)
ORANGE = (1.1, 0.5, 0.16)


def filing_cabinet(p, w=0.45, h=1.32, d=0.6):
    """About its own middle, stood up, its drawers towards -z."""
    p.box("Enamel", (-w / 2, -h / 2, -d / 2), (w / 2, h / 2, d / 2), 0.006, tint=PALE)
    for i in range(4):
        y = -h / 2 + 0.03 + i * (h - 0.05) / 4
        drawer_front(p, (-w / 2 + 0.012, y), (w / 2 - 0.012, y + (h - 0.05) / 4 - 0.008), -d / 2, "Enamel", PALE)


def desk(p, w=1.5, d=0.7):
    """About the middle of its top's underside."""
    p.box("Wood", (-w / 2, 0.0, -d / 2), (w / 2, 0.028, d / 2), 0.004, 2)
    for s in (-1, 1):
        for z in (-d / 2 + 0.06, d / 2 - 0.06):
            p.box("DarkSteel", (s * (w / 2 - 0.06) - 0.02, -0.7, z - 0.02), (s * (w / 2 - 0.06) + 0.02, 0.0, z + 0.02), 0.003)
        p.box("DarkSteel", (s * (w / 2 - 0.06) - 0.015, -0.1, -d / 2 + 0.06), (s * (w / 2 - 0.06) + 0.015, -0.05, d / 2 - 0.06), 0.002)
    p.box("Enamel", (-w / 2 + 0.08, -0.38, d / 2 - 0.085), (w / 2 - 0.08, -0.01, d / 2 - 0.075), 0, tint=PALE)


def barricade():
    # What there was in the room, dragged across its doorway: a desk on its side, a cabinet laid against it, another over the top, sacks and a
    # chair jammed in. Its back (+z) to the door.
    p = Prop("scene_barricade", 300)
    with p.at((-0.1, 0.36, 0.22), pitch=90, yaw=3):
        desk(p)
    with p.at((0.25, 0.3, -0.18), yaw=-7, roll=90):
        filing_cabinet(p)
    with p.at((-0.2, 0.86, 0.05), yaw=12, roll=84):
        filing_cabinet(p, h=1.28, d=0.5)
    with p.at((1.12, 0.31, -0.12), yaw=-60, roll=-96):
        chair(p, (0, -0.45, 0), 1)
    for k, (x, y, z, yaw) in enumerate(((-0.75, 0.11, -0.22, 20), (-0.7, 0.3, -0.12, -12), (-0.35, 0.1, -0.62, 80))):
        p.cushion("Fabric", (x, y, z), (0.55, 0.22, 0.36), k=3.6, cuts=6, pinch=0.2, wrinkle=0.03, yaw=yaw, seed=k * 3.1, tint=(1.4, 1.2, 0.85))
    with p.at((-0.72, 0.72, -0.42), yaw=-14, roll=72, pitch=-8):  # (a plank stood against it)
        p.box("Wood", (-0.75, -0.015, -0.07), (0.75, 0.015, 0.07), 0.004)
    return [p]


def sealed_door():
    # A door that was shut for good: planks bolted across it, the leaf bent out in its middle from behind, gouged. Against a wall (+z).
    p = Prop("scene_sealed_door", 301)
    w, h = 1.06, 2.14
    for s in (-1, 1):
        p.box("DarkSteel", (s * (w / 2 + 0.05) - 0.05, 0.0, -0.07), (s * (w / 2 + 0.05) + 0.05, h + 0.1, 0.0), 0.006)
    p.box("DarkSteel", (-w / 2, h, -0.07), (w / 2, h + 0.1, 0.0), 0.006)

    def leaf(u, v):
        x, y = (u - 0.5) * w, v * h
        bulge = math.exp(-((x - 0.12) / 0.26) ** 2 - ((y - 1.22) / 0.34) ** 2) * 0.1
        dent = 0.035 * math.exp(-((x + 0.22) / 0.16) ** 2 - ((y - 0.62) / 0.2) ** 2)
        crease = 0.012 * noise.noise(Vector((x * 5, y * 5, 2.0))) * min(1.0, (bulge + dent) * 30)
        return (x, y, -0.025 - bulge - dent - crease)
    p.sheet("Enamel", 18, 34, lambda u, v: leaf(u, 1 - v), thick=0.02, tint=(0.62, 0.68, 0.72))
    # (Bare bright metal where it has been dug into, three or four lines side by side.)
    for x0, y0, lean, length in ((0.1, 1.5, -18, 0.5), (-0.28, 0.95, 24, 0.42), (0.25, 0.75, -8, 0.36)):
        for k in range(4):
            pts = []
            for q in range(7):
                t = q / 6
                x = x0 + k * 0.034 + math.sin(math.radians(lean)) * length * t + 0.01 * math.sin(t * 5 + k)
                y = y0 - math.cos(math.radians(lean)) * length * t + 0.02 * k
                z = leaf(x / w + 0.5, y / h)[2] - 0.0225
                pts.append((x, y, z))
            p.tube("DarkSteel", pts, 0.006 - 0.0008 * abs(k - 1.5), 5, tint=(2.6, 2.6, 2.7))
    for y, roll, long in ((0.46, 4, 1.42), (1.06, -5, 1.46), (1.78, 3, 1.4)):
        with p.at((0.0, y, -0.145 if y == 1.06 else -0.09), roll=roll):
            p.box("Wood", (-long / 2, -0.075, -0.02), (long / 2, 0.075, 0.018), 0.004, tint=(0.95 + 0.06 * math.sin(y * 9),) * 3)
            for s in (-1, 1):
                for e in (-0.035, 0.035):
                    p.bolt("DarkSteel", (s * (long / 2 - 0.1), e, -0.024), "z", 0.014, 0.012)
                if y == 1.06:
                    p.box("Wood", (s * (long / 2 - 0.1) - 0.05, -0.06, 0.018), (s * (long / 2 - 0.1) + 0.05, 0.06, 0.075), 0.003)
    for s in (-1, 1):
        p.box("DarkSteel", (s * 0.5 - 0.03, 1.36, -0.085), (s * 0.5 + 0.03, 1.42, -0.06), 0.004)
    return [p]


def camp():
    # A bedroll, slept in, a blanket thrown back off it; and beside it what somebody lived off.
    a = Prop("scene_bedroll", 302)
    mattress(a, 0.68, -0.95, 0.95, 0.004, 0.06, 5.0)
    blanket(a, 0.68, -0.97, 0.42, 0.062, 0.05, 2.4, tint=OLIVE, thrown=True)
    a.cushion("Fabric", (0.02, 0.12, 0.74), (0.46, 0.15, 0.3), k=3.2, cuts=6, pinch=0.4, wrinkle=0.03, yaw=8, seed=8.0, tint=NAVY)

    b = Prop("scene_stove", 303)
    # A little stove on its bottle, a pan on it; tins, a flask, a lamp.
    b.cyl("Paint", (0, 0.045, 0), 0.055, 0.09, seg=20, bevel=0.012, tint=(0.4, 0.75, 1.6))
    b.cyl("Steel", (0, 0.105, 0), 0.016, 0.03, seg=12)
    b.cyl("DarkSteel", (0, 0.126, 0), 0.034, 0.014, seg=16, bevel=0.003)
    for k in range(3):
        an = 2 * math.pi * k / 3
        b.tube("Steel", [(0.02 * math.cos(an), 0.12, 0.02 * math.sin(an)), (0.075 * math.cos(an), 0.142, 0.075 * math.sin(an)), (0.08 * math.cos(an), 0.15, 0.08 * math.sin(an))], 0.003, 6)
    b.lathe("Steel", [(0.0, 0.152), (0.078, 0.152), (0.086, 0.162), (0.088, 0.225), (0.084, 0.225), (0.08, 0.166), (0.0, 0.16)], seg=24)
    b.tube("DarkPlastic", [(0.085, 0.205, 0), (0.12, 0.212, 0), (0.24, 0.222, 0.02)], 0.008, 8)
    for x, z, lying in ((0.26, -0.16, False), (0.2, 0.2, True), (-0.18, 0.2, False), (-0.24, 0.1, False)):
        with b.at((x, 0.036 if lying else 0.0, z), roll=90 if lying else 0, yaw=33):
            o = -0.05 if lying else 0.0
            b.lathe("Steel", [(0.0, o), (0.036, o), (0.036, o + 0.1), (0.032, o + 0.1), (0.032, o + 0.012), (0.0, o + 0.012)], seg=18)
            b.lathe("Paper", [(0.0364, o + 0.012), (0.0368, o + 0.012), (0.0368, o + 0.088), (0.0364, o + 0.088)], seg=18, tint=(0.95, 0.55, 0.35) if x > 0 else (0.6, 0.8, 0.5))
    b.cyl("DarkSteel", (-0.2, 0.125, -0.14), 0.04, 0.25, seg=18, bevel=0.01)
    b.cyl("Steel", (-0.2, 0.27, -0.14), 0.034, 0.05, seg=18, bevel=0.006)
    return [a, b]


def lamp():
    # A battery lamp stood on a box, gone out.
    p = Prop("scene_lamp", 304)
    p.box("Plastic", (-0.2, 0.0, -0.15), (0.2, 0.27, 0.15), 0.014, 2, tint=(0.4, 0.45, 0.4))
    p.box("Plastic", (-0.21, 0.24, -0.16), (0.21, 0.285, 0.16), 0.012, 2, tint=(0.36, 0.4, 0.36))
    y = 0.285
    p.cyl("DarkPlastic", (0.03, y + 0.025, 0), 0.065, 0.05, seg=22, bevel=0.006)
    p.cyl("Porcelain", (0.03, y + 0.115, 0), 0.046, 0.13, seg=22)
    for k in range(4):
        an = math.pi * (k + 0.5) / 2
        p.cyl("DarkSteel", (0.03 + 0.056 * math.cos(an), y + 0.115, 0.056 * math.sin(an)), 0.004, 0.14, seg=6)
    p.cyl("DarkPlastic", (0.03, y + 0.195, 0), 0.062, 0.035, seg=22, bevel=0.008)
    p.tube("Steel", [(-0.03, y + 0.2, 0), (-0.03, y + 0.27, 0), (0.09, y + 0.27, 0), (0.09, y + 0.2, 0)], 0.004, 6, bend=0.03)
    return [p]


def hurt():
    # A stretcher on the floor, its blanket pulled aside, what soaked into it dried; a drip on its stand; dressings thrown down.
    a = Prop("scene_stretcher", 305)
    for s in (-1, 1):
        a.tube("Steel", [(s * 0.26, 0.11, -1.1), (s * 0.26, 0.11, 1.1)], 0.016, 10)
        for z in (-1, 1):
            a.cyl("DarkPlastic", (s * 0.26, 0.11, z * 1.02), 0.02, 0.17, "z", 10, bevel=0.004)
            a.tube("Steel", [(s * 0.26, 0.11, z * 0.7), (s * 0.25, 0.012, z * 0.7), (s * 0.25, 0.012, z * 0.58), (s * 0.26, 0.11, z * 0.58)], 0.01, 8, bend=0.03)
    a.sheet("Fabric", 10, 24, lambda u, v: ((u - 0.5) * 0.53, 0.118 - 0.035 * math.sin(math.pi * u) * (0.6 + 0.4 * math.sin(math.pi * v)), 0.88 - 1.76 * v), thick=0.006, tint=ORANGE)
    stain = lambda u, v: ((u - 0.5) * 0.34 * (0.7 + 0.3 * math.sin(v * math.pi)) + 0.03, 0.1262 - 0.035 * math.sin(math.pi * (0.5 + (u - 0.5) * 0.64)) * 0.94, 0.36 - 0.56 * v)
    a.sheet("Fabric", 8, 10, stain, thick=0.004, tint=BLOOD)
    a.sheet("Fabric", 18, 14, lambda u, v: (0.36 - 0.62 * u, max(0.012, 0.15 * math.exp(-((u - 0.45) / 0.3) ** 2) + 0.05 * noise.noise(Vector((u * 5, v * 5, 1.0)))), -0.95 + 0.62 * v), thick=0.01, tint=OLIVE)
    for x in (-0.262, 0.262):
        a.box("DarkPlastic", (x - 0.02, 0.095, 0.3), (x + 0.02, 0.13, 0.34), 0.003)

    b = Prop("scene_drip", 306)
    for k in range(5):
        an = 2 * math.pi * k / 5
        b.tube("DarkSteel", [(0, 0.1, 0), (0.24 * math.cos(an), 0.06, 0.24 * math.sin(an))], 0.011, 8)
        b.cyl("DarkPlastic", (0.24 * math.cos(an), 0.03, 0.24 * math.sin(an)), 0.03, 0.03, "x", 10, bevel=0.004)
    b.cyl("Steel", (0, 1.0, 0), 0.011, 1.8, seg=12)
    b.tube("Steel", [(-0.13, 1.93, 0), (-0.13, 1.89, 0), (0.13, 1.89, 0), (0.13, 1.93, 0)], 0.006, 8, bend=0.02)
    b.cushion("Plastic", (-0.12, 1.74, 0), (0.13, 0.24, 0.035), k=3.5, cuts=4, tint=(1.1, 1.15, 1.2))
    b.tube("Plastic", [(-0.12, 1.63, 0), (-0.12, 1.3, 0.02), (-0.04, 0.8, 0.06), (0.12, 0.35, 0.1), (0.3, 0.02, 0.12), (0.5, 0.01, 0.05)], 0.0035, 6, bend=0.1, tint=(1.1, 1.1, 1.15))

    c = Prop("scene_dressings", 307)
    for k in range(9):
        r = c.rng
        x, z, yaw = r.uniform(-0.42, 0.42), r.uniform(-0.3, 0.3), r.uniform(0, 360)
        used = k % 3 != 0
        with c.at((x, 0.0, z), yaw=yaw):
            c.sheet("Bedding", 7, 7, lambda u, v, k=k: ((u - 0.5) * 0.15, 0.009 + 0.035 * abs(noise.noise(Vector((u * 4 + k, v * 4, k * 1.7)))), (v - 0.5) * 0.12), thick=0.003, tint=(0.36, 0.06, 0.05) if used else (1.1, 1.1, 1.08))
    c.box("Plastic", (-0.5, 0.0, 0.12), (-0.16, 0.16, 0.36), 0.015, 2, tint=(1.15, 0.28, 0.2))
    with c.at((-0.33, 0.16, 0.36), pitch=-72):
        c.box("Plastic", (-0.17, -0.02, -0.24), (0.17, 0.03, 0.0), 0.012, 2, tint=(1.15, 0.28, 0.2))
    return [a, b, c]


def spill():
    # Glassware off a bench, smashed where it fell, what was in it dried to a crust.
    p = Prop("scene_spill", 308)
    r = p.rng
    for k in range(34):
        x, z = r.gauss(0, 0.28), r.gauss(0, 0.22)
        s = r.uniform(0.012, 0.05)
        with p.at((x, 0.004, z), yaw=r.uniform(0, 360), pitch=r.uniform(-14, 14)):
            p.prism("Porcelain" if k % 4 == 0 else "Glazing", [(-s, -s * 0.5), (s * 0.8, -s * 0.7), (s * 0.3, s * 0.9)], "y", 0.0, 0.0035, 0.0, tint=(1, 1, 1) if k % 4 == 0 else (4, 5, 5.4))
    with p.at((0.3, 0.045, -0.12), yaw=35, roll=90):  # (the one that did not break)
        p.lathe("Porcelain", [(0.0, -0.08), (0.045, -0.08), (0.045, -0.02), (0.018, 0.04), (0.018, 0.08), (0.013, 0.08), (0.013, 0.04)], seg=20)
    with p.at((-0.36, 0.012, 0.2), yaw=-25):
        p.box("DarkPlastic", (-0.16, -0.012, -0.11), (0.16, 0.004, 0.11), 0.004)
        p.box("Paper", (-0.14, 0.004, -0.095), (0.13, 0.006, 0.1), 0)
        p.box("Steel", (-0.03, 0.004, -0.11), (0.03, 0.016, -0.085), 0.003)
        for q in range(9):
            p.box("DarkPlastic", (-0.12, 0.006, -0.07 + q * 0.018), (0.1 - 0.04 * (q % 3), 0.0066, -0.068 + q * 0.018), 0)
    return [p]


def luggage():
    # What was to go and did not: bags, cases and a crate, put down together.
    p = Prop("scene_luggage", 309)
    with p.at((-0.36, 0.0, 0.1), yaw=8):
        p.box("Plastic", (-0.28, 0.0, -0.13), (0.28, 0.4, 0.13), 0.03, 3, tint=(0.35, 0.42, 0.52))
        p.box("DarkPlastic", (-0.282, 0.0, -0.006), (0.282, 0.402, 0.006), 0)
        p.handle("DarkPlastic", (-0.07, 0.4, 0), (0.07, 0.4, 0), (0, 0.04, 0), 0.01)
        for s in (-1, 1):
            p.box("Steel", (s * 0.17 - 0.02, 0.37, -0.02), (s * 0.17 + 0.02, 0.405, 0.02), 0.004)
    bag(p, (0.3, 0.0, 0.12), -14, NAVY)
    bag(p, (0.12, 0.0, -0.36), 62, (0.9, 0.7, 0.4))
    carton(p, (-0.62, 0.0, -0.46), (-0.22, 0.28, -0.16))

    b = Prop("scene_bag", 310)
    bag(b, (0, 0, 0), 0, NAVY)
    return [p, b]


def shard(p, kind, at, size, high, tint, tip=12.0):
    """A broken piece of something flat, lying where it fell."""
    r = p.rng
    outline = []
    n = r.randint(5, 7)
    turn = r.uniform(0, 2 * math.pi)
    for k in range(n):
        a = turn + 2 * math.pi * (k + r.uniform(-0.25, 0.25)) / n
        reach = size * r.uniform(0.6, 1.1)
        outline.append((math.cos(a) * reach, math.sin(a) * reach * 0.8))
    with p.at((at[0], at[1] + high * 0.35, at[2]), yaw=r.uniform(0, 360), pitch=r.uniform(-tip, tip), roll=r.uniform(-tip, tip)):
        p.prism(kind, outline, "y", -high * 0.5, high * 0.5, min(high * 0.2, 0.004), tint=tint)


def charred():
    # What burnt on a floor: the ends of timbers, split and crusted, in their own ash.
    made = []
    for which in range(2):
        p = Prop("scene_charred_%s" % "ab"[which], 320 + which)
        r = p.rng
        black = (0.03, 0.029, 0.03)
        for k in range(6 if which == 0 else 5):
            long, wide, thick = r.uniform(0.3, 0.72), r.uniform(0.07, 0.13), r.uniform(0.022, 0.04)
            # A board burnt through at both ends: its sides eaten in and out, its ends in splinters.
            side = 7
            outline = [(-long / 2 + long * i / side, -wide / 2 + r.uniform(0.0, 0.016)) for i in range(side + 1)]
            teeth = 5
            outline += [(long / 2 + (r.uniform(0.03, 0.09) if i % 2 else r.uniform(-0.03, 0.01)), -wide / 2 + wide * (i + 0.5) / teeth) for i in range(teeth)]
            outline += [(long / 2 - long * i / side, wide / 2 - r.uniform(0.0, 0.016)) for i in range(side + 1)]
            outline += [(-long / 2 - (r.uniform(0.03, 0.09) if i % 2 else r.uniform(-0.03, 0.01)), wide / 2 - wide * (i + 0.5) / teeth) for i in range(teeth)]
            lift = thick * 0.5 + (0.0 if k < 2 else 0.028 * (k - 1))
            with p.at((r.uniform(-0.15, 0.15), lift, r.uniform(-0.14, 0.14)), yaw=r.uniform(0, 360), pitch=0 if k < 2 else r.uniform(-4, 4), roll=0 if k < 2 else r.uniform(-6, 6)):
                p.prism("Wood", outline, "y", -thick / 2, thick / 2, 0.003, tint=black)
        for k in range(46):
            a, d = r.uniform(0, 2 * math.pi), abs(r.gauss(0, 0.26))
            grey = r.random() < 0.35
            shard(p, "Rubble" if grey else "Wood", (math.cos(a) * d, 0.003, math.sin(a) * d), r.uniform(0.008, 0.034), r.uniform(0.008, 0.02), (0.4, 0.39, 0.38) if grey else black)
        made.append(p)
    return made


def fallen():
    # What came down off a ceiling: broken board and plaster, the big pieces on the small.
    made = []
    for which in range(2):
        p = Prop("scene_fallen_%s" % "ab"[which], 330 + which)
        r = p.rng
        for k in range(34):
            a, d = r.uniform(0, 2 * math.pi), abs(r.gauss(0, 0.3))
            shard(p, "Rubble", (math.cos(a) * d, 0.002, math.sin(a) * d), r.uniform(0.012, 0.05), r.uniform(0.01, 0.03), (1.25, 1.22, 1.16))
        for k in range(6 if which == 0 else 4):
            shard(p, "Porcelain", (r.gauss(0, 0.2), 0.02 + 0.014 * k, r.gauss(0, 0.18)), r.uniform(0.11, 0.2), 0.016, (0.92, 0.9, 0.85), 9.0)
        made.append(p)
    return made


def bag(p, at, yaw, tint):
    """A holdall, full, its straps fallen over it."""
    with p.at(at, yaw=yaw):
        p.cushion("Fabric", (0, 0.15, 0), (0.58, 0.3, 0.28), k=3.6, cuts=7, pinch=0.05, wrinkle=0.02, seed=yaw * 0.1 + 2, tint=tint)
        p.tube("DarkPlastic", [(-0.2, 0.294, 0.0), (0.2, 0.296, 0.0)], 0.005, 6)
        for s in (-1, 1):
            p.tube("DarkPlastic", [(-0.13, 0.1, s * 0.142), (-0.12, 0.26, s * 0.12), (-0.07, 0.33, s * 0.07), (0.07, 0.33, s * 0.05), (0.12, 0.26, s * 0.12), (0.13, 0.1, s * 0.142)], 0.011, 6, bend=0.05, flat=0.5)


export([barricade, sealed_door, camp, lamp, hurt, spill, luggage, charred, fallen], "scenes")
