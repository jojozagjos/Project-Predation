"""The pieces a space station's outside is put together from: blender --background --python stations.py -- out.glb out.blend"""

import math
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from proplib import Prop, export  # noqa: E402

CELL = 3.0
STOREY = 3.6
SKIN = 0.8   # how far a hull stands out from the rooms in it
UNDER = -1.2  # its underside, below the floor
SINK = 0.16  # how deep what is bolted to a face goes into it
END = 0.07   # how far the dark inside of a thing stops short of what closes its end

HULL = [(0.135, 0.139, 0.143), (0.12, 0.124, 0.13), (0.15, 0.15, 0.146), (0.128, 0.132, 0.14)]
PALE = (0.205, 0.2, 0.187)
DARK = (0.06, 0.063, 0.068)
RUST = (0.2, 0.1, 0.05)
AMBER = (0.75, 0.38, 0.06)
GREY = (0.17, 0.174, 0.18)

# Everything on a face is drawn lying in x and y, out of it along z

def hull(rng):
    roll = rng.random()
    return PALE if roll < 0.05 else RUST if roll < 0.065 else rng.choice(HULL)

def louvre(p, x0, y0, x1, y1, z):
    p.box("DarkSteel", (x0, y0, z - SINK), (x1, y1, z + 0.05), 0.0)
    n = max(3, int((y1 - y0) / 0.16))
    for k in range(n):
        y = y0 + (k + 0.5) * (y1 - y0) / n
        p.box("Enamel", (x0 + 0.05, y - 0.045, z), (x1 - 0.05, y + 0.02, z + 0.1), 0.0, tint=DARK)

def fitting(p, rng, x, y, w, h, z):
    """One thing bolted to a hull, w by h about x, y."""
    kind = rng.random()
    x0, x1, y0, y1 = x - w / 2, x + w / 2, y - h / 2, y + h / 2
    out = rng.uniform(0.12, 0.4)
    if kind < 0.3:
        p.box("Enamel", (x0, y0, z - SINK), (x1, y1, z + out), 0.03, tint=hull(rng))
        if w > 0.7 and h > 0.5:
            p.box("DarkSteel", (x0 + w * 0.18, y0 + h * 0.2, z + out - 0.02), (x1 - w * 0.18, y1 - h * 0.2, z + out + 0.05), 0.0)
    elif kind < 0.5:
        louvre(p, x0, y0, x1, y1, z)
    elif kind < 0.65:
        r = min(w, h) * 0.38
        p.cyl("Enamel", (x, y, z + 0.035), r * 1.2, 0.39, "z", 14, bevel=0.03, tint=hull(rng))
        p.cyl("DarkSteel", (x, y, z + 0.2), r * 0.8, 0.2, "z", 14)
    elif kind < 0.85:
        n = max(2, int(h / 0.24))
        for k in range(n):
            yy = y0 + (k + 0.5) * h / n
            p.cyl("Steel" if k % 3 == 1 else "DarkSteel", (x, yy, z + 0.1), 0.07, w, "x", 8)
        for s in (-1, 1):
            p.box("Enamel", (x + s * w * 0.32 - 0.05, y0, z - SINK), (x + s * w * 0.32 + 0.05, y1, z + 0.2), 0.0, tint=DARK)
    else:
        for s in range(3):
            xx = x0 + (s + 0.5) * w / 3
            p.box("Enamel", (xx - w * 0.13, y0, z - SINK), (xx + w * 0.13, y1, z + out * rng.uniform(0.5, 1.0)), 0.02, tint=hull(rng))

def crowd(p, rng, w, y0, y1, z=0.0, size=1.1):
    """A dark band crowded with fittings."""
    p.box("Enamel", (-w / 2, y0, z - 0.25), (w / 2, y1, z), 0.0, tint=DARK)
    h = y1 - y0
    rows = max(1, int(round(h / size)))
    for r in range(rows):
        x = -w / 2 + 0.05
        while x < w / 2 - 0.3:
            wide = min(rng.uniform(0.5, 1.9) * size, w / 2 - 0.05 - x)
            if wide > 0.25 and rng.random() < 0.86:
                fitting(p, rng, x + wide / 2, y0 + (r + 0.5) * h / rows, wide - 0.08, h / rows - 0.1, z)
            x += wide

def plates(p, rng, w, y0, y1, step=2.6, split=1.8, bare=0.05, z=0.0):
    """A stretch of hull in plates, seams between them, a few with something on them."""
    rows = max(1, int(round((y1 - y0) / split)))
    ys = [y0 + (y1 - y0) * (k + (rng.uniform(-0.18, 0.18) if 0 < k < rows else 0)) / rows for k in range(rows + 1)]
    for a, b in zip(ys, ys[1:]):
        n = max(1, int(round(w / step)))
        xs = [-w / 2 + w * (k + (rng.uniform(-0.28, 0.28) if 0 < k < n else 0)) / n for k in range(n + 1)]
        for c, d in zip(xs, xs[1:]):
            if rng.random() < bare:
                fitting(p, rng, (c + d) / 2, (a + b) / 2, (d - c) * 0.8, (b - a) * 0.8, z)
                continue
            proud = rng.choice((0.05, 0.07, 0.07, 0.11))
            p.box("Enamel", (c + 0.03, a + 0.03, z - SINK), (d - 0.03, b - 0.03, z + proud), 0.02, tint=hull(rng))
            roll = rng.random()
            if roll < 0.12 and d - c > 1.4 and b - a > 1.0:
                fitting(p, rng, (c + d) / 2 + rng.uniform(-0.3, 0.3), (a + b) / 2, rng.uniform(0.5, 1.0), rng.uniform(0.4, 0.8), z + proud)

def windows(p, rng, w, y, high=0.46, wide=0.78, apart=1.2, lit=0.45, z=0.07):
    """A row of small windows in one long frame."""
    n = max(1, int((w - 0.8) / apart))
    long = n * apart
    p.box("Enamel", (-long / 2 - 0.2, y - high / 2 - 0.2, z - 0.24), (long / 2 + 0.2, y + high / 2 + 0.2, z + 0.08), 0.04, tint=DARK)
    for k in range(n):
        x = (k + 0.5) * apart - long / 2
        p.box("Lit" if rng.random() < lit else "Glazing", (x - wide / 2, y - high / 2, z), (x + wide / 2, y + high / 2, z + 0.1), 0.0)
        for s in (-1, 1):
            p.box("Enamel", (x + s * (wide / 2 + 0.05) - 0.05, y - high / 2 - 0.08, z), (x + s * (wide / 2 + 0.05) + 0.05, y + high / 2 + 0.08, z + 0.2), 0.0, tint=GREY)
        p.box("Enamel", (x - wide / 2 - 0.1, y + high / 2, z), (x + wide / 2 + 0.1, y + high / 2 + 0.1, z + 0.26), 0.0, tint=GREY)

def lamp(p, at, tint=None):
    """A small red lamp on a stub."""
    x, y, z = at
    p.cyl("DarkSteel", (x, y - 0.02, z), 0.12, 0.3, "y", 8)
    p.cyl("Beacon", (x, y + 0.2, z), 0.11, 0.2, "y", 8)

SIDES = {"front": (0, 1), "back": (180, 1), "right": (90, 0), "left": (-90, 0)}

def on(p, side, hx, hz):
    """The face of a block hx by hz about the origin, and how wide it is."""
    yaw, along_x = SIDES[side]
    out = hz if along_x else hx
    a = math.radians(yaw)
    return p.at((math.sin(a) * out, 0, math.cos(a) * out), yaw=yaw), 2 * (hx if along_x else hz)

def grow(shape, d):
    """A convex outline, counterclockwise, with every edge moved out by d."""
    n = len(shape)
    lines = []
    for i in range(n):
        (x0, y0), (x1, y1) = shape[i], shape[(i + 1) % n]
        long = math.hypot(x1 - x0, y1 - y0)
        nx, ny = (y1 - y0) / long, -(x1 - x0) / long
        lines.append((nx, ny, nx * x0 + ny * y0 + d))
    out = []
    for i in range(n):
        a, b = lines[i - 1], lines[i]
        det = a[0] * b[1] - a[1] * b[0]
        out.append(((a[2] * b[1] - a[1] * b[2]) / det, (a[0] * b[2] - a[2] * b[0]) / det))
    return out

def edges(shape):
    """Each edge of an outline: its middle, the way out of it in degrees, and how long it is."""
    for (x0, y0), (x1, y1) in zip(shape, shape[1:] + shape[:1]):
        yield (x0 + x1) / 2, (y0 + y1) / 2, math.degrees(math.atan2(-(x1 - x0), y1 - y0)), math.hypot(x1 - x0, y1 - y0)

def facing(p, x, y, z, way):
    """Lying on a face along z whose way out is `way` round from x: x along it, y up it, z out of it."""
    way = (way + 180) % 360 - 180
    left = abs(way) > 91
    outer = p.at((x, y, z), roll=way + (180 if way < 0 else -180) if left else way)
    inner = p.at(yaw=-90 if left else 90)

    class Both:
        def __enter__(self):
            outer.__enter__()
            inner.__enter__()

        def __exit__(self, *_):
            inner.__exit__()
            outer.__exit__()

    return Both()

def body(floors, hx):
    """The section of a hull round `floors` storeys: cut at the shoulders and under the floor."""
    top = floors * STOREY + 1.6
    return [(hx - 2.4, -2.4), (hx, -0.3), (hx, floors * STOREY - 0.5), (hx - 2.6, top), (-hx + 2.6, top), (-hx, floors * STOREY - 0.5), (-hx, -0.3), (-hx + 2.4, -2.4)]

def ribbed(p, rng, shape, z0, z1, bays, floors=0, lit=0.45, windowed=0.6, heavy=2, busy=0.35, size=1.0):
    """A hull along z in bays, a rib between each: plates on its faces, windows where its sides stand up, plant on its slopes."""
    p.prism("Enamel", grow(shape, -0.12), "z", z0 + END, z1 - END, 0.0, tint=DARK)
    long = (z1 - z0) / bays
    for k in range(bays + 1):
        z = z0 + k * long
        big = k in (0, bays) or k % heavy == 0
        t = 0.34 if big else 0.16
        a, b = max(z - t, z0), min(z + t, z1)
        p.prism("Enamel", grow(shape, 0.34 if big else 0.2), "z", a, b, 0.06, tint=GREY if big else DARK)
    for x, y, way, w in edges(shape):
        upright = abs(abs((way + 180) % 360 - 180) - 90) > 60
        for k in range(bays):
            z = z0 + (k + 0.5) * long
            room = long - 0.6
            with facing(p, x, y, z, way):
                if upright and floors:
                    foot = -y
                    for f in range(floors):
                        a = foot + f * STOREY
                        lo = max(a + 0.05, -w / 2 + 0.05)
                        hi = min(a + STOREY - 0.05, w / 2 - 0.05)
                        plates(p, rng, room, lo, a + 1.35, split=1.3, bare=0.12)
                        if rng.random() < windowed:
                            windows(p, rng, room * rng.choice((1.0, 0.8, 0.5)), a + 1.85, lit=lit)
                        else:
                            crowd(p, rng, room, a + 1.4, a + 2.3, 0.0, size=0.9)
                        plates(p, rng, room, a + 2.4, hi, split=1.2, bare=0.05)
                elif rng.random() < busy:
                    crowd(p, rng, room, -w / 2 + 0.1, w / 2 - 0.1, 0.0, size=size)
                else:
                    plates(p, rng, room, -w / 2 + 0.08, w / 2 - 0.08, step=2.4, split=1.5, bare=0.1)

def eight(h, cut, deep=1.0):
    """A square in x and z with its corners cut, counterclockwise from over it as (x, z)."""
    d = h * deep
    return [(-h + cut, -d), (h - cut, -d), (h, -d + cut), (h, d - cut), (h - cut, d), (-h + cut, d), (-h, d - cut), (-h, -d + cut)]

def tier(p, rng, shape, y0, y1, lit=0.45, windowed=0.55, busy=0.4, storey=2.7):
    """One step of a tower standing up from y0: ribs up its corners, a deck round it every so often."""
    p.prism("Enamel", grow(shape, -0.12), "y", y0 + END, y1 - END, 0.0, tint=DARK)
    p.prism("Enamel", grow(shape, 0.4), "y", y0, y0 + 0.35, 0.06, tint=GREY)
    p.prism("Enamel", grow(shape, 0.3), "y", y1 - 0.4, y1, 0.06, tint=GREY)
    rows = max(1, int(round((y1 - y0 - 0.8) / storey)))
    high = (y1 - y0 - 0.8) / rows
    for r in range(1, rows):
        if rng.random() < 0.45:
            y = y0 + 0.4 + r * high
            p.prism("Enamel", grow(shape, 0.24), "y", y - 0.12, y + 0.12, 0.03, tint=DARK)
    for (x0, z0), (x1, z1) in zip(shape, shape[1:] + shape[:1]):
        w = math.hypot(x1 - x0, z1 - z0)
        yaw = math.degrees(math.atan2((z1 - z0) / w, -(x1 - x0) / w))
        p.box("Enamel", (x0 - 0.2, y0, z0 - 0.2), (x0 + 0.2, y1, z0 + 0.2), 0.05, tint=GREY)
        with p.at(((x0 + x1) / 2, 0, (z0 + z1) / 2), yaw=yaw):
            for r in range(rows):
                a = y0 + 0.4 + r * high
                if w < 1.6:
                    plates(p, rng, w - 0.45, a, a + high, split=1.4)
                    continue
                roll = rng.random()
                if roll < busy * 0.5:
                    crowd(p, rng, w - 0.5, a + 0.1, a + high - 0.1, 0.0, size=0.9)
                elif roll < busy * 0.5 + windowed:
                    plates(p, rng, w - 0.5, a, a + high * 0.42, split=1.2)
                    windows(p, rng, w - 0.6, a + high * 0.62, high=0.36, wide=0.6, apart=0.95, lit=lit)
                    plates(p, rng, w - 0.5, a + high * 0.82, a + high, split=1.0, step=1.6)
                else:
                    plates(p, rng, w - 0.5, a, a + high, split=1.4, bare=0.1)

def flat(p, rng, hx, hz, y, up=True, size=1.4, keep=0.75):
    """A roof or an underside, crowded."""
    with p.at((0, y, 0), pitch=-90 if up else 90):
        for r in range(max(1, int(2 * hz / size))):
            v = -hz + (r + 0.5) * size
            x = -hx + 0.1
            while x < hx - 0.4:
                wide = min(rng.uniform(0.8, 2.6), hx - 0.1 - x)
                if rng.random() < keep:
                    fitting(p, rng, x + wide / 2, v, wide - 0.1, size - 0.15, 0.0)
                x += wide

def lattice(p, z0, z1, r0, r1, kind="DarkSteel", bays=None, t=0.09):
    """A square lattice boom along z, r0 to r1 from its middle."""
    n = bays or max(2, int(round((z1 - z0) / (2.2 * max(r0, 0.6)))))
    def at(k):
        s = k / n
        return z0 + (z1 - z0) * s, r0 + (r1 - r0) * s
    for sx in (-1, 1):
        for sy in (-1, 1):
            p.tube(kind, [(sx * r0, sy * r0, z0), (sx * r1, sy * r1, z1)], t, 6)
    for k in range(n + 1):
        z, r = at(k)
        ring = [(-r, -r, z), (r, -r, z), (r, r, z), (-r, r, z)]
        for a, b in zip(ring, ring[1:] + ring[:1]):
            p.tube(kind, [a, b], t * 0.7, 5)
        if k < n:
            z2, q = at(k + 1)
            s = 1 if k % 2 else -1
            for a, b in (((-r * s, -r, z), (q * s, -q, z2)), ((-r * s, r, z), (q * s, q, z2)), ((-r, -r * s, z), (-q, q * s, z2)), ((r, -r * s, z), (q, q * s, z2))):
                p.tube(kind, [a, b], t * 0.6, 5)

# The spine, a corridor two cells wide in it, 12 m of it at a time along z
def octagon(w, y0, y1, cut):
    return [(-w + cut, y0), (w - cut, y0), (w, y0 + cut), (w, y1 - cut), (w - cut, y1), (-w + cut, y1), (-w, y1 - cut), (-w, y0 + cut)]

def spine(name, seed, dressed):
    p = Prop(name, seed)
    rng = random.Random(seed)
    w, y0, y1, half = 3.8, UNDER, 4.4, 6.0
    p.prism("Enamel", octagon(w - 0.1, y0 + 0.1, y1 - 0.1, 1.1), "z", -half + END, half - END, 0.0, tint=DARK)
    # Hoops every cell
    for k in range(5):
        z = -half + k * CELL
        lo, hi = max(z - 0.22, -half), min(z + 0.22, half)
        p.prism("Enamel", octagon(w + 0.28, y0 - 0.22, y1 + 0.22, 1.25), "z", lo, hi, 0.05, tint=GREY if k % 2 == 0 else HULL[1])
    for k in range(4):
        z = -half + (k + 0.5) * CELL
        for s in (-1, 1):
            with p.at((s * (w - 0.1), 0, z), yaw=90 * s):
                plates(p, rng, 2.5, 0.0, 1.0, step=1.5, split=1.0)
                if dressed and k in (1, 2):
                    windows(p, rng, 2.5, 1.75, high=0.7, wide=0.9, apart=1.2)
                else:
                    plates(p, rng, 2.5, 1.0, 2.3, step=2.5, split=1.3, bare=0.3)
                plates(p, rng, 2.5, 2.35, 3.2, step=1.5, split=1.0)
        with p.at((0, y1 - 0.1, z), pitch=-90):
            crowd(p, rng, 4.6, -1.2, 1.2, 0.02, size=0.8) if dressed else plates(p, rng, 5.0, -1.2, 1.2)
        with p.at((0, y0 + 0.1, z), pitch=90):
            crowd(p, rng, 4.8, -1.2, 1.2, 0.02, size=1.2)
    # Pipes along its shoulders, through the hoops
    for s in (-1, 1):
        for k in range(3):
            p.cyl("Steel" if k == 1 else "DarkSteel", (s * (w - 0.42 + k * 0.17 - 0.3), y1 - 0.42 - k * 0.24 + 0.24, 0), 0.12, 2 * (half - END), "z", 10)
        p.cyl("DarkSteel", (s * (w - 0.55), y0 + 0.55, 0), 0.2, 2 * (half - END), "z", 12)
    return p

def truss():
    """A stretch with only a tube through it, in an open frame."""
    p = Prop("st_truss", 431)
    rng = random.Random(431)
    p.prism("Enamel", octagon(2.2, UNDER + 0.3, 3.7, 0.8), "z", -6 + END, 6 - END, 0.0, tint=HULL[1])
    for k in range(9):
        z = -6 + k * 1.5
        p.prism("Enamel", octagon(2.34, UNDER + 0.16, 3.84, 0.86), "z", max(z - 0.09, -6), min(z + 0.09, 6), 0.02, tint=DARK)
    with p.at((0, 1.25, 0)):
        lattice(p, -6, 6, 3.2, 3.2, "Steel", 4, 0.14)
        for z in (-6, 0, 6):
            for sx in (-1, 1):
                for sy in (-1, 1):
                    p.tube("DarkSteel", [(sx * 3.2, sy * 3.2, z * 0.98), (sx * 1.6, sy * 1.6, z * 0.98)], 0.11, 6)
    for s in (-1, 1):
        for k in range(2):
            p.cyl("Enamel", (s * 2.75, 0.4 + k * 1.5, -2.5 + k * 3.0), 0.62, 4.2, "z", 16, bevel=0.2, tint=PALE if k else hull(rng))
            for z in (-1.2, 1.2):
                p.box("DarkSteel", (s * 2.1 - 0.15, 0.3 + k * 1.5, -2.5 + k * 3.0 + z - 0.1), (s * 2.6 + 0.15, 0.5 + k * 1.5, -2.5 + k * 3.0 + z + 0.1), 0.0)
    return p

def cap():
    """What closes the spine's end, facing +z."""
    p = Prop("st_cap", 433)
    rng = random.Random(433)
    for k, (w, z0, z1) in enumerate(((3.9, 0.0, 1.6), (3.3, 1.6, 2.6), (2.4, 2.6, 3.3))):
        p.prism("Enamel", octagon(w, UNDER + k * 0.5, 4.4 - k * 0.5, 1.1 - k * 0.2), "z", z0 - 0.02, z1, 0.08, tint=HULL[k])
    with p.at((0, 1.6, 3.3)):
        p.cyl("DarkSteel", (0, 0, 0.1), 1.5, 0.4, "z", 24, bevel=0.05)
        for k in range(6):
            a = k * math.pi / 3
            p.cyl("Lit" if k % 2 == 0 else "Glazing", (math.cos(a) * 0.9, math.sin(a) * 0.9, 0.3), 0.28, 0.08, "z", 14)
        p.tube("DarkSteel", [(0, 0, 0.2), (0, 0, 5.4)], 0.09, 8)
        p.tube("DarkSteel", [(0.5, 0.4, 0.2), (0.5, 0.4, 3.4)], 0.05, 6)
        with p.at((0, 0, 5.35), pitch=90):
            lamp(p, (0, 0, 0))
    return p

def node():
    """Where the spine is crossed: two storeys, its corners cut."""
    p = Prop("st_node", 439)
    rng = random.Random(439)
    h, top = 8.3, 2 * STOREY + 0.6
    shape = eight(h - 0.3, 2.6)
    p.prism("Enamel", grow(shape, -0.1), "y", -2.4, STOREY + 1.64, 0.0, tint=DARK)
    p.prism("Enamel", grow(shape, 0.3), "y", -1.6, -0.3, 0.1, tint=GREY)
    tier(p, rng, grow(shape, -0.5), STOREY + 1.6, top, windowed=1.0, busy=0.0, storey=3.0)
    for k in range(8):
        a = k * 45
        square = k % 2 == 0
        w = 2 * (h - 0.3 - 2.6) if square else 2.6 * math.sqrt(2)
        out = h - 0.35 if square else (2 * (h - 0.3) - 2.6) / math.sqrt(2)
        r = math.radians(a)
        with p.at((math.sin(r) * out, 0, math.cos(r) * out), yaw=a):
            if square:
                # A heavy frame round each way through it
                for s in (-1, 1):
                    p.prism("Enamel", [(s * 4.2, -0.6), (s * 5.4, -0.6), (s * 5.4, 3.9), (s * 4.2, 4.9)], "z", -0.3, 0.35, 0.08, tint=GREY)
                p.box("Enamel", (-4.4, 4.2, -0.3), (4.4, 5.0, 0.35), 0.08, tint=GREY)
                plates(p, rng, 8.3, -0.2, 4.2)
            else:
                crowd(p, rng, w - 0.3, -0.2, 1.3, 0.02)
                plates(p, rng, w - 0.3, 1.4, 5.0, split=1.8)
    with p.at((0, top, 0), pitch=-90):
        p.cyl("Enamel", (0, 0, 0.35), 5.2, 0.9, "z", 32, bevel=0.1, tint=HULL[1])
        p.cyl("DarkSteel", (0, 0, 0.75), 4.6, 0.3, "z", 32, bevel=0.05)
    flat(p, rng, 4.6, 6.8, top - 0.04, keep=0.4)
    return p

def module(name, seed, cells_x, cells_z, floors):
    """Rooms joined to the spine or a node by their -z face."""
    p = Prop(name, seed)
    rng = random.Random(seed)
    hx, hz = cells_x * CELL / 2 + SKIN, cells_z * CELL / 2 + SKIN
    shape = body(floors, hx)
    ribbed(p, rng, shape, -hz, hz, max(2, cells_z // 2 * 2 if cells_z % 2 == 0 else cells_z), floors)
    # Its far end: a stepped plate, windows in a row across it
    p.prism("Enamel", grow(shape, -0.7), "z", hz - 0.05, hz + 0.5, 0.08, tint=HULL[1])
    p.prism("Enamel", grow(shape, -1.8), "z", hz + 0.45, hz + 0.9, 0.08, tint=HULL[3])
    with p.at((0, 0, hz + 0.9)):
        for f in range(floors):
            a = f * STOREY
            if rng.random() < 0.6:
                windows(p, rng, 2 * hx - 5.0, a + 1.9, z=0.02)
            else:
                crowd(p, rng, 2 * hx - 5.0, a + 1.2, a + 2.5, 0.02)
    # Clamps and a pipe round the step of it
    for x, y, way, w in edges(grow(shape, -1.25)):
        n = max(1, int(w / 1.7))
        with facing(p, x, y, hz + 0.45, way):
            for k in range(n):
                u = (k - (n - 1) / 2) * w / n
                p.box("DarkSteel" if k % 2 else "Enamel", (-0.22, u - 0.3, -0.5), (0.22, u + 0.3, 0.5), 0.04, tint=GREY)
    ring = [(x, y, hz + 0.62) for x, y in grow(shape, -0.95)]
    p.tube("DarkSteel", ring, 0.11, 8, closed=True)
    # The way in from the spine
    p.prism("Enamel", octagon(2.9, -1.0, 3.9, 0.8), "z", -hz - 1.4, -hz + 0.2, 0.05, tint=GREY)
    # Along its roof
    y = floors * STOREY + 1.6
    if cells_x >= 4:
        for s in (-1, 1):
            p.cyl("Enamel", (s * 1.9, y + 0.62, 0), 0.7, hz * 1.3, "z", 20, bevel=0.25, tint=HULL[2])
            for z in (-hz * 0.5, 0, hz * 0.5):
                p.box("DarkSteel", (s * 1.9 - 0.8, y - 0.1, z - 0.12), (s * 1.9 + 0.8, y + 0.7, z + 0.12), 0.0)
    return p

def drum():
    """A round one lying along z, two storeys high inside at its middle."""
    p = Prop("st_drum", 457)
    rng = random.Random(457)
    r, cy, half = 5.3, 2.4, 9.8
    p.cyl("Enamel", (0, cy, 0), r - 0.06, 2 * half, "z", 40, bevel=0.5, tint=HULL[1])
    for k in range(7):
        z = -half + 0.5 + k * (2 * half - 1.0) / 6
        p.cyl("Enamel", (0, cy, z), r + 0.2, 0.42, "z", 40, bevel=0.06, tint=GREY if k in (0, 6) else DARK)
    for k in range(6):
        z = -half + 0.5 + (k + 0.5) * (2 * half - 1.0) / 6
        for j in range(12):
            a = j * 30 + 15
            if k in (0, 5) and j % 2:
                continue
            # Out from the axis: a face turned about z
            with p.at((0, cy, z), roll=-a):
                with p.at((0, r - 0.1, 0), pitch=-90):
                    if j in (2, 3, 8, 9) and 0 < k < 5:
                        p.box("Enamel", (-0.95, -1.2, -0.1), (0.95, 1.2, 0.12), 0.05, tint=DARK)
                        for s in (-1, 1):
                            p.box("Lit" if rng.random() < 0.6 else "Glazing", (-0.55, s * 0.58 - 0.42, 0.05), (0.55, s * 0.58 + 0.42, 0.16), 0.0)
                    elif rng.random() < 0.7:
                        p.box("Enamel", (-1.05, -1.25, -0.12), (1.05, 1.25, rng.choice((0.1, 0.14, 0.2))), 0.04, tint=hull(rng))
                    else:
                        fitting(p, rng, 0, 0, 1.7, 2.0, 0.02)
    # Its far end, domed
    p.lathe("Enamel", [(r - 0.1, 0.0), (r - 0.3, 0.6), (r * 0.72, 1.7), (r * 0.36, 2.3), (0.0, 2.45)], (0, cy, half - 0.05), axis="z", seg=40, tint=HULL[2])
    p.cyl("DarkSteel", (0, cy, half + 2.3), 1.2, 0.5, "z", 24, bevel=0.05)
    p.prism("Enamel", octagon(2.6, -0.8, 3.8, 0.8), "z", -half - 1.4, -half + 0.3, 0.05, tint=GREY)
    # Cradled along its belly
    for s in (-1, 1):
        p.box("Enamel", (s * 2.6 - 0.35, UNDER - 1.9, -half + 1.0), (s * 2.6 + 0.35, -1.9, half - 1.0), 0.08, tint=DARK)
    return p

def skirt(name, seed, hx, hz):
    """Plate over plate, wide and thin, darkest underneath: no way in. Its top at 0."""
    p = Prop(name, seed)
    rng = random.Random(seed)
    layers = [(1.0, 0.0, -0.7), (0.9, -0.65, -1.6), (0.97, -1.55, -2.1), (0.72, -2.05, -3.2), (0.46, -3.1, -4.3)]
    for k, (s, a, b) in enumerate(layers):
        lx, lz = hx * s, hz * s
        shape = [(-lx + 2, -lz), (lx - 2, -lz), (lx, -lz + 2), (lx, lz - 2), (lx - 2, lz), (-lx + 2, lz), (-lx, lz - 2), (-lx, -lz + 2)]
        p.prism("Enamel", shape, "y", b, a, 0.05, tint=[HULL[1], DARK, HULL[3], DARK, (0.11, 0.115, 0.12)][k])
        if k in (1, 3):
            for side in SIDES:
                frame, w = on(p, side, lx, lz)
                with frame:
                    crowd(p, rng, w - 4.6, b + 0.05, a - 0.05, 0.02, size=0.9)
    with p.at((0, -0.02, 0)):
        for side in SIDES:
            frame, w = on(p, side, hx, hz)
            with frame:
                plates(p, rng, w - 4.4, -0.62, -0.04, step=3.4, split=0.6)
                n = int((w - 6) / 6)
                for j in range(n):
                    x = (j - (n - 1) / 2) * 6
                    p.box("Lit" if rng.random() < 0.5 else "Glazing", (x - 0.5, -0.45, 0.0), (x + 0.5, -0.25, 0.12), 0.0)
    flat(p, rng, hx - 2.4, hz - 2.4, -0.02, size=2.2, keep=0.55)
    with p.at((0, -4.3, 0)):
        flat(p, rng, hx * 0.42, hz * 0.42, 0.02, up=False, size=1.6)
    with p.at((0, -3.2, 0)):
        flat(p, rng, hx * 0.68, hz * 0.68, 0.02, up=False, size=2.0, keep=0.7)
    return p

def tower(name, seed, half, heights):
    """Stepped back as it goes up, its steps off centre: no way in. Its foot at 0."""
    p = Prop(name, seed)
    rng = random.Random(seed)
    y, h, x, z = -0.4, half, 0.0, 0.0
    for k, high in enumerate(heights):
        with p.at((x, 0, z)):
            shape = eight(h, h * 0.34, rng.uniform(0.8, 1.0))
            tier(p, rng, shape, y, y + high)
            s = rng.choice((-1, 1))
            for j in range(3):
                p.cyl("Steel" if j == 1 else "DarkSteel", (s * (h + 0.14), y + high / 2, (j - 1) * 0.36), 0.14, high + 0.8, "y", 10)
            flat(p, rng, h * 0.8, h * 0.75, y + high - 0.02, size=0.9, keep=0.5)
        y += high - 0.02
        # A lower one beside the next
        if k + 1 < len(heights):
            with p.at((x - s * h * 0.62, 0, z + h * 0.2)):
                tier(p, rng, eight(h * 0.3, h * 0.08), y, y + heights[k + 1] * rng.uniform(0.35, 0.7))
        h *= rng.uniform(0.58, 0.7)
        x += s * h * 0.25
    with p.at((x, 0, z)):
        for k in range(4):
            px, pz, up = rng.uniform(-0.6, 0.6) * h, rng.uniform(-0.6, 0.6) * h, rng.uniform(2.5, 9.0)
            p.tube("DarkSteel", [(px, y - 0.2, pz), (px, y + up, pz)], 0.06, 6)
            if k == 0:
                lamp(p, (px, y + up, pz))
    return p

def keel(name, seed, half, long, bays, deep):
    """What lies under it all, wide and thin, along z; its top at 0."""
    p = Prop(name, seed)
    rng = random.Random(seed)
    shape = [(half - 3.4, -1.9), (half, -0.75), (half, -0.35), (half - 1.6, 0.0), (-half + 1.6, 0.0), (-half, -0.35), (-half, -0.75), (-half + 3.4, -1.9)]
    ribbed(p, rng, shape, -long / 2, long / 2, bays, busy=0.4, size=1.7)
    # A deeper one hanging from it
    q = half * 0.5
    low = [(q - 1.2, -1.8 - deep), (q, -1.8 - deep * 0.6), (q, -1.8), (-q, -1.8), (-q, -1.8 - deep * 0.6), (-q + 1.2, -1.8 - deep)]
    ribbed(p, rng, low, -long / 2, long / 2, bays, busy=0.7, size=1.5)
    # Lights low along its edge
    for s in (-1, 1):
        for k in range(bays):
            if rng.random() < 0.35:
                z = -long / 2 + (k + 0.5) * long / bays
                p.box("Lit", (s * (half + 0.02) - 0.08, -0.66, z - 0.5), (s * (half + 0.02) + 0.08, -0.5, z + 0.5), 0.0)
    return p

def bridge():
    """A thin way between two towers, 12 m along z."""
    p = Prop("st_bridge", 479)
    rng = random.Random(479)
    p.prism("Enamel", octagon(1.3, 0.0, 2.6, 0.45), "z", -6.0 + END, 6.0 - END, 0.0, tint=HULL[1])
    for k in range(9):
        z = -6 + k * 1.5
        p.prism("Enamel", octagon(1.42, -0.12, 2.72, 0.5), "z", max(z - 0.1, -6), min(z + 0.1, 6), 0.02, tint=DARK)
    for k in range(8):
        for s in (-1, 1):
            p.box("Lit" if rng.random() < 0.4 else "Glazing", (s * 1.3 - 0.05, 1.2, -5.25 + k * 1.5 - 0.35), (s * 1.3 + 0.05, 1.7, -5.25 + k * 1.5 + 0.35), 0.0)
    with p.at((0, -0.55, 0)):
        lattice(p, -6, 6, 0.55, 0.55, "DarkSteel", 8, 0.06)
    return p

def mast(name, seed, long, foot):
    """A lattice mast standing up from 0."""
    p = Prop(name, seed)
    rng = random.Random(seed)
    p.box("Enamel", (-foot - 0.4, -0.3, -foot - 0.4), (foot + 0.4, 0.5, foot + 0.4), 0.08, tint=DARK)
    with p.at((0, 0, 0), pitch=-90):
        lattice(p, 0.3, long, foot, foot * 0.28, "DarkSteel", None, 0.08)
        for k in range(3):
            z = long * (0.35 + 0.2 * k)
            r = foot * (1 - 0.72 * z / long)
            p.box("Enamel", (-r - 0.3, -r - 0.3, z - 0.3), (r + 0.3, r + 0.3, z + 0.3), 0.05, tint=hull(rng))
            p.box("Enamel", (r * 0.2, -0.3, z + 0.2), (r + 0.9, 0.3, z + 1.3), 0.04, tint=hull(rng))
    y = long
    p.box("Enamel", (-0.45, y - 0.2, -0.45), (0.45, y + 0.6, 0.45), 0.05, tint=GREY)
    for k in range(4):
        up = rng.uniform(2.0, 6.0) * long / 18
        x, z = (k % 2 - 0.5) * 0.6, (k // 2 - 0.5) * 0.6
        p.tube("DarkSteel", [(x, y + 0.4, z), (x, y + up, z)], 0.045, 6)
    lamp(p, (0, y + 0.6, 0))
    return p

def arm():
    """A long arm running out along +z and narrowing."""
    p = Prop("st_arm", 491)
    rng = random.Random(491)
    parts = [(0.0, 12.0, 2.6), (12.0, 23.0, 1.9), (23.0, 33.0, 1.2)]
    for k, (a, b, r) in enumerate(parts):
        p.prism("Enamel", octagon(r, -r * 0.7, r * 0.7, r * 0.35), "z", a - 0.3, b, 0.05, tint=HULL[k])
        for j in range(int((b - a) / 2)):
            z = a + 1 + j * 2
            p.prism("Enamel", octagon(r + 0.14, -r * 0.7 - 0.14, r * 0.7 + 0.14, r * 0.38), "z", z - 0.14, z + 0.14, 0.03, tint=GREY if j % 3 == 0 else DARK)
        for s in (-1, 1):
            with p.at((s * r, 0, (a + b) / 2), yaw=90 * s):
                crowd(p, rng, b - a - 1.0, -r * 0.3, r * 0.3, 0.02, size=0.8)
        with p.at((0, r * 0.7, (a + b) / 2), pitch=-90):
            crowd(p, rng, r * 1.1, -(b - a) * 0.45, (b - a) * 0.45, 0.02, size=1.1)
        for s in (-1, 1):
            p.cyl("Steel", (s * r * 0.55, -r * 0.7 - 0.05, (a + b) / 2), 0.14, b - a, "z", 10)
    with p.at((0, 0, 32.8)):
        lattice(p, 0, 9, 0.75, 0.25, "DarkSteel", 7, 0.06)
        with p.at((0, 0, 9), pitch=90):
            p.box("Enamel", (-0.3, -0.2, -0.3), (0.3, 0.1, 0.3), 0.03, tint=GREY)
            lamp(p, (0, 0.1, 0))
    return p

def leaf(name, seed, w, high, thick):
    """One leaf of a hangar's gate, w across and as high, its foot in the middle at 0 and its outside to +z."""
    p = Prop(name, seed)
    h, t = w / 2, thick / 2
    p.box("Enamel", (-h, 0.0, -t + 0.12), (h, high, t - 0.12), 0.02, tint=(0.2, 0.205, 0.21))
    rows = int(round(high / 1.9))
    cols = int(round(w / 2.2))
    for s in (-1, 1):
        z0, z1 = sorted((s * (t - 0.13), s * t))
        # Its frame, and the bars across it
        for x in (-h + 0.14, h - 0.14):
            p.box("Enamel", (x - 0.14, 0.0, z0), (x + 0.14, high, z1), 0.02, tint=GREY)
        for k in range(1, cols):
            x = -h + k * w / cols
            p.box("Enamel", (x - 0.08, 0.31, z0), (x + 0.08, high - 0.2, z1 - s * 0.03), 0.015, tint=(0.11, 0.113, 0.12))
        for k in range(rows + 1):
            y = 0.15 + k * (high - 0.35) / rows
            p.box("Enamel", (-h + 0.29, y - 0.15, z0), (h - 0.29, y + 0.15, z1), 0.02, tint=GREY)
        # Stripes along one of them
        y = 0.15 + (high - 0.35) / rows
        n = int((w - 0.8) / 0.7)
        zs = sorted((s * (t - 0.02), s * (t + 0.012)))
        for k in range(n):
            x = (k + 0.5 - n / 2) * 0.7
            p.prism("Enamel", [(x - 0.3, y - 0.13), (x - 0.02, y - 0.13), (x + 0.24, y + 0.13), (x - 0.04, y + 0.13)], "z", zs[0], zs[1], 0.0, tint=AMBER)
    # What it runs on
    for x in (-h * 0.6, h * 0.6):
        p.box("DarkSteel", (x - 0.35, high - 0.05, -t * 0.6), (x + 0.35, high + 0.16, t * 0.6), 0.03)
    return p

def lock_block(p, rng, back):
    """Across the back of a hangar: a deep wall with the airlock's front flush in it, a control room looking out over that. Its face 3 off `back`."""
    face = back + 3.0
    side = 17.84
    gap = 2.11       # the airlock's own shell is 2.1 either side and 3.3 high (FacilityMap.cpp, Vestibule)
    over = 3.31
    top = 4.8
    dark = (0.1, 0.103, 0.108)
    for s in (-1, 1):
        x0, x1 = sorted((s * gap, s * side))
        p.box("Enamel", (x0, -0.02, back + 0.02), (x1, top, face), 0.0, tint=dark)
    p.box("Enamel", (-gap - 0.02, over, back + 0.02), (gap + 0.02, top - 0.01, face - 0.01), 0.0, tint=dark)
    # The airlock's frame, stood out from the wall: two thick posts and a beam, chamfered inwards
    for s in (-1, 1):
        x0, x1 = sorted((s * (gap - 0.12), s * (gap + 0.86)))
        p.box("Enamel", (x0, 0.0, face - 0.3), (x1, over + 0.75, face + 0.42), 0.07, tint=GREY)
        x0, x1 = sorted((s * (gap + 0.1), s * (gap + 0.62)))
        p.box("DarkSteel", (x0, 0.55, face + 0.36), (x1, over + 0.1, face + 0.47), 0.02)
        for k in range(5):
            y = 0.8 + k * 0.52
            p.box("Enamel", (x0 + 0.06, y, face + 0.4), (x1 - 0.06, y + 0.34, face + 0.52), 0.02, tint=DARK)
        p.box("Enamel", (s * (gap + 0.37) - 0.53, 0.06, face - 0.2), (s * (gap + 0.37) + 0.53, 0.32, face + 0.49), 0.03, tint=AMBER)
        # Clamps over the seam of its shell
        for y in (0.9, 2.0, 3.0):
            x0, x1 = sorted((s * (gap - 0.4), s * (gap - 0.08)))
            p.box("Enamel", (x0, y - 0.13, face + 0.02), (x1, y + 0.13, face + 0.24), 0.03, tint=DARK)
    p.box("Enamel", (-gap - 0.8, over - 0.1, face - 0.28), (gap + 0.8, over + 0.8, face + 0.5), 0.07, tint=GREY)
    p.box("Enamel", (-gap + 0.1, over + 0.02, face + 0.4), (gap - 0.1, over + 0.62, face + 0.56), 0.03, tint=DARK)
    p.box("Lit", (-1.5, over + 0.2, face + 0.5), (1.5, over + 0.42, face + 0.6), 0.0)
    for s in (-1, 1):
        p.box("Beacon", (s * 1.78 - 0.1, over + 0.2, face + 0.52), (s * 1.78 + 0.1, over + 0.42, face + 0.64), 0.0)
    # Either side: plates low down, plant above, pipes up into the floor of the control room
    for s in (-1, 1):
        wide = side - gap - 1.06
        with p.at((s * (gap + 0.96 + wide / 2), 0, face)):
            plates(p, rng, wide, 0.12, 2.3, split=1.1, bare=0.0)
            crowd(p, rng, wide, 2.42, 3.5, 0.02)
            plates(p, rng, wide, 3.62, top - 0.06, split=1.2, bare=0.0)
        for k in range(3):
            x = s * (4.1 + k * 0.42)
            p.tube("Steel" if k == 1 else "DarkSteel", [(x, 0.0, face + 0.34), (x, top - 0.04, face + 0.34)], 0.12, 10)
        for y in (0.7, 2.36, 4.1):
            p.box("Enamel", (s * 4.52 - 0.7, y - 0.09, face + 0.02), (s * 4.52 + 0.7, y + 0.09, face + 0.5), 0.02, tint=DARK)
    # The control room: its front leans out, windows all along it
    half = 11.4
    y0, y1, y2, y3 = top + 0.02, 5.75, 7.5, 8.4
    z0, z1, z2, z3 = face + 0.35, face + 0.72, face + 1.2, face + 0.85
    pale = (0.3, 0.3, 0.29)
    # Under its windows and over them, its ends, and the room behind
    p.prism("Enamel", [(back + 0.03, y0), (z0, y0), (z1, y1), (z1 - 0.16, y1), (z0 - 0.16, y0 + 0.24), (back + 0.03, y0 + 0.24)], "x", -half, half, 0.0, tint=dark)
    p.prism("Enamel", [(back + 0.03, y3), (z3, y3), (z2, y2), (z2 - 0.16, y2), (z3 - 0.2, y3 - 0.22), (back + 0.03, y3 - 0.22)], "x", -half, half, 0.0, tint=dark)
    for s in (-1, 1):
        x0, x1 = sorted((s * half, s * (half - 0.2)))
        p.prism("Enamel", [(back + 0.03, y0 + 0.1), (z0 - 0.05, y0 + 0.1), (z1 - 0.03, y1), (z2 - 0.03, y2), (z3 - 0.05, y3 - 0.1), (back + 0.03, y3 - 0.1)], "x", x0, x1, 0.0, tint=dark)
    p.box("Enamel", (-half + 0.18, y0 + 0.2, back + 0.05), (half - 0.18, y3 - 0.2, back + 0.14), 0.0, tint=pale)
    for k in range(11):
        x = -half + 1.05 + k * 2.08
        p.box("Enamel", (x - 0.98, y0 + 0.36, back + 0.12), (x + 0.98, y0 + 1.3, back + 0.2), 0.02, tint=GREY)
        p.box("Enamel", (x - 0.98, y0 + 1.36, back + 0.12), (x + 0.98, y3 - 0.62, back + 0.18), 0.02, tint=pale)
    # Its lamps, the desk along its windows, the screens and chairs at that
    for x in (-8.4, -4.2, 0.0, 4.2, 8.4):
        p.box("Enamel", (x - 1.25, y3 - 0.3, back + 1.5), (x + 1.25, y3 - 0.2, back + 1.9), 0.02, tint=GREY)
        p.box("Lit", (x - 1.15, y3 - 0.32, back + 1.56), (x + 1.15, y3 - 0.29, back + 1.84), 0.0)
    p.box("Enamel", (-half + 0.6, y1 - 0.2, z1 - 1.0), (half - 0.6, y1 - 0.14, z1 - 0.18), 0.02, tint=(0.09, 0.092, 0.096))
    for k in range(8):
        x = -half + 1.5 + k * 2.83
        p.box("Enamel", (x - 0.55, y0 + 0.24, z1 - 0.92), (x + 0.55, y1 - 0.18, z1 - 0.3), 0.02, tint=GREY)
        for s in (-1, 1):
            p.box("Enamel", (x + s * 0.36 - 0.3, y1 - 0.02, z1 - 0.44), (x + s * 0.36 + 0.3, y1 + 0.36, z1 - 0.38), 0.01, tint=DARK)
            p.box("DarkSteel", (x + s * 0.36 - 0.04, y1 - 0.16, z1 - 0.42), (x + s * 0.36 + 0.04, y1, z1 - 0.38), 0.0)
        if k % 3 != 1:
            p.cyl("DarkSteel", (x, y0 + 0.45, z1 - 1.5), 0.04, 0.42, "y", 8)
            p.box("Enamel", (x - 0.24, y0 + 0.64, z1 - 1.74), (x + 0.24, y0 + 0.74, z1 - 1.26), 0.03, tint=(0.08, 0.085, 0.09))
            p.box("Enamel", (x - 0.22, y0 + 0.66, z1 - 1.8), (x + 0.22, y0 + 1.36, z1 - 1.72), 0.03, tint=(0.08, 0.085, 0.09))
    p.box("Enamel", (-half - 0.16, y3 - 0.06, back + 0.03), (half + 0.16, y3 + 0.16, z3 + 0.2), 0.04, tint=GREY)
    p.box("Enamel", (-half - 0.12, y0 - 0.1, back + 0.03), (half + 0.12, y0 + 0.14, z0 + 0.14), 0.04, tint=GREY)
    lean = math.degrees(math.atan2(z2 - z1, y2 - y1))
    n = 9
    each = (2 * half - 0.5) / n
    rise = math.hypot(z2 - z1, y2 - y1)
    with p.at((0, (y1 + y2) / 2, (z1 + z2) / 2), pitch=lean):
        for k in range(n):
            x = -half + 0.25 + (k + 0.5) * each
            p.box("Glass", (x - each / 2 + 0.1, -rise / 2 + 0.15, 0.02), (x + each / 2 - 0.1, rise / 2 - 0.15, 0.03), 0.0)
        for k in range(n + 1):
            x = -half + 0.25 + k * each
            p.box("Enamel", (x - 0.11, -rise / 2 + 0.02, -0.06), (x + 0.11, rise / 2 - 0.02, 0.2), 0.03, tint=GREY)
        for y in (-rise / 2 + 0.1, rise / 2 - 0.1):
            p.box("Enamel", (-half + 0.1, y - 0.09, -0.06), (half - 0.1, y + 0.09, 0.17), 0.03, tint=GREY)
    # Shades over them, brackets under it
    for k in range(n + 1):
        x = -half + 0.25 + k * each
        if abs(x) > gap + 1.2 and not 3.6 < abs(x) < 5.4:
            p.prism("Enamel", [(face - 0.05, top - 1.0), (face + 0.12, top - 1.0), (z0 + 0.02, top - 0.06), (face - 0.05, top - 0.06)], "x", x - 0.1, x + 0.1, 0.02, tint=GREY)
    # Its roof: a rail, and a cabinet or two
    for s in (-1, 1):
        for k in range(6):
            x = s * (0.6 + k * 2.1)
            p.cyl("DarkSteel", (x, y3 + 0.6, z3 - 0.1), 0.03, 1.0, "y", 8)
    for y in (0.62, 1.08):
        p.cyl("DarkSteel", (0, y3 + y, z3 - 0.1), 0.03, 22.3, "x", 8)
    for x, w in ((-7.5, 1.6), (5.2, 2.2)):
        p.box("Enamel", (x - w / 2, y3 + 0.1, back + 0.4), (x + w / 2, y3 + 1.5, back + 1.8), 0.05, tint=HULL[2])
        with p.at((x, 0, back + 1.8)):
            louvre(p, -w / 2 + 0.2, y3 + 0.4, w / 2 - 0.2, y3 + 1.2, 0.0)

def bay():
    """A station's hangar: 34 across, 14 high and 44 deep, its deck at 0, its mouth to +z 26 across and 11 high and the way in from it at its back."""
    p = Prop("st_bay", 499)
    rng = random.Random(499)
    w, high, half = 17.0, 14.0, 22.0
    shape = [(16.2, -2.6), (19.0, -0.4), (19.0, 10.4), (13.6, 15.8), (-13.6, 15.8), (-19.0, 10.4), (-19.0, -0.4), (-16.2, -2.6)]
    thick = 1.15
    ribs = 8
    step = 2 * half / ribs
    for x, y, way, long in edges(shape):
        with facing(p, x, y, 0, way):
            p.box("Enamel", (-half, -long / 2 + 0.02, -thick), (half, long / 2 - 0.02, -0.1), 0.0, tint=DARK)
        for k in range(ribs):
            with facing(p, x, y, -half + step * (k + 0.5), way):
                if way % 180 == 0:
                    plates(p, rng, step - 0.6, -long / 2 + 0.05, -2.2, split=1.8, bare=0.1)
                    if k % 3 != 0:
                        windows(p, rng, step - 0.6, -1.2)
                    else:
                        crowd(p, rng, step - 0.6, -2.1, -0.3, 0.0)
                    plates(p, rng, step - 0.6, -0.2, long / 2 - 0.05, split=1.9)
                elif long > 20:
                    for s in (-1, 1):
                        with p.at((0, s * long / 4, 0)):
                            plates(p, rng, step - 0.6, -long / 4 + 0.1, long / 4 - 0.1, split=2.4, bare=0.12)
                elif rng.random() < 0.5:
                    crowd(p, rng, step - 0.6, -long / 2 + 0.1, long / 2 - 0.1, 0.0, size=1.3)
                else:
                    plates(p, rng, step - 0.6, -long / 2 + 0.1, long / 2 - 0.1, split=1.8, bare=0.1)
        for k in range(ribs + 1):
            z = -half + k * step
            big = k % 2 == 0
            t, out = (0.36, 0.42) if big else (0.2, 0.24)
            with facing(p, x, y, z, way):
                p.box("Enamel", (-t, -long / 2 - 0.16, -0.4), (t, long / 2 + 0.16, out), 0.05, tint=GREY if big else DARK)
    # Its deck, in plates, and the lines on it
    p.box("DarkSteel", (-w - 1.0, -0.8, -half), (w + 1.0, -0.06, half + 0.6), 0.0)
    for i in range(8):
        for k in range(10):
            x, z = -w + (i + 0.5) * w / 4, -half + (k + 0.5) * 2 * half / 10
            p.box("Enamel", (x - w / 8 + 0.02, -0.3, z - half / 10 + 0.02), (x + w / 8 - 0.02, 0.0, z + half / 10 - 0.02), 0.012, tint=(0.15, 0.153, 0.158) if (i + k) % 3 else (0.17, 0.172, 0.176))
    for s in (-1, 1):
        p.box("Enamel", (s * 6.0 - 0.09, -0.02, -11.0), (s * 6.0 + 0.09, 0.008, half - 0.4), 0.0, tint=AMBER)
        p.box("Enamel", (s * 2.2 - 0.06, -0.02, -half + 3.6), (s * 2.2 + 0.06, 0.008, -11.4), 0.0, tint=(0.6, 0.6, 0.57))
    p.box("Enamel", (-6.09, -0.02, -11.18), (6.09, 0.009, -11.0), 0.0, tint=AMBER)
    # Its back, the way in through it 4.4 wide and 3.4 high
    p.prism("Enamel", grow(shape, -0.1) + [(-2.2, -2.5), (-2.2, 3.4), (2.2, 3.4), (2.2, -2.5)], "z", -half - 1.0, -half + 0.05, 0.0, tint=(0.1, 0.103, 0.108))
    p.box("Enamel", (-2.21, -2.49, -half - 1.0), (2.21, -0.03, -half + 0.04), 0.0, tint=DARK)
    with p.at((0, 0, -half + 0.05)):
        plates(p, rng, 34.0, 8.7, 10.3, split=1.6)
        plates(p, rng, 25.0, 10.4, 13.6, split=1.6)
    lock_block(p, rng, -half)
    # Its walls, frames up them and over
    for s in (-1, 1):
        for k in range(ribs + 1):
            z = min(max(-half + k * step, -half + 0.5), half - 0.5)
            x0, x1 = sorted((s * 18.0, s * (w + 0.05)))
            p.box("Enamel", (x0, 0.0, z - 0.4), (x1, 10.6, z + 0.4), 0.05, tint=GREY)
            p.box("Enamel", (x0 - 0.02, 0.3, z - 0.42), (x1 + 0.02, 0.5, z + 0.42), 0.0, tint=AMBER)
            p.tube("DarkSteel", [(s * 17.4, 10.3, z), (s * 13.2, 14.45, z), (0, 14.45, z)], 0.24, 6)
        for k in range(ribs):
            z = -half + step * (k + 0.5)
            with p.at((s * 17.86, 0, z), yaw=-90 * s):
                p.box("Enamel", (-2.36, 0.0, -0.1), (2.36, 10.7, 0.0), 0.0, tint=(0.13, 0.133, 0.138))
                plates(p, rng, 4.6, 0.1, 2.4, split=1.15, bare=0.0)
                fitting(p, rng, -1.0, 3.6, 2.0, 1.9, 0.0)
                p.box("Lit", (0.5, 2.9, -0.02), (2.0, 3.12, 0.06), 0.0)
                crowd(p, rng, 4.6, 5.0, 6.3, 0.0)
                plates(p, rng, 4.6, 6.4, 10.4, split=2.0)
    # Lamps along under its roof
    for x in (-8.5, 0.0, 8.5):
        for k in range(ribs):
            z = -half + step * (k + 0.5)
            p.box("Enamel", (x - 0.5, 13.75, z - 1.5), (x + 0.5, 14.1, z + 1.5), 0.03, tint=DARK)
            p.box("Lit", (x - 0.38, 13.7, z - 1.38), (x + 0.38, 13.78, z + 1.38), 0.0)
            p.box("DarkSteel", (x - 0.06, 14.05, z - 0.06), (x + 0.06, 14.9, z + 0.06), 0.0)
    # The wall its mouth is in, and what the gate slides away into
    mouth, tall = 13.0, 11.0
    p.prism("Enamel", grow(shape, 0.9) + [(-mouth, -3.4), (-mouth, tall), (mouth, tall), (mouth, -3.4)], "z", half, half + 0.5, 0.0, tint=(0.11, 0.113, 0.12))
    p.prism("Enamel", grow(shape, 0.9) + [(-mouth, -3.4), (-mouth, tall), (mouth, tall), (mouth, -3.4)], "z", half + 2.3, half + 2.9, 0.06, tint=GREY)
    p.box("Enamel", (-mouth - 0.5, -2.9, half - 0.02), (mouth + 0.5, -0.02, half + 2.95), 0.0, tint=(0.15, 0.153, 0.158))
    p.box("Enamel", (-20.2, tall + 0.32, half + 0.45), (20.2, tall + 1.1, half + 2.35), 0.0, tint=DARK)
    for s in (-1, 1):
        x0, x1 = sorted((s * 20.6, s * 19.95))
        p.box("Enamel", (x0, -0.8, half - 0.1), (x1, tall + 1.2, half + 3.0), 0.06, tint=GREY)
        x0, x1 = sorted((s * 20.0, s * mouth))
        p.box("Enamel", (x0, -0.75, half + 0.45), (x1, -0.05, half + 2.35), 0.0, tint=DARK)
        # Its frame, striped, and lamps up it
        x0, x1 = sorted((s * mouth, s * (mouth + 0.6)))
        p.box("Enamel", (x0, 0.0, half + 2.85), (x1, tall + 0.6, half + 3.05), 0.03, tint=AMBER)
        for y in (0.8, 3.4, 6.0, 8.6):
            p.box("Lit", (s * (mouth + 1.5) - 0.18, y, half + 2.88), (s * (mouth + 1.5) + 0.18, y + 1.5, half + 2.96), 0.0)
        x0, x1 = sorted((s * mouth, s * (mouth + 0.45)))
        p.box("Enamel", (x0, 0.0, half - 0.12), (x1, tall + 0.45, half + 0.02), 0.03, tint=AMBER)
    p.box("Enamel", (-mouth, tall, half + 2.85), (mouth, tall + 0.6, half + 3.05), 0.03, tint=AMBER)
    p.box("Enamel", (-mouth, tall, half - 0.12), (mouth, tall + 0.45, half + 0.02), 0.03, tint=AMBER)
    for s in (-1, 1):
        for y in (tall + 1.6,):
            with p.at((s * 9.0, y, half + 3.0), pitch=90):
                p.cyl("DarkSteel", (0, 0.0, 0), 0.55, 0.3, "y", 14)
                p.cyl("Lit", (0, 0.14, 0), 0.42, 0.12, "y", 14)
    return p

def collar():
    """What the ship is met by: out along +z, its way through at 0."""
    p = Prop("st_collar", 503)
    p.prism("Enamel", octagon(2.6, -0.8, 3.8, 0.8), "z", -1.0, 2.4, 0.05, tint=HULL[1])
    for k in range(6):
        z = 2.2 + k * 0.5
        p.prism("DarkPlastic", octagon(2.35 if k % 2 else 2.15, -0.55, 3.55, 0.7), "z", z, z + 0.52, 0.05)
    p.prism("Enamel", octagon(2.7, -0.9, 3.9, 0.85), "z", 5.1, 5.7, 0.06, tint=GREY)
    for s in (-1, 1):
        for y in (-0.3, 3.3):
            p.cyl("Steel", (s * 2.34, y, 3.0), 0.12, 5.0, "z", 12)
            p.cyl("DarkSteel", (s * 2.34, y, 1.4), 0.22, 2.6, "z", 14)
        p.box("Beacon", (s * 2.72 - 0.08, 1.2, 5.25), (s * 2.72 + 0.08, 1.8, 5.55), 0.0)
    return p

def tanks():
    """Tanks in a frame, 12 long: no way in."""
    p = Prop("st_tanks", 509)
    rng = random.Random(509)
    with p.at((0, 0, 0)):
        lattice(p, -6, 6, 3.4, 3.4, "DarkSteel", 3, 0.15)
    for sx in (-1, 1):
        for sy in (-1, 1):
            r, long = 1.55, 10.6
            tint = PALE if (sx, sy) != (1, -1) else RUST
            with p.at((sx * 1.68, sy * 1.68, 0)):
                p.cyl("Enamel", (0, 0, 0), r, long, "z", 28, bevel=0.55, tint=tint)
                for z in (-3.6, 0, 3.6):
                    p.cyl("DarkSteel", (0, 0, z), r + 0.09, 0.28, "z", 28)
                p.box("DarkSteel", (min(0, sx * 1.75), min(0, sy * 1.75), -0.12), (max(0, sx * 1.75), max(0, sy * 1.75), 0.12), 0.0)
    p.cyl("Steel", (0, 0, 0), 0.3, 12.0, "z", 14)
    for z in (-5.9, 5.9):
        p.box("Enamel", (-3.55, -0.3, z - 0.12), (3.55, 0.3, z + 0.12), 0.03, tint=GREY)
        p.box("Enamel", (-0.3, -3.55, z - 0.12), (0.3, 3.55, z + 0.12), 0.03, tint=GREY)
    return p

def radiator():
    """Fins folded out to +z, 15 long."""
    p = Prop("st_radiator", 521)
    p.box("Enamel", (-0.7, -0.7, -0.4), (0.7, 0.7, 1.2), 0.1, tint=GREY)
    p.cyl("Steel", (0, 0, 8.0), 0.2, 15.4, "z", 12)
    for k in range(5):
        z = 2.4 + k * 2.9
        for s in (-1, 1):
            x0, x1 = sorted((s * 0.15, s * 4.2))
            p.box("Enamel", (x0, -0.06, z - 1.3), (x1, 0.06, z + 1.3), 0.02, tint=(0.2, 0.2, 0.21))
            for j in range(8):
                p.box("DarkSteel", (s * (0.6 + j * 0.48) - 0.04, -0.1, z - 1.28), (s * (0.6 + j * 0.48) + 0.04, 0.1, z + 1.28), 0.0)
            for zz in (z - 1.25, z + 1.25):
                p.box("Steel", (x0, -0.12, zz - 0.07), (x1, 0.12, zz + 0.07), 0.0)
    return p

def dish():
    p = Prop("st_dish", 523)
    p.box("Enamel", (-0.9, -0.3, -0.9), (0.9, 0.6, 0.9), 0.1, tint=DARK)
    p.cyl("Enamel", (0, 1.5, 0), 0.4, 2.2, "y", 16, tint=GREY)
    with p.at((0, 2.9, 0), pitch=-38):
        p.box("DarkSteel", (-0.5, -0.5, -0.9), (0.5, 0.5, 0.35), 0.05)
        p.lathe("Enamel", [(0.0, 0.2), (1.2, 0.34), (2.4, 0.8), (3.2, 1.4), (3.26, 1.34), (2.45, 0.7), (1.2, 0.2), (0.0, 0.06)], axis="z", seg=36, tint=PALE)
        for k in range(3):
            a = k * math.tau / 3
            p.tube("DarkSteel", [(math.cos(a) * 2.4, math.sin(a) * 2.4, 0.78), (0, 0, 2.9)], 0.05, 6)
        p.cyl("Enamel", (0, 0, 2.9), 0.25, 0.4, "z", 12, tint=GREY)
    return p

if __name__ == "__main__":
    export([lambda: [spine("st_spine_a", 421, True), spine("st_spine_b", 422, False)], lambda: [truss()], lambda: [cap()], lambda: [node()],
            lambda: [module("st_hab", 443, 4, 6, 2), module("st_hab_low", 444, 4, 5, 1), module("st_hab_tall", 445, 4, 4, 4), module("st_hab_small", 446, 3, 3, 2)],
            lambda: [drum()], lambda: [skirt("st_skirt_a", 461, 15, 21), skirt("st_skirt_b", 463, 11, 13)],
            lambda: [keel("st_keel", 471, 9.0, 12.0, 4, 1.6), keel("st_keel_wide", 472, 13.5, 24.0, 8, 2.6)],
            lambda: [tower("st_tower_a", 465, 5.6, (12.0, 10.0, 8.0, 5.0)), tower("st_tower_b", 466, 4.4, (9.0, 8.0, 5.0)), tower("st_tower_c", 467, 3.2, (8.0, 5.0)), tower("st_tower_d", 468, 2.4, (11.0, 7.0, 4.0))],
            lambda: [bridge()], lambda: [mast("st_mast_a", 487, 18.0, 1.3), mast("st_mast_b", 488, 30.0, 1.7)], lambda: [arm()], lambda: [bay()], lambda: [leaf("st_leaf", 641, 6.7, 11.15, 0.62), leaf("st_leaf_tall", 643, 11.2, 19.2, 0.8)],
            lambda: [collar()], lambda: [tanks()], lambda: [radiator()], lambda: [dish()]], "stations", apart=0.007)
