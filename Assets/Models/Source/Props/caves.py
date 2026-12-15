"""The ways out of a building into a cave (Game/World/SiteMap.cpp: BuildCave): the linings of the tunnel through the rock.

  blender --background --factory-startup --python caves.py -- <caves.glb> <caves.blend> [preview.png [model ...]]

The tunnel runs from the building's wall (z 0) out along +z, 2.2 across and 2.6 high; a bay is a metre of it, from z 0 to 1, a set
stands at z 0.
"""

import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import bmesh  # noqa: E402
from mathutils import Vector, noise  # noqa: E402

from proplib import Prop, export  # noqa: E402

OLD_WOOD = (0.5, 0.4, 0.3)
DARK_WOOD = (0.36, 0.28, 0.21)
CONCRETE = (1.15, 1.15, 1.12)
SPRING = 1.46  # where the legs of an arch end and its crown begins


def arch(r, seg=18, foot=0.0, through=None):
    """From one foot up and over to the other: (point, outward) across the tunnel, with a point at the angle `through` either side."""
    pts = [((r, foot), (1.0, 0.0)), ((r, SPRING), (1.0, 0.0))]
    turns = [math.pi * k / seg for k in range(1, seg)]
    if through is not None:
        turns = sorted([a for a in turns if min(abs(a - through), abs(math.pi - a - through)) > 0.03] + [through, math.pi - through])
    for a in turns:
        pts.append(((r * math.cos(a), SPRING + r * math.sin(a)), (math.cos(a), math.sin(a))))
    pts += [((-r, SPRING), (-1.0, 0.0)), ((-r, foot), (-1.0, 0.0))]
    return pts


def sweep(p, kind, path, profile, tint=(1, 1, 1), sharp=35.0, caps=True):
    """A closed profile [(out, along z)] carried round a path across the tunnel."""
    bm = bmesh.new()
    rings = []
    for (x, y), (nx, ny) in path:
        rings.append([bm.verts.new((x + nx * o, y + ny * o, z)) for o, z in profile])
    n = len(profile)
    for a, b in zip(rings, rings[1:]):
        for k in range(n):
            bm.faces.new((a[k], a[(k + 1) % n], b[(k + 1) % n], b[k]))
    if caps:
        bm.faces.new(rings[0])
        bm.faces.new(list(reversed(rings[-1])))
    p.add(kind, bm, tint, sharp)


def log(p, a, b, r, tint, seed):
    """A round timber, not quite straight nor quite round, sawn at its ends."""
    a, b = Vector(a), Vector(b)
    along = (b - a).normalized()
    side = along.cross(Vector((0, 0, 1)) if abs(along.z) < 0.9 else Vector((1, 0, 0))).normalized()
    up = along.cross(side)
    bm = bmesh.new()
    rings = []
    cuts, seg = 10, 14
    for i in range(cuts + 1):
        t = i / cuts
        c = a.lerp(b, t) + side * 0.018 * noise.noise((seed, t * 2.0, 0.0)) + up * 0.018 * noise.noise((seed + 5.0, t * 2.0, 0.0))
        ring = []
        for k in range(seg):
            ang = 2 * math.pi * k / seg
            rr = r * (1.0 + 0.07 * noise.noise((seed + math.cos(ang) * 1.3, math.sin(ang) * 1.3, t * 5.0)))
            ring.append(bm.verts.new(c + (side * math.cos(ang) + up * math.sin(ang)) * rr))
        rings.append(ring)
    for x, y in zip(rings, rings[1:]):
        for k in range(seg):
            bm.faces.new((x[k], x[(k + 1) % seg], y[(k + 1) % seg], y[k]))
    bm.faces.new(rings[0])
    bm.faces.new(list(reversed(rings[-1])))
    p.add("Wood", bm, tint, 45.0)


def plank(p, lo, hi, rng, tint):
    shade = rng.choice((0.85, 1.0, 1.15))
    p.box("Wood", lo, hi, 0.006, 1, tint=tuple(c * shade for c in tint), roll=rng.uniform(-0.5, 0.5))


def timber_set():
    p = Prop("adit_timber_set", 1)
    for s in (-1, 1):
        log(p, (s * 0.97, -0.05, 0), (s * 0.9, 2.3, 0), 0.095, OLD_WOOD, 3.0 + s)
        p.box("Wood", (s * 0.96 - 0.17, -0.02, -0.13), (s * 0.96 + 0.17, 0.045, 0.13), 0.008, tint=DARK_WOOD)
        # The wedges its cap is driven tight with, and the dog that holds it.
        p.prism("Wood", [(s * 1.0, 2.5), (s * 0.78, 2.5), (s * 0.78, 2.56)], "z", -0.07, 0.07, 0.003, tint=OLD_WOOD)
        p.tube("DarkSteel", [(s * 0.9, 2.08, -0.09), (s * 0.9, 2.08, -0.125), (s * 0.8, 2.36, -0.135), (s * 0.8, 2.36, -0.1)], 0.008, 8, bend=0.02)
    log(p, (-1.08, 2.4, 0), (1.08, 2.4, 0), 0.115, OLD_WOOD, 9.0)
    return p


def timber_bay():
    p = Prop("adit_timber_bay", 2)
    for s in (-1, 1):
        y = 0.1
        while y < 2.3:
            h = p.rng.uniform(0.13, 0.2)
            if p.rng.random() < 0.9:
                d = p.rng.uniform(0.0, 0.015)
                plank(p, (s * (1.062 + d), y, -0.02), (s * (1.092 + d), min(y + h, 2.34), 1.02), p.rng, DARK_WOOD)
            y += h + p.rng.uniform(0.006, 0.03)
    x = -1.02
    while x < 0.98:
        w = p.rng.uniform(0.14, 0.2)
        plank(p, (x, 2.512, -0.02), (min(x + w, 1.04), 2.54, 1.02), p.rng, DARK_WOOD)
        x += w + p.rng.uniform(0.004, 0.02)
    # Its floor: boards across on two bearers, worn down the middle.
    for s in (-1, 1):
        p.box("Wood", (s * 0.6 - 0.05, -0.12, 0.0), (s * 0.6 + 0.05, 0.0, 1.0), 0, tint=DARK_WOOD)
    for k in range(5):
        z = k * 0.2
        e = p.rng.uniform(-0.02, 0.02)
        shade = p.rng.choice((0.85, 1.0, 1.15))
        p.box("Wood", (-0.84 + e, 0.0, z + 0.006), (0.84 + e, 0.032, z + 0.194), 0.005, tint=tuple(c * shade for c in OLD_WOOD))
        for s in (-1, 1):
            for d in (0.05, 0.15):
                p.cyl("DarkSteel", (s * 0.6, 0.033, z + d), 0.006, 0.003, "y", 8)
    return p


def steel_set():
    """A colliery arch: an H section bent round, its crown bolted to its legs with plates, on feet."""
    p = Prop("adit_steel_set", 3)
    f, d, w, t = 0.045, 0.1, 0.006, 0.008
    section = [(0.0, -f), (t, -f), (t, -w), (d - t, -w), (d - t, -f), (d, -f), (d, f), (d - t, f), (d - t, w), (t, w), (t, f), (0.0, f)]
    sweep(p, "DarkSteel", arch(0.94, 22), section, (1.5, 1.45, 1.4), 30.0)
    for s in (-1, 1):
        p.box("DarkSteel", (s * 0.99 - 0.1, -0.01, -0.1), (s * 0.99 + 0.1, 0.012, 0.1), 0.003)
        for x in (-0.07, 0.07):
            for z in (-0.07, 0.07):
                p.bolt("Steel", (s * 0.99 + x, 0.018, z), "y", 0.011, 0.014)
        a = math.radians(38)
        for z in (-1, 1):
            c = (s * math.cos(a) * 0.99, SPRING + math.sin(a) * 0.99, z * 0.014)
            with p.at(c, roll=s * math.degrees(a) if s > 0 else math.degrees(-a)):
                p.box("DarkSteel", (-0.034, -0.2, -0.006), (0.034, 0.2, 0.006), 0.002, tint=(1.3, 1.25, 1.2))
                for k in (-0.14, -0.05, 0.05, 0.14):
                    p.bolt("Steel", (0.0, k, z * 0.011), "z", 0.012, 0.014)
    return p


def steel_bay():
    p = Prop("adit_steel_bay", 4)
    # Corrugated sheet behind the arches, its laps and bolts.
    n = 32
    inside, outside = [], []
    for k in range(n + 1):
        z = -0.01 + 1.02 * k / n
        r = 0.011 * math.cos(2 * math.pi * z / 0.125)
        inside.append((r, z))
        outside.append((r + 0.004, z))
    sweep(p, "Steel", arch(1.062, 26), inside + list(reversed(outside)), (0.82, 0.84, 0.85), 60.0)
    for s in (-1, 1):
        for a in (0.0, 48.0):
            for k in range(4):
                z = 0.125 + k * 0.25
                x, y = 1.05 * math.cos(math.radians(a)), SPRING + 1.05 * math.sin(math.radians(a))
                with p.at((s * x, y, z), roll=s * a):
                    p.bolt("DarkSteel", (-s * 0.006, 0.0, 0.0), "x", 0.011, 0.014)
    # A cable tray up one side, and the cables in it.
    for z in (0.15, 0.85):
        p.box("DarkSteel", (-1.05, 1.62, z - 0.015), (-0.77, 1.63, z + 0.015), 0.002)
        p.box("DarkSteel", (-0.78, 1.62, z - 0.015), (-0.77, 1.68, z + 0.015), 0.002)
    for k, r in enumerate((0.018, 0.013, 0.022)):
        p.cyl("DarkPlastic", (-0.81 - k * 0.04, 1.632 + r, 0.5), r, 1.0, "z", 10)
    # Its deck: plate on bearers, in panels, the gap down either side.
    p.box("DarkSteel", (-0.86, -0.08, 0.02), (-0.8, 0.0, 0.98), 0)
    p.box("DarkSteel", (0.8, -0.08, 0.02), (0.86, 0.0, 0.98), 0)
    for s in (-1, 1):
        p.box("Steel", (s * 0.004, 0.0, 0.004), (s * 0.9, 0.018, 0.996), 0.003, tint=(0.62, 0.63, 0.64))
        for x in (0.06, 0.84):
            for z in (0.06, 0.94):
                p.cyl("DarkSteel", (s * x, 0.019, z), 0.011, 0.003, "y", 10)
        for i in range(6):
            for j in range(8):
                with p.at((s * (0.13 + i * 0.13), 0.0185, 0.09 + j * 0.117), yaw=45 if (i + j) % 2 else -45):
                    p.box("Steel", (-0.028, 0.0, -0.005), (0.028, 0.0022, 0.005), 0, tint=(0.75, 0.76, 0.77))
    return p


def concrete_bay():
    p = Prop("adit_concrete_bay", 5)
    path = arch(0.98, 26)
    sweep(p, "Rubble", path, [(0.0, 0.006), (0.0, 0.994), (0.008, 1.0), (0.12, 1.0), (0.12, 0.0), (0.008, 0.0)], CONCRETE, 30.0)
    # The holes its shuttering was tied through, the marks of its boards.
    for s in (-1, 1):
        for y in (0.5, 1.2):
            for z in (0.25, 0.75):
                p.cyl("DarkPlastic", (s * 0.9795, y, z), 0.011, 0.002, "x", 12)
        p.box("Rubble", (s * 0.86, 0.0, 0.0), (s * 0.99, 0.09, 1.0), 0.02, 2, tint=CONCRETE)
    # Two conduits along its shoulder on saddles.
    for k, a in enumerate((38, 44)):
        x, y = 0.955 * math.cos(math.radians(a)), SPRING + 0.955 * math.sin(math.radians(a))
        p.cyl("Steel", (x, y, 0.5), 0.0125, 1.0, "z", 12, tint=(0.9, 0.9, 0.9))
        with p.at((x, y, 0.5), roll=a):
            p.box("DarkSteel", (-0.015, -0.028, -0.012), (0.026, 0.028, 0.012), 0.004)
    # Its floor: a slab, and the drain down one side under its grating.
    p.box("Rubble", (-0.88, -0.2, 0.004), (0.6, 0.022, 0.996), 0.004, tint=(1.0, 1.0, 0.98))
    p.box("Rubble", (0.74, -0.2, 0.004), (0.88, 0.022, 0.996), 0.004, tint=(1.0, 1.0, 0.98))
    p.box("DarkPlastic", (0.6, -0.2, 0.0), (0.74, -0.08, 1.0), 0)
    for k in range(20):
        z = 0.025 + k * 0.05
        p.box("DarkSteel", (0.602, -0.008, z - 0.008), (0.738, 0.016, z + 0.008), 0)
    for x in (0.604, 0.736):
        p.box("DarkSteel", (x - 0.003, -0.012, 0.0), (x + 0.003, 0.019, 1.0), 0)
    return p


def concrete_rib():
    p = Prop("adit_concrete_rib", 6)
    sweep(p, "Rubble", arch(0.86, 26), [(0.02, -0.11), (0.0, -0.09), (0.0, 0.09), (0.02, 0.11), (0.14, 0.11), (0.14, -0.11)], CONCRETE, 30.0)
    return p


def head():
    """The building's end of it: a wall across the tunnel round its doorway (1.2 by 2.2), the doorway's steel surround."""
    p = Prop("adit_head", 7)
    half, high = 0.6, 2.2
    bm = bmesh.new()
    outer = [(x, y) for (x, y), _ in arch(1.12, 26, 0.0, math.atan2(high - SPRING, half))]
    inner = [(half, 0.0)] + [(half, SPRING)] + [None] * (len(outer) - 4) + [(-half, SPRING), (-half, 0.0)]
    for i in range(2, len(outer) - 2):
        x, y = outer[i]
        t = min(half / max(abs(x), 1e-6), (high - SPRING) / max(y - SPRING, 1e-6))
        inner[i] = (x * t, SPRING + (y - SPRING) * t)
    z0, z1 = 0.0, 0.07
    rings = [[bm.verts.new((*o, z1)), bm.verts.new((*i, z1)), bm.verts.new((*i, z0)), bm.verts.new((*o, z0))] for o, i in zip(outer, inner)]
    for a, b in zip(rings, rings[1:]):
        for k in range(4):
            bm.faces.new((a[k], a[(k + 1) % 4], b[(k + 1) % 4], b[k]))
    bm.faces.new(rings[0])
    bm.faces.new(list(reversed(rings[-1])))
    p.add("Rubble", bm, CONCRETE, 30.0)
    for s in (-1, 1):
        p.box("DarkSteel", (s * (half - 0.004), 0.0, 0.01), (s * (half + 0.07), high + 0.07, 0.085), 0.005, 2, tint=(1.4, 1.4, 1.4))
        for y in (0.2, 0.9, 1.6):
            p.bolt("Steel", (s * (half + 0.035), y, 0.089), "z", 0.012, 0.01)
    p.box("DarkSteel", (-half, high - 0.004, 0.01), (half, high + 0.07, 0.085), 0.005, 2, tint=(1.4, 1.4, 1.4))
    return p


def lumps(p, kind, path0, path1, z0, z1, seed, rough, tint=(1, 1, 1), across=6):
    """A skin of sprayed or broken rock between two arches, one at either depth."""
    bm = bmesh.new()
    grid = []
    for i, (((x0, y0), n0), ((x1, y1), _)) in enumerate(zip(path0, path1)):
        row = []
        for j in range(across + 1):
            t = j / across
            e = t * t * (3 - 2 * t)
            q = Vector((x0 + (x1 - x0) * e, y0 + (y1 - y0) * e, z0 + (z1 - z0) * t))
            amp = rough * min(1.0, t * 3.0)
            q += Vector((n0[0], n0[1], 0.6)) * amp * noise.fractal(q * 2.6 + Vector((seed, 0, 0)), 0.8, 2.0, 3)
            row.append(bm.verts.new(q))
        grid.append(row)
    for a, b in zip(grid, grid[1:]):
        for j in range(across):
            bm.faces.new((a[j], b[j], b[j + 1], a[j + 1]))
    bm.normal_update()
    bmesh.ops.solidify(bm, geom=list(bm.faces), thickness=0.05)
    p.add(kind, bm, tint, 55.0)


def fine(path, each=3):
    out = []
    for (a, na), (b, nb) in zip(path, path[1:]):
        steps = max(1, int(math.dist(a, b) / 0.12))
        for k in range(steps):
            t = k / steps
            out.append(((a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t), (na[0] + (nb[0] - na[0]) * t, na[1] + (nb[1] - na[1]) * t)))
    out.append(path[-1])
    return out


def collar():
    """The cave's end of a lining: rock sprayed over from its edge back to the face of the cave round it."""
    p = Prop("adit_collar", 8)
    inner = fine(arch(0.935, 26, -0.25))
    outer = [((x * 1.75, SPRING + (y - SPRING) * (1.55 if y > SPRING else 1.1)), n) for (x, y), n in inner]
    lumps(p, "Own", inner, outer, 0.07, -0.4, 3.0, 0.2)
    return p


def stone(p, at, size, seed, kind="Own", tint=(1, 1, 1)):
    bm = bmesh.new()
    bmesh.ops.create_icosphere(bm, subdivisions=3, radius=1.0)
    # Flattened on a few sides, as broken rock is.
    cuts = []
    rng = p.rng
    for _ in range(9):
        v = Vector((rng.gauss(0, 1), rng.gauss(0, 1), rng.gauss(0, 1))).normalized()
        cuts.append((v, rng.uniform(0.55, 0.85)))
    for v in bm.verts:
        q = v.co.copy()
        for n, far in cuts:
            over = q.dot(n) - far
            if over > 0:
                q -= n * over
        q *= 1.0 + 0.05 * noise.noise(q * 3.0 + Vector((seed, 0, 0)))
        v.co = Vector(at) + Vector((q.x * size[0], q.y * size[1], q.z * size[2]))
    p.add(kind, bm, tint, 28.0)


def breach():
    """The wall broken through and never lined: what is left of it round the hole."""
    p = Prop("adit_breach", 9)
    rng = p.rng
    # What is left of the wall: a ragged edge of it round the doorway, thick and broken.
    bm = bmesh.new()
    path = fine(arch(1.2, 26, 0.0, math.atan2(2.2 - SPRING, 0.6)))
    rows = []
    for (x, y), _ in path:
        t = min(0.6 / max(abs(x), 1e-6), (2.2 - SPRING) / max(y - SPRING, 1e-6)) if y > SPRING else 0.6 / abs(x)
        ix, iy = x * t, (SPRING + (y - SPRING) * t) if y > SPRING else y
        row = [Vector((ix, iy, 0.0))]
        ragged = 0.5 + 0.5 * noise.noise((x * 2.3, y * 2.3, 4.0))
        for k, (f, z) in enumerate(((0.0, 0.05), (0.12 + 0.25 * ragged, 0.1 + 0.07 * ragged), (0.5 + 0.2 * ragged, 0.14), (0.72 + 0.2 * ragged, 0.04), (1.0, 0.02))):
            q = Vector((ix + (x - ix) * f, iy + (y - iy) * f, z))
            q += Vector((noise.noise(q * 6.0), noise.noise(q * 6.0 + Vector((7, 0, 0))), noise.noise(q * 6.0 + Vector((0, 9, 0))))) * (0.035 if k else 0.0)
            row.append(q)
        rows.append([bm.verts.new(q) for q in row])
    for a, b in zip(rows, rows[1:]):
        for k in range(len(a) - 1):
            bm.faces.new((a[k], b[k], b[k + 1], a[k + 1]))
    bm.normal_update()
    bmesh.ops.solidify(bm, geom=list(bm.faces), thickness=0.03)
    p.add("Rubble", bm, CONCRETE, 25.0)
    return p


def spoil():
    """Broken wall and rock heaped along the sides of a breach, a metre of it, the way down the middle clear."""
    p = Prop("adit_spoil", 10)
    rng = p.rng
    for s in (-1, 1):
        for k in range(16):
            size = rng.uniform(0.05, 0.2) * (1.0 if k % 4 else 1.3)
            x = s * rng.uniform(0.74 + size * 0.3, 1.08)
            stone(p, (x, size * 0.25, rng.uniform(0.0, 1.0)), (size, size * rng.uniform(0.6, 0.9), size * rng.uniform(0.7, 1.1)), k * 3.1,
                  "Rubble" if k % 3 == 0 else "Own", CONCRETE if k % 3 == 0 else (1, 1, 1))
    for k in range(14):
        size = rng.uniform(0.015, 0.045)
        stone(p, (rng.uniform(-0.7, 0.7), size * 0.4, rng.uniform(0.0, 1.0)), (size, size * 0.7, size), k * 1.7)
    return p


def everything():
    return [timber_set(), timber_bay(), steel_set(), steel_bay(), concrete_bay(), concrete_rib(), head(), collar(), breach(), spoil()]


export([everything], "caves")
