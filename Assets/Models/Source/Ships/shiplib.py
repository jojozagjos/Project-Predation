"""Helpers for building the ships' models in Blender from a script.

Everything is given in the GAME's frame -- x to starboard (port is -x), y up, the bow towards -z, metres -- and turned into
Blender's (z up) here, so the numbers in the build scripts are the same numbers as in Game/World/ShipMap.cpp. The glTF
exporter turns Blender's frame back into the game's.

Conventions the game reads (Game/World/ShipMap.cpp, Engine/Assets/GltfImport.cpp):
  * An EMPTY is a socket: where something goes (a screen on a console, a seat). Its name is the socket's name.
  * An EMPTY with a size (boxpart) is a box instead: solid where it is if named "solid_...", or a place the game asks for by
    name and that moves with the model (a seat, a console), never drawn ("hidden").
  * An object named "solid_..." is never drawn: only something to walk into, as the box round it.
  * An object named "fx_..." is drawn and never solid: glass, glow, lamps. "fx_engine_glow..." is what a burn lights.
  * A material's custom properties lay a surface set on it: surface, surface_scale, surface_keep, surface_wear,
    surface_on_thing, glass. Its emission is its glow.
  * The hull's paint: materials named paint_primary / paint_secondary / paint_accent are coloured by the campaign's look.
  * An object of one material is called what it is named, so the game can ask for it (fx_windscreen, fx_console_screen).
  * Objects named "ramp_..." or "innerdoor_..." (the shuttle's back door and airlock door) are kept apart from the rest, to move.
  * On the hull, an object whose name starts "driveN_" shows only at drive tier N or more, "driveltN_" only under it,
    "sensorsN_" at sensor tier N or more, "stage_" only on the ship cinematics fly (its rooms filled in).
  * On a hull or in its rooms, "slotN_key_..." shows only with the module of that key in slot N ("empty": with none) -- fittings.py.

Run with:  blender --background --factory-startup --python <script> -- <out.glb> <out.blend>
"""

import math
import re
import sys

import bmesh
import bpy
from mathutils import Matrix, Vector

# The game's frame to Blender's: (x, y, z) -> (x, -z, y).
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


def turned_box(name, centre, size, yaw, material, bevel=0.0, pitch=0.0, roll=0.0):
    """A box of a size about its middle, turned yaw degrees about up (0 its front to -z), then pitched about its own x."""
    obj = box(name, (-size[0] / 2, -size[1] / 2, -size[2] / 2), (size[0] / 2, size[1] / 2, size[2] / 2), material, bevel)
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
    # Blender's cone runs along its z, which is the game's y.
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


def bell(name, throat, length, r_throat, r_exit, material, back, glow_name=None, glow=None, segments=20):
    """An engine's bell opening aft (+z) from its throat (x, y, z): a walled cone, its throat closed by a dark plate, and the burn's
    glow (glow_name: fx_engine_glow..., lit by the game) just in front of that plate."""
    x, y, z = throat
    cyl(name, (x, y, z + length / 2), r_throat, length, "z", material, segments=segments, cap=False, radius2=r_exit, wall=0.04)
    cyl(name + "_back", (x, y, z + 0.03), r_throat, 0.06, "z", back, segments=segments)
    if glow_name:
        cyl(glow_name, (x, y, z + 0.075), r_throat * 0.88, 0.02, "z", glow, segments=segments)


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

    cx, top, bottom = -total / 2, 0.0, 1.0  # (as on the canvas: y down)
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
            # Into the mark's own plane (Blender's xy, facing +z): across, and up from its middle; wound to face +z.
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
    # Lettering lies in Blender's xy plane facing +z; stood up to face the game's +z, then turned to yaw (+180, so 0 faces -z).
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


def finish(glb_path, blend_path, join=True):
    """Modifiers applied, the drawn objects joined by material and by what the game reads in their names, then saved and exported."""
    scene = bpy.context.scene
    meshes = [o for o in scene.objects if o.type == "MESH"]
    for o in meshes:
        if o.modifiers:
            bpy.context.view_layer.objects.active = o
            for m in list(o.modifiers):
                bpy.ops.object.modifier_apply(modifier=m.name)
    if join:
        groups = {}
        for o in [o for o in scene.objects if o.type == "MESH"]:
            if o.name.startswith("solid_") or "_solid_" in o.name or "fx_" in o.name or "bench_" in o.name and o.name.rsplit("bench_", 1)[1].split(".")[0] in ("screen", "case"):
                continue
            slot = re.match(r"slot\d+_[a-z]+_", o.name)
            prefix = slot.group(0) if slot else o.name.split("_", 1)[0] + "_" if any(o.name.startswith(p) for p in ("drive", "sensors", "stage_", "rooms_", "ramp_", "innerdoor_", "supply_")) else ""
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
