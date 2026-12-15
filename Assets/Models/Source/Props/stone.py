"""Broken rock and crystals, for what is dug up (items.py) and what it is dug out of (rocks.py)."""

import math
import random

import bmesh
from mathutils import Matrix, Vector, noise

WHITE = (1.0, 1.0, 1.0)


def lump(p, kind, centre, radii, seed, tint=WHITE, detail=3, rough=1.0, knobs=False, sharp=30.0, flat=0.0):
    """A piece of rock: a ball broken by flat faces, as rock splits along its planes, and weathered a little between them. `knobs`: not
    split but grown, in rounded lumps (native metal, a mould). `flat`: cut off level that far under its middle (a share of its height)."""
    rng = random.Random(seed * 7919)
    bm = bmesh.new()
    bmesh.ops.create_icosphere(bm, subdivisions=detail, radius=1.0)
    planes = []
    if not knobs:
        for _ in range(13):
            n = Vector((rng.uniform(-1, 1), rng.uniform(-0.8, 1), rng.uniform(-1, 1)))
            if n.length > 0.2:
                planes.append((n.normalized(), rng.uniform(0.62, 0.9)))
    off = Vector((seed * 3.17, seed * 1.31, seed * 2.23))
    for v in bm.verts:
        d = v.co.normalized()
        if knobs:
            r = 0.8 + 0.34 * abs(noise.noise(d * 2.3 + off)) ** 0.6 + 0.14 * abs(noise.noise(d * 5.1 + off))
        else:
            r = 1.0
            for n, far in planes:
                along = d.dot(n)
                if along > 0.05:
                    r = min(r, far / along)
            r *= 1.0 + rough * (0.055 * noise.noise(d * 3.1 + off) + 0.03 * noise.noise(d * 8.3 + off))
        v.co = Vector((d.x * r * radii[0], d.y * r * radii[1], d.z * r * radii[2]))
        if flat > 0.0:
            v.co.y = max(v.co.y, -flat * radii[1])
    bmesh.ops.transform(bm, matrix=Matrix.Translation(Vector(centre)) @ Matrix.Rotation(rng.uniform(0, 6.28), 4, "Y"), verts=bm.verts)
    p.add(kind, bm, tint, sharp)


def crystals(p, kind, foot, spread, count, tall, wide, seed, lean=0.75, tint=WHITE):
    """A cluster of crystals: six-sided, each ending in a point of unequal faces, standing out of one foot and leaning away from it."""
    rng = random.Random(seed * 104729)
    for k in range(count):
        a = k * 2.399 + rng.uniform(-0.3, 0.3)
        r = spread * math.sqrt((k + 0.15) / count)
        out = r / max(spread, 1e-5)
        t = tall * (1.0 - 0.55 * out) * rng.uniform(0.72, 1.1)
        w = wide * (1.0 - 0.35 * out) * rng.uniform(0.75, 1.2)
        bm = bmesh.new()
        rings = []
        tip = t * rng.uniform(0.7, 0.82)
        for y, s in ((-0.25 * t, 0.94), (tip, 0.86)):
            rings.append([bm.verts.new((w * s * math.cos(math.pi / 3 * q), y + (w * 0.4 * math.sin(q * 2.0 + k) if y > 0 else 0.0), w * s * 0.92 * math.sin(math.pi / 3 * q))) for q in range(6)])
        point = bm.verts.new((w * rng.uniform(-0.25, 0.25), t, w * rng.uniform(-0.25, 0.25)))
        for q in range(6):
            j = (q + 1) % 6
            bm.faces.new((rings[0][q], rings[1][q], rings[1][j], rings[0][j]))
            bm.faces.new((rings[1][q], point, rings[1][j]))
        tip_out = lean * out * rng.uniform(0.7, 1.15) + rng.uniform(0.0, 0.08)
        axis = Vector((math.sin(a), 0.0, -math.cos(a)))
        lie = Matrix.Translation(Vector(foot) + Vector((r * math.cos(a), 0.0, r * math.sin(a)))) @ Matrix.Rotation(-tip_out, 4, axis) @ Matrix.Rotation(rng.uniform(0, 6.28), 4, "Y")
        bmesh.ops.transform(bm, matrix=lie, verts=bm.verts)
        p.add(kind, bm, tint, 10.0)
