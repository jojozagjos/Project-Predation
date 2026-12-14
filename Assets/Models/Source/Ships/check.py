"""Looks over a ship's model for what a player would see as wrong (you, 2026-12-13: no floating, no z fighting), and says where:

  floating      a piece that touches nothing else of the model -- nor, in the rooms, a wall, a floor or a ceiling
  in a room     with her rooms (other), a piece of her hull come through a wall into one
  inside shows  from outside her, the back of a room's wall seen past her skin (other)
  z-fighting    two faces of different materials in one plane, facing the same way and overlapping: drawn one through the other

    blender --background <file.blend> --python check.py [-- <other.blend>]     (places in the game's frame; ends with how many were
                                                                                found; other: her rooms, looking at a hull: only
                                                                                what is wrong between the two)

Looked at once for every module there is in the slots, with the ship's drive and sensors at their lowest and at their highest.
"""
import math
import os
import re
import sys

import bpy
from mathutils import Vector
from mathutils.bvhtree import BVHTree

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import shiplib as s  # noqa: E402

TOUCH = 0.012    # (pieces this near touch)
PLANE = 0.0015   # (faces this near are in one plane)
B2G = s.G2B.inverted()
scene = bpy.context.scene
other = set()
if s.args():
    with bpy.data.libraries.load(os.path.abspath(s.args()[0])) as (source, target):
        target.objects = source.objects
    for o in target.objects:
        scene.collection.objects.link(o)
        other.add(o)
    bpy.context.view_layer.update()
rooms, ways, seen_through, hatches = [], [], [], []  # (the doorways and the wells through floors as well, for what stands in them; the windows and the ways in, looked in through)
for o in scene.objects:
    if o.type != "MESH" and re.match(r"room_|door_|well_|window_|ramp_|foldstair_|levelstair_|gangway_", o.name):
        corners = [B2G @ (o.matrix_world @ Vector((x, y, z))) for x in (-1, 1) for y in (-1, 1) for z in (-1, 1)]
        (rooms if o.name.startswith("room_") else ways if re.match(r"door_|well_", o.name) else seen_through).append((Vector([min(c[i] for c in corners) for i in range(3)]), Vector([max(c[i] for c in corners) for i in range(3)])))
        if re.match(r"ramp_|foldstair_|levelstair_|gangway_", o.name):
            hatches.append(seen_through[-1])


def on_room(p):
    """Whether a point is on a room's wall, floor or ceiling (or past it)."""
    for lo, hi in rooms:
        if all(lo[i] - 0.3 <= p[i] <= hi[i] + 0.3 for i in range(3)):
            if any(p[i] - lo[i] < 0.03 or hi[i] - p[i] < 0.03 for i in range(3)):
                return True
    return False


def shown(name, key, tier):
    m = re.match(r"slot\d+_([a-z]+)_(.*)", name)
    if m:
        if m.group(1) != key:
            return False
        name = m.group(2)
    m = re.match(r"(drivelt|drive|sensors)(\d)_(.*)", name)
    if m:
        wanted = int(m.group(2))
        if (tier >= wanted) == (m.group(1) == "drivelt"):
            return False
        name = m.group(3)
    return not name.startswith("solid_")


def gather(key, tier):
    """The triangles drawn: their corners (game frame), their material, and the piece (joined-up triangles) each is of."""
    verts, tris, mats, names = [], [], [], []
    for o in scene.objects:
        if o.type != "MESH" or not shown(o.name, key, tier):
            continue
        base = len(verts)
        m = B2G @ o.matrix_world
        verts += [m @ v.co for v in o.data.vertices]
        o.data.calc_loop_triangles()
        for t in o.data.loop_triangles:
            tris.append(tuple(base + i for i in t.vertices))
            mats.append(o.data.materials[t.material_index].name if o.data.materials else "")
            names.append(("+" if o in other else "") + o.name)
    parent = list(range(len(verts)))

    def find(i):
        while parent[i] != i:
            parent[i] = parent[parent[i]]
            i = parent[i]
        return i
    at = {}
    for i, v in enumerate(verts):  # (corners in one place are one corner)
        k = tuple(round(c * 5000) for c in v)
        if k in at:
            parent[find(i)] = find(at[k])
        else:
            at[k] = i
    for a, c, d in tris:
        parent[find(a)] = find(c)
        parent[find(d)] = find(c)
    return verts, tris, mats, names, [find(t[0]) for t in tris]


def floating(verts, tris, mats, names, piece):
    tree = BVHTree.FromPolygons(verts, tris, epsilon=0.0)
    group = {p: p for p in piece}

    def find(i):
        while group[i] != i:
            group[i] = group[group[i]]
            i = group[i]
        return i
    for a, c in tree.overlap(tree):
        if piece[a] != piece[c]:
            group[find(piece[a])] = find(piece[c])
    members = {}
    for i, p in enumerate(piece):
        members.setdefault(p, []).append(i)
    for p, faces in members.items():
        near = set()
        for f in faces[:400]:
            t = tris[f]
            for q in [verts[i] for i in t] + [(verts[t[0]] + verts[t[1]]) / 2, (verts[t[0]] + verts[t[1]] + verts[t[2]]) / 3]:
                for _, _, g, _ in tree.find_nearest_range(q, TOUCH):
                    if piece[g] != p and piece[g] not in near:
                        near.add(piece[g])
                        group[find(p)] = find(piece[g])
    clusters = {}
    for p, faces in members.items():
        clusters.setdefault(find(p), []).extend(faces)
    biggest = max(clusters, key=lambda c: len(clusters[c]))
    out = []
    for c, faces in clusters.items():
        if rooms:
            if any(on_room(verts[i]) for f in faces for i in tris[f]):
                continue
        elif c == biggest or names[faces[0]].startswith("stage_"):  # (only on the stage: the glass behind its windows)
            continue
        points = [verts[i] for f in faces for i in tris[f]]
        middle = sum(points, Vector((0.0, 0.0, 0.0))) / len(points)
        out.append(("floating", names[faces[0]] + " (" + mats[faces[0]] + ")", middle))
    return out


def hidden(tree, p, n):
    """Whether nobody could see a face there, facing n: against its room's wall, floor or ceiling, or inside something solid."""
    inside = [(lo, hi) for lo, hi in rooms if all(lo[i] - 0.001 < (p - n * 0.02)[i] < hi[i] + 0.001 for i in range(3))]
    if inside and not any(all(lo[i] < (p + n * 0.02)[i] < hi[i] for i in range(3)) for lo, hi in inside):
        return True
    _, normal, _, _ = tree.ray_cast(p + n * 0.004, n)
    return normal is not None and normal.dot(n) > 0.0


def fighting(verts, tris, mats, names, piece):
    tree = BVHTree.FromPolygons(verts, tris, epsilon=0.0)
    planes = {}
    for i, (a, c, d) in enumerate(tris):
        n = (verts[c] - verts[a]).cross(verts[d] - verts[a])
        if n.length < 2e-5:
            continue
        n.normalize()
        planes.setdefault((round(n.x * 200), round(n.y * 200), round(n.z * 200)), []).append((n.dot(verts[a]), i, n))
    out = {}
    for faces in planes.values():
        faces.sort(key=lambda f: f[0])
        for x in range(len(faces)):
            d0, i, n = faces[x]
            u = n.orthogonal().normalized()
            w = n.cross(u)
            pa = [(verts[k].dot(u), verts[k].dot(w)) for k in tris[i]]
            for y in range(x + 1, len(faces)):
                d1, j, _ = faces[y]
                if d1 - d0 > PLANE:
                    break
                if mats[i].split(".")[0] == mats[j].split(".")[0] or (other and names[i][0] == "+") == (names[j][0] == "+") and other:
                    continue
                if abs((verts[tris[j][0]] - verts[tris[i][0]]).dot(n)) > PLANE:
                    continue
                pb = [(verts[k].dot(u), verts[k].dot(w)) for k in tris[j]]
                area, centre = overlap(pa, pb)
                if area > 2e-5:
                    k = (names[i], names[j], mats[i], mats[j])
                    p = u * centre[0] + w * centre[1] + n * d0
                    if hidden(tree, p, n):
                        continue
                    if k not in out or out[k][0] < area:
                        out[k] = (area, p, n)
    return [("z-fighting %.4f m2 facing (%.1f %.1f %.1f)" % (a, *n), " / ".join(k[2:]) + "  [" + k[0] + ", " + k[1] + "]", p) for k, (a, p, n) in out.items()]


def overlap(pa, pb):
    """The area two triangles share in their plane, and its middle."""
    def signed(p):
        return sum(p[i][0] * p[(i + 1) % len(p)][1] - p[(i + 1) % len(p)][0] * p[i][1] for i in range(len(p))) / 2
    if signed(pb) < 0:
        pb = pb[::-1]
    poly = list(pa)
    for k in range(3):
        (ax, ay), (bx, by) = pb[k], pb[(k + 1) % 3]
        side = [(bx - ax) * (y - ay) - (by - ay) * (x - ax) for x, y in poly]
        cut = []
        for i in range(len(poly)):
            j = (i + 1) % len(poly)
            if side[i] >= 0:
                cut.append(poly[i])
            if (side[i] >= 0) != (side[j] >= 0):
                t = side[i] / (side[i] - side[j])
                cut.append((poly[i][0] + (poly[j][0] - poly[i][0]) * t, poly[i][1] + (poly[j][1] - poly[i][1]) * t))
        poly = cut
        if len(poly) < 3:
            return 0.0, (0.0, 0.0)
    return abs(signed(poly)), (sum(p[0] for p in poly) / len(poly), sum(p[1] for p in poly) / len(poly))


def in_rooms(verts, tris, mats, names, piece):
    """The hull's faces (not the rooms' own) that are in a room."""
    out = {}
    for lo, hi in rooms + ways:
        a, c = [v + 0.02 for v in lo], [v - 0.02 for v in hi]
        box = [Vector((x, y, z)) for x in (a[0], c[0]) for y in (a[1], c[1]) for z in (a[2], c[2])]
        walls = BVHTree.FromPolygons(box, [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)])
        mine = [i for i, n in enumerate(names) if n[0] != "+" and not n.startswith("stage_")]
        hull = BVHTree.FromPolygons(verts, [tris[i] for i in mine])
        hits = {mine[f] for f, _ in hull.overlap(walls)}
        hits |= {i for i in mine if all(a[k] < verts[tris[i][0]][k] < c[k] for k in range(3))}
        for i in hits:
            p = (verts[tris[i][0]] + verts[tris[i][1]] + verts[tris[i][2]]) / 3
            out.setdefault((names[i], mats[i], round(lo[0], 1), round(lo[2], 1), round(lo[1])), ("in a room", names[i] + " (" + mats[i] + ") in the room at (%.1f %.1f %.1f)" % tuple(lo), p))
    return list(out.values())


def inside_showing(verts, tris, mats, names, piece):
    """Where, from outside her, the outside of her rooms' walls is seen past her skin -- but through a window, the way in's hole or the
    bay's doors. Looked for from all round and underneath, at points all over her rooms."""
    import random
    rng = random.Random(7)
    mine = [i for i, n in enumerate(names) if n[0] != "+" and not n.startswith("stage_")]
    # (With what the game lines the bay's shaft and the way in's hole with: ShipMap's ship_bay_shaft, WayIn's Lining.)
    skin_verts = list(verts)
    skin_faces = [tuple(t) for t, n in zip(tris, names) if not n.startswith("stage_")]  # (what stands in the rooms and lines her windows too)
    def lined(x0, z0, x1, z1):
        n = len(skin_verts)
        skin_verts.extend(Vector(p) for p in ((x0, -0.92, z0), (x1, -0.92, z1), (x1, -0.44, z1), (x0, -0.44, z0)))
        skin_faces.append((n, n + 1, n + 2, n + 3))
    for x0, z0, x1, z1 in ((-4.5, 4.5, -4.5, 18.5), (4.5, 4.5, 4.5, 18.5), (-4.5, 4.5, 4.5, 4.5), (-4.5, 18.5, 4.5, 18.5)):
        lined(x0, z0, x1, z1)
    skin = BVHTree.FromPolygons(verts, [tris[i] for i in mine])
    for lo, hi in hatches:
        x0, x1, z0, z1 = lo[0], hi[0], lo[2], hi[2]
        sides = {"x0": (x0, z0, x0, z1), "x1": (x1, z0, x1, z1), "z0": (x0, z0, x1, z0), "z1": (x0, z1, x1, z1)}
        # (All but the far end, where it is walked out of: no belly under it just past there.)
        past = {"x0": (x0 - 0.3, (z0 + z1) / 2), "x1": (x1 + 0.3, (z0 + z1) / 2), "z0": ((x0 + x1) / 2, z0 - 0.3), "z1": ((x0 + x1) / 2, z1 + 0.3)}
        for key, side in sides.items():
            if skin.ray_cast(Vector((past[key][0], -0.6, past[key][1])), Vector((0, -1, 0)), 1.0)[0] is not None:
                lined(*side)
    hull = BVHTree.FromPolygons(skin_verts, skin_faces)
    corners, faces, which = [], [], []
    for r, (lo, hi) in enumerate(rooms):
        low = lo[1] - (0.5 if lo[1] < 0.5 else 0.2)
        a, c = (lo[0] - 0.24, low, lo[2] - 0.24), (hi[0] + 0.24, hi[1] + 0.2, hi[2] + 0.24)
        n = len(corners)
        corners += [Vector((x, y, z)) for x in (a[0], c[0]) for y in (a[1], c[1]) for z in (a[2], c[2])]
        faces += [tuple(n + k for k in f) for f in ((0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3))]
        which += [r] * 6
    walls = BVHTree.FromPolygons(corners, faces)
    lows = [min(r[0][k] for r in rooms) for k in range(3)]
    highs = [max(r[1][k] for r in rooms) for k in range(3)]
    holes = [([v - 0.45 for v in lo], [v + 0.45 for v in hi]) for lo, hi in seen_through] + [([-4.7, -3.0, 4.3], [4.7, 0.6, 18.7])]
    out = {}
    for k in range(60000):
        lo, hi = rooms[rng.randrange(len(rooms))]
        to = Vector([rng.uniform(lo[i] - 0.3, hi[i] + 0.3) for i in range(3)])
        if k % 2:  # from somebody's eye out on the pad or under her
            at = Vector((rng.uniform(lows[0] - 14, highs[0] + 14), rng.uniform(-2.2, -0.95), rng.uniform(lows[2] - 14, highs[2] + 14)))
        else:      # from anywhere round her
            d = Vector((rng.gauss(0, 1), rng.gauss(0, 1), rng.gauss(0, 1))).normalized()
            at = to + d * 60.0
        way = (to - at).normalized()
        wall, _, face, far = walls.ray_cast(at, way)
        if wall is None:
            continue
        skin = hull.ray_cast(at, way)
        if skin[0] is not None and skin[3] < far + 0.12:
            continue
        if any(all(a[i] < wall[i] < c[i] for i in range(3)) for a, c in holes):
            continue
        r = rooms[which[face]][0]
        out.setdefault((which[face], round(wall.x), round(wall.y), round(wall.z)), ("inside shows", "the room at (%.1f %.1f %.1f), looking from (%.1f %.1f %.1f)" % (*r, *at), wall))
    return list(out.values())


found = {}
for key, tier in (("empty", 0), ("empty", 9), ("drive", 0), ("sensors", 0), ("cargo", 0), ("medbay", 0), ("workshop", 0), ("lab", 0), ("armoury", 0), ("quarters", 0)):
    model = gather(key, tier)
    for kind, what, p in (in_rooms(*model) + (inside_showing(*model) if key == "empty" else []) if other else floating(*model)) + fighting(*model):
        found.setdefault((kind.split(" ")[0], what, round(p.x, 1), round(p.y, 1), round(p.z, 1)), "%-9s %s  %s  at (%.2f %.2f %.2f)" % (key, kind, what, p.x, p.y, p.z))
for line in found.values():
    print("CHECK", line)
print("CHECK", len(found), "found")
