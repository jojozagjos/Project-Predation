"""Helpers for building the ships' models in Blender from a script"""

import math
import re
import sys

import bmesh
import bpy
from mathutils import Matrix, Vector, noise

# The game's frame to Blender's
G2B = Matrix(((1, 0, 0, 0), (0, 0, -1, 0), (0, 1, 0, 0), (0, 0, 0, 1)))

def b(p):
    """A point in the game's frame, in Blender's."""
    return Vector((p[0], -p[2], p[1]))

def reset():
    bpy.ops.wm.read_factory_settings(use_empty=True)

_materials = {}

def mat(name, colour, rough=0.6, metal=0.0, glow=None, glow_strength=1.0, **extras):
    """A material once by name: its colour, roughness, metalness, glow, and the game's own properties (extras)."""
    if name in _materials:
        return _materials[name]
    m = bpy.data.materials.new(name)
    if m.node_tree is None:
        m.use_nodes = True
    bsdf = m.node_tree.nodes.get("Principled BSDF")
    bsdf.inputs["Base Color"].default_value = (colour[0], colour[1], colour[2], 1.0)
    bsdf.inputs["Roughness"].default_value = rough
    bsdf.inputs["Metallic"].default_value = metal
    if glow is not None:
        bsdf.inputs["Emission Color"].default_value = (glow[0], glow[1], glow[2], 1.0)
        bsdf.inputs["Emission Strength"].default_value = glow_strength
    m.diffuse_color = (colour[0], colour[1], colour[2], 1.0)
    for key, value in extras.items():
        m[key] = value
    _materials[name] = m
    return m

def _object(name, mesh_data, material, collection=None):
    obj = bpy.data.objects.new(name, mesh_data)
    (collection or bpy.context.scene.collection).objects.link(obj)
    if material is not None:
        obj.data.materials.append(material)
    return obj

def _bevel(obj, width, segments=1, angle=40.0):
    if width <= 0.0:
        return
    mod = obj.modifiers.new("bevel", "BEVEL")
    mod.width = width
    mod.segments = segments
    mod.limit_method = "ANGLE"
    mod.angle_limit = math.radians(angle)
    mod.harden_normals = False

def box(name, lo, hi, material, bevel=0.0, segments=1):
    """A box between two corners in the game's frame."""
    lo_b = b(lo)
    hi_b = b(hi)
    mn = Vector((min(lo_b.x, hi_b.x), min(lo_b.y, hi_b.y), min(lo_b.z, hi_b.z)))
    mx = Vector((max(lo_b.x, hi_b.x), max(lo_b.y, hi_b.y), max(lo_b.z, hi_b.z)))
    me = bpy.data.meshes.new(name)
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=1.0)
    for v in bm.verts:
        v.co = Vector((mn.x + (v.co.x + 0.5) * (mx.x - mn.x), mn.y + (v.co.y + 0.5) * (mx.y - mn.y), mn.z + (v.co.z + 0.5) * (mx.z - mn.z)))
    bm.to_mesh(me)
    bm.free()
    obj = _object(name, me, material)
    max_bevel = 0.45 * min(mx.x - mn.x, mx.y - mn.y, mx.z - mn.z)
    _bevel(obj, min(bevel, max_bevel), segments)
    return obj

def turned_box(name, centre, size, yaw, material, bevel=0.0, pitch=0.0, roll=0.0, segments=1):
    """A box of a size about its middle, turned yaw degrees about up (0 its front to -z), then pitched about its own x."""
    obj = box(name, (-size[0] / 2, -size[1] / 2, -size[2] / 2), (size[0] / 2, size[1] / 2, size[2] / 2), material, bevel, segments)
    place(obj, centre, yaw, pitch, roll)
    return obj

def game_matrix(at, yaw=0.0, pitch=0.0, roll=0.0):
    """A place and turn in the game's frame: yaw about up as the game has it (TurnFromDegrees: positive to the right, 0 facing
    -z, 90 facing +x), then pitch about x (positive up), roll about z."""
    rot = Matrix.Rotation(math.radians(-yaw), 4, "Y") @ Matrix.Rotation(math.radians(pitch), 4, "X") @ Matrix.Rotation(math.radians(roll), 4, "Z")
    return Matrix.Translation(Vector(at)) @ rot

def place(obj, at, yaw=0.0, pitch=0.0, roll=0.0):
    """Moves an object built about the game's origin to a place and turn in the game's frame."""
    m = G2B @ game_matrix(at, yaw, pitch, roll) @ G2B.inverted()
    obj.data.transform(m)
    obj.data.update()
    return obj

def cyl(name, centre, radius, length, axis, material, segments=16, bevel=0.0, cap=True, smooth=True, radius2=None, wall=0.0):
    """A cylinder (or a cone, radius2) along one of the game's axes ('x', 'y' or 'z') about its middle. Open (cap=False), give it
    a wall: a skin alone is seen from outside only, and the far side of the inside is missing (a bell looked like a sheet)."""
    me = bpy.data.meshes.new(name)
    bm = bmesh.new()
    bmesh.ops.create_cone(bm, cap_ends=cap, cap_tris=False, segments=segments, radius1=radius,
                          radius2=radius if radius2 is None else radius2, depth=length)
    bm.to_mesh(me)
    bm.free()
    obj = _object(name, me, material)
    # Blender's cone runs along its z
    turn = {"y": Matrix.Identity(4), "x": Matrix.Rotation(math.radians(90), 4, "Y"), "z": Matrix.Rotation(math.radians(90), 4, "X")}[axis]
    obj.data.transform(Matrix.Translation(b(centre)) @ turn)
    if smooth:
        obj.data.shade_smooth()
        obj.data.set_sharp_from_angle(angle=math.radians(40))
    _bevel(obj, bevel)
    if wall > 0.0:
        sol = obj.modifiers.new("wall", "SOLIDIFY")
        sol.thickness = wall
        sol.offset = -1.0
        sol.use_even_offset = True
    return obj

def soft(name, lo, hi, material, k=6.0, cuts=6, pinch=0.0, sag=0.0, wrinkle=0.0, seed=0.0):
    """Something stuffed between two corners in the game's frame: squarer the higher k, thinner at its ends by `pinch`, sunk in
    its middle by `sag`, rumpled by `wrinkle`."""
    me = bpy.data.meshes.new(name)
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=2.0)
    bmesh.ops.subdivide_edges(bm, edges=list(bm.edges), cuts=cuts, use_grid_fill=True)
    half = [abs(h - l) / 2 for l, h in zip(lo, hi)]
    mid = [(h + l) / 2 for l, h in zip(lo, hi)]
    for v in bm.verts:
        q = [math.copysign(abs(c) ** 0.8, c) for c in (v.co.x, v.co.z, -v.co.y)]
        norm = sum(abs(c) ** k for c in q) ** (1.0 / k)
        q = [c / norm for c in q]
        thin = 1.0 - pinch * (abs(q[0]) ** 3 * 0.5 + abs(q[2]) ** 3 * 0.5 + (q[0] * q[2]) ** 2 * 0.6)
        p = [q[0] * half[0], q[1] * half[1] * thin, q[2] * half[2]]
        if q[1] > 0.0:
            p[1] -= sag * (1.0 - q[0] ** 2) * (1.0 - q[2] ** 2)
            p[1] += wrinkle * noise.noise(Vector((p[0] * 6.0 + seed, p[1] * 5.0, p[2] * 6.0 - seed)))
        v.co = b([m + c for m, c in zip(mid, p)])
    bm.to_mesh(me)
    bm.free()
    obj = _object(name, me, material)
    obj.data.shade_smooth()
    return obj

def skin(name, nu, nv, fn, material, thick):
    """A cloth: fn(u, v), u and v 0..1, a point in the game's frame."""
    me = bpy.data.meshes.new(name)
    bm = bmesh.new()
    grid = [[bm.verts.new(b(fn(i / nu, j / nv))) for j in range(nv + 1)] for i in range(nu + 1)]
    for i in range(nu):
        for j in range(nv):
            bm.faces.new((grid[i][j], grid[i + 1][j], grid[i + 1][j + 1], grid[i][j + 1]))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(me)
    bm.free()
    obj = _object(name, me, material)
    obj.data.shade_smooth()
    sol = obj.modifiers.new("thick", "SOLIDIFY")
    sol.thickness = thick
    sol.offset = 0.0
    return obj

def ring(name, centre, radius, thick, axis, material, segments=20, sides=8):
    """A hoop about one of the game's axes."""
    me = bpy.data.meshes.new(name)
    bm = bmesh.new()
    loops = []
    for i in range(segments):
        a = 2 * math.pi * i / segments
        loop = []
        for j in range(sides):
            t = 2 * math.pi * j / sides
            r, o = radius + thick * math.cos(t), thick * math.sin(t)
            u, w = r * math.cos(a), r * math.sin(a)
            p = {"x": (o, u, w), "y": (u, o, w), "z": (u, w, o)}[axis]
            loop.append(bm.verts.new(b([c + d for c, d in zip(centre, p)])))
        loops.append(loop)
    for i in range(segments):
        for j in range(sides):
            n, m = (i + 1) % segments, (j + 1) % sides
            bm.faces.new((loops[i][j], loops[n][j], loops[n][m], loops[i][m]))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(me)
    bm.free()
    obj = _object(name, me, material)
    obj.data.shade_smooth()
    return obj

def turned_shape(name, at, profile, material, segments, flute=None):
    """A shape turned about z, open at both ends: (radius, how far along z) in turn. flute(i): how much every other rib of point i
    stands in from its radius."""
    me = bpy.data.meshes.new(name)
    bm = bmesh.new()
    rings = []
    for i, (r, z) in enumerate(profile):
        ring = []
        for k in range(segments):
            a = 2 * math.pi * k / segments
            rr = r - (flute(i) if flute and k % 2 else 0.0)
            ring.append(bm.verts.new(b((at[0] + rr * math.cos(a), at[1] + rr * math.sin(a), at[2] + z))))
        rings.append(ring)
    for lo, hi in zip(rings, rings[1:]):
        for k in range(segments):
            n = (k + 1) % segments
            bm.faces.new((lo[k], lo[n], hi[n], hi[k]))
    bm.to_mesh(me)
    bm.free()
    obj = _object(name, me, material)
    obj.data.shade_smooth()
    obj.data.set_sharp_from_angle(angle=math.radians(35))
    return obj

def bell(name, throat, length, r_throat, r_exit, material, back, glow_name=None, glow=None, segments=20):
    """An engine's bell opening aft (+z) from its throat (x, y, z): curved, a rolled lip, hoops round it, cooling ribs down its inside
    to a narrow throat, and behind that the ringed plate its fuel comes through; the slots in it are the burn's glow (glow_name:
    fx_engine_glow..., lit by the game)."""
    x, y, z = throat
    around = max(segments, 24) * 2
    neck = r_throat * 0.8
    neck_at = min(length * 0.16, r_throat * 0.5)
    wall = min(0.04, r_throat * 0.06)

    def curve(t):
        return neck + (r_exit - neck) * (1.0 - (1.0 - t) ** 2.1) ** 0.9 if t > 0.0 else neck

    steps = 9
    inner = [(curve(k / steps) - wall, neck_at + (length - neck_at) * k / steps) for k in range(steps + 1)]
    outer = [(max(r + wall * 2.0, r_throat * (1.0 - 0.1 * min(p / length * 4.0, 1.0))), p) for r, p in inner]
    turned_shape(name, throat, [(r_throat, 0.0)] + outer, material, segments * 2)
    turned_shape(name + "_lip", throat, [(r_exit + wall * 0.9, length - wall * 2), (r_exit + wall * 1.9, length - wall), (r_exit + wall * 1.7, length + wall * 0.6),
                                         (r_exit + wall * 0.3, length + wall), (r_exit - wall * 0.9, length + wall * 0.3), (r_exit - wall * 1.2, length - wall)],
                 material, segments * 2)
    for t in (0.32, 0.66):
        r = curve(t) + wall
        p = neck_at + (length - neck_at) * t
        turned_shape(name + "_hoop", throat, [(r, p - wall * 1.2), (r + wall * 1.4, p - wall * 0.8), (r + wall * 1.4, p + wall * 0.8), (r + wall * 0.4, p + wall * 1.2)],
                     back, segments * 2)
    # Turned the other way round, seen from inside
    rib = max(r_throat * 0.035, 0.01)
    turned_shape(name + "_ribs", throat, list(reversed(inner)), material, around, flute=lambda i: rib if 0 < i else 0.0)
    chamber = r_throat * 0.95
    turned_shape(name + "_throat", throat, [(neck - wall, neck_at), (neck, neck_at * 0.72), (chamber, 0.045), (chamber, 0.02)], back, segments * 2)
    cyl(name + "_back", (x, y, z + 0.015), chamber, 0.03, "z", back, segments=segments * 2)
    ring_wide = r_throat * 0.045
    slots = (0.74, 0.55, 0.36, 0.17)
    for k, share in enumerate(slots[:-1]):
        mid = r_throat * (share + slots[k + 1]) * 0.5
        turned_shape(name + "_plate", throat, [(mid + ring_wide, 0.03), (mid + ring_wide, 0.055), (mid - ring_wide, 0.055), (mid - ring_wide, 0.03)], material, segments * 2)
    if glow_name:
        me = bpy.data.meshes.new(glow_name)
        bm = bmesh.new()
        for share in slots:
            mid = r_throat * share
            made = [[bm.verts.new(b((x + r * math.cos(2 * math.pi * k / (segments * 2)), y + r * math.sin(2 * math.pi * k / (segments * 2)), z + 0.034)))
                     for k in range(segments * 2)] for r in (mid + ring_wide, mid - ring_wide)]
            for k in range(segments * 2):
                n = (k + 1) % (segments * 2)
                bm.faces.new((made[0][k], made[0][n], made[1][n], made[1][k]))
        bm.to_mesh(me)
        bm.free()
        _object(glow_name, me, glow)

def octagon(half, low, high, cut):
    """A section across something long, (x, y): eight points round, its corners cut by `cut`."""
    return [(-half + cut, low), (-half, low + cut), (-half, high - cut), (-half + cut, high),
            (half - cut, high), (half, high - cut), (half, low + cut), (half - cut, low)]

def thruster(name, at, half, length, body, band, nozzle, back, glow_name, glow, segments=20):
    """A thruster pod (the ship's and the shuttle's the same make): an eight-sided body from its nose to its aft face at z, its
    nose drawn in, a band round it, and a bell out of its aft face. `at` is the middle of its aft face; `half` its half-width."""
    x, y, z = at
    sec = lambda h, zz: (zz, [(x + px, y + py) for px, py in octagon(h, -h, h, h * 0.38)])  # noqa: E731
    loft(name, [sec(half * 0.72, z - length), sec(half, z - length + half * 0.6), sec(half, z - half * 0.35), sec(half * 0.86, z)], body,
         closed=True, cap_start=True, cap_end=True)
    zb = z - length * 0.55
    loft(name + "_band", [(zb - 0.05 * half, [(x + px, y + py) for px, py in octagon(half * 1.03, -half * 1.03, half * 1.03, half * 0.39)]),
                          (zb + 0.05 * half, [(x + px, y + py) for px, py in octagon(half * 1.03, -half * 1.03, half * 1.03, half * 0.39)])],
         band, closed=True)
    bell(name + "_bell", (x, y, z - 0.02), half * 1.1, half * 0.62, half * 0.84, nozzle, back, glow_name, glow, segments)

def cirra_mark(name, at, height, yaw, letters, bar):
    """The CIRRA mark painted flat (as KestrelStation's DrawLogo draws it on its signs: five squared letters, an orange bar low in
    the A), its middle at `at`, `height` tall, its face towards yaw (0: -z). About 4.47 times as wide as it is tall."""
    t, w, gap = 0.17, 0.86, 0.16
    total = w * 3 + t + w * 1.25 + gap * 4
    lp, bp = [], []
    rr = t * 0.9

    def rect(x0, y0, x1, y1, into=lp):
        into.append([(x0, y0), (x1, y0), (x1, y1), (x0, y1)])

    def disc(cx_, cy_, rad):
        lp.append([(cx_ + rad * math.cos(2 * math.pi * k / 12), cy_ + rad * math.sin(2 * math.pi * k / 12)) for k in range(12)])

    def rounded(x0, y0, x1, y1):
        rect(x0 + rr, y0, x1 - rr, y1)
        rect(x0, y0 + rr, x1, y1 - rr)
        for cx_, cy_ in ((x0 + rr, y0 + rr), (x1 - rr, y0 + rr), (x0 + rr, y1 - rr), (x1 - rr, y1 - rr)):
            disc(cx_, cy_, rr)

    cx, top, bottom = -total / 2, 0.0, 1.0  # As on the canvas
    rounded(cx, top, cx + t * 1.6, bottom)
    rect(cx + t, top, cx + w, top + t)
    rect(cx + t, bottom - t, cx + w, bottom)
    cx += w + gap
    rect(cx, top, cx + t, bottom)
    cx += t + gap
    for _ in range(2):
        mid = top + 0.56
        rect(cx, top, cx + t, bottom)
        rect(cx, top, cx + w - rr, top + t)
        rounded(cx + w - t * 1.6, top, cx + w, mid)
        rect(cx, mid - t, cx + w - rr, mid)
        lp.append([(cx + w * 0.32, mid - t), (cx + w * 0.32 + t * 1.3, mid - t), (cx + w + t * 0.2, bottom), (cx + w - t * 1.1, bottom)])
        cx += w + gap
    aw = w * 1.25
    ax = cx + aw * 0.5
    lp.append([(ax - t * 0.6, top), (ax + t * 0.6, top), (cx + t * 1.3, bottom), (cx, bottom)])
    lp.append([(ax - t * 0.6, top), (ax + t * 0.6, top), (cx + aw, bottom), (cx + aw - t * 1.3, bottom)])
    b0, b1 = top + 0.72, top + 0.86

    def inner(yy, left):
        along = (yy - top)
        return ax - (ax - cx - t * 1.3) * along + t * 0.2 if left else ax + (cx + aw - t * 1.3 - ax) * along - t * 0.2

    bp.append([(inner(b0, True), b0), (inner(b0, False), b0), (inner(b1, False), b1), (inner(b1, True), b1)])
    made = []
    for polys, material, suffix in ((lp, letters, ""), (bp, bar, "_bar")):
        me = bpy.data.meshes.new(name + suffix)
        bm = bmesh.new()
        for poly in polys:
            # Into the mark's own plane (Blender's xy, facing +z)
            pts = [(px * height, (0.5 - py) * height) for px, py in poly]
            area = sum(pts[i][0] * pts[(i + 1) % len(pts)][1] - pts[(i + 1) % len(pts)][0] * pts[i][1] for i in range(len(pts)))
            if area < 0:
                pts.reverse()
            bm.faces.new([bm.verts.new((px, py, 0.0)) for px, py in pts])
        bm.to_mesh(me)
        bm.free()
        obj = _object(name + suffix, me, material)
        obj.data.transform(Matrix.Rotation(math.radians(90), 4, "X"))
        place(obj, at, yaw + 180.0)
        made.append(obj)
    return made

def loft(name, sections, material, closed=True, cap_start=False, cap_end=False, bevel=0.0):
    """A skin through outlines across the ship: [(z, [(x, y), ...]), ...], each the same number of points, in order round."""
    me = bpy.data.meshes.new(name)
    bm = bmesh.new()
    rings = []
    for z, outline in sections:
        rings.append([bm.verts.new(b((x, y, z))) for x, y in outline])
    count = len(sections[0][1])
    edges = count if closed else count - 1
    for a, c in zip(rings, rings[1:]):
        for i in range(edges):
            j = (i + 1) % count
            bm.faces.new((a[i], a[j], c[j], c[i]))
    if cap_start:
        bm.faces.new(list(reversed(rings[0])))
    if cap_end:
        bm.faces.new(rings[-1])
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(me)
    bm.free()
    obj = _object(name, me, material)
    _bevel(obj, bevel)
    return obj

def plate(name, corners, thick, material, bevel=0.0):
    """A plate of a thickness from four corners in the game's frame (in order round), thickened along its normal outward."""
    me = bpy.data.meshes.new(name)
    bm = bmesh.new()
    verts = [bm.verts.new(b(c)) for c in corners]
    face = bm.faces.new(verts)
    bmesh.ops.recalc_face_normals(bm, faces=[face])
    res = bmesh.ops.extrude_face_region(bm, geom=[face])
    moved = [e for e in res["geom"] if isinstance(e, bmesh.types.BMVert)]
    n = face.normal.copy()
    bmesh.ops.translate(bm, verts=moved, vec=n * thick)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(me)
    bm.free()
    obj = _object(name, me, material)
    _bevel(obj, bevel)
    return obj

def text(name, words, at, yaw, height, material, depth=0.01, align="CENTER"):
    """Lettering standing upright, its face towards yaw (0: facing -z), its baseline's middle at `at`."""
    curve = bpy.data.curves.new(name, "FONT")
    curve.body = words
    curve.align_x = align
    curve.size = height
    curve.extrude = depth * 0.5
    curve.fill_mode = "BOTH"
    obj = bpy.data.objects.new(name, curve)
    bpy.context.scene.collection.objects.link(obj)
    obj.data.materials.append(material)
    bpy.context.view_layer.objects.active = obj
    for o in bpy.context.scene.objects:
        o.select_set(o == obj)
    bpy.ops.object.convert(target="MESH")
    obj = bpy.context.view_layer.objects.active
    # Lettering lies in Blender's xy plane facing +z
    obj.data.transform(Matrix.Rotation(math.radians(90), 4, "X"))
    place(obj, at, yaw + 180.0)
    return obj

def socket(name, at, yaw=0.0, pitch=0.0, roll=0.0):
    """An empty where something goes: at a place, turned (yaw about up, 0 its front -z; then pitch about its x)."""
    e = bpy.data.objects.new(name, None)
    e.empty_display_type = "ARROWS"
    e.empty_display_size = 0.25
    bpy.context.scene.collection.objects.link(e)
    e.matrix_world = G2B @ game_matrix(at, yaw, pitch, roll) @ G2B.inverted()
    return e

def boxpart(name, centre, size, yaw=0.0, pitch=0.0, roll=0.0, hidden=False):
    """A box the game makes a part of (GltfImport): its middle, its size in the game's frame, turned as socket() turns."""
    e = socket(name, centre, yaw, pitch, roll)
    e.empty_display_type = "CUBE"
    e.empty_display_size = 1.0
    e.matrix_world = e.matrix_world @ Matrix.Diagonal((size[0] / 2, size[2] / 2, size[1] / 2, 1.0))
    e["box"] = [float(size[0]), float(size[1]), float(size[2])]
    if hidden:
        e["hidden"] = 1
    return e

def boxpart_axes(name, centre, size, x_axis, y_axis, hidden=False):
    """A box part as boxpart() makes, turned any way: its own x along x_axis and its y along y_axis (made square to x), in the
    game's frame -- a slab laid along a face of a hull that leans two ways at once."""
    x = Vector(x_axis).normalized()
    y = Vector(y_axis)
    y = (y - x * y.dot(x)).normalized()
    z = x.cross(y)
    m = Matrix.Identity(4)
    for r in range(3):
        m[r][0], m[r][1], m[r][2] = x[r], y[r], z[r]
    m.translation = Vector(centre)
    e = socket(name, (0.0, 0.0, 0.0))
    e.empty_display_type = "CUBE"
    e.empty_display_size = 1.0
    e.matrix_world = G2B @ m @ G2B.inverted() @ Matrix.Diagonal((size[0] / 2, size[2] / 2, size[1] / 2, 1.0))
    e["box"] = [float(size[0]), float(size[1]), float(size[2])]
    if hidden:
        e["hidden"] = 1
    return e

def mirror_x(obj, name=None):
    """A copy of an object mirrored across the ship's middle (port to starboard)."""
    copy = obj.copy()
    copy.data = obj.data.copy()
    copy.name = name or obj.name + "_m"
    bpy.context.scene.collection.objects.link(copy)
    copy.data.transform(Matrix.Scale(-1, 4, Vector((1, 0, 0))))
    copy.data.flip_normals()
    return copy

# The hangar's room behind the shuttle, on every ship: what is aft of the line across it stands this much further back
BAY_LINE, BAY_MORE = 19.0, 2.5

def lengthen_bay():
    """The hangar stretched at its line, in the hull and in the rooms alike, everything aft of it moved with it."""
    for o in bpy.context.scene.objects:
        if o.type == "MESH":
            m = o.matrix_world.copy()
            back = m.inverted()
            for v in o.data.vertices:
                p = m @ v.co
                if p.y < -BAY_LINE:
                    p.y -= BAY_MORE
                    v.co = back @ p
        elif o.type == "EMPTY":
            m = o.matrix_world.copy()
            at = -m.translation.y
            reach = [abs(m[1][c]) for c in range(3)] if o.get("box") is not None else [0.0, 0.0, 0.0]
            half = sum(reach)
            if at - half >= BAY_LINE - 1.0e-4:
                m.translation.y -= BAY_MORE
            elif at + half > BAY_LINE + 1.0e-4:
                k = reach.index(max(reach))
                longer = (reach[k] + BAY_MORE / 2) / reach[k]
                for r in range(3):
                    m[r][k] *= longer
                m.translation.y -= BAY_MORE / 2
                size = list(o["box"])
                own = (0, 2, 1)[k]
                size[own] *= longer
                o["box"] = size
            o.matrix_world = m

def finish(glb_path, blend_path, join=True, bay=False):
    """Modifiers applied, the drawn objects joined by material and by what the game reads in their names, then saved and exported."""
    scene = bpy.context.scene
    # All at once: one at a time takes minutes over a ship's thousands of parts
    bpy.context.view_layer.update()
    seen = bpy.context.evaluated_depsgraph_get()
    made = [(o, bpy.data.meshes.new_from_object(o.evaluated_get(seen), preserve_all_data_layers=True, depsgraph=seen))
            for o in scene.objects if o.type == "MESH" and o.modifiers]
    for o, mesh in made:
        o.modifiers.clear()
        o.data = mesh
    if bay:
        bpy.context.view_layer.update()
        lengthen_bay()
    if join:
        groups = {}
        for o in [o for o in scene.objects if o.type == "MESH"]:
            if o.name.startswith("solid_") or "_solid_" in o.name or "fx_" in o.name or "bench_" in o.name and o.name.rsplit("bench_", 1)[1].split(".")[0] in ("screen", "case"):
                continue
            slot = re.match(r"slot\d+_[a-z]+_|dock_(hatch|cradle)_\d_?", o.name)
            prefix = slot.group(0).rstrip("_") + "_" if slot else o.name.split("_", 1)[0] + "_" if any(o.name.startswith(p) for p in ("drive", "sensors", "stage_", "rooms_", "ramp_", "innerdoor_", "supply_")) else ""
            key = (prefix, o.data.materials[0].name if o.data.materials else "")
            groups.setdefault(key, []).append(o)
        for (prefix, material), objs in groups.items():
            if len(objs) < 2:
                objs[0].name = prefix + (material or "part")
                continue
            for o in scene.objects:
                o.select_set(False)
            for o in objs:
                o.select_set(True)
            bpy.context.view_layer.objects.active = objs[0]
            bpy.ops.object.join()
            bpy.context.view_layer.objects.active.name = prefix + (material or "part")
    tris = 0
    for o in scene.objects:
        if o.type == "MESH":
            o.data.calc_loop_triangles()
            tris += len(o.data.loop_triangles)
    bpy.ops.wm.save_as_mainfile(filepath=blend_path)
    bpy.ops.export_scene.gltf(filepath=glb_path, export_format="GLB", export_extras=True, export_yup=True, export_apply=True,
                              export_lights=False, export_cameras=False)
    return tris

def args():
    argv = sys.argv
    return argv[argv.index("--") + 1:] if "--" in argv else []
