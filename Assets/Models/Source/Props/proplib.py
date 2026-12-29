"""Helpers for building the facilities' props in Blender from a script (furniture.py, rocks.py)"""

import json
import math
import os
import random
import sys

import bmesh
import bpy
from mathutils import Matrix, Vector, noise

G2B = Matrix(((1, 0, 0, 0), (0, 0, -1, 0), (0, 1, 0, 0), (0, 0, 0, 1)))
WHITE = (1.0, 1.0, 1.0)
# How each kind is drawn in a preview
KINDS = {
    "Wood": ((0.42, 0.3, 0.2), 0.5, 0), "Cardboard": ((0.55, 0.42, 0.27), 0.9, 0), "Fabric": ((0.2, 0.26, 0.32), 0.95, 0),
    "Bedding": ((0.7, 0.7, 0.68), 0.95, 0), "Steel": ((0.55, 0.56, 0.57), 0.4, 1), "DarkSteel": ((0.2, 0.21, 0.22), 0.45, 1),
    "Enamel": ((0.7, 0.7, 0.69), 0.45, 0), "Paint": ((0.75, 0.42, 0.1), 0.5, 0), "Plastic": ((0.72, 0.72, 0.7), 0.45, 0), "DarkPlastic": ((0.08, 0.085, 0.09), 0.4, 0),
    "Screen": ((0.18, 0.32, 0.42), 0.3, 0), "Porcelain": ((0.88, 0.88, 0.86), 0.2, 0), "Glazing": ((0.05, 0.07, 0.08), 0.1, 0), "Glass": ((0.5, 0.6, 0.62), 0.1, 0),
    "Paper": ((0.82, 0.81, 0.76), 0.9, 0), "Rubble": ((0.35, 0.33, 0.31), 0.95, 0), "Crystal": ((0.75, 0.8, 0.85), 0.15, 0),
    "Ore": ((0.5, 0.45, 0.4), 0.5, 1),
    "Own": ((0.25, 0.6, 0.35), 0.3, 0), "Print": ((0.8, 0.8, 0.8), 0.8, 0), "Display": ((0.2, 0.3, 0.35), 0.3, 0),
    "Lit": ((1.0, 0.86, 0.6), 0.3, 0), "Beacon": ((0.9, 0.05, 0.03), 0.3, 0),
}
# Where each page, label and screen is on their sheet (prints/make.mjs)
HERE = os.path.dirname(os.path.abspath(__file__))
with open(os.path.join(HERE, "..", "..", "..", "Textures", "prints.json"), encoding="utf-8") as _f:
    PRINTS = json.load(_f)["prints"]

def turn(pitch=0.0, yaw=0.0, roll=0.0):
    """About y, then x, then z, in degrees, right-handed about each."""
    return Matrix.Rotation(math.radians(yaw), 4, "Y") @ Matrix.Rotation(math.radians(pitch), 4, "X") @ Matrix.Rotation(math.radians(roll), 4, "Z")

class Prop:
    """One model: what is added to it is kept by what it is made of, and joined at the end."""

    def __init__(self, name, seed=1):
        self.name = name
        self.made = {}
        self.stack = [Matrix.Identity(4)]
        self.order = []
        self.moving = None
        self.rng = random.Random(seed * 7919 + len(name) * 131)

    def at(self, where=(0, 0, 0), pitch=0.0, yaw=0.0, roll=0.0):
        prop = self

        class Frame:
            def __enter__(self):
                prop.stack.append(prop.stack[-1] @ Matrix.Translation(Vector(where)) @ turn(pitch, yaw, roll))

            def __exit__(self, *_):
                prop.stack.pop()

        return Frame()

    def part(self, name, pivot=(0, 0, 0)):
        """What is added inside moves by itself in the game, about `pivot`."""
        prop = self

        class Moving:
            def __enter__(self):
                prop.moving = (name, tuple(pivot))

            def __exit__(self, *_):
                prop.moving = None

        return Moving()

    def add(self, kind, bm, tint=WHITE, sharp=38.0):
        """A bmesh in the game's frame, made of `kind`."""
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
        self.raw(kind, bm, tint, sharp)

    def raw(self, kind, bm, tint=WHITE, sharp=38.0):
        me = bpy.data.meshes.new(self.name)
        bm.to_mesh(me)
        bm.free()
        obj = bpy.data.objects.new(self.name, me)
        bpy.context.scene.collection.objects.link(obj)
        obj.data.transform(G2B @ self.stack[-1])
        if self.stack[-1].determinant() < 0:
            obj.data.flip_normals()
        obj.data.shade_smooth()
        obj.data.set_sharp_from_angle(angle=math.radians(sharp))
        look = (kind, tuple(round(c, 4) for c in tint), self.moving)
        self.made.setdefault(look, []).append(obj)
        self.order.append((obj, look))

    # Shapes
    def box(self, kind, lo, hi, bevel=0.004, seg=1, tint=WHITE, pitch=0.0, yaw=0.0, roll=0.0):
        """A box between two corners, its edges rounded over by `bevel`, turned about its middle."""
        lo, hi = Vector(lo), Vector(hi)
        size = Vector((abs(hi.x - lo.x), abs(hi.y - lo.y), abs(hi.z - lo.z)))
        bm = bmesh.new()
        bmesh.ops.create_cube(bm, size=1.0)
        for v in bm.verts:
            v.co = Vector((v.co.x * size.x, v.co.y * size.y, v.co.z * size.z))
        bevel = min(bevel, 0.42 * min(size))
        if bevel > 0.0008:
            bmesh.ops.bevel(bm, geom=list(bm.edges), offset=bevel, segments=seg, profile=0.5, affect="EDGES")
        bmesh.ops.transform(bm, matrix=Matrix.Translation((lo + hi) * 0.5) @ turn(pitch, yaw, roll), verts=bm.verts)
        self.add(kind, bm, tint)

    def card(self, name, centre, w, h, thick=0.002, pitch=0.0, yaw=0.0, roll=0.0, flat=False, round_=0):
        """Something printed (prints/make.mjs), or a screen, `w` by `h`: its face towards -z, its back at `centre`; or `flat`, face up, read
        from -z. A disc of `round_` sides if given."""
        u0, v0, u1, v1 = PRINTS[name]
        bm = bmesh.new()
        uv = bm.loops.layers.uv.new("UVMap")
        if round_:
            rim = [(math.cos(2 * math.pi * k / round_) * w / 2, math.sin(2 * math.pi * k / round_) * h / 2) for k in range(round_)]
        else:
            rim = [(-w / 2, -h / 2), (w / 2, -h / 2), (w / 2, h / 2), (-w / 2, h / 2)]
        face = [bm.verts.new((x, y, -thick)) for x, y in rim]
        back = [bm.verts.new((x, y, 0.0)) for x, y in rim]
        n = len(rim)
        front = bm.faces.new(face)
        rest = [bm.faces.new((face[i], face[(i + 1) % n], back[(i + 1) % n], back[i])) for i in range(n)]
        rest.append(bm.faces.new(list(reversed(back))))
        edge = (u0 + (u1 - u0) * 0.01, 1.0 - (v0 + (v1 - v0) * 0.01))
        for f in rest:
            for loop in f.loops:
                loop[uv].uv = edge
        for loop in front.loops:
            x, y = loop.vert.co.x, loop.vert.co.y
            loop[uv].uv = (u0 + (u1 - u0) * (0.5 - x / w), 1.0 - (v0 + (v1 - v0) * (0.5 - y / h)))
        lie = Matrix.Rotation(math.radians(90), 4, "X") if flat else Matrix.Identity(4)
        bmesh.ops.transform(bm, matrix=Matrix.Translation(Vector(centre)) @ turn(pitch, yaw, roll) @ lie, verts=bm.verts)
        self.add("Display" if name.startswith("scr_") else "Print", bm)

    @staticmethod
    def fine(r, seg):
        """As many sides as it takes to look round, where it was meant to: half a millimetre off at the most."""
        if r < 1e-4:
            return seg
        need = math.ceil(math.pi / math.acos(max(0.0, 1.0 - 0.0005 / r)))
        return max(seg, min(need, 56))

    def cyl(self, kind, centre, r, length, axis="y", seg=16, bevel=0.0, r2=None, tint=WHITE):
        """A cylinder (a cone, r2 its far end) along an axis about its middle."""
        r2 = r if r2 is None else r2
        h = length * 0.5
        if bevel > 0.0:
            b = min(bevel, r * 0.6, h * 0.8)
            profile = [(0.0, -h), (r - b, -h), (r, -h + b), (r2, h - b), (r2 - b, h), (0.0, h)]
        else:
            profile = [(0.0, -h), (r, -h), (r2, h), (0.0, h)]
        self.lathe(kind, profile, centre, axis, seg, tint=tint)

    def lathe(self, kind, profile, at=(0, 0, 0), axis="y", seg=20, oval=(1.0, 1.0), tint=WHITE, sharp=38.0, pitch=0.0, yaw=0.0, roll=0.0, ripple=None):
        """A profile [(radius, along)] turned round an axis; `oval` scales it across; `ripple`(angle, along) scales the radius."""
        if seg >= 10 and not ripple:  # Fewer than that has its corners on purpose
            seg = self.fine(max(r for r, _ in profile) * max(oval), seg)
        bm = bmesh.new()
        rings = []
        for radius, along in profile:
            if radius < 1e-5:
                rings.append([bm.verts.new((0.0, along, 0.0))])
                continue
            ring = []
            for k in range(seg):
                a = 2 * math.pi * k / seg
                r = radius * (ripple(a, along) if ripple else 1.0)
                ring.append(bm.verts.new((r * math.cos(a) * oval[0], along, r * math.sin(a) * oval[1])))
            rings.append(ring)
        looped = profile[0][0] > 1e-5 and tuple(profile[0]) == tuple(profile[-1])
        if looped:  # It ends where it began: a solid ring
            bmesh.ops.delete(bm, geom=rings[-1], context="VERTS")
            rings[-1] = rings[0]
        for a, b in zip(rings, rings[1:]):
            if len(a) == 1 and len(b) == 1:
                continue
            for k in range(seg):
                j = (k + 1) % seg
                if len(a) == 1:
                    bm.faces.new((a[0], b[j], b[k]))
                elif len(b) == 1:
                    bm.faces.new((a[k], a[j], b[0]))
                else:
                    bm.faces.new((a[k], a[j], b[j], b[k]))
        lie = {"y": Matrix.Identity(4), "x": Matrix.Rotation(math.radians(-90), 4, "Z"), "z": Matrix.Rotation(math.radians(90), 4, "X")}[axis]
        bmesh.ops.transform(bm, matrix=Matrix.Translation(Vector(at)) @ turn(pitch, yaw, roll) @ lie, verts=bm.verts)
        closed = looped or len(rings[0]) == 1 and len(rings[-1]) == 1
        if closed:
            self.add(kind, bm, tint, sharp)
        else:
            # An open skin
            bmesh.ops.reverse_faces(bm, faces=bm.faces)
            self.raw(kind, bm, tint, sharp)

    def tube(self, kind, points, r, seg=8, bend=0.0, closed=False, tint=WHITE, flat=1.0):
        """A round bar or a pipe along points, its corners bent to a radius."""
        if seg >= 6 and r >= 0.01:
            seg = self.fine(r, seg)
        steps = 5 if bend < 0.05 else 9
        pts = [Vector(p) for p in points]
        if bend > 0.0:
            out = []
            n = len(pts)
            for i, p in enumerate(pts):
                if not closed and i in (0, n - 1):
                    out.append(p)
                    continue
                a, c = pts[(i - 1) % n], pts[(i + 1) % n]
                u, w = (a - p), (c - p)
                cut = min(bend, u.length * 0.45, w.length * 0.45)
                p0, p2 = p + u.normalized() * cut, p + w.normalized() * cut
                for k in range(steps):
                    t = k / (steps - 1.0)
                    out.append((1 - t) ** 2 * p0 + 2 * t * (1 - t) * p + t * t * p2)
            pts = out
        n = len(pts)
        bm = bmesh.new()
        rings = []
        up = None
        for i, p in enumerate(pts):
            if closed:
                along = (pts[(i + 1) % n] - pts[(i - 1) % n]).normalized()
            else:
                along = (pts[min(i + 1, n - 1)] - pts[max(i - 1, 0)]).normalized()
            if up is None:
                up = Vector((0, 1, 0)) if abs(along.y) < 0.9 else Vector((1, 0, 0))
            side = along.cross(up).normalized()
            up = side.cross(along).normalized()
            rings.append([bm.verts.new(p + (side * math.cos(2 * math.pi * k / seg) + up * math.sin(2 * math.pi * k / seg) * flat) * r) for k in range(seg)])
        for i in range(n if closed else n - 1):
            a, b = rings[i], rings[(i + 1) % n]
            for k in range(seg):
                bm.faces.new((a[k], a[(k + 1) % seg], b[(k + 1) % seg], b[k]))
        if not closed:
            bm.faces.new(rings[0])
            bm.faces.new(list(reversed(rings[-1])))
        self.add(kind, bm, tint, 50.0)

    def strap(self, kind, points, w, faces, t=0.005, tint=WHITE):
        """Webbing `w` wide laid along points, the side of it that shows towards `faces`: one way for all of it, or one for each point."""
        pts = [Vector(q) for q in points]
        n = len(pts)
        ways = [Vector(faces)] * n if isinstance(faces[0], (int, float)) else [Vector(f) for f in faces]
        line, up = [], []
        for i in range(n - 1):
            a, b, c, d = pts[max(i - 1, 0)], pts[i], pts[i + 1], pts[min(i + 2, n - 1)]
            for k in range(6 if i < n - 2 else 7):
                u = k / 6.0
                line.append(0.5 * (2 * b + (c - a) * u + (2 * a - 5 * b + 4 * c - d) * u * u + (3 * b - a - 3 * c + d) * u ** 3))
                up.append(ways[i].lerp(ways[i + 1], u))
        bm = bmesh.new()
        rings = []
        for i, q in enumerate(line):
            along = (line[min(i + 1, len(line) - 1)] - line[max(i - 1, 0)]).normalized()
            side = along.cross(up[i]).normalized() * (w / 2)
            out = side.cross(along).normalized() * (t / 2)
            rings.append([bm.verts.new(q + side * s + out * o) for s, o in ((-1, 1), (1, 1), (1, -1), (-1, -1))])
        for a, b in zip(rings, rings[1:]):
            for k in range(4):
                bm.faces.new((a[k], a[(k + 1) % 4], b[(k + 1) % 4], b[k]))
        bm.faces.new(rings[0])
        bm.faces.new(list(reversed(rings[-1])))
        self.add(kind, bm, tint)

    def prism(self, kind, outline, axis, a, b, bevel=0.004, seg=1, tint=WHITE):
        """An outline drawn out from a to b along an axis: in (z, y) for x, (x, z) for y, (x, y) for z."""
        def put(p, along):
            return {"x": (along, p[1], p[0]), "y": (p[0], along, p[1]), "z": (p[0], p[1], along)}[axis]
        bm = bmesh.new()
        one = [bm.verts.new(put(p, a)) for p in outline]
        two = [bm.verts.new(put(p, b)) for p in outline]
        n = len(outline)
        bm.faces.new(one)
        bm.faces.new(list(reversed(two)))
        for i in range(n):
            bm.faces.new((one[i], one[(i + 1) % n], two[(i + 1) % n], two[i]))
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
        if bevel > 0.0:
            edges = [e for e in bm.edges if len(e.link_faces) == 2 and e.calc_face_angle(0.0) > math.radians(30)]
            bmesh.ops.bevel(bm, geom=edges, offset=bevel, segments=seg, profile=0.5, affect="EDGES", clamp_overlap=True)
        self.add(kind, bm, tint)

    def cushion(self, kind, centre, size, k=7.0, cuts=5, tint=WHITE, pinch=0.0, sag=0.0, wrinkle=0.0, pitch=0.0, yaw=0.0, roll=0.0, seed=0.0, curl=0.0):
        """Something soft: a box swollen round (the higher k the squarer), thinner towards its corners by `pinch` (a pillow), sunk in
        its middle by `sag`, rumpled by `wrinkle`, its sides brought forward by `curl`."""
        bm = bmesh.new()
        bmesh.ops.create_cube(bm, size=2.0)
        bmesh.ops.subdivide_edges(bm, edges=list(bm.edges), cuts=cuts, use_grid_fill=True)
        half = Vector(size) * 0.5
        for v in bm.verts:
            p = v.co
            q = Vector([math.copysign(abs(c) ** 0.8, c) for c in p])
            norm = (abs(q.x) ** k + abs(q.y) ** k + abs(q.z) ** k) ** (1.0 / k)
            q = q / norm
            thin = 1.0 - pinch * (abs(q.x) ** 3 * 0.5 + abs(q.z) ** 3 * 0.5 + abs(q.x * q.z) ** 2 * 0.6)
            out = Vector((q.x * half.x, q.y * half.y * thin, q.z * half.z))
            if pinch > 0.0:
                out.x *= 1.0 - 0.1 * (1.0 - abs(q.z)) * 0.4
            if q.y > 0.0 and sag > 0.0:
                out.y -= sag * (1.0 - q.x * q.x) * (1.0 - q.z * q.z)
            if wrinkle > 0.0:
                s = Vector((out.x * 5.0 + seed, out.y * 5.0, out.z * 5.0 - seed))
                out.y += wrinkle * noise.noise(s)
                out.x += wrinkle * 0.5 * noise.noise(s + Vector((9.1, 3.3, 1.7)))
            out.z += curl * out.x * out.x
            v.co = out
        bmesh.ops.transform(bm, matrix=Matrix.Translation(Vector(centre)) @ turn(pitch, yaw, roll), verts=bm.verts)
        self.add(kind, bm, tint, 80.0)

    def sheet(self, kind, nu, nv, fn, thick=0.0, tint=WHITE, both=False, flip=False, page=None):
        """A cloth or a skin: fn(u, v) -> a point, u and v 0..1, its top towards the side its u cross v points away from (or the other, `flip`);
        `page` printed across it, u to its right and v down it."""
        bm = bmesh.new()
        grid = [[bm.verts.new(Vector(fn(i / nu, j / nv))) for j in range(nv + 1)] for i in range(nu + 1)]
        for i in range(nu):
            for j in range(nv):
                bm.faces.new((grid[i][j], grid[i][j + 1], grid[i + 1][j + 1], grid[i + 1][j]))
        if page:
            u0, v0, u1, v1 = PRINTS[page]
            uv = bm.loops.layers.uv.new("UVMap")
            at = {grid[i][j]: (u0 + (u1 - u0) * i / nu, 1.0 - (v0 + (v1 - v0) * j / nv)) for i in range(nu + 1) for j in range(nv + 1)}
            for f in bm.faces:
                for loop in f.loops:
                    loop[uv].uv = at[loop.vert]
        if flip:
            bmesh.ops.reverse_faces(bm, faces=list(bm.faces))
        bm.normal_update()
        if thick > 0.0 or both:
            geom = bmesh.ops.solidify(bm, geom=list(bm.faces), thickness=max(thick, 0.004))
            del geom
            self.add(kind, bm, tint, 70.0)
        else:
            self.raw(kind, bm, tint, 70.0)

    # And what they have in common
    def handle(self, kind, a, b, out, r=0.006, tint=WHITE):
        """A bar handle between two points on a face, standing off it by `out` (a vector)."""
        a, b, out = Vector(a), Vector(b), Vector(out)
        self.tube(kind, [a, a + out, b + out, b], r, 6, bend=0.018, tint=tint)

    def bolt(self, kind, at, axis="z", r=0.009, high=0.006, tint=WHITE):
        self.cyl(kind, at, r, high, axis, 6, tint=tint)

    def unstick(self, gap=0.007):
        """Parts with a face lying in the face of an earlier one are moved off it by `gap`, so the two never flicker."""
        cells = {}
        near = gap * 0.8

        def cut(a, b):
            """How much of one triangle is over another, both counterclockwise."""
            out = a
            for i in range(3):
                (ax, ay), (bx, by) = b[i], b[(i + 1) % 3]
                kept = []
                for k in range(len(out)):
                    p, q = out[k], out[(k + 1) % len(out)]
                    sp = (bx - ax) * (p[1] - ay) - (by - ay) * (p[0] - ax)
                    sq = (bx - ax) * (q[1] - ay) - (by - ay) * (q[0] - ax)
                    if sp >= 0:
                        kept.append(p)
                    if sp * sq < 0:
                        u = sp / (sp - sq)
                        kept.append((p[0] + (q[0] - p[0]) * u, p[1] + (q[1] - p[1]) * u))
                out = kept
                if len(out) < 3:
                    return 0.0
            return 0.5 * abs(sum(out[k][0] * out[(k + 1) % len(out)][1] - out[(k + 1) % len(out)][0] * out[k][1] for k in range(len(out))))

        def faces(obj, look):
            me = obj.data
            me.calc_loop_triangles()
            for t in me.loop_triangles:
                if t.area < 1.0e-3:
                    continue
                n = t.normal
                size = (abs(n.x), abs(n.y), abs(n.z))
                w = size.index(max(size))
                a, b = ((1, 2), (2, 0), (0, 1))[w]
                pts = [me.vertices[v].co for v in t.vertices]
                flat = [(p[a], p[b]) for p in pts]
                if (flat[1][0] - flat[0][0]) * (flat[2][1] - flat[0][1]) - (flat[1][1] - flat[0][1]) * (flat[2][0] - flat[0][0]) < 0:
                    flat.reverse()
                key = (w, n[w] > 0, round(n[a] * 40), round(n[b] * 40))
                yield key, n.dot(pts[0]), flat, n.copy(), a, b, look

        def spans(flat):
            xs, ys = [p[0] for p in flat], [p[1] for p in flat]
            for x in range(math.floor(min(xs)), math.floor(max(xs)) + 1):
                for y in range(math.floor(min(ys)), math.floor(max(ys)) + 1):
                    yield x, y

        def clashes(mine, by):
            """How much of it lies in what is there already, moved by `by`, and which way those faces look."""
            total, ways = 0.0, []
            for key, d, flat, n, a, b, look in mine:
                d2 = d + n.dot(by)
                moved = [(p[0] + by[a], p[1] + by[b]) for p in flat]
                seen = set()
                lo = (min(p[0] for p in moved), min(p[1] for p in moved))
                hi = (max(p[0] for p in moved), max(p[1] for p in moved))
                for x, y in spans(moved):
                    for bin_ in range(math.floor((d2 - near) / 0.02), math.floor((d2 + near) / 0.02) + 1):
                        for other in cells.get((key, bin_, x, y), ()):
                            if id(other) in seen or abs(other[1] - d2) > near or other[3] == look:
                                continue
                            seen.add(id(other))
                            if other[4][0] >= hi[0] or other[4][1] >= hi[1] or other[5][0] <= lo[0] or other[5][1] <= lo[1]:
                                continue
                            over = cut(moved, other[2])
                            if over > 8.0e-4:
                                total += over
                                if not any(abs(n.dot(w)) > 0.98 for w in ways):
                                    ways.append(n)
            return total, ways

        moved = 0
        for obj, look in self.order:
            mine = list(faces(obj, look))
            by = Vector((0, 0, 0))
            worst, ways = clashes(mine, by)
            for _ in range(4):
                if worst <= 0.0:
                    break
                tries = [by + w * s * gap * k for w in ways for s in (1, -1) for k in (1, 2)]
                scored = [(clashes(mine, t), t) for t in tries]
                (least, others), to = min(scored, key=lambda one: one[0][0])
                if least >= worst:
                    break
                worst, ways, by = least, others, to
            if by.length > 0.0:
                obj.data.transform(Matrix.Translation(by))
                moved += 1
            for key, d, flat, n, a, b, _ in mine:
                d += n.dot(by)
                flat = [(p[0] + by[a], p[1] + by[b]) for p in flat]
                kept = (key, d, flat, look, (min(p[0] for p in flat), min(p[1] for p in flat)), (max(p[0] for p in flat), max(p[1] for p in flat)))
                for x, y in spans(flat):
                    cells.setdefault((key, math.floor(d / 0.02), x, y), []).append(kept)
        return moved

    def finish(self):
        """Joined: one object for each thing it is made of."""
        joined = []
        counts = {}
        for (kind, tint, moving), objs in self.made.items():
            for o in bpy.context.scene.objects:
                o.select_set(False)
            for o in objs:
                o.select_set(True)
            bpy.context.view_layer.objects.active = objs[0]
            if len(objs) > 1:
                bpy.ops.object.join()
            obj = bpy.context.view_layer.objects.active
            # Once for the lot
            mod = obj.modifiers.new("n", "WEIGHTED_NORMAL")
            mod.keep_sharp = True
            bpy.ops.object.modifier_apply(modifier=mod.name)
            n = counts.get(kind, 0)
            counts[kind] = n + 1
            obj.name = f"{self.name}-{kind}" + (f"-{n}" if n or moving else "") + (f"@{moving[0]}" if moving else "")
            if moving:
                pivot = G2B @ Vector(moving[1])
                obj.data.transform(Matrix.Translation(-pivot))
                obj.location = pivot
            obj.data.materials.clear()
            obj.data.materials.append(material(kind, tint))
            joined.append(obj)
        return joined

_materials = {}

def material(kind, tint):
    """What a part's colour is told to the game by: white, or what its kind's own colour is multiplied by."""
    key = (kind, tint)
    if key not in _materials:
        m = bpy.data.materials.new(kind + ("" if tint == WHITE else "_%02x%02x%02x" % tuple(int(min(max(c, 0), 1) * 255) for c in tint)))
        if m.node_tree is None:
            m.use_nodes = True
        bsdf = m.node_tree.nodes.get("Principled BSDF")
        bsdf.inputs["Base Color"].default_value = (*tint, 1.0)
        bsdf.inputs["Roughness"].default_value = KINDS[kind][1]
        _materials[key] = m
    return _materials[key]

def args():
    argv = sys.argv
    return argv[argv.index("--") + 1:] if "--" in argv else []

def export(models, title, skin=None, apart=0.0):
    """Every model built (those named, or all), written out, set out in rows in the .blend, and a picture of them if asked for.
    `apart` keeps faces from lying in one another (Prop.unstick). `skin` is given them all as made, to lay them out on a picture of their own and paint it."""
    a = args()
    glb, blend = a[0], a[1]
    picture = a[2] if len(a) > 2 else None
    only = a[3:]
    bpy.ops.wm.read_factory_settings(use_empty=True)
    made = []
    total = 0
    for fn in models:
        for prop in fn():
            if only and not any(prop.name.startswith(o) for o in only):
                for objs in prop.made.values():
                    for o in objs:
                        bpy.data.objects.remove(o)
                continue
            if apart > 0.0:
                prop.unstick(apart)
            objs = prop.finish()
            tris = 0
            for o in objs:
                o.data.calc_loop_triangles()
                tris += len(o.data.loop_triangles)
            total += tris
            print("MODEL", prop.name, tris, [o.name.split("-", 1)[1] for o in objs])
            made.append((prop.name, objs))
    print("TRIANGLES", title, total, "models", len(made))
    if skin and not only:
        skin(made)
    if not only:
        bpy.ops.export_scene.gltf(filepath=glb, export_format="GLB", export_yup=True, export_apply=True, export_lights=False,
                                  export_cameras=False)
    # Set out in rows, to be looked at
    columns = max(1, math.ceil(math.sqrt(len(made) * 1.8)))
    spacing = 3.2
    if only and made:
        spacing = 1.25 * max(max(o.dimensions[:2]) for _, objs in made for o in objs)
    for i, (_, objs) in enumerate(made):
        low = min((v.co.z for o in objs for v in o.data.vertices), default=0.0) if only else 0.0
        for o in objs:
            o.location += Vector((-(i % columns) * spacing, -(i // columns) * spacing * 1.15, -low))  # Their fronts are towards Blender's +y
    if not only:
        bpy.ops.wm.save_as_mainfile(filepath=blend, compress=True)
    if picture:
        for (kind, tint), m in _materials.items():
            c, rough, metal = KINDS[kind]
            bsdf = m.node_tree.nodes.get("Principled BSDF")
            bsdf.inputs["Base Color"].default_value = (c[0] * tint[0], c[1] * tint[1], c[2] * tint[2], 1.0)
            bsdf.inputs["Metallic"].default_value = 0.6 * metal
            if kind == "Glass":
                bsdf.inputs["Alpha"].default_value = 0.15
            if kind in ("Print", "Display"):
                tex = m.node_tree.nodes.new("ShaderNodeTexImage")
                tex.image = bpy.data.images.load(os.path.join(HERE, "..", "..", "..", "Textures", "prints.png"))
                m.node_tree.links.new(tex.outputs["Color"], bsdf.inputs["Base Color"])
                if kind == "Display":
                    m.node_tree.links.new(tex.outputs["Color"], bsdf.inputs["Emission Color"])
                    bsdf.inputs["Emission Strength"].default_value = 1.0
            if kind == "Screen":
                bsdf.inputs["Emission Color"].default_value = (*c, 1.0)
                bsdf.inputs["Emission Strength"].default_value = 1.0
        preview(picture, len(made), columns, spacing)

def preview(path, count, columns, spacing):
    scene = bpy.context.scene
    rows = (count + columns - 1) // columns
    w, d = (columns - 1) * spacing, (rows - 1) * spacing * 1.15
    floor = bpy.data.meshes.new("floor")
    bm = bmesh.new()
    bmesh.ops.create_grid(bm, x_segments=1, y_segments=1, size=60)
    bm.to_mesh(floor)
    bm.free()
    obj = bpy.data.objects.new("floor", floor)
    m = bpy.data.materials.new("floor")
    m.use_nodes = True
    m.node_tree.nodes.get("Principled BSDF").inputs["Base Color"].default_value = (0.16, 0.17, 0.18, 1)
    floor.materials.append(m)
    scene.collection.objects.link(obj)
    for at, power, size in (((-w * 0.5 + 4, 7, 9), 1500, 4), ((-w * 0.5 - 7, -1, 8), 800, 5)):
        light = bpy.data.lights.new("l", "AREA")
        light.energy = power * max(1.0, w * d / 60)
        light.size = size + max(w, d) * 0.5
        lo = bpy.data.objects.new("l", light)
        lo.location = at
        lo.rotation_euler = (Vector((-w * 0.5, -d * 0.5, 0.5)) - Vector(at)).to_track_quat("-Z", "Y").to_euler()
        scene.collection.objects.link(lo)
    world = bpy.data.worlds.new("w")
    scene.world = world
    world.use_nodes = True
    world.node_tree.nodes["Background"].inputs[0].default_value = (0.25, 0.27, 0.3, 1)
    world.node_tree.nodes["Background"].inputs[1].default_value = 0.7
    cam = bpy.data.cameras.new("c")
    cam.lens = 60
    cam.clip_start = 0.005
    co = bpy.data.objects.new("c", cam)
    target = Vector((-w * 0.5, -d * 0.5, 0.2 * spacing))
    reach = max((w + spacing) * 1.75, (d + spacing) * 2.2)
    co.location = target + Vector((0.36, 0.8, 0.5)).normalized() * reach
    co.rotation_euler = (target - co.location).to_track_quat("-Z", "Y").to_euler()
    scene.collection.objects.link(co)
    scene.camera = co
    scene.render.engine = "BLENDER_EEVEE_NEXT" if "BLENDER_EEVEE_NEXT" in [e.identifier for e in bpy.types.RenderSettings.bl_rna.properties["engine"].enum_items] else "BLENDER_EEVEE"
    scene.render.resolution_x, scene.render.resolution_y = 2200, 1300
    scene.view_settings.view_transform = "AgX"
    scene.render.filepath = path
    bpy.ops.render.render(write_still=True)
