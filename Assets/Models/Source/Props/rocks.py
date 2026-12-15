"""The rock what is dug up stands in: a deposit on a site (Game/PredationGameResources.cpp), three of each kind, and an outcrop a core is
drilled out of (MissionProps). Foot at the origin, sunk a little in the ground. "Rubble" is drawn in the site's own rock by the game,
"Own" in the colour of what is in it.

  blender --background --factory-startup --python rocks.py -- <rocks.glb> <rocks.blend> [preview.png [model ...]]
"""

import math
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import bmesh  # noqa: E402
from mathutils import Vector, noise  # noqa: E402

from proplib import Prop, export  # noqa: E402
from stone import crystals, lump  # noqa: E402

PALE = (1.12, 1.1, 1.06)
DARK = (0.78, 0.77, 0.76)


def outcrop(p, rng, seed, big=1.0):
    """Rock pushed up out of the ground: one great split piece, others leaning on it, and what has broken off lying about."""
    lump(p, "Rubble", (0, 0.1 * big, 0), (0.66 * big, 0.52 * big, 0.54 * big), seed, detail=4, sharp=26)
    for k in range(3):
        a = rng.uniform(0, 1.2) + k * 2.1
        r = rng.uniform(0.5, 0.66) * big
        s = rng.uniform(0.28, 0.42) * big
        lump(p, "Rubble", (r * math.cos(a), 0.02 * big, r * math.sin(a)), (s * 1.15, s * rng.uniform(0.7, 1.0), s), seed + 10 + k, detail=3, sharp=26, tint=DARK if k == 1 else PALE if k == 2 else (1, 1, 1))
    for k in range(9):
        a = rng.uniform(0, 6.28)
        r = rng.uniform(0.75, 1.15) * big
        s = rng.uniform(0.04, 0.11)
        lump(p, "Rubble", (r * math.cos(a), s * 0.15, r * math.sin(a)), (s * 1.2, s * 0.8, s), seed + 40 + k, detail=2, sharp=26)


def surface(seed, big=1.0):
    """How far out the great piece's face is each way: for what is in it to show in its surface."""
    rng = random.Random(seed * 7919)
    planes = []
    for _ in range(13):
        n = Vector((rng.uniform(-1, 1), rng.uniform(-0.8, 1), rng.uniform(-1, 1)))
        if n.length > 0.2:
            planes.append((n.normalized(), rng.uniform(0.62, 0.9)))
    spin = rng.uniform(0, 6.28)
    off = Vector((seed * 3.17, seed * 1.31, seed * 2.23))

    def at(d, proud=0.0):
        d = d.normalized()
        r = 1.0
        for n, far in planes:
            along = d.dot(n)
            if along > 0.05:
                r = min(r, far / along)
        r *= 1.0 + 0.055 * noise.noise(d * 3.1 + off) + 0.03 * noise.noise(d * 8.3 + off)
        q = Vector((d.x * r * 0.66 * big, d.y * r * 0.52 * big, d.z * r * 0.54 * big)) * (1.0 + proud)
        return Vector((q.x * math.cos(spin) + q.z * math.sin(spin), q.y + 0.1 * big, -q.x * math.sin(spin) + q.z * math.cos(spin)))
    return at


def vein(p, at, rng, start, along, length, wide):
    """A seam running through the rock and showing in its face: a band a little proud of it, wandering, its edges ragged."""
    n = 26
    bm = bmesh.new()
    rows = []
    side = start.cross(along).normalized()
    for i in range(n + 1):
        t = i / n
        a = (t - 0.5) * length
        w = wide * math.sin(math.pi * min(max(t, 0.02), 0.98)) ** 0.4
        mid = start * math.cos(a) + along * math.sin(a) + side * 0.16 * noise.noise(Vector((t * 3.0, start.x * 5, start.z * 5)))
        row = []
        for j in range(5):
            s = (j - 2) / 2.0
            ragged = 1.0 + 0.5 * noise.noise(Vector((t * 11.0, s * 2.0, start.y * 9)))
            proud = (-0.05 if abs(s) > 0.9 else 0.018 + 0.03 * max(noise.noise(Vector((t * 14.0, s * 5.0, start.x * 7))), -0.3))
            row.append(bm.verts.new(at(mid + side * s * w * ragged, proud)))
        rows.append(row)
    for i in range(n):
        for j in range(4):
            bm.faces.new((rows[i][j], rows[i + 1][j], rows[i + 1][j + 1], rows[i][j + 1]))
    bm.normal_update()
    mean = sum((f.normal.dot(f.calc_center_median() - Vector((0, 0.1, 0))) for f in bm.faces), 0.0)
    if mean < 0:
        bmesh.ops.reverse_faces(bm, faces=bm.faces)
    p.raw("Own", bm, sharp=24.0)


def up_dir(rng, low=0.25, high=1.0):
    a = rng.uniform(0, 6.28)
    y = rng.uniform(low, high)
    r = math.sqrt(max(1.0 - y * y, 0.0))
    return Vector((r * math.cos(a), y, r * math.sin(a)))


def deposits():
    out = []
    for variant in range(3):
        rng = random.Random(900 + variant)
        # Iron: bands of it through the rock, rust-red and metal-grey, and lumps of it weathered out.
        seed = 100 + variant
        p = Prop(f"deposit_iron_{variant}", seed)
        outcrop(p, rng, seed)
        at = surface(seed)
        tilt = rng.uniform(0, 6.28)
        for k in range(5):
            s = Vector((math.cos(tilt + k * 1.3), 0.15 + 0.2 * k, math.sin(tilt + k * 1.3))).normalized()
            vein(p, at, rng, s, Vector((-s.z, 0.12, s.x)).normalized(), rng.uniform(1.5, 2.4), rng.uniform(0.08, 0.17))
        for k in range(6):
            a = rng.uniform(0, 6.28)
            lump(p, "Own", (0.82 * math.cos(a), 0.02, 0.82 * math.sin(a)), (0.07, 0.05, 0.06), seed + 70 + k, detail=2, sharp=22)
        out.append(p)
        # Copper: green crusts spread over its faces in rounded growths, and threads of it between.
        seed = 200 + variant
        p = Prop(f"deposit_copper_{variant}", seed)
        outcrop(p, rng, seed)
        at = surface(seed)
        for k in range(16):
            c = at(up_dir(rng), -0.04)
            s = rng.uniform(0.05, 0.13)
            lump(p, "Own", c, (s, s * 0.7, s), seed + 60 + k, detail=3 if s > 0.09 else 2, knobs=True)
        for k in range(3):
            s = up_dir(rng, 0.2, 0.7)
            vein(p, at, rng, s, s.cross(Vector((0.2, 1, 0.1))).normalized(), rng.uniform(0.9, 1.6), 0.045)
        out.append(p)
        # Crystal: clusters of it standing out of the rock's cracks.
        seed = 300 + variant
        p = Prop(f"deposit_crystal_{variant}", seed)
        outcrop(p, rng, seed, 0.9)
        at = surface(seed, 0.9)
        for k in range(6):
            d = up_dir(rng, 0.35 if k else 0.85, 0.95)
            c = at(d, -0.12)
            yaw = math.degrees(math.atan2(d.x, d.z))
            with p.at(c, yaw=yaw):
                with p.at((0, 0, 0), pitch=math.degrees(math.acos(max(min(d.y, 1.0), -1.0))) * 0.75):
                    big = rng.uniform(0.75, 1.2) if k else 1.7
                    crystals(p, "Own", (0, 0, 0), 0.12 * big, 8 if k else 12, 0.34 * big, 0.06 * big, seed + 50 + k)
        for k in range(5):
            a = rng.uniform(0, 6.28)
            crystals(p, "Own", (0.85 * math.cos(a), 0.0, 0.85 * math.sin(a)), 0.05, 5, 0.12, 0.018, seed + 90 + k)
        out.append(p)
        # Regolith: not rock but a low heap of pale fines, crusted over and slumped, a few stones in it.
        seed = 400 + variant
        p = Prop(f"deposit_helium3_{variant}", seed)
        bm = bmesh.new()
        rings, spokes = 16, 44
        off = Vector((seed * 1.7, 0, seed * 0.9))
        centre = bm.verts.new((0, 0.31, 0))
        grid = []
        for i in range(1, rings + 1):
            t = i / rings
            row = []
            for q in range(spokes):
                a = 2 * math.pi * q / spokes
                r = 1.15 * t * (1 + 0.16 * noise.noise(Vector((math.cos(a), 0, math.sin(a))) * 1.3 + off))
                x, z = r * math.cos(a), r * math.sin(a)
                h = 0.31 * (1 - t * t) ** 1.6 * (1 + 0.5 * noise.noise(Vector((x * 2.2, 0, z * 2.2)) + off)) + 0.03 * noise.noise(Vector((x * 9, 1, z * 9)) + off) * (1 - t) - 0.06 * t ** 4
                # (Slumped in steps where its crust broke.)
                h += 0.035 * (math.floor(h / 0.07 + 0.5) * 0.07 - h) / 0.07
                row.append(bm.verts.new((x, h, z)))
            grid.append(row)
        for q in range(spokes):
            j = (q + 1) % spokes
            bm.faces.new((centre, grid[0][j], grid[0][q]))
            for i in range(rings - 1):
                bm.faces.new((grid[i][q], grid[i][j], grid[i + 1][j], grid[i + 1][q]))
        bm.normal_update()
        if sum(f.normal.y for f in bm.faces) < 0:
            bmesh.ops.reverse_faces(bm, faces=bm.faces)
        p.raw("Own", bm, sharp=50.0)
        for k in range(12):
            a, r = rng.uniform(0, 6.28), rng.uniform(0.2, 1.1)
            s = rng.uniform(0.04, 0.13)
            lump(p, "Rubble" if k % 3 else "Own", (r * math.cos(a), 0.3 * (1 - r / 1.15), r * math.sin(a)), (s * 1.2, s * 0.8, s), seed + 30 + k, detail=2, sharp=26)
        out.append(p)
        # Biomass: grown over a low rock -- caps on stems, pale knobs, strands hanging down its sides.
        seed = 500 + variant
        p = Prop(f"deposit_biomass_{variant}", seed)
        outcrop(p, rng, seed, 0.75)
        at = surface(seed, 0.75)
        for k in range(14):
            c = at(up_dir(rng, 0.1), -0.05)
            s = rng.uniform(0.06, 0.15)
            lump(p, "Own", c, (s, s * 0.55, s), seed + 60 + k, detail=3 if s > 0.1 else 2, knobs=True, tint=(0.8, 0.85, 0.7) if k % 3 else (1.25, 1.2, 0.9))
        for k in range(13):
            d = up_dir(rng, 0.15, 0.95)
            c = at(d, -0.03)
            tall = rng.uniform(0.12, 0.32)
            lean = Vector((d.x, 0, d.z)) * rng.uniform(0.05, 0.16)
            top = c + lean + Vector((0, tall, 0))
            p.tube("Own", [c, c + lean * 0.35 + Vector((0, tall * 0.5, 0)), top], 0.011 + tall * 0.02, 7, bend=tall * 0.3, tint=(1.5, 1.45, 1.2))
            cap = 0.035 + tall * 0.2
            p.lathe("Own", [(0.0, cap * 0.42), (cap * 0.5, cap * 0.36), (cap * 0.88, cap * 0.1), (cap, -cap * 0.12), (cap * 0.9, -cap * 0.14), (cap * 0.2, cap * 0.02), (0.0, cap * 0.02)], tuple(top), seg=16,
                    pitch=math.degrees(lean.z) * 1.6, roll=-math.degrees(lean.x) * 1.6, ripple=lambda a_, y: 1 + 0.05 * math.sin(a_ * 3 + k))
        for k in range(9):
            d = up_dir(rng, 0.2, 0.5)
            pts = [tuple(at(Vector((d.x, d.y - i * 0.16, d.z)), 0.03)) for i in range(5)]
            p.tube("Own", pts, 0.012, 6, bend=0.04, tint=(0.7, 0.75, 0.6))
        out.append(p)
    return out


def cores():
    """An outcrop a core is drilled out of: a flat top 0.72 up for the drill to stand on, what is wanted veined through it."""
    out = []
    for variant in range(3):
        seed = 600 + variant
        rng = random.Random(seed)
        p = Prop(f"outcrop_{variant}", seed)
        bm = bmesh.new()
        bmesh.ops.create_icosphere(bm, subdivisions=5, radius=1.0)
        planes = [(Vector((math.cos(a), rng.uniform(-0.1, 0.35), math.sin(a))).normalized(), rng.uniform(0.72, 0.92)) for a in [k * 0.78 + rng.uniform(-0.2, 0.2) for k in range(8)]]
        off = Vector((seed * 0.37, seed * 0.11, 3.0))

        def shape(d, proud=0.0, planes=planes, off=off):
            d = d.normalized()
            r = 1.0
            for n, far in planes:
                along = d.dot(n)
                if along > 0.05:
                    r = min(r, far / along)
            r *= 1.0 + 0.05 * noise.noise(d * 3.0 + off) + 0.028 * noise.noise(d * 8.0 + off)
            q = Vector((d.x * r * 0.86, d.y * r * 1.0, d.z * r * 0.78)) * (1.0 + proud)
            # (Its top split off level, nearly; a step round the edge of it.)
            level = 0.715 + 0.006 * noise.noise(d * 14.0 + off)
            if q.y > level:
                q.y = level + (0.004 + proud * 0.35)
            return q
        for v in bm.verts:
            v.co = shape(v.co)
        p.add("Rubble", bm, sharp=24.0)
        for k in range(6):
            a = k * 1.05 + rng.uniform(-0.2, 0.2)
            s = Vector((math.cos(a), rng.uniform(0.2, 0.75), math.sin(a))).normalized()
            vein(p, shape, rng, s, (Vector((0, 1, 0)) - s * s.y + Vector((rng.uniform(-0.4, 0.4), 0, rng.uniform(-0.4, 0.4)))).normalized(), rng.uniform(0.9, 1.5), rng.uniform(0.03, 0.055))
        for k in range(4):
            a = rng.uniform(0, 1.2) + k * 1.6
            s = rng.uniform(0.2, 0.34)
            lump(p, "Rubble", (0.85 * math.cos(a), 0.02, 0.8 * math.sin(a)), (s * 1.15, s * 0.8, s), seed + 20 + k, detail=3, sharp=26, tint=DARK if k % 2 else (1, 1, 1))
        for k in range(10):
            a, r = rng.uniform(0, 6.28), rng.uniform(0.95, 1.35)
            s = rng.uniform(0.04, 0.1)
            lump(p, "Rubble", (r * math.cos(a), s * 0.2, r * math.sin(a)), (s * 1.2, s * 0.8, s), seed + 40 + k, detail=2, sharp=26)
        out.append(p)
    return out


if __name__ == "__main__":
    export([deposits, cores], "rocks")
