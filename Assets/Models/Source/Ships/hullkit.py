"""How the later ships' outsides are built (you, 2026-12-13: not just a bigger box, nothing sticking out harshly, nothing floating, no
two faces in one plane): a hull is lofted through ten-sided sections -- a flat belly, flanks leaning out to an upright belt and in again
to the shoulders -- in dark steel, and armour plates are laid over every face of it, each standing a little proud with a dark seam round
it. What is on her sits in recesses cut into that (service bays, pipes, tanks) or is faired into it.

Everything in the game's frame (shiplib.py): x to starboard, y up, the bow towards -z.
"""

import math
import random

import bmesh
import bpy
from mathutils import Vector

import kit
import shiplib as s

PROUD = 0.045   # how far a plate stands off the hull under it
SEAM = 0.05     # half a seam between two plates

# The faces round a section, from its port lower flank: what sec()'s points run between.
PORT_LOW, PORT_BELT, PORT_UP, PORT_SHOULDER, ROOF, STAR_SHOULDER, STAR_UP, STAR_BELT, STAR_LOW, BELLY = range(10)
SIDES = (PORT_LOW, PORT_BELT, PORT_UP, PORT_SHOULDER, STAR_SHOULDER, STAR_UP, STAR_BELT, STAR_LOW)
ALL = SIDES + (ROOF,)
BELLY_LOW = -0.9  # (where every hull's belly is, over a way in)


def sec(belly, low, belt, y0, y1, shoulder, ys, roof, high, dx=0.0):
    """A section: the belly's half-width at `low`, the belt's from y0 to y1, the shoulder's at ys, the roof's at `high`."""
    half = [(belly, low), (belt, y0), (belt, y1), (shoulder, ys), (roof, high)]
    return [(dx - x, y) for x, y in half] + [(dx + x, y) for x, y in reversed(half)]


def mix(a, c, t):
    return [(x0 + (x1 - x0) * t, y0 + (y1 - y0) * t) for (x0, y0), (x1, y1) in zip(a, c)]


class Hull:
    """A hull in the making: lofted (its sections), plated, its openings cut through both, then finished."""

    def __init__(self, name, sections, hm, seed, thickness=0.06):
        # A long run between two unlike sections is cut into short ones: its faces are twisted, and the skin came up through the flat
        # plates over them.
        fine = [sections[0]]
        for (z0, a), (z1, c) in zip(sections, sections[1:]):
            same = max(abs(p[0] - q[0]) + abs(p[1] - q[1]) for p, q in zip(a, c)) < 1e-6
            n = 1 if same else max(1, int(round((z1 - z0) / 0.8)))
            fine += [(z0 + (z1 - z0) * k / n, mix(a, c, k / n)) for k in range(1, n)] + [(z1, c)]
        self.name = name
        self.sections = sections
        self.hm = hm
        self.rng = random.Random(seed)
        self.cuts = []
        self.boxed = []
        self.flaps = []    # (the cutter, the axis it runs out along, the way in's edge, its top)
        self.plates = {}   # by material: [(8 corners)]
        self.shell = kit.shell(name, fine, hm["dark"], thickness)

    # --- Plates -----------------------------------------------------------------------------------------------------------------
    def _plate(self, corners, material, proud):
        """A plate over four corners (in order round), standing `proud` off them, its edges cut back."""
        p = [Vector(c) for c in corners]
        n = (p[2] - p[0]).cross(p[3] - p[1])
        if n.length < 1e-6:
            return
        n.normalize()
        mid = sum(p, Vector()) / 4.0
        # Out from the hull: away from its middle line.
        centre = Vector((self.middle_x, self.middle_y(mid.z), mid.z))
        out = mid - centre
        if n.dot(out) < 0.0:
            n = -n
        edge = proud * 0.8
        outer = []
        for k in range(4):
            a = (p[(k + 1) % 4] - p[k]).normalized() + (p[(k - 1) % 4] - p[k]).normalized()
            outer.append(p[k] + n * proud + a * edge)
        self.plates.setdefault(material.name, (material, []))[1].append(([v - n * 0.02 for v in p], outer))

    middle_x = 0.0

    def middle_y(self, z):
        ys = [y for zz, o in self.sections for _, y in o if abs(zz - z) < 4.0]
        return sum(ys) / len(ys) if ys else 2.0

    def outline_at(self, z):
        for (z0, a), (z1, c) in zip(self.sections, self.sections[1:]):
            if z0 <= z <= z1:
                return mix(a, c, (z - z0) / max(z1 - z0, 1e-6))
        return self.sections[-1][1]

    def plating(self, z0, z1, faces=ALL, step=3.0, pick=None, proud=PROUD, split=2.6, skip=0.0, jitter=0.25):
        """Plates over `faces` from z0 to z1: cut at every section, in runs about `step` long, a face taller than `split` cut across."""
        stops = sorted({z0, z1} | {z for z, _ in self.sections if z0 < z < z1})
        for a, c in zip(stops, stops[1:]):
            if c - a < 0.35:
                continue
            for f in faces:
                oa, oc = self.outline_at(a), self.outline_at(c)
                g = (f + 1) % len(oa)
                n = max(1, int(round((c - a) / step)))
                cuts = [0.0] + [(k + self.rng.uniform(-jitter, jitter)) / n for k in range(1, n)] + [1.0]
                wide = Vector((oa[f][0] - oa[g][0], oa[f][1] - oa[g][1])).length
                wide2 = Vector((oc[f][0] - oc[g][0], oc[f][1] - oc[g][1])).length
                rows = max(1, int(round(max(wide, wide2) / split)))
                if min(wide, wide2) < 0.2:
                    continue
                for t0, t1 in zip(cuts, cuts[1:]):
                    for r in range(rows):
                        if self.rng.random() < skip:
                            continue
                        self._patch(a, c, oa, oc, f, g, t0, t1, r / rows, (r + 1) / rows, self._material(f, a + (c - a) * t0, pick), proud)

    def _material(self, face, z, pick):
        if pick is not None:
            chosen = pick(face, z, self.rng)
            if chosen is not None:
                return chosen
        roll = self.rng.random()
        hm = self.hm
        if face in (PORT_BELT, STAR_BELT) and roll >= 0.05:
            return hm["primary"]  # (her name and number go there)
        return hm["patch"] if roll < 0.05 else hm["bare"] if roll < 0.085 else hm["secondary"] if roll < 0.13 else hm["primary"]

    def _patch(self, a, c, oa, oc, f, g, t0, t1, v0, v1, material, proud):
        def at(t, v):
            x0 = oa[f][0] + (oa[g][0] - oa[f][0]) * v
            y0 = oa[f][1] + (oa[g][1] - oa[f][1]) * v
            x1 = oc[f][0] + (oc[g][0] - oc[f][0]) * v
            y1 = oc[f][1] + (oc[g][1] - oc[f][1]) * v
            return Vector((x0 + (x1 - x0) * t, y0 + (y1 - y0) * t, a + (c - a) * t))
        q = [at(t0, v0), at(t1, v0), at(t1, v1), at(t0, v1)]
        # Drawn in by the seam all round.
        inset = []
        for k in range(4):
            e1, e2 = q[(k + 1) % 4] - q[k], q[(k - 1) % 4] - q[k]
            if e1.length < 2.5 * SEAM or e2.length < 2.5 * SEAM:
                return
            inset.append(q[k] + e1.normalized() * SEAM + e2.normalized() * SEAM)
        self._plate(inset, material, proud)

    def face_plate(self, corners, material=None, proud=PROUD):
        """One plate over four corners given by hand (a hull's end)."""
        self._plate(corners, material or self.hm["primary"], proud)

    # --- Openings ---------------------------------------------------------------------------------------------------------------
    def open(self, lo, hi, plate_grow=0.0):
        """An opening through the skin: a box; through the plates `plate_grow` wider all round (a frame's place)."""
        self.cuts.append((lo, hi, plate_grow))

    def notch(self, hole, out, far, top=-0.45):
        """The opening round a way in's hole (x0, x1, z0, z1) in her belly, on `out` ("-x", "-z") from it to `far`, up to `top`: headroom
        for whoever walks out from under her. Boxed in past the hole -- a roof over it and a side down each edge, up to the skin -- or
        what is behind her rooms' walls is seen up it (you, 2026-12-13)."""
        x0, x1, z0, z1 = hole
        g, t = 0.02, 0.04
        # And what was cut out of her for it, a flap of its own hinged along its top (you, 2026-12-13: "there is a gap in the front of the
        # lantern for the stairs"): shut, her skin; the way in opening, it swings up flat under the roof (ShipMap::WayFlap).
        c = 0.014  # (clear of what it is cut from)
        if out == "-z":
            self.flaps.append(((x0 - g + c, -1.3, far), (x1 + g - c, top - c, z0 - c), "z", z0 - c, top - c, (x0 + x1) / 2))
        else:
            self.flaps.append(((far, -1.3, z0 - g + c), (x0 - c, top - c, z1 + g - c), "x", x0 - c, top - c, (z0 + z1) / 2))
        if out == "-z":
            self.open((x0 - g, -1.3, far), (x1 + g, top, z1 + g))
            self.boxed += [((x0 - g - t, top - 0.008, far), (x1 + g + t, top + t, z0 + 0.1)),
                           ((x0 - g - t, -1.3, far), (x0 - g + 0.008, top, z0)), ((x1 + g - 0.008, -1.3, far), (x1 + g + t, top, z0))]
        else:
            self.open((far, -1.3, z0 - g), (x1 + g, top, z1 + g))
            self.boxed += [((far, top - 0.008, z0 - g - t), (x0 + 0.1, top + t, z1 + g + t)),
                           ((far, -1.3, z0 - g - t), (x0, top, z0 - g + 0.008)), ((far, -1.3, z1 + g - 0.008), (x0, top, z1 + g + t))]

    def _box_in(self):
        # Each plate of it as much as is inside her skin: a solid a little in from that.
        for lo, hi in self.boxed:
            plate = s.box(self.name + "_notch", lo, hi, self.hm["dark"])
            inner = []
            for z, outline in self.sections:
                c = Vector((sum(x for x, _ in outline), sum(y for _, y in outline))) / len(outline)
                inner.append((z, [tuple(Vector(p) + (c - Vector(p)).normalized() * 0.035) for p in outline]))
            body = s.loft("cutter_body", inner, None, closed=True, cap_start=True, cap_end=True)
            mod = plate.modifiers.new("in", "BOOLEAN")
            mod.operation, mod.solver, mod.object = "INTERSECT", "EXACT", body
            bpy.context.view_layer.objects.active = plate
            bpy.ops.object.modifier_apply(modifier="in")
            bpy.data.objects.remove(body, do_unlink=True)

    def _flap_of(self, source, name, back=0.0):
        """The part of `source` (the skin, or plates of one paint) in each notch, as its flap's: `back` in from the cut, so the skin's
        edges are not in one plane with its plates'."""
        for lo, hi, *_ in self.flaps:
            lo, hi = tuple(v + back for v in lo), tuple(v - back for v in hi)
            piece = source.copy()
            piece.data = source.data.copy()
            bpy.context.scene.collection.objects.link(piece)
            piece.name = "fx_wayflap_" + name
            box = s.box("cutter_flap", lo, hi, None)
            bpy.context.view_layer.objects.active = piece
            mod = piece.modifiers.new("in", "BOOLEAN")
            mod.operation, mod.solver, mod.object = "INTERSECT", "EXACT", box
            for m in list(piece.modifiers):
                bpy.ops.object.modifier_apply(modifier=m.name)
            bpy.data.objects.remove(box, do_unlink=True)
            if not piece.data.polygons:
                bpy.data.objects.remove(piece, do_unlink=True)

    def _hinge_flaps(self):
        """Where each flap turns and the far end of it, on her skin: the two places the game swings it by."""
        skin = [o for o in bpy.context.scene.objects if o.name.startswith("fx_wayflap_" + self.hm["dark"].name)]
        for o in skin:
            points = [s.G2B.inverted() @ v.co for v in o.data.vertices]
            for lo, hi, axis, edge, top, mid in self.flaps:
                k = 2 if axis == "z" else 0
                hinge = min(p[k] for p in points if p.y > top - 0.007)
                low = min(p.y for p in points if p[k] > edge - 0.007)
                # (Where her skin has already risen off the belly at the hole's edge, a lip down to the belly's door there.)
                if low > BELLY_LOW + 0.06:
                    across = [p.x if axis == "z" else p.z for p in points]
                    a, c, out = min(across) + 0.003, max(across) - 0.003, edge - 0.006
                    lip = ((a, BELLY_LOW + 0.004, out - 0.04), (c, low + 0.05, out)) if axis == "z" else \
                          ((out - 0.04, BELLY_LOW + 0.004, a), (out, low + 0.05, c))
                    s.box("fx_wayflap_" + self.hm["dark"].name + "_lip", lip[0], lip[1], self.hm["dark"])
                for which, along, y in (("hinge", hinge, top), ("edge", edge, low)):
                    s.socket("wayflap_" + which, (mid, y, along) if axis == "z" else (along, y, mid))

    def finish(self):
        self._box_in()
        self._flap_of(self.shell, self.hm["dark"].name, 0.003)
        self._hinge_flaps()
        if self.cuts:
            kit.cut(self.shell, [(lo, hi) for lo, hi, _ in self.cuts])
        for material, plates in self.plates.values():
            me = bpy.data.meshes.new(self.name + "_plates")
            bm = bmesh.new()
            for base, outer in plates:
                lower = [bm.verts.new(s.b(p)) for p in base]
                upper = [bm.verts.new(s.b(p)) for p in outer]
                bm.faces.new(lower)
                bm.faces.new(upper)
                for k in range(4):
                    bm.faces.new((lower[k], lower[(k + 1) % 4], upper[(k + 1) % 4], upper[k]))
            bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
            bm.to_mesh(me)
            bm.free()
            obj = s._object(self.name + "_plates", me, material)
            self._flap_of(obj, material.name)
            # (Only the cuts that meet a plate: each boolean costs.)
            boxes = []
            for lo, hi, grow in self.cuts:
                grow += 0.005  # (back from the skin's own edge: cut in one plane, the two showed through each other)
                lo = [min(a, c) - grow for a, c in zip(lo, hi)], [max(a, c) + grow for a, c in zip(lo, hi)]
                for base, outer in plates:
                    pts = base + outer
                    if all(min(p[k] for p in pts) < lo[1][k] and max(p[k] for p in pts) > lo[0][k] for k in range(3)):
                        boxes.append((tuple(lo[0]), tuple(lo[1])))
                        break
            if boxes:
                kit.cut(obj, boxes)
        return self.shell


# --- Things set into a hull or on it ----------------------------------------------------------------------------------------------------

def pipe(points, radius, material, name="pipe", segments=10):
    """A pipe along straight runs between points, a ball at each bend."""
    for p, q in zip(points, points[1:]):
        a, c = s.b(p), s.b(q)
        d = c - a
        me = bpy.data.meshes.new(name)
        bm = bmesh.new()
        bmesh.ops.create_cone(bm, cap_ends=True, segments=segments, radius1=radius, radius2=radius, depth=d.length)
        bm.to_mesh(me)
        bm.free()
        o = s._object(name, me, material)
        o.data.transform(s.Matrix.Translation((a + c) / 2) @ d.to_track_quat("Z", "Y").to_matrix().to_4x4())
        o.data.shade_smooth()
        o.data.set_sharp_from_angle(angle=math.radians(50))
    for p in points[1:-1]:
        me = bpy.data.meshes.new(name)
        bm = bmesh.new()
        bmesh.ops.create_uvsphere(bm, u_segments=segments, v_segments=6, radius=radius * 1.02)
        bm.to_mesh(me)
        bm.free()
        o = s._object(name, me, material)
        o.data.transform(s.Matrix.Translation(s.b(p)))
        o.data.shade_smooth()


def tank(centre, radius, length, axis, body, band, name="tank", segments=20, bands=2):
    """A pressure tank, domed at both ends, strapped: `length` end to end."""
    import itertools  # noqa: F401
    dome = radius * 0.55
    straight = length - 2 * dome
    rings = [(-length / 2, 0.12), (-length / 2 + dome * 0.12, 0.5), (-length / 2 + dome * 0.45, 0.82), (-straight / 2, 1.0),
             (straight / 2, 1.0), (length / 2 - dome * 0.45, 0.82), (length / 2 - dome * 0.12, 0.5), (length / 2, 0.12)]
    me = bpy.data.meshes.new(name)
    bm = bmesh.new()
    loops = []
    for t, r in rings:
        loops.append([bm.verts.new((radius * r * math.cos(2 * math.pi * k / segments), radius * r * math.sin(2 * math.pi * k / segments), t))
                      for k in range(segments)])
    for a, c in zip(loops, loops[1:]):
        for k in range(segments):
            j = (k + 1) % segments
            bm.faces.new((a[k], a[j], c[j], c[k]))
    bm.faces.new(list(reversed(loops[0])))
    bm.faces.new(loops[-1])
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(me)
    bm.free()
    o = s._object(name, me, body)
    turn = {"y": s.Matrix.Identity(4), "x": s.Matrix.Rotation(math.radians(90), 4, "Y"), "z": s.Matrix.Rotation(math.radians(90), 4, "X")}[axis]
    o.data.transform(s.Matrix.Translation(s.b(centre)) @ turn)
    o.data.shade_smooth()
    for k in range(bands):
        t = straight * ((k + 0.5) / bands - 0.5)
        at = [centre[0], centre[1], centre[2]]
        at["xyz".index(axis)] += t
        s.cyl(name + "_strap", tuple(at), radius * 1.035, 0.16, axis, band, segments=segments)


def recess(hull, sg, x_out, y0, y1, z0, z1, depth, hm, fill="pipes"):
    """A service bay sunk into an upright side (at x sg * x_out, as wide as the belt there): its lining, and what is in it."""
    a, c = sorted((sg * (x_out - depth), sg * (x_out + 0.4)))
    hull.open((a, y0, z0), (c, y1, z1), 0.0)
    y0, y1, z0, z1 = y0 + 0.008, y1 - 0.008, z0 + 0.008, z1 - 0.008  # (its lining a little inside the hole's own edges)
    t = 0.04
    face = x_out + PROUD * 0.5
    def bx(name, d0, d1, ya, yb, za, zb, m, bevel=0.0):
        lo, hi = sorted((sg * d0, sg * d1))
        return s.box(name, (lo, ya, za), (hi, yb, zb), m, bevel=bevel)
    back = x_out - depth
    bx("recess_back", back - t, back, y0 - t, y1 + t, z0 - t, z1 + t, hm["dark"])
    for ya, yb in ((y0 - t, y0), (y1, y1 + t)):
        bx("recess_side", back, face, ya, yb, z0 - t, z1 + t, hm["secondary"])
    for za, zb in ((z0 - t, z0), (z1, z1 + t)):
        bx("recess_side", back, face, y0, y1, za, zb, hm["secondary"])
    mid = back + depth * 0.45
    length = z1 - z0
    if fill == "pipes":
        n = max(2, int((y1 - y0) / 0.3))
        for i in range(n):
            y = y0 + (y1 - y0) * (i + 0.5) / n
            r = 0.05 if i % 2 else 0.085
            s.cyl("recess_pipe", (sg * mid, y, (z0 + z1) / 2), r, length, "z", hm["bare"] if i % 3 else hm["nozzle"], segments=10)
        for k in range(max(2, int(length / 1.6))):
            z = z0 + length * (k + 0.5) / max(2, int(length / 1.6))
            bx("recess_clamp", back, mid + 0.12, y0 + 0.02, y1 - 0.02, z - 0.05, z + 0.05, hm["dark"])
    elif fill == "tanks":
        r = min((y1 - y0) / 2 - 0.06, depth * 0.5 - 0.02)
        n = max(1, int(length / (r * 5)))
        for k in range(n):
            z = z0 + length * (k + 0.5) / n
            tank((sg * (back + r + 0.03), (y0 + y1) / 2, z), r, length / n - 0.12, "z", hm["bare"], hm["dark"], "recess_tank", 16)
            for e in (-0.25, 0.25):
                bx("recess_cradle", back - 0.01, back + r * 0.6, (y0 + y1) / 2 - r * 0.7, (y0 + y1) / 2 + r * 0.7, z + e * length / n - 0.05, z + e * length / n + 0.05, hm["dark"])
    elif fill == "louvres":
        n = int((length - 0.1) / 0.22)
        for k in range(n):
            z = z0 + 0.1 + (length - 0.2) * (k + 0.5) / n
            o = s.box("louvre", (-depth * 0.4, y0 + 0.01, -0.02), (depth * 0.4, y1 - 0.01, 0.02), hm["bare"])
            s.place(o, (sg * (back + depth * 0.5), 0.0, z), yaw=sg * 35.0)


def window_frame_z(x0, x1, y0, y1, z, hm, mullions=(), w=0.12, deep=0.14, face=-1.0):
    """A window's frame on a face across the ship at z (looking out forward): round the opening and up through it, dark steel."""
    x0, x1, y0, y1 = x0 + 0.008, x1 - 0.008, y0 + 0.008, y1 - 0.008  # (a little inside the hole's own edges)
    a, c = sorted((z, z + face * deep))
    a2, c2 = sorted((z - face * 0.12, z + face * deep))
    d = hm["secondary"]
    s.box("window_frame", (x0 - w, y0 - w, a), (x1 + w, y0, c), d, bevel=0.02)
    s.box("window_frame", (x0 - w, y1, a), (x1 + w, y1 + w, c), d, bevel=0.02)
    s.box("window_frame", (x0 - w, y0, a), (x0, y1, c), d, bevel=0.02)
    s.box("window_frame", (x1, y0, a), (x1 + w, y1, c), d, bevel=0.02)
    for x in mullions:
        s.box("window_mullion", (x - 0.045, y0, a2), (x + 0.045, y1, c2), d)


def window_frame_x(sg, x, y0, y1, z0, z1, hm, w=0.1, deep=0.1):
    """The same on a side at sg * x."""
    y0, y1, z0, z1 = y0 + 0.008, y1 - 0.008, z0 + 0.008, z1 - 0.008
    a, c = sorted((sg * (x - 0.03), sg * (x + deep)))
    for ya, yb, za, zb in ((y0 - w, y0, z0 - w, z1 + w), (y1, y1 + w, z0 - w, z1 + w), (y0, y1, z0 - w, z0), (y0, y1, z1, z1 + w)):
        s.box("window_frame", (a, ya, za), (c, yb, zb), hm["secondary"], bevel=0.015)


def rcs(at, hm, up=1.0, yaw=0.0, size=0.42):
    """A thruster quad: a low faired block on a face, a nozzle out of its top and one out of each side."""
    x, y, z = at
    h = 0.26
    kit.slab("rcs_fairing", [(x - size, y - 0.05, z - size * 1.5), (x + size, y - 0.05, z - size * 1.5), (x + size, y - 0.05, z + size * 1.5), (x - size, y - 0.05, z + size * 1.5)],
             [(x - size * 0.6, y + h, z - size * 0.9), (x + size * 0.6, y + h, z - size * 0.9), (x + size * 0.6, y + h, z + size * 0.9), (x - size * 0.6, y + h, z + size * 0.9)],
             hm["secondary"])
    for dz in (-size * 0.45, size * 0.45):
        s.cyl("rcs_nozzle", (x, y + h + 0.03, z + dz), 0.09, 0.1, "y", hm["nozzle"], segments=12)


def radiator(corners_fn, hm, ribs=10):
    """A heat radiator lying on a face: corners_fn(u, v, off) gives a point on it (u along, v across, 0..1) `off` out from it."""
    def quad(u0, u1, v0, v1, o0, o1, m, name):
        kit.slab(name, [corners_fn(u0, v0, o0), corners_fn(u1, v0, o0), corners_fn(u1, v1, o0), corners_fn(u0, v1, o0)],
                 [corners_fn(u0, v0, o1), corners_fn(u1, v0, o1), corners_fn(u1, v1, o1), corners_fn(u0, v1, o1)], m)
    quad(0.0, 1.0, 0.0, 1.0, 0.02, 0.09, hm["dark"], "radiator_bed")
    for k in range(ribs):
        u0 = (k + 0.15) / ribs
        u1 = (k + 0.85) / ribs
        quad(u0, u1, 0.05, 0.95, 0.07, 0.15, hm["bare"], "radiator_fin")


def on_face(hull, face, z0, z1, v0=0.0, v1=1.0):
    """corners_fn for radiator(): a patch of a hull's face from z0 to z1, v0 to v1 across it."""
    def at(u, v, off):
        z = z0 + (z1 - z0) * u
        o = hull.outline_at(z)
        p, q = o[face], o[(face + 1) % len(o)]
        t = v0 + (v1 - v0) * v
        x, y = p[0] + (q[0] - p[0]) * t, p[1] + (q[1] - p[1]) * t
        nx, ny = q[1] - p[1], -(q[0] - p[0])
        ln = math.hypot(nx, ny)
        nx, ny = nx / ln, ny / ln
        if nx * (x - hull.middle_x) + ny * (y - 2.5) < 0:
            nx, ny = -nx, -ny
        return (x + nx * off, y + ny * off, z)
    return at


def dome(at, radius, material, ring, name="sensor_dome"):
    """A sensor's dome on a roof, on its ring."""
    x, y, z = at
    s.cyl(name + "_ring", (x, y + 0.05, z), radius * 1.18, 0.22, "y", ring, segments=24)
    me = bpy.data.meshes.new(name)
    bm = bmesh.new()
    bmesh.ops.create_uvsphere(bm, u_segments=20, v_segments=12, radius=radius)
    geom = [v for v in bm.verts if v.co.z < -0.01]
    bmesh.ops.delete(bm, geom=geom, context="VERTS")
    bm.to_mesh(me)
    bm.free()
    o = s._object(name, me, material)
    o.data.transform(s.Matrix.Translation(s.b((x, y + 0.14, z))))
    o.data.shade_smooth()


def hazard_edges(edges, hm, y=-0.985, w=0.3):
    """Hazard paint along an opening's edges underneath: each (x0, x1, z0, z1), its longer way striped."""
    for x0, x1, z0, z1 in edges:
        along_x = (x1 - x0) > (z1 - z0)
        if along_x:  # (back from the opening's own edge)
            z0, z1 = z0 + 0.008, z1 - 0.008
        else:
            x0, x1 = x0 + 0.008, x1 - 0.008
        n = max(1, int(round(((x1 - x0) if along_x else (z1 - z0)) / 0.6)))
        for i in range(n):
            t0, t1 = i / n, (i + 1) / n
            lo = (x0 + (x1 - x0) * t0, y, z0) if along_x else (x0, y, z0 + (z1 - z0) * t0)
            hi = (x0 + (x1 - x0) * t1, y + 0.1, z1) if along_x else (x1, y + 0.1, z0 + (z1 - z0) * t1)
            s.box("hazard", lo, hi, hm["hazard_y"] if i % 2 == 0 else hm["hazard_k"])


def container(x0, x1, y0, y1, z0, z1, material, hm):
    """A cargo container clamped on a hull's back: its body, ribs down its sides and over its lid, its corner posts, its clamps."""
    s.box("container", (x0, y0, z0), (x1, y1, z1), material)
    r = 0.04
    n = max(2, int(round((z1 - z0) / 0.55)))
    for k in range(1, n):
        z = z0 + (z1 - z0) * k / n
        s.box("container_rib", (x0 - r, y0 + 0.12, z - 0.06), (x1 + r, y1 + r, z + 0.06), material)
    for x in (x0, x1):
        for z in (z0, z1):
            s.box("container_post", (x - 0.09, y0 - 0.04, z - 0.09), (x + 0.09, y1 + 0.08, z + 0.09), hm["dark"], bevel=0.02)
    for x in (x0, x1):
        s.box("container_rail", (x - 0.07, y1 - 0.04, z0 + 0.09), (x + 0.07, y1 + 0.07, z1 - 0.09), hm["dark"])
        s.box("container_rail", (x - 0.07, y0 - 0.04, z0 + 0.09), (x + 0.07, y0 + 0.1, z1 - 0.09), hm["dark"])
    for z in (z0, z1):
        s.box("container_rail", (x0 + 0.09, y1 - 0.04, z - 0.07), (x1 - 0.09, y1 + 0.07, z + 0.07), hm["dark"])


def truss(x, y0, y1, z0, z1, material, half=0.3, bay=1.2):
    """A girder of tubes along z: four chords, braces between them."""
    r = 0.055
    for sx in (-half, half):
        for y in (y0, y1):
            s.cyl("truss_chord", (x + sx, y, (z0 + z1) / 2), r, z1 - z0, "z", material, segments=8)
    n = max(1, int(round((z1 - z0) / bay)))
    for k in range(n + 1):
        z = z0 + (z1 - z0) * k / n
        for sx in (-half, half):
            s.cyl("truss_post", (x + sx, (y0 + y1) / 2, z), r * 0.8, y1 - y0, "y", material, segments=8)
        for y in (y0, y1):
            s.cyl("truss_tie", (x, y, z), r * 0.8, 2 * half, "x", material, segments=8)
        if k < n:
            z2 = z0 + (z1 - z0) * (k + 1) / n
            for sx in (-half, half):
                pipe([(x + sx, y0 if k % 2 else y1, z), (x + sx, y1 if k % 2 else y0, z2)], r * 0.7, material, "truss_brace", 6)


def face_text(hull, face, z, v, words, height, material):
    """Lettering painted on a side of the hull that leans: its middle at z, its baseline v of the way across the face."""
    at = on_face(hull, face, z - 1.0, z + 1.0)
    port = face < ROOF
    centre = Vector(at(0.5, v, PROUD + 0.006))
    up = Vector(at(0.5, 1.0, 0.0)) - Vector(at(0.5, 0.0, 0.0))
    up = (up if up.y > 0 else -up).normalized()
    along = Vector((0.0, 0.0, 1.0 if port else -1.0))       # (the way it reads, to whoever looks at that side)
    out = along.cross(up).normalized()
    o = s.text("name", words, (0.0, 0.0, 0.0), 0.0, height, material, depth=0.004)  # (facing -z, reading towards -x)
    m = s.Matrix.Identity(4)
    for r in range(3):
        m[r][0], m[r][1], m[r][2] = -along[r], up[r], -out[r]
    m.translation = centre
    o.data.transform(s.G2B @ m @ s.G2B.inverted())
    return o
