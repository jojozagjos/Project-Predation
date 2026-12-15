"""What was left behind in a building nobody looks after now (Game/World/FacilityCondition.cpp, Scenes)"""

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
    """What there was in the room, dragged across its doorway: the wall at z 0.6."""
    p = Prop("scene_barricade", 300)
    with p.at((-0.08, 0.36, 0.5), pitch=90):  # A desk on its side, its legs into the room
        desk(p)
    with p.at((-0.05, 0.955, 0.25), pitch=3.5, yaw=2, roll=90):
        filing_cabinet(p, w=0.45, h=1.32, d=0.6)
    for k, (x, y, yaw) in enumerate(((-0.42, 0.205, 4), (0.24, 0.205, -5), (-0.1, 0.4, 2))):
        p.cushion("Fabric", (x, y, 0.16), (0.62, 0.21, 0.4), k=3.6, cuts=6, pinch=0.2, wrinkle=0.03, yaw=yaw, seed=k * 3.1, tint=(1.4, 1.2, 0.85))
    # Boards braced against it
    for x, lean, long in ((-0.4, 31, 1.22), (0.36, 33, 1.26)):
        with p.at((x, 0.02, -0.72), pitch=lean):
            p.box("Wood", (-0.07, 0.0, -0.016), (0.07, long, 0.016), 0.004)
    return [p]

def camp():
    # A bedroll, slept in, a blanket thrown back off it
    a = Prop("scene_bedroll", 302)
    mattress(a, 0.68, -0.95, 0.95, 0.004, 0.06, 5.0)
    blanket(a, 0.68, -0.97, 0.42, 0.062, 0.05, 2.4, tint=OLIVE, thrown=True)
    a.cushion("Fabric", (0.02, 0.12, 0.74), (0.46, 0.15, 0.3), k=3.2, cuts=6, pinch=0.4, wrinkle=0.03, yaw=8, seed=8.0, tint=NAVY)

    b = Prop("scene_stove", 303)
    # A little stove on its bottle, a pan on it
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
    # A battery lamp stood on a box, gone out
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
    # A stretcher on the floor, its blanket pulled aside
    a = Prop("scene_stretcher", 305)
    for s in (-1, 1):
        a.tube("Steel", [(s * 0.26, 0.11, -1.1), (s * 0.26, 0.11, 1.1)], 0.016, 10)
        for z in (-1, 1):
            a.cyl("DarkPlastic", (s * 0.26, 0.11, z * 1.02), 0.02, 0.17, "z", 10, bevel=0.004)
            a.tube("Steel", [(s * 0.26, 0.11, z * 0.7), (s * 0.25, 0.012, z * 0.7), (s * 0.25, 0.012, z * 0.58), (s * 0.26, 0.11, z * 0.58)], 0.01, 8, bend=0.03)
    # Canvas, sewn round both poles, slack between them
    def canvas(x, z):
        return 0.128 - 0.042 * max(0.0, 1.0 - (x / 0.26) ** 2) * (0.55 + 0.45 * math.cos(z * math.pi / 1.9))

    def sewn(u, v):
        z, along = 0.9 - 1.8 * v, (u - 0.5) * 2
        if abs(along) < 0.8:
            return (along / 0.8 * 0.26, canvas(along / 0.8 * 0.26, z), z)
        turn = (abs(along) - 0.8) / 0.2 * math.pi * 1.1
        return (math.copysign(0.26 + 0.018 * math.sin(turn), along), 0.11 + 0.018 * math.cos(turn), z)
    a.sheet("Fabric", 30, 24, sewn, thick=0.003, tint=ORANGE)

    def stain(u, v):
        round_, far = u * 2 * math.pi, v * (1 + 0.45 * noise.noise(Vector((math.cos(u * 2 * math.pi) * 1.6, math.sin(u * 2 * math.pi) * 1.6, 3.0))))
        x, z = 0.04 + math.cos(round_) * far * 0.13, 0.42 + math.sin(round_) * far * 0.2
        return (x, canvas(x, z) + 0.005, z)
    a.sheet("Fabric", 30, 5, stain, thick=0.002, tint=BLOOD)

    # Its blanket over the foot of it, one side fallen to the floor
    def blanket_at(u, v):
        s, z = u * 0.82, -0.93 + 0.78 * v + 0.05 * math.sin(u * 5)
        ridge = 0.016 * (1 + noise.noise(Vector((u * 5.0, v * 3.2, 1.0))))
        if s < 0.46:
            x = -0.2 + s
            return (x, max(canvas(x, z), 0.0) + 0.012 + ridge, z)
        if s < 0.51:
            turn = (s - 0.46) / 0.05 * math.pi / 2
            return (0.26 + (0.034 + ridge) * math.sin(turn), 0.11 + (0.034 + ridge) * math.cos(turn), z)
        if s < 0.61:
            return (0.294 + ridge + (s - 0.51) * 0.2, 0.11 - (s - 0.51) * 0.95, z)
        return (0.314 + ridge + (s - 0.61), 0.013 + ridge * 0.6, z)
    a.sheet("Fabric", 34, 24, blanket_at, thick=0.008, tint=OLIVE)
    for x in (-0.26, 0.26):
        a.box("Steel", (x - 0.022, 0.09, 0.93), (x + 0.022, 0.132, 0.96), 0.004)

    b = Prop("scene_drip", 306)
    for k in range(5):
        an = 2 * math.pi * k / 5
        b.tube("DarkSteel", [(0, 0.1, 0), (0.24 * math.cos(an), 0.06, 0.24 * math.sin(an))], 0.011, 8)
        b.cyl("DarkPlastic", (0.24 * math.cos(an), 0.03, 0.24 * math.sin(an)), 0.03, 0.03, "x", 10, bevel=0.004)
    b.cyl("Steel", (0, 1.0, 0), 0.011, 1.8, seg=12)
    b.tube("Steel", [(-0.13, 1.93, 0), (-0.13, 1.89, 0), (0.13, 1.89, 0), (0.13, 1.93, 0)], 0.006, 8, bend=0.02)
    b.tube("Steel", [(-0.12, 1.84, 0), (-0.12, 1.892, 0)], 0.003, 6)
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
    p = Prop("scene_spill", 308)
    r = p.rng
    for k in range(34):
        x, z = r.gauss(0, 0.28), r.gauss(0, 0.22)
        s = r.uniform(0.012, 0.05)
        with p.at((x, 0.003 + (k % 5) * 0.0015, z), yaw=r.uniform(0, 360), pitch=r.uniform(-14, 14)):
            p.prism("Porcelain" if k % 4 == 0 else "Glass", [(-s, -s * 0.5), (s * 0.8, -s * 0.7), (s * 0.3, s * 0.9)], "y", 0.0, 0.0035, 0.0, tint=(1, 1, 1) if k % 4 == 0 else (4, 5, 5.4))
    with p.at((0.3, 0.045, -0.12), yaw=35, roll=90):  # The one that did not break
        p.lathe("Porcelain", [(0.0, -0.08), (0.045, -0.08), (0.045, -0.02), (0.018, 0.04), (0.018, 0.08), (0.013, 0.08), (0.013, 0.04)], seg=20)
    with p.at((-0.36, 0.012, 0.2), yaw=-25):
        p.box("DarkPlastic", (-0.16, -0.012, -0.11), (0.16, 0.004, 0.11), 0.004)
        p.card("page_log", (0.0, 0.004, 0.0), 0.15, 0.21, yaw=90, flat=True)
        p.box("Steel", (-0.152, 0.004, -0.03), (-0.122, 0.014, 0.03), 0.003)
    return [p]

def luggage():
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
    # What burnt on a floor
    made = []
    for which in range(2):
        p = Prop("scene_charred_%s" % "ab"[which], 320 + which)
        r = p.rng
        black = (0.03, 0.029, 0.03)
        for k in range(6 if which == 0 else 5):
            long, wide, thick = r.uniform(0.3, 0.72), r.uniform(0.07, 0.13), r.uniform(0.022, 0.04)
            # A board burnt through at both ends
            side = 7
            outline = [(-long / 2 + long * i / side, -wide / 2 + r.uniform(0.0, 0.016)) for i in range(side + 1)]
            teeth = 5
            outline += [(long / 2 + (r.uniform(0.03, 0.09) if i % 2 else r.uniform(-0.03, 0.01)), -wide / 2 + wide * (i + 0.5) / teeth) for i in range(teeth)]
            outline += [(long / 2 - long * i / side, wide / 2 - r.uniform(0.0, 0.016)) for i in range(side + 1)]
            outline += [(-long / 2 - (r.uniform(0.03, 0.09) if i % 2 else r.uniform(-0.03, 0.01)), wide / 2 - wide * (i + 0.5) / teeth) for i in range(teeth)]
            lift = thick * 0.5 + (0.0 if k < 2 else 0.019 * (k - 1))
            with p.at((r.uniform(-0.15, 0.15), lift, r.uniform(-0.14, 0.14)), yaw=r.uniform(0, 360), pitch=0 if k < 2 else r.uniform(-4, 4), roll=0 if k < 2 else r.uniform(-6, 6)):
                p.prism("Wood", outline, "y", -thick / 2, thick / 2, 0.003, tint=black)
        for k in range(46):
            a, d = r.uniform(0, 2 * math.pi), abs(r.gauss(0, 0.26))
            grey = r.random() < 0.35
            shard(p, "Rubble" if grey else "Wood", (math.cos(a) * d, 0.003, math.sin(a) * d), r.uniform(0.008, 0.034), r.uniform(0.008, 0.02), (0.4, 0.39, 0.38) if grey else black)
        made.append(p)
    return made

def fallen():
    # What came down off a ceiling
    made = []
    for which in range(2):
        p = Prop("scene_fallen_%s" % "ab"[which], 330 + which)
        r = p.rng
        for k in range(34):
            a, d = r.uniform(0, 2 * math.pi), abs(r.gauss(0, 0.3))
            shard(p, "Rubble", (math.cos(a) * d, 0.002, math.sin(a) * d), r.uniform(0.012, 0.05), r.uniform(0.01, 0.03), (1.25, 1.22, 1.16))
        for k in range(6 if which == 0 else 4):
            shard(p, "Porcelain", (r.gauss(0, 0.26), 0.004 + 0.006 * k, r.gauss(0, 0.24)), r.uniform(0.11, 0.2), 0.016, (0.92, 0.9, 0.85), 4.0)
        made.append(p)
    return made

def bag(p, at, yaw, tint):
    """A holdall, full, its straps fallen over it."""
    with p.at(at, yaw=yaw):
        p.cushion("Fabric", (0, 0.15, 0), (0.58, 0.3, 0.28), k=3.6, cuts=7, pinch=0.05, wrinkle=0.02, seed=yaw * 0.1 + 2, tint=tint)
        p.tube("DarkPlastic", [(-0.2, 0.294, 0.0), (0.2, 0.296, 0.0)], 0.005, 6)
        for s in (-1, 1):
            p.tube("DarkPlastic", [(-0.13, 0.1, s * 0.142), (-0.12, 0.26, s * 0.12), (-0.07, 0.33, s * 0.07), (0.07, 0.33, s * 0.05), (0.12, 0.26, s * 0.12), (0.13, 0.1, s * 0.142)], 0.011, 6, bend=0.05, flat=0.5)

export([barricade, camp, lamp, hurt, spill, luggage, charred, fallen], "scenes")
