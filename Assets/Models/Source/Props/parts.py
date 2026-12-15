"""What several of the facilities' props have in common (furniture.py, clutter.py): chairs, screens, papers, cartons, bedding."""

import math

from mathutils import Vector, noise

GREY = (0.55, 0.56, 0.58)
DARK = (0.3, 0.31, 0.33)
BLUE = (0.16, 0.3, 0.5)
GREEN = (0.2, 0.42, 0.3)
RED = (0.75, 0.09, 0.06)
YELLOW = (1.0, 0.72, 0.08)
CREAM = (0.95, 0.9, 0.75)
BLACK = (0.08, 0.08, 0.09)
WHITE = (1.0, 1.0, 1.0)
DOOR = (0.78, 0.83, 0.86)


def along(profile, v):
    """A point a share v of the way along a list of tuples."""
    t = v * (len(profile) - 1)
    i = min(int(t), len(profile) - 2)
    f = t - i
    return [a * (1 - f) + b * f for a, b in zip(profile[i], profile[i + 1])]


def chair(p, at, facing):
    """An office chair: facing +1 looks towards +z."""
    with p.at(at, yaw=0.0 if facing > 0 else 180.0):
        # The seat: a cushion on a shell; the back a curved pad on a spine; arms; a gas column; five spokes on castors.
        p.cushion("DarkPlastic", (0, 0.445, 0.0), (0.46, 0.05, 0.46), k=5, cuts=3)
        p.cushion("Fabric", (0, 0.49, 0.01), (0.49, 0.1, 0.48), k=4.5, cuts=5, sag=0.015)

        def back(u, v, front):
            x = (u - 0.5) * (0.46 - 0.16 * abs(v - 0.4) ** 2)
            edge = min(min(u, 1 - u, v, 1 - v) * 8, 1.0) ** 0.5
            z = -0.25 - 0.1 * v + 0.03 * math.sin(v * math.pi) + 0.56 * x * x
            return (x, 0.6 + v * 0.52, z + (0.035 if front else -0.015) * edge)
        p.sheet("Fabric", 10, 10, lambda u, v: back(u, 1 - v, True))
        p.sheet("DarkPlastic", 8, 8, lambda u, v: back(u, v, False))
        p.tube("DarkPlastic", [(0, 0.43, -0.12), (0, 0.44, -0.27), (0, 0.62, -0.3), (0, 0.85, -0.315)], 0.024, 8, bend=0.07)
        for s in (-1, 1):
            p.tube("DarkPlastic", [(s * 0.17, 0.43, 0.02), (s * 0.285, 0.43, 0.02), (s * 0.285, 0.67, 0.0)], 0.013, 6, bend=0.05)
            p.cushion("DarkPlastic", (s * 0.285, 0.685, 0.02), (0.07, 0.035, 0.26), k=4, cuts=2)
        p.cyl("Steel", (0, 0.31, 0), 0.016, 0.22, seg=10)
        p.cyl("DarkPlastic", (0, 0.2, 0), 0.028, 0.2, seg=12, bevel=0.004)
        for i in range(5):
            a = 2 * math.pi * (i + 0.25) / 5
            c, s = math.cos(a), math.sin(a)
            p.tube("DarkPlastic", [(0, 0.115, 0), (c * 0.15, 0.1, s * 0.15), (c * 0.29, 0.07, s * 0.29)], 0.02, 6, flat=0.7)
            p.cyl("DarkPlastic", (c * 0.29, 0.032, s * 0.29), 0.032, 0.045, axis="x" if i % 2 else "z", seg=10, bevel=0.008)


def display(p, x0, x1, y0, y1, z, rows=7):
    """What is on a screen, seen dark against its glow: a side bar, rows of writing, a chart."""
    w, h = x1 - x0, y1 - y0
    t = 0.0006

    def ink(ax, ay, bx, by):
        p.box("DarkPlastic", (ax, ay, z - t), (bx, by, z), 0)
    ink(x0, y1 - h * 0.1, x1, y1 - h * 0.085)
    ink(x0 + w * 0.24, y0, x0 + w * 0.25, y1 - h * 0.1)
    for i in range(rows):
        y = y1 - h * (0.2 + i * 0.105)
        ink(x0 + w * 0.03, y, x0 + w * (0.1 + 0.1 * p.rng.random()), y + h * 0.035)
        if i < 3:
            ink(x0 + w * 0.3, y, x0 + w * (0.5 + 0.4 * p.rng.random()), y + h * 0.035)
    for i in range(10):
        x = x0 + w * (0.32 + i * 0.064)
        ink(x, y0 + h * 0.08, x + w * 0.04, y0 + h * (0.12 + 0.3 * p.rng.random()))


def monitor(p, at, w=0.58, h=0.34, facing=-1, yaw=0.0):
    with p.at(at, yaw=(0.0 if facing < 0 else 180.0) + yaw):
        p.prism("DarkPlastic", [(-0.11, -0.09), (0.11, -0.09), (0.13, 0.06), (-0.13, 0.06)], "y", 0.0, 0.012, 0.004)
        p.box("DarkPlastic", (-0.03, 0.01, 0.015), (0.03, 0.2, 0.035), 0.006)
        y0, y1 = 0.1, 0.1 + h
        p.box("DarkPlastic", (-w / 2, y0, -0.012), (w / 2, y1, 0.012), 0.005)
        p.box("DarkPlastic", (-w * 0.3, y0 + 0.06, 0.01), (w * 0.3, y1 - 0.05, 0.035), 0.012)
        p.box("Screen", (-w / 2 + 0.01, y0 + 0.022, -0.0135), (w / 2 - 0.01, y1 - 0.01, -0.011), 0)
        display(p, -w / 2 + 0.01, w / 2 - 0.01, y0 + 0.022, y1 - 0.01, -0.0137)


def keyboard(p, at, w=0.42, facing=-1):
    with p.at(at, yaw=0.0 if facing < 0 else 180.0):
        p.prism("DarkPlastic", [(-0.07, 0.0), (-0.07, 0.012), (0.07, 0.024), (0.07, 0.0)], "x", -w / 2, w / 2, 0.004)
        for r in range(5):
            z = 0.052 - r * 0.0255
            y = 0.0185 + z * 0.0857
            x = -w / 2 + 0.012
            for wide in ([1] * 13 if r < 4 else [2, 2, 5, 2, 2]):
                span = (w - 0.024) / 13 * wide
                p.box("DarkPlastic", (x + 0.002, y, z - 0.011), (x + span - 0.002, y + 0.006, z + 0.011), 0)
                x += span


def mouse(p, at):
    p.cushion("DarkPlastic", (at[0], at[1] + 0.012, at[2]), (0.062, 0.036, 0.11), k=3, cuts=2)


def mug(p, at, tint=WHITE, yaw=0.0):
    with p.at(at, yaw=yaw):
        p.lathe("Porcelain", [(0.0, 0.0), (0.034, 0.0), (0.04, 0.006), (0.041, 0.092), (0.0375, 0.094), (0.036, 0.012), (0.0, 0.01)], seg=16, tint=tint)
        p.tube("Porcelain", [(0.038, 0.075, 0), (0.068, 0.07, 0), (0.066, 0.03, 0), (0.038, 0.022, 0)], 0.006, 6, bend=0.02, tint=tint)


def writing(p, w, d, y, lines=7):
    """Lines of writing on a sheet lying flat."""
    for k in range(lines):
        z = -d * 0.36 + k * d * 0.7 / lines
        p.box("DarkPlastic", (-w * 0.38, y, z), (w * (0.1 + 0.28 * p.rng.random()), y + 0.0003, z + 0.004), 0)


def papers(p, at, n=4, yaw=0.0, size=(0.21, 0.297)):
    for i in range(n):
        with p.at((at[0], at[1] + i * 0.0022, at[2]), yaw=yaw + (p.rng.random() - 0.5) * (24 if i == n - 1 else 7)):
            p.box("Paper", (-size[0] / 2, 0.0, -size[1] / 2), (size[0] / 2, 0.0018, size[1] / 2), 0)
            if i == n - 1:
                writing(p, size[0], size[1], 0.0018)


def binder(p, at, tint, high=0.31, wide=0.07, deep=0.25):
    """Standing on its foot, its spine towards -z."""
    x, y, z = at
    p.box("Plastic", (x - wide / 2, y, z), (x + wide / 2, y + high, z + 0.004), 0.001, tint=tint)
    for s in (-1, 1):
        p.box("Plastic", (x + s * wide / 2 - 0.0015, y, z), (x + s * wide / 2 + 0.0015, y + high, z + deep), 0, tint=tint)
    p.box("Paper", (x - wide / 2 + 0.006, y + 0.01, z + 0.02), (x + wide / 2 - 0.006, y + high - 0.015, z + deep - 0.01), 0)
    p.box("Paper", (x - wide * 0.3, y + high * 0.5, z - 0.001), (x + wide * 0.3, y + high * 0.85, z + 0.001), 0)


def drawer_front(p, lo, hi, z, kind="Steel", tint=WHITE, label=True):
    """A drawer's face, towards -z, standing a hair off its carcase; a bar handle on it and a card in its holder."""
    p.box(kind, (lo[0], lo[1], z - 0.014), (hi[0], hi[1], z), 0.004, tint=tint)
    mid, top = (lo[0] + hi[0]) / 2, hi[1]
    p.handle("Steel", (mid - 0.07, top - 0.06, z - 0.014), (mid + 0.07, top - 0.06, z - 0.014), (0, 0, -0.026), 0.0055)
    if label and hi[1] - lo[1] > 0.2:
        p.box("DarkSteel", (mid - 0.045, top - 0.145, z - 0.0165), (mid + 0.045, top - 0.1, z - 0.0135), 0.001)
        p.box("Paper", (mid - 0.04, top - 0.14, z - 0.0172), (mid + 0.04, top - 0.105, z - 0.0164), 0)


def carton(p, lo, hi, tape=True, tint=WHITE):
    """A cardboard carton: its flaps' seam across its top, taped, a label on its front."""
    lo, hi = Vector(lo), Vector(hi)
    p.box("Cardboard", lo, hi, 0.006, tint=tint)
    x, z = (lo.x + hi.x) / 2, (lo.z + hi.z) / 2
    if tape:
        p.box("Plastic", (lo.x - 0.0006, hi.y - 0.06, z - 0.025), (hi.x + 0.0006, hi.y + 0.0006, z + 0.025), 0.0, tint=(0.75, 0.6, 0.36))
    p.box("DarkPlastic", (lo.x + 0.004, hi.y - 0.0005, z - 0.001), (hi.x - 0.004, hi.y + 0.0009, z + 0.001), 0)
    p.box("Paper", (x - 0.05, lo.y + (hi.y - lo.y) * 0.55, lo.z - 0.0008), (x + 0.04, lo.y + (hi.y - lo.y) * 0.8, lo.z + 0.0005), 0)


def swivel_wheel(p, at, r=0.05):
    x, _, z = at
    p.cyl("DarkPlastic", (x, r, z), r, 0.03, axis="x", seg=14, bevel=0.006)
    p.cyl("Steel", (x, r, z), r * 0.45, 0.034, axis="x", seg=10)
    for s in (-1, 1):
        p.box("Steel", (x + s * 0.022 - 0.0025, r - 0.012, z - 0.015), (x + s * 0.022 + 0.0025, r * 2 + 0.014, z + 0.015), 0.001)
    p.box("Steel", (x - 0.026, r * 2 + 0.01, z - 0.02), (x + 0.026, r * 2 + 0.018, z + 0.02), 0.002)


def bottle(p, at, r, h, kind="Porcelain", tint=WHITE, cap=BLUE, neck=0.4):
    p.lathe(kind, [(0.0, 0.0), (r * 0.94, 0.0), (r, r * 0.1), (r, h * 0.62), (r * 0.85, h * 0.72), (r * neck, h * 0.82), (r * neck, h * 0.9), (0.0, h * 0.9)], at, seg=14, tint=tint)
    p.cyl("Plastic", (at[0], at[1] + h * 0.93, at[2]), r * neck * 1.2, h * 0.12, seg=10, tint=cap)


def mattress(p, w, z0, z1, y, high, seed):
    p.cushion("Bedding", (0, y + high / 2, (z0 + z1) / 2), (w, high, z1 - z0), k=14, cuts=7, sag=0.012, wrinkle=0.004, seed=seed)


def pillow(p, at, seed, yaw=0.0, roll=0.0, size=(0.6, 0.15, 0.4)):
    p.cushion("Bedding", at, size, k=3.4, cuts=7, pinch=0.62, wrinkle=0.02, yaw=yaw, pitch=-8, roll=roll, seed=seed)


def blanket(p, w, z0, z1, y, drop, seed, tint=WHITE, thrown=False):
    """Over a mattress from its foot (z0) to its turned-down edge (z1), hanging over its sides in folds. Thrown: left back across it,
    rumpled."""
    half = w / 2

    def lie(u, v):
        s = (u - 0.5) * 2 * (half + drop)
        over = max(0.0, abs(s) - half)
        x = math.copysign(min(abs(s), half + 0.012 + 0.02 * min(over * 6, 1)), s)
        z = z0 - 0.02 + (z1 - z0 + 0.02) * v
        ridge = noise.noise(Vector((x * 1.6 - seed, z * 7.0, 4.2)))
        yy = y + 0.012
        if over > 0:
            yy -= max(0.0, over - 0.02)
            x += math.copysign((0.014 + 0.016 * math.sin(z * 17 + seed * 3)) * min(over * 7, 1.0), s)
        elif thrown:
            yy += 0.07 * abs(noise.noise(Vector((x * 3.1 + seed, z * 4.1, 1.0)))) + 0.03 * abs(ridge) + 0.05 * math.exp(-((v - 0.95) / 0.1) ** 2)
        else:
            yy += 0.012 * noise.noise(Vector((x * 4 + seed, z * 3.2, 0))) + 0.012 * abs(ridge) + 0.004
        if thrown:
            z += 0.22 * (u - 0.5) * v + 0.05 * noise.noise(Vector((u * 5, seed, 2.0))) * v
        return (x, yy, z)
    p.sheet("Fabric", 26, 22, lambda u, v: lie(u, 1 - v), thick=0.012, tint=tint)
    if not thrown:
        # Its top turned down over itself: the sheet under it showing.
        def cuff(u, v):
            x, yy, z = lie(u, 1.0)
            top = abs((u - 0.5) * 2 * (half + drop)) < half
            return (x if top else x + math.copysign(0.016, x), yy + (0.02 if top else 0.004), z - 0.2 * v + 0.012)
        p.sheet("Bedding", 26, 4, cuff, thick=0.008)


def sink(p, x, y, z, w=0.46, d=0.36, deep=0.17):
    """A steel sink let into a top at y: its rim, and the bowl's inside."""
    prof = [(1.06, 0.003), (1.0, 0.004), (0.97, -0.012), (0.94, -deep * 0.75), (0.86, -deep * 0.97), (0.5, -deep), (0.0, -deep - 0.006)]

    def bowl(u, v):
        a = u * 2 * math.pi
        c, s = math.cos(a), math.sin(a)
        r = (abs(c) ** 5 + abs(s) ** 5) ** -0.2
        wide, down = along(prof, v)
        return (x + c * r * wide * w / 2, y + down, z + s * r * wide * d / 2)
    p.sheet("Steel", 32, 6, bowl)
    p.cyl("DarkSteel", (x, y - deep + 0.001, z), 0.025, 0.006, seg=14)


def tap(p, at, high=0.26, reach=0.17):
    x, y, z = at
    p.cyl("Steel", (x, y + 0.012, z), 0.026, 0.024, seg=16, bevel=0.004)
    p.tube("Steel", [(x, y + 0.02, z), (x, y + high, z), (x, y + high, z - reach), (x, y + high - 0.07, z - reach)], 0.011, 10, bend=0.07)
    p.tube("Steel", [(x + 0.02, y + 0.045, z), (x + 0.075, y + 0.07, z - 0.01)], 0.006, 8)


def top_with_hole(p, w, back, y0, y1, hole, tint=WHITE):
    """A worktop with a square hole through it: (x0, z0, x1, z1)."""
    x0, z0, x1, z1 = hole
    p.box("Porcelain", (-w / 2, y0, -back), (w / 2, y1, z0), 0.004, tint=tint)
    p.box("Porcelain", (-w / 2, y0, z1), (w / 2, y1, back), 0.004, tint=tint)
    p.box("Porcelain", (-w / 2, y0, z0 - 0.004), (x0, y1, z1 + 0.004), 0, tint=tint)
    p.box("Porcelain", (x1, y0, z0 - 0.004), (w / 2, y1, z1 + 0.004), 0, tint=tint)


def flange(p, at, r, axis, kind="Paint", bolts=8, tint=WHITE):
    p.cyl(kind, at, r, 0.024, axis, 20, bevel=0.003, tint=tint)
    for k in range(bolts):
        a = 2 * math.pi * k / bolts
        c, s = math.cos(a) * r * 0.82, math.sin(a) * r * 0.82
        off = {"x": (0, c, s), "y": (c, 0, s), "z": (c, s, 0)}[axis]
        p.bolt("Steel", (at[0] + off[0], at[1] + off[1], at[2] + off[2]), axis, r * 0.1, 0.036)


def dial(p, at, r=0.038):
    """A gauge on a face towards -z."""
    x, y, z = at
    p.lathe("DarkSteel", [(0.0, -0.006), (r, -0.006), (r * 1.15, -0.016), (r * 1.28, 0.0)], at, "z", 18)
    p.cyl("Paper", (x, y, z - 0.008), r * 0.95, 0.002, axis="z", seg=18)
    with p.at((x, y, z - 0.0095), roll=p.rng.random() * 200 - 100):
        p.box("DarkPlastic", (-0.0015, -r * 0.1, -0.001), (0.0015, r * 0.75, 0), 0)
