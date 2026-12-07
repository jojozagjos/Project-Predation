# The crew suit's modelling tools (Blender): run inside Blender, with the "Suit" collection in the file.
#
# Shapes are lofted from rings (loft), fused and relaxed into one surface (solid), hard plates are cut out of a surface with a
# "cookie cutter" (cutter_prism, plate_cut), straps are laid along it (strap). The suit is designed standing with its arms down
# (the game skeleton's rest pose) and posed into an A-pose -- arms 45 degrees out, legs 5 degrees apart -- so no part of it touches
# another (pose_point / to_rest).

import bpy, bmesh, math
import numpy as np
from mathutils import Vector, Matrix
from mathutils.bvhtree import BVHTree

COLL = bpy.data.collections["Suit"]
N = 32

# --- The pose ----------------------------------------------------------------------------------------------------------------------
H = 1.8
SHOULDER = {s: Vector((s * 0.115 * H, 0.0, (0.53 + 0.090 + 0.170 + 0.028) * H)) for s in (-1, 1)}
HIP = {s: Vector((s * 0.055 * H, 0.0, 0.53 * H)) for s in (-1, 1)}
ARM_ANGLE = math.radians(45.0)
LEG_ANGLE = math.radians(5.0)


def arm_matrix(s, w=1.0):
    return Matrix.Rotation(-s * ARM_ANGLE * w, 3, 'Y')


def leg_matrix(s, w=1.0):
    return Matrix.Rotation(-s * LEG_ANGLE * w, 3, 'Y')


def pose_arm(p, s, w=1.0):
    return SHOULDER[s] + arm_matrix(s, w) @ (Vector(p) - SHOULDER[s])


def pose_leg(p, s, w=1.0):
    return HIP[s] + leg_matrix(s, w) @ (Vector(p) - HIP[s])


def ankle_shift(s):
    # A foot keeps flat on the ground: the boot is carried with the leg's ankle, not turned with it.
    ankle = Vector((s * 0.099, 0.0, 0.0479))
    return pose_leg(ankle, s) - ankle


def pose_mesh(ob, fn):
    me = ob.data
    for v in me.vertices:
        v.co = fn(v.co)
    me.update()


def _smooth(e0, e1, v):
    u = np.clip((v - e0) / (e1 - e0), 0, 1)
    return u * u * (3 - 2 * u)


def to_rest(co):
    # Where a point of the posed suit was with the arms down: for working out folds, seams and colours, which are designed there.
    out = co.copy()
    for s in (-1, 1):
        R = np.array(arm_matrix(s))
        piv = np.array(SHOULDER[s])
        axis = R @ np.array([0.0, 0.0, -1.0])
        v = co - piv
        along = v @ axis
        radial = np.linalg.norm(v - np.outer(along, axis), axis=1)
        w = _smooth(-0.03, 0.03, along) * (radial < 0.13) * (co[:, 0] * s > 0.12)
        rest = piv + v @ R  # (R^-1 v, row-wise)
        out = out * (1 - w[:, None]) + rest * w[:, None]
        L = np.array(leg_matrix(s))
        hp = np.array(HIP[s])
        laxis = L @ np.array([0.0, 0.0, -1.0])
        lv = co - hp
        lalong = lv @ laxis
        lw = _smooth(0.0, 0.06, lalong) * (co[:, 0] * s > -0.01) * (co[:, 2] < 0.97)
        lrest = hp + lv @ L
        out = out * (1 - lw[:, None]) + lrest * lw[:, None]
    return out


# --- Building -----------------------------------------------------------------------------------------------------------------------
def ring_at(center, tangent, w, df, db, n=2.0, fwd=(0, 1, 0), side=(1, 0, 0)):
    t = Vector(tangent).normalized()
    f = Vector(fwd)
    across = f.cross(t)
    if across.length < 1e-4:
        across = Vector(side)
    across.normalize()
    front = t.cross(across).normalized()
    if front.dot(f) < 0:
        front = -front
    pts = []
    for i in range(N):
        a = 2 * math.pi * i / N
        c, s = math.cos(a), math.sin(a)
        x = w * math.copysign(abs(c) ** (2.0 / n), c)
        d = df if s > 0 else db
        y = d * math.copysign(abs(s) ** (2.0 / n), s)
        pts.append(Vector(center) + across * x + front * y)
    return pts


def loft(bm, specs, fwd=(0, 1, 0), side=(1, 0, 0), cap=True, post=None):
    # A tube through rings (centre, half-width, front depth, back depth, squareness), each ring square to the way the tube runs;
    # `post` moves every point afterwards (posing).
    cs = [Vector(sp[0]) for sp in specs]
    rings = []
    for i, sp in enumerate(specs):
        a = cs[max(i - 1, 0)]
        b = cs[min(i + 1, len(cs) - 1)]
        rings.append(ring_at(sp[0], b - a, *sp[1:], fwd=fwd, side=side))
    if post:
        rings = [[post(p, i) for p in r] for i, r in enumerate(rings)]
    loops = [[bm.verts.new(p) for p in r] for r in rings]
    for A, B in zip(loops, loops[1:]):
        for i in range(N):
            bm.faces.new((A[i], A[(i + 1) % N], B[(i + 1) % N], B[i]))
    if cap:
        for loop, flip in ((loops[0], True), (loops[-1], False)):
            c = bm.verts.new(sum((v.co for v in loop), Vector()) / N)
            for i in range(N):
                f = (loop[i], loop[(i + 1) % N], c)
                bm.faces.new(tuple(reversed(f)) if flip else f)


def replace(name):
    o = bpy.data.objects.get(name)
    if o:
        bpy.data.objects.remove(o, do_unlink=True)


def obj_from_bm(name, bm, mat=None):
    replace(name)
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    ob = bpy.data.objects.new(name, me)
    COLL.objects.link(ob)
    if mat:
        me.materials.append(mat)
    return ob


def bake_modifiers(ob):
    bpy.context.view_layer.update()
    dg = bpy.context.evaluated_depsgraph_get()
    me = bpy.data.meshes.new_from_object(ob.evaluated_get(dg), depsgraph=dg)
    old = ob.data
    ob.modifiers.clear()
    ob.data = me
    me.name = ob.name
    me.materials.clear()
    for m in old.materials:
        me.materials.append(m)
    bpy.data.meshes.remove(old)
    for p in me.polygons:
        p.use_smooth = True
    return ob


def solid(ob, voxel=0.003, smooth=6, factor=0.5, subdiv=0):
    # One clean surface from overlapping pieces: remeshed and relaxed.
    if subdiv:
        sd = ob.modifiers.new("Sub", "SUBSURF")
        sd.levels = subdiv
    r = ob.modifiers.new("Remesh", "REMESH")
    r.mode = 'VOXEL'
    r.voxel_size = voxel
    r.use_smooth_shade = True
    if smooth:
        s = ob.modifiers.new("Smooth", "SMOOTH")
        s.factor = factor
        s.iterations = smooth
    return bake_modifiers(ob)


def subdivided(ob, levels=3):
    sd = ob.modifiers.new("Sub", "SUBSURF")
    sd.levels = levels
    return bake_modifiers(ob)


def smoothstep(x, a, b):
    # 0 below a, 1 above b, smoothly between.
    t = np.clip((x - a) / (b - a), 0.0, 1.0)
    return t * t * (3 - 2 * t)


def arrays(me):
    n = len(me.vertices)
    co = np.empty(n * 3, np.float32)
    me.vertices.foreach_get("co", co)
    nr = np.empty(n * 3, np.float32)
    me.vertices.foreach_get("normal", nr)
    return co.reshape(-1, 3), nr.reshape(-1, 3)


def push(me, co, nr, d):
    me.vertices.foreach_set("co", (co + nr * np.asarray(d, np.float32)[:, None]).ravel())
    me.update()


def material(name, colour, rough, metal=0.0, emit=0.0):
    m = bpy.data.materials.get(name) or bpy.data.materials.new(name)
    m.use_nodes = True
    b = m.node_tree.nodes.get("Principled BSDF")
    b.inputs["Base Color"].default_value = (*colour, 1)
    b.inputs["Roughness"].default_value = rough
    b.inputs["Metallic"].default_value = metal
    if emit:
        b.inputs["Emission Color"].default_value = (*colour, 1)
        b.inputs["Emission Strength"].default_value = emit
    return m


def shot(loc, target, lens=50):
    cam = bpy.data.objects["SuitCam"]
    cam.location = loc
    cam.rotation_euler = (Vector(target) - Vector(loc)).to_track_quat('-Z', 'Y').to_euler()
    cam.data.lens = lens


def bvh_of(name):
    ob = bpy.data.objects[name]
    return BVHTree.FromPolygons([v.co.copy() for v in ob.data.vertices], [tuple(p.vertices) for p in ob.data.polygons])


def bvh_masked(name, keep):
    # A surface for laying things onto, only the polygons whose middle keep(x, y, z) accepts (the torso, without the arms in the way).
    ob = bpy.data.objects[name]
    me = ob.data
    polys = [tuple(p.vertices) for p in me.polygons if keep(*p.center)]
    return BVHTree.FromPolygons([v.co.copy() for v in me.vertices], polys)


def bvh_layers(parts):
    # The outermost of several surfaces, for laying things onto what is on top: (name, keep or None) each, in the world.
    verts, polys = [], []
    for name, keep in parts:
        ob = bpy.data.objects[name]
        me = ob.data
        base = len(verts)
        verts += [ob.matrix_world @ v.co for v in me.vertices]
        polys += [tuple(base + i for i in p.vertices) for p in me.polygons if keep is None or keep(*p.center)]
    return BVHTree.FromPolygons(verts, polys)


def onto(bvh, p, axis_point):
    # A surface under a point: cast from well outside, in towards an axis point.
    p = Vector(p)
    a = Vector(axis_point)
    d = (a - p).normalized()
    hit = bvh.ray_cast(p - d * 0.5, d)
    if hit[0] is None:
        return p, Vector((0, 0, 1))
    return hit[0], hit[1]


def strap(name, bvh, guide, axis_fn, width, thick, lift, mat, samples=60):
    # A flat strap lying on a surface along a guide line, `lift` off it.
    g = [Vector(p) for p in guide]
    lens = [0.0]
    for a, b in zip(g, g[1:]):
        lens.append(lens[-1] + (b - a).length)
    pts = []
    nrm = []
    for i in range(samples):
        s = lens[-1] * i / (samples - 1)
        k = min(max(j for j in range(len(lens)) if lens[j] <= s + 1e-9), len(g) - 2)
        u = (s - lens[k]) / max(lens[k + 1] - lens[k], 1e-9)
        p = g[k].lerp(g[k + 1], u)
        hp, hn = onto(bvh, p, axis_fn(p))
        pts.append(hp + hn * lift)
        nrm.append(hn)
    # Smoothed along its length and laid back on the surface, a few times over: a strap is pulled taut, so it bridges a hollow and
    # rounds a corner rather than following every dip in what is under it (kinked below the chest unit, and where the plates meet the
    # cloth). Never pushed in under the surface: a point that smoothing took inside is put back on it -- on the outermost surface, cast
    # in again as it was laid (put on whichever surface was nearest instead, the plate's or the cloth under its edge, it zigzagged).
    def smoothed(vs):
        return [vs[0]] + [(vs[i - 1] + vs[i] * 2 + vs[i + 1]) / 4 for i in range(1, len(vs) - 1)] + [vs[-1]]
    for _ in range(6):
        for _ in range(3):
            pts = smoothed(pts)
            nrm = [n.normalized() for n in smoothed(nrm)]
        for i, p in enumerate(pts):
            hp, hn = onto(bvh, p, axis_fn(p))
            if (p - hp).dot(hn) < lift:
                pts[i] = hp + hn * lift
    bm = bmesh.new()
    rings = []
    for i, p in enumerate(pts):
        t_ = (pts[min(i + 1, len(pts) - 1)] - pts[max(i - 1, 0)]).normalized()
        n_ = nrm[i]
        ac = t_.cross(n_).normalized()
        n_ = ac.cross(t_).normalized()
        rings.append([bm.verts.new(p + ac * sx * width * 0.5 + n_ * sy * thick) for sx, sy in ((-1, 0), (1, 0), (1, 1), (-1, 1))])
    for A, B in zip(rings, rings[1:]):
        for j in range(4):
            bm.faces.new((A[j], A[(j + 1) % 4], B[(j + 1) % 4], B[j]))
    bm.faces.new(tuple(rings[0][::-1]))
    bm.faces.new(tuple(rings[-1]))
    # Facing out, whichever way along the guide it was laid (laid the other way, it was inside out: drawn and lit from within).
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    ob = obj_from_bm(name, bm, mat)
    bv = ob.modifiers.new("Bevel", "BEVEL")
    bv.width = min(thick * 0.4, 0.0015)
    bv.segments = 2
    return bake_modifiers(ob)


def cutter_prism(name, outline_pts, axis, start, length, post=None):
    # A cookie cutter: a closed outline (points in the plane across `axis`) pushed along it; `post` poses it.
    a = Vector(axis).normalized()
    bm = bmesh.new()
    r0 = [Vector(p) + a * start for p in outline_pts]
    r1 = [Vector(p) + a * (start + length) for p in outline_pts]
    if post:
        r0 = [post(p) for p in r0]
        r1 = [post(p) for p in r1]
    v0 = [bm.verts.new(p) for p in r0]
    v1 = [bm.verts.new(p) for p in r1]
    n = len(outline_pts)
    for i in range(n):
        bm.faces.new((v0[i], v0[(i + 1) % n], v1[(i + 1) % n], v1[i]))
    bm.faces.new(v0[::-1])
    bm.faces.new(v1)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    ob = obj_from_bm(name, bm)
    ob.hide_viewport = True
    ob.hide_render = True
    return ob


def outline(cu, cv, ru, rv, p=4.0, n=96, u=Vector((1, 0, 0)), v=Vector((0, 0, 1)), centre=Vector((0, 0, 0))):
    pts = []
    for i in range(n):
        a = 2 * math.pi * i / n
        c, s = math.cos(a), math.sin(a)
        du = ru * math.copysign(abs(c) ** (2 / p), c)
        dv = rv * math.copysign(abs(s) ** (2 / p), s)
        pts.append(Vector(centre) + Vector(u) * (cu + du) + Vector(v) * (cv + dv))
    return pts


def chaikin(pts, k=4):
    for _ in range(k):
        out = []
        for i in range(len(pts)):
            a, b = pts[i], pts[(i + 1) % len(pts)]
            out += [a.lerp(b, 0.25), a.lerp(b, 0.75)]
        pts = out
    return pts


def plate_cut(name, cutter, lift, thick, mat, source, bevel=0.0012, holes=(), self_cut=True, relax=0):
    # A hard plate: the source surface round the cutter, lifted, given thickness, cut to the cutter's outline, its edges bevelled.
    srcme = bpy.data.objects[source].data
    co, nr = arrays(srcme)
    replace(name)
    corners = [cutter.matrix_world @ Vector(c) for c in cutter.bound_box]
    lo = np.array([min(c[i] for c in corners) for i in range(3)]) - 0.03
    hi = np.array([max(c[i] for c in corners) for i in range(3)]) + 0.03
    inside = np.all((co >= lo) & (co <= hi), axis=1)
    bm = bmesh.new()
    bm.from_mesh(srcme)
    bm.verts.ensure_lookup_table()
    bmesh.ops.delete(bm, geom=[f for f in bm.faces if not all(inside[v.index] for v in f.verts)], context='FACES')
    for v in bm.verts:
        if inside[v.index]:
            v.co = v.co + Vector(nr[v.index]) * lift
    bmesh.ops.delete(bm, geom=[v for v in bm.verts if not v.link_faces], context='VERTS')
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    ob = bpy.data.objects.new(name, me)
    COLL.objects.link(ob)
    me.materials.append(mat)
    so = ob.modifiers.new("Solid", "SOLIDIFY")
    so.thickness = thick
    so.offset = 1.0
    so.use_rim = True
    bo = ob.modifiers.new("Cut", "BOOLEAN")
    bo.operation = 'INTERSECT'
    bo.solver = 'EXACT'
    bo.object = cutter
    bo.use_hole_tolerant = True
    bo.use_self = self_cut
    for h in holes:
        hb = ob.modifiers.new("Hole", "BOOLEAN")
        hb.operation = 'DIFFERENCE'
        hb.solver = 'EXACT'
        hb.object = h
        hb.use_hole_tolerant = True
    bv = ob.modifiers.new("Bevel", "BEVEL")
    bv.width = bevel
    bv.segments = 3
    bv.limit_method = 'ANGLE'
    bv.angle_limit = 0.7
    bv.use_clamp_overlap = True
    if relax:
        # (Slivers the cut leaves along an edge, relaxed away.)
        sm = ob.modifiers.new("Relax", "SMOOTH")
        sm.factor = 0.5
        sm.iterations = relax
    return bake_modifiers(ob)


def band_around(name, bvh, centre, z_lo, z_top, lift, thick, mat, around=128, rows=10, bevel=0.0025):
    # A band wrapped round a body of revolution-ish (the helmet): every angle round it, from z_lo up to z_top(angle), the surface found
    # by casting out from the centre line, and the band built on it -- `lift` off it, `thick` deep -- as one clean solid, its edges
    # bevelled. (Cut with a boolean, the helmet's mesh lines came through as teeth.)
    cx, cy = centre
    bm = bmesh.new()
    outer, inner = [], []
    for i in range(around):
        a = 2 * math.pi * i / around
        d = Vector((math.cos(a), math.sin(a), 0.0))
        top = z_top(a)
        oc, ic = [], []
        for j in range(rows + 1):
            z = z_lo + (top - z_lo) * j / rows
            o = Vector((cx, cy, z))
            hit = bvh.ray_cast(o, d, 1.0)
            if hit[0] is None:
                p, n = o + d * 0.12, d
            else:
                p, n = hit[0], hit[1]
                if n.dot(d) < 0:
                    n = -n
            oc.append(bm.verts.new(p + n * (lift + thick)))
            ic.append(bm.verts.new(p + n * lift))
        outer.append(oc)
        inner.append(ic)
    for i in range(around):
        k = (i + 1) % around
        for j in range(rows):
            bm.faces.new((outer[i][j], outer[k][j], outer[k][j + 1], outer[i][j + 1]))
            bm.faces.new((inner[i][j + 1], inner[k][j + 1], inner[k][j], inner[i][j]))
        bm.faces.new((outer[i][rows], outer[k][rows], inner[k][rows], inner[i][rows]))
        bm.faces.new((inner[i][0], inner[k][0], outer[k][0], outer[i][0]))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    ob = obj_from_bm(name, bm, mat)
    bv = ob.modifiers.new("Bevel", "BEVEL")
    bv.width = bevel
    bv.segments = 3
    bv.limit_method = 'ANGLE'
    bv.angle_limit = 0.8
    bv.use_clamp_overlap = True
    return bake_modifiers(ob)


def prim(kind, name, mat, location=(0, 0, 0), scale=(1, 1, 1), rotation=(0, 0, 0), **kw):
    replace(name)
    getattr(bpy.ops.mesh, "primitive_%s_add" % kind)(location=location, rotation=rotation, **kw)
    ob = bpy.context.active_object
    ob.name = name
    for c in ob.users_collection:
        c.objects.unlink(ob)
    COLL.objects.link(ob)
    ob.scale = scale
    ob.data.materials.append(mat)
    for p in ob.data.polygons:
        p.use_smooth = True
    return ob


def apply_transform(ob):
    for o in bpy.context.selected_objects:
        o.select_set(False)
    bpy.context.view_layer.objects.active = ob
    ob.select_set(True)
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)


def tag(ob, part, bone=None, upgrade=None, tier=0, tier_max=None):
    # What the game makes of a piece: which part of the suit (its material group), which bone carries it when it is rigid (None:
    # weighted to the skeleton), and which upgrade and tier shows it (None: always).
    ob["suit_part"] = part
    if bone:
        ob["suit_bone"] = bone
    if upgrade:
        ob["suit_upgrade"] = upgrade
        ob["suit_tier"] = tier
        if tier_max is not None:
            ob["suit_tier_max"] = tier_max
    return ob
