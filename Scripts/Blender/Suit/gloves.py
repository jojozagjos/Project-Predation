# The crew's gloves: one hand sculpted from its bones out, a light quad copy of it, its detail baked, its finger joints.
# blender -b --factory-startup -P gloves.py -- <preview picture or -> <write: 0 or 1>
import math, os, struct, sys
import bpy
import numpy as np
import openvdb
from mathutils import Matrix, Vector

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", "..", ".."))
SUIT = os.path.join(ROOT, "Assets", "Models", "Suit", "suit.psuit")
MAPS = os.path.join(ROOT, "Assets", "Textures", "suit")
SIZE = 1024
FACES = 2600

# The right hand hanging: x to the back of the hand, y to the thumb, z up, from the wrist
# A finger: its knuckle (down, to the thumb), its bones, its thickness at each joint, its fan and how far it hangs closed
FINGERS = [((0.106, 0.0305), (0.043, 0.0255, 0.0215), (0.0106, 0.0099, 0.0094, 0.0085), 9.0, 0.85),
           ((0.110, 0.0104), (0.047, 0.0285, 0.0225), (0.0109, 0.0102, 0.0097, 0.0087), 2.5, 1.0),
           ((0.108, -0.0098), (0.044, 0.0265, 0.0215), (0.0104, 0.0098, 0.0093, 0.0084), -5.0, 1.12),
           ((0.100, -0.0285), (0.035, 0.0205, 0.0195), (0.0096, 0.0089, 0.0085, 0.0077), -13.0, 1.25)]
THUMB = [(-0.006, 0.016, -0.030), (-0.0145, 0.0425, -0.069)]
THUMB_WAY = (-0.30, 0.50, -0.81)
THUMB_BONES = (0.035, 0.029)
THUMB_THICK = (0.0135, 0.0126, 0.0114, 0.0096)
# Each joint hanging open and closed right up, degrees
OPEN = (10.0, 16.0, 9.0)
FIST = (78.0, 98.0, 62.0)
THUMB_OPEN = (4.0, 6.0, 8.0)
THUMB_FIST = (38.0, 42.0, 58.0)


def smoothstep(v, a, b):
    t = np.clip((v - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def unit(v):
    v = np.asarray(v, float)
    return v / np.linalg.norm(v)


def bones():
    # Every digit's joints, knuckle to tip, and the way its pad faces; the thumb first
    out = [([np.array(p, float) for p in THUMB], unit((-0.62, -0.72, -0.18)), THUMB_THICK)]
    way = unit(THUMB_WAY)
    for n in THUMB_BONES:
        out[0][0].append(out[0][0][-1] + way * n)
    for (down, across), lengths, thick, fan, _ in FINGERS:
        d = np.array([0.0, math.sin(math.radians(fan)), -math.cos(math.radians(fan))])
        joints = [np.array([0.0015, across, -down])]
        for n in lengths:
            joints.append(joints[-1] + d * n)
        out.append((joints, np.array([-1.0, 0, 0]), thick))
    return out


DIGITS = bones()


def cone(p, a, b, ra, rb, flat=1.0):
    # How far from a tapering rod, a little flatter through the hand
    a, b = np.asarray(a, np.float32), np.asarray(b, np.float32)
    ab = b - a
    q = p - a
    t = np.clip((q @ ab) / (ab @ ab), 0, 1)
    d = q - t[..., None] * ab
    return np.sqrt((d[..., 0] / flat) ** 2 + d[..., 1] ** 2 + d[..., 2] ** 2) - (ra + (rb - ra) * t)


def soft(a, b, k):
    h = np.clip(0.5 + 0.5 * (b - a) / k, 0, 1)
    return b + (a - b) * h - k * h * (1 - h)


def body(p):
    palm = None
    for (joints, _, thick), y0 in zip(DIGITS[1:], (0.0165, 0.0055, -0.0055, -0.0165)):
        d = cone(p, (0.0, y0, -0.004), joints[0] + np.array([-0.001, 0, 0.002]), 0.0150, 0.0122, 0.92)
        palm = d if palm is None else soft(palm, d, 0.010)
    palm = soft(palm, cone(p, (-0.0040, -0.0165, -0.026), (-0.0045, -0.0265, -0.078), 0.0145, 0.0118), 0.012)
    palm = soft(palm, cone(p, (0.0, 0.010, 0.03), (0.0, 0.010, -0.01), 0.0165, 0.0165), 0.010)
    palm = soft(palm, cone(p, (0.0, -0.010, 0.03), (0.0, -0.010, -0.01), 0.0165, 0.0165), 0.010)
    joints, _, thick = DIGITS[0]
    thumb = cone(p, joints[1], joints[2], thick[1], thick[2])
    thumb = soft(thumb, cone(p, joints[2], joints[3] - unit(THUMB_WAY) * thick[3], thick[2], thick[3]), 0.003)
    base = cone(p, joints[0], joints[1], 0.0150, thick[1] + 0.0008)
    whole = soft(palm, base, 0.013)
    whole = soft(whole, thumb, 0.006)
    # The web between the thumb and the hand
    whole = soft(whole, cone(p, (-0.006, 0.026, -0.060), (-0.008, 0.034, -0.072), 0.0095, 0.0075), 0.012)
    fingers = None
    for joints, _, thick in DIGITS[1:]:
        way = unit(joints[3] - joints[0])
        ends = joints[:3] + [joints[3] - way * thick[3]]
        d = None
        for k in range(3):
            c = cone(p, ends[k], ends[k + 1], thick[k], thick[k + 1], 0.95)
            d = c if d is None else soft(d, c, 0.0025)
        fingers = d if fingers is None else soft(fingers, d, 0.0012)
    return soft(whole, fingers, 0.007)


def surface(voxel):
    lo, hi = np.array([-0.050, -0.062, -0.225]), np.array([0.036, 0.095, 0.018])
    axes = [np.arange(a, b, voxel, dtype=np.float32) for a, b in zip(lo, hi)]
    field = np.empty([len(a) for a in axes], np.float32)
    yy, zz = np.meshgrid(axes[1], axes[2], indexing='ij')
    for at in range(0, len(axes[0]), 24):
        xs = axes[0][at:at + 24]
        p = np.empty((len(xs),) + yy.shape + (3,), np.float32)
        p[..., 0] = xs[:, None, None]
        p[..., 1] = yy
        p[..., 2] = zz
        d = body(p)
        # Cut level at the wrist
        field[at:at + 24] = np.maximum(d, p[..., 2] - 0.012)
    grid = openvdb.FloatGrid(1.0)
    grid.copyFromArray(field)
    pts, quads = grid.convertToQuads(isovalue=0.0)
    pts = pts * voxel + lo
    me = bpy.data.meshes.new("Hand")
    me.from_pydata(pts.tolist(), [], quads[:, ::-1].tolist())
    me.update()
    ob = bpy.data.objects.new("Hand", me)
    bpy.context.collection.objects.link(ob)
    # Outward
    co, no = arrays(me)
    if np.mean(np.einsum('ij,ij->i', no, co - np.array([0, 0, -0.06]))) < 0:
        me.flip_normals()
    return ob


def arrays(me):
    co = np.empty(len(me.vertices) * 3, np.float32)
    no = np.empty(len(me.vertices) * 3, np.float32)
    me.vertices.foreach_get("co", co)
    me.vertex_normals.foreach_get("vector", no)
    return co.reshape(-1, 3), no.reshape(-1, 3)


def nearest(co):
    # Which bone of which digit each point is by, how far along it, and how far off
    best = np.full(len(co), 1e9)
    digit, link, along = np.zeros(len(co), int), np.zeros(len(co), int), np.zeros(len(co))
    for d, (joints, _, thick) in enumerate(DIGITS):
        for k in range(0 if d else 1, 3):
            a, ab = joints[k], joints[k + 1] - joints[k]
            n = np.linalg.norm(ab)
            u = (co - a) @ ab / n
            off = np.linalg.norm(co - a - np.outer(np.clip(u, 0, n), ab / n), axis=1) - thick[k]
            hit = off < best
            best[hit], digit[hit], link[hit], along[hit] = off[hit], d, k, u[hit]
    return digit, link, along, best


def box(u, lo, hi, edge):
    return smoothstep(u, lo - edge, lo + edge) * (1 - smoothstep(u, hi - edge, hi + edge))


def rounded(y, z, y0, y1, z0, z1, r):
    # How far out of a round-cornered patch
    a = np.maximum(y0 - y, y - y1) + r
    b = np.maximum(z0 - z, z - z1) + r
    return np.hypot(np.maximum(a, 0), np.maximum(b, 0)) + np.minimum(np.maximum(a, b), 0) - r


def dress(co, no, work, soften=1.0):
    # What is sewn and moulded on: how far out it stands, and each point's colour and roughness
    e = 0.00035 * soften
    d = np.zeros(len(co))
    cloth, dark, rubber = (np.array(c) for c in (((0.058, 0.058, 0.062), (0.036, 0.036, 0.039), (0.024, 0.024, 0.026)) if work else
                                                 ((0.105, 0.110, 0.120), (0.042, 0.044, 0.049), (0.020, 0.020, 0.022))))
    colour = np.tile(cloth, (len(co), 1))

    def paint(mask, c):
        colour[:] = colour * (1 - mask[:, None]) + c * mask[:, None]

    def groove(field, width, deep):
        return -deep * np.exp(-(field / width) ** 2)

    digit, link, along, off = nearest(co)
    for n, (joints, pad, thick) in enumerate(DIGITS):
        way = unit(joints[2] - joints[1])
        back = -unit(pad - way * (pad @ way))
        side = np.cross(way, back)
        for k in range(0 if n else 1, 3):
            mine = (digit == n) & (link == k)
            # Past where it leaves the hand
            mine &= off < 0.004
            if not mine.any():
                continue
            u, length = along[mine], np.linalg.norm(joints[k + 1] - joints[k])
            q = co[mine] - joints[k]
            turn = np.arctan2(q @ side, q @ back)
            around = np.abs(turn)
            r = thick[k]
            add = np.zeros(mine.sum())
            if not work:
                # A pad on the back of each bone
                lo, hi = (0.42 if n and k == 0 else 0.2) * length, (0.80 if k < 2 else 0.50) * length
                edge = np.maximum(np.maximum(lo - u, u - hi), (around - 1.02) * r)
                corner = np.hypot(np.maximum(edge * 0 + np.maximum(lo - u, u - hi) + 0.002, 0), np.maximum((around - 1.02) * r + 0.002, 0)) - 0.002
                edge = np.where((np.maximum(lo - u, u - hi) > -0.002) & ((around - 1.02) * r > -0.002), corner, edge)
                raised = 1 - smoothstep(edge, -e, e)
                add += 0.0013 * raised + (groove(edge - 0.0008, 0.0005, 0.0004) if soften == 1.0 else 0)
                full = np.zeros(len(co)); full[mine] = raised
                paint(full, dark)
                # Gathers over the bend behind the next joint
                if k < 2 and soften == 1.0:
                    near = np.exp(-((u - length) / 0.0052) ** 4) * (1 - smoothstep(around, 1.0, 1.5))
                    add += 0.00045 * near * np.cos((u - length) / 0.0030 * 2 * math.pi)
            if soften == 1.0:
                # The seams down each side
                add += groove((around - 1.72) * r, 0.00042, 0.00045)
                # The creases inside each bend
                inner = smoothstep(around, 1.9, 2.4)
                if k > 0:
                    add += inner * groove(u, 0.0007, 0.0006)
            if k == 2:
                # The tip, dipped in rubber
                cap = smoothstep(u + 0.004 * np.cos(turn), 0.42 * length - e, 0.42 * length + e)
                add += (0.0004 if work else 0.0007) * cap
                if soften == 1.0:
                    add += -0.00035 * cap * smoothstep(around, 1.9, 2.2) * smoothstep(np.cos(u / 0.0021 * 2 * math.pi), 0.2, 0.7)
                full = np.zeros(len(co)); full[mine] = cap
                paint(full, rubber)
            d[mine] += add
    x, y, z = co[:, 0], co[:, 1], co[:, 2]
    # The palm's patch
    face = smoothstep(-no[:, 0], 0.15, 0.4)
    lean = y - 0.10 * (z + 0.07)
    edge = rounded(lean, z, -0.0325, 0.0315, -0.1075, -0.029, 0.012)
    patch = face * (1 - smoothstep(edge, -e * 2, e * 2)) * ((digit != 0) | (off > 0.004))
    d += (0.0006 if work else 0.0009) * patch
    paint(patch, rubber if not work else dark)
    if soften == 1.0:
        d += face * groove(edge + 0.0022, 0.0004, 0.0004)
        # Where the palm folds
        for a, b in (((0.030, -0.083), (-0.030, -0.090)), ((0.024, -0.070), (-0.010, -0.045))):
            a, b = np.array(a), np.array(b)
            ab = b - a
            q = np.stack([y, z], 1) - a
            t = np.clip(q @ ab / (ab @ ab), 0, 1)
            d += patch * groove(np.linalg.norm(q - np.outer(t, ab), axis=1), 0.0009, 0.0007)
    rear = smoothstep(no[:, 0], 0.1, 0.35)
    if work:
        if soften == 1.0:
            # Three darts sewn down the back
            for (joints, _, _t), y1 in zip(DIGITS[2:5], (0.004, 0.0, -0.004)):
                top, end = np.array([y1, -0.045]), np.array([joints[0][1] * 0.96, -0.100])
                ab = end - top
                q = np.stack([y, z], 1) - top
                t = np.clip(q @ ab / (ab @ ab), 0, 1)
                d += rear * groove(np.linalg.norm(q - np.outer(t, ab), axis=1), 0.0007, 0.0006)
    else:
        # The guard moulded over the knuckles, a dome on each
        ys = [DIGITS[n][0][0][1] for n in (4, 3, 2, 1)]
        zs = [DIGITS[n][0][0][2] for n in (4, 3, 2, 1)]
        line = np.interp(y, ys, zs)
        ridge = np.min([np.abs(y - v) for v in ys], axis=0)
        half = 0.0125 - 0.0035 * smoothstep(ridge, 0.002, 0.010)
        edge = np.maximum(np.abs(z - line - 0.001) - half, np.maximum(y - 0.0385, -0.0360 - y))
        guard = rear * (1 - smoothstep(edge, -e * 1.5, e * 1.5))
        dome = 1 - smoothstep(ridge, 0.0, 0.0105)
        d += guard * (0.0016 + 0.0016 * dome * (1 - np.clip(np.abs(z - line) / 0.0125, 0, 1) ** 2))
        paint(guard, dark * 0.8)
        # A panel on the back behind it
        lines = rounded(y * (1 - (-0.06 - z) * 2.0), z, -0.0245, 0.0265, -0.084, -0.043, 0.006)
        panel = rear * (1 - smoothstep(lines, -e * 1.5, e * 1.5))
        d += 0.0010 * panel
        paint(panel, dark)
        if soften == 1.0:
            d += rear * groove(edge - 0.0007, 0.0005, 0.0004) + rear * groove(lines - 0.0007, 0.0005, 0.0004)
            for at in (-0.053, -0.062, -0.071):
                d += panel * groove(z - at, 0.0008, 0.0006) * (1 - smoothstep(np.abs(y - 0.001), 0.019, 0.021))
    rough = np.where(colour.mean(1) < rubber.mean() * 1.25, 0.6, 0.82)
    return d, colour, rough


def displaced(ob, work, soften):
    co, no = arrays(ob.data)
    d, colour, rough = dress(co, no, work, soften)
    if work:
        d = d - 0.0009 * smoothstep(-co[:, 2], 0.03, 0.05)
    me = ob.data.copy()
    me.vertices.foreach_set("co", (co + no * d[:, None]).astype(np.float32).ravel())
    layer = me.attributes.new("Paint", 'FLOAT_COLOR', 'POINT')
    layer.data.foreach_set("color", np.hstack([colour, np.ones((len(co), 1))]).astype(np.float32).ravel())
    me.update()
    new = bpy.data.objects.new(ob.name + ("Work" if work else "Suit"), me)
    bpy.context.collection.objects.link(new)
    me.shade_smooth()
    return new, rough


def only(ob, *others):
    bpy.ops.object.select_all(action='DESELECT')
    for o in others + (ob,):
        o.hide_set(False)
        o.select_set(True)
    bpy.context.view_layer.objects.active = ob


def light_copy():
    ob = surface(0.0013)
    ob.name = "Light"
    only(ob)
    # In centimetres and with no edge next to nothing: it refuses a mesh otherwise
    ob.data.transform(Matrix.Scale(100, 4))
    sm = ob.modifiers.new("Even", "SMOOTH")
    sm.iterations = 3
    bpy.ops.object.modifier_apply(modifier="Even")
    if 'FINISHED' not in bpy.ops.object.quadriflow_remesh(mode='FACES', target_faces=FACES, use_mesh_symmetry=False, seed=3):
        raise RuntimeError("no quads")
    ob.data.transform(Matrix.Scale(0.01, 4))
    # Onto the shape again
    exact = surface(0.0009)
    sw = ob.modifiers.new("On", "SHRINKWRAP")
    sw.target = exact
    only(ob)
    bpy.ops.object.modifier_apply(modifier="On")
    bpy.data.objects.remove(exact)
    bpy.ops.object.mode_set(mode='EDIT')
    bpy.ops.mesh.select_all(action='SELECT')
    bpy.ops.mesh.normals_make_consistent(inside=False)
    bpy.ops.uv.smart_project(angle_limit=math.radians(62), island_margin=0.006, area_weight=0.2)
    bpy.ops.uv.pack_islands(margin=0.004, rotate=True)
    bpy.ops.object.mode_set(mode='OBJECT')
    ob.data.shade_smooth()
    return ob


def bake(low, high, name):
    scene = bpy.context.scene
    scene.render.engine = 'CYCLES'
    scene.cycles.device = 'CPU'
    images = {}
    for o in bpy.data.objects:
        o.hide_render = o not in (low, high)
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    low.data.materials.clear()
    low.data.materials.append(mat)
    paint = bpy.data.materials.new(name + "Paint")
    paint.use_nodes = True
    nodes = paint.node_tree.nodes
    nodes.clear()
    attr = nodes.new("ShaderNodeAttribute"); attr.attribute_name = "Paint"
    glow = nodes.new("ShaderNodeEmission"); out = nodes.new("ShaderNodeOutputMaterial")
    paint.node_tree.links.new(attr.outputs["Color"], glow.inputs["Color"])
    paint.node_tree.links.new(glow.outputs[0], out.inputs[0])
    high.data.materials.clear()
    high.data.materials.append(paint)
    tex = mat.node_tree.nodes.new("ShaderNodeTexImage")
    mat.node_tree.nodes.active = tex
    for kind, samples in (("NORMAL", 1), ("EMIT", 1), ("AO", 24)):
        im = bpy.data.images.new(name + kind, SIZE, SIZE, float_buffer=True, is_data=True)
        tex.image = im
        scene.cycles.samples = samples
        only(low, high)
        bpy.ops.object.bake(type=kind, use_selected_to_active=True, cage_extrusion=0.0035, max_ray_distance=0.009, margin=12)
        images[kind] = np.array(im.pixels[:], np.float32).reshape(SIZE, SIZE, 4)
    colour = images["EMIT"][..., :3] * (0.35 + 0.65 * np.clip(images["AO"][..., :1] * 1.15, 0, 1))
    return np.clip(colour, 0, 1) ** (1 / 2.2), images["NORMAL"][..., :3]


def save(pixels, path):
    im = bpy.data.images.new("Out", SIZE, SIZE, alpha=False, is_data=True)
    full = np.ones((SIZE, SIZE, 4), np.float32)
    full[..., :3] = pixels
    im.pixels.foreach_set(full.ravel())
    im.filepath_raw = path
    im.file_format = 'PNG'
    im.save()
    return im


# The bones a glove is skinned to: the forearm, the hand, then every digit's three, the thumb first
def weights(co):
    W = np.zeros((len(co), 17))
    z = co[:, 2]
    arm = 1 - smoothstep(-z, 0.002, 0.030)
    share = np.zeros((len(co), len(DIGITS)))
    for d, (joints, _, thick) in enumerate(DIGITS):
        off = np.full(len(co), 1e9)
        for k in range(0 if d else 1, 3):
            a, ab = joints[k], joints[k + 1] - joints[k]
            t = np.clip((co - a) @ ab / (ab @ ab), 0, 1)
            off = np.minimum(off, np.linalg.norm(co - a - np.outer(t, ab), axis=1) - thick[k])
        share[:, d] = np.exp(-np.maximum(off, -0.004) / 0.0011)
    share /= share.sum(1, keepdims=True)
    left = np.ones(len(co))
    for d, (joints, _, thick) in enumerate(DIGITS):
        past = []
        for k in range(3):
            before = unit(joints[k + 1] - joints[k])
            if k:
                before = unit(before + unit(joints[k] - joints[k - 1]))
            u = (co - joints[k]) @ before
            reach = 0.65 * thick[k]
            past.append(smoothstep(u, -reach, reach) if d or k else smoothstep(u, -0.010, 0.030) * smoothstep(co[:, 1], 0.014, 0.034))
        past[1] = np.minimum(past[1], past[0])
        past[2] = np.minimum(past[2], past[1])
        for k in range(3):
            w = past[k] - (past[k + 1] if k < 2 else 0)
            W[:, 2 + d * 3 + k] = share[:, d] * np.maximum(w, 0)
    rest = 1 - W[:, 2:].sum(1)
    W[:, 0] = rest * arm
    W[:, 1] = rest * (1 - arm)
    return W


def joint_table():
    # (digit, link, where, its bending axis, its fan axis, open, closed, fan)
    table = []
    for d, (joints, pad, _) in enumerate(DIGITS):
        for k in range(3):
            way = unit(joints[k + 1] - joints[k])
            axis = unit(np.cross(way, pad))
            if d == 0:
                if k == 0:
                    # Across the palm
                    axis = unit((0.10, -0.25, -1.0))
                    if np.cross(axis, way)[0] > 0:
                        axis = -axis
                table.append((d, k, joints[k], axis, (1.0, 0, 0), THUMB_OPEN[k], THUMB_FIST[k], 0.0))
            else:
                fan = FINGERS[d - 1][3] if k == 0 else 0.0
                table.append((d, k, joints[k], axis, (1.0, 0, 0), OPEN[k] * FINGERS[d - 1][4], FIST[k], fan))
    return table


def posed(co, W, closed):
    # As the game bends them: closed, a share for each digit
    mats = [np.eye(4), np.eye(4)]
    for d, k, at, axis, fan_axis, a, b, fan in joint_table():
        c = closed[d]
        turn = Matrix.Rotation(math.radians(a + (b - a) * c), 4, Vector(axis))
        if fan:
            turn = Matrix.Rotation(math.radians(-fan * (0.55 + 0.45 * c)), 4, Vector(fan_axis)) @ turn
        m = Matrix.Translation(Vector(at)) @ turn @ Matrix.Translation(-Vector(at))
        parent = mats[1] if k == 0 else mats[-1]
        mats.append(parent @ np.array(m))
    p = np.hstack([co, np.ones((len(co), 1))])
    return np.einsum('ij,jkl,il->ik', W, np.array(mats), p)[:, :3]


POSES = {"open": (0, 0, 0, 0, 0), "rest": (0.2, 0.15, 0.2, 0.25, 0.3), "grip": (0.75, 0.30, 0.72, 0.72, 0.74), "fist": (1, 1, 1, 1, 1), "pinch": (0.7, 0.55, 0.55, 0.6, 0.65)}


def preview(low, maps, path):
    scene = bpy.context.scene
    co, _ = arrays(low.data)
    W = weights(co)
    for ob in list(bpy.data.objects):
        ob.hide_render = True
    world = bpy.data.worlds.new("W")
    scene.world = world
    world.use_nodes = True
    world.node_tree.nodes["Background"].inputs[0].default_value = (0.75, 0.8, 0.9, 1)
    world.node_tree.nodes["Background"].inputs[1].default_value = 0.9
    sun = bpy.data.objects.new("Sun", bpy.data.lights.new("Sun", 'SUN'))
    sun.data.energy = 5
    sun.rotation_euler = (0.7, 0.5, 0.3)
    bpy.context.collection.objects.link(sun)
    for row, (d_map, n_map) in enumerate(maps):
        mat = bpy.data.materials.new("Show%d" % row)
        mat.use_nodes = True
        nt = mat.node_tree
        bsdf = nt.nodes["Principled BSDF"]
        bsdf.inputs["Roughness"].default_value = 0.7
        t = nt.nodes.new("ShaderNodeTexImage"); t.image = d_map; d_map.colorspace_settings.name = 'sRGB'
        # Lifted, to see its shape
        gain = nt.nodes.new("ShaderNodeVectorMath"); gain.operation = 'SCALE'; gain.inputs["Scale"].default_value = 2.2
        nt.links.new(t.outputs[0], gain.inputs[0]); nt.links.new(gain.outputs[0], bsdf.inputs["Base Color"])
        n = nt.nodes.new("ShaderNodeTexImage"); n.image = n_map
        nm = nt.nodes.new("ShaderNodeNormalMap")
        nt.links.new(n.outputs[0], nm.inputs["Color"]); nt.links.new(nm.outputs[0], bsdf.inputs["Normal"])
        for i, (name, closed) in enumerate(POSES.items()):
            for view, spin in enumerate((0, math.pi)):
                me = low.data.copy()
                p = posed(co, W, closed)
                me.vertices.foreach_set("co", p.astype(np.float32).ravel())
                me.materials.clear(); me.materials.append(mat)
                me.update()
                o = bpy.data.objects.new("Show", me)
                bpy.context.collection.objects.link(o)
                o.matrix_world = Matrix.Translation((0, (i * 2 + view) * 0.155 - 0.70, -row * 0.235)) @ Matrix.Rotation(spin + (0.35 if view == 0 else -0.35), 4, 'Z')
    cam = bpy.data.objects.new("Cam", bpy.data.cameras.new("Cam"))
    bpy.context.collection.objects.link(cam)
    cam.data.type = 'ORTHO'
    cam.data.ortho_scale = 1.6
    cam.location = (2, 0.0, -0.10 - 0.1175 * (len(maps) - 1))
    cam.rotation_euler = (math.pi / 2, 0, math.pi / 2)
    scene.camera = cam
    scene.render.engine = 'CYCLES'
    scene.cycles.samples = 20
    scene.cycles.use_denoising = True
    scene.render.resolution_x, scene.render.resolution_y = 2000, 300 * len(maps)
    scene.render.filepath = path
    bpy.ops.render.render(write_still=True)


def write(made):
    data = open(SUIT, "rb").read()
    at = 0

    def take(form):
        nonlocal at
        out = struct.unpack_from("<" + form, data, at)
        at += struct.calcsize("<" + form)
        return out if len(out) > 1 else out[0]

    def text():
        nonlocal at
        n = data[at]
        at += 1 + n
        return data[at - n:at].decode()

    assert take("4s") == b"PSUT"
    version = take("I")
    names = [text() for _ in range(take("I"))]
    angles = take("2f")
    roles = [text() for _ in range(take("I"))]
    if version == 5:
        count = take("I")
        at += count * 68
    vertex = np.dtype([("p", "<f4", 3), ("n", "<f4", 3), ("uv", "<f4", 2), ("c", "u1", 4), ("j", "u1", 4), ("w", "u1", 4)])
    parts = []
    for _ in range(take("I")):
        head = [text(), take("B"), take("B"), take("i"), text(), take("i"), take("i"), text(), take("f")]
        nv, ni = take("I"), take("I")
        v = np.frombuffer(data, vertex, nv, at).copy()
        at += nv * 44
        i = np.frombuffer(data, "<u4", ni, at).reshape(-1, 3).copy()
        at += ni * 4
        if version == 4 and take("B"):
            at += nv * 24
        parts.append([head, v, i])
    if version == 5:
        names = [n for n in names if not n.startswith("digit_")]
        parts = [p for p in parts if not p[0][0].startswith("Hand")]
    # The old hands out: the gloves, the bar on the knuckles, the pads on the fingers
    hands = [names.index("hand_left"), names.index("hand_right")]
    for head, v, i in parts:
        if head[3] >= 0 or version == 5:
            continue
        if head[0] in ("skinned_0", "skinned_cloth_0", "skinned_cloth_gloves_1"):
            on_hand = np.where(np.isin(v["j"], hands), v["w"], 0).sum(1) > 127
            role = np.array([roles[r] for r in v["c"][:, 0]])
            gone = np.isin(role, ("Glove", "WorkGlove")) if head[0] != "skinned_cloth_gloves_1" else role == "Pad"
            if head[0] == "skinned_0":
                gone |= on_hand & (role == "HardDark")
            keep = ~gone
            tri = i[keep[i].all(1)]
            used = np.unique(tri)
            place = np.zeros(len(v), int)
            place[used] = np.arange(len(used))
            print("GLOVE", head[0], "drops", len(i) - len(tri), "of", len(i))
            v, i = v[used], place[tri].astype("<u4")
        v["c"][:, 2:] = 0
        for p in parts:
            if p[0] is head:
                p[1], p[2] = v, i
    if "Baked" not in roles:
        roles.append("Baked")
    turn = math.radians(45)
    shoulder = np.array([0.207, 0.0, 1.4724])

    def place_hand(p, s, way=False):
        # Hanging by the side, then out with the arm, then the game's axes
        q = np.asarray(p, float) * (s, 1, 1)
        if not way:
            q = q + (s * 0.207, 0, 0.890) - shoulder * (s, 1, 1)
        c, k = math.cos(turn), math.sin(turn) * s
        q = np.stack([q[..., 0] * c - q[..., 2] * k, q[..., 1], q[..., 0] * k + q[..., 2] * c], -1)
        if not way:
            q = q + shoulder * (s, 1, 1)
        return np.stack([q[..., 0], q[..., 2], -q[..., 1]], -1)

    joints = []
    for s, side in ((-1, "left"), (1, "right")):
        for d, k, where, axis, fan_axis, a, b, fan in joint_table():
            names.append("digit_%d_%d_%s" % (d, k, side))
            parent = len(names) - 2 if k else names.index("hand_" + side)
            # A mirrored hand turns the other way about a mirrored axis
            joints.append((len(names) - 1, parent, 0 if s < 0 else 1, d, k, *place_hand(where, s), *(place_hand(axis, s, True) * s),
                           *(place_hand(fan_axis, s, True) * s), a, b, -fan))
    for work, (_, _, low, rough) in enumerate(made):
        me = low.data
        me.calc_loop_triangles()
        co, no = arrays(me)
        W = weights(co)
        uv = np.empty(len(me.loops) * 2, np.float32)
        me.uv_layers.active.data.foreach_get("uv", uv)
        uv = uv.reshape(-1, 2)
        tri = np.array([t.loops for t in me.loop_triangles])
        of = np.array([l.vertex_index for l in me.loops])
        key = np.column_stack([of, np.round(uv * 8192).astype(int)])
        _, first, back = np.unique(key, axis=0, return_index=True, return_inverse=True)
        back = back.ravel()
        # The cap inside the sleeve is never seen
        cap = (co[of[tri]][:, :, 2] > 0.011).all(1)
        tri = tri[~cap]
        for s, side in ((-1, "left"), (1, "right")):
            v = np.zeros(len(first), vertex)
            v["p"] = place_hand(co[of[first]], s)
            v["n"] = place_hand(no[of[first]], s, True)
            v["uv"] = uv[first] * (1, -1) + (0, 1)
            v["c"][:, 0] = roles.index("Baked")
            v["c"][:, 1] = np.clip(rough[of[first]] * 255, 0, 255)
            own = [names.index("lower_arm_" + side), names.index("hand_" + side)] + [names.index("digit_%d_%d_%s" % (d, k, side)) for d in range(5) for k in range(3)]
            w = W[of[first]]
            top = np.argsort(-w, axis=1)[:, :4]
            share = np.take_along_axis(w, top, 1)
            share = np.round(share / share.sum(1, keepdims=True) * 255).astype(int)
            share[:, 0] += 255 - share.sum(1)
            v["j"] = np.array(own)[top]
            v["w"] = share
            i = back[tri].astype("<u4")
            # The mirrored one wound the other way
            if s < 0:
                i = i[:, ::-1]
            parts.append([["Hand%s_%s" % ("Work" if work else "", side), 5 if work else 4, 0, -1, "", 0, 99, "", 1.0], v, i])
            print("GLOVE", parts[-1][0][0], len(v), "corners", len(i), "tris")
    out = [b"PSUT", struct.pack("<II", 5, len(names))]
    say = lambda t: bytes([len(t)]) + t.encode()
    out += [say(n) for n in names] + [struct.pack("<2f", *angles), struct.pack("<I", len(roles))] + [say(r) for r in roles]
    out.append(struct.pack("<I", len(joints)))
    out += [struct.pack("<5i9f3f", *j) for j in joints]
    out.append(struct.pack("<I", len(parts)))
    for head, v, i in parts:
        n, atlas, finish, bone, upgrade, lo, hi, prints, aspect = head
        out.append(say(n) + struct.pack("<BBi", atlas, finish, bone) + say(upgrade) + struct.pack("<ii", lo, hi) + say(prints) +
                   struct.pack("<fII", aspect, len(v), i.size) + v.tobytes() + i.astype("<u4").tobytes())
    with open(SUIT, "wb") as f:
        f.write(b"".join(out))


def main():
    args = sys.argv[sys.argv.index("--") + 1:]
    bpy.ops.object.select_all(action='SELECT')
    bpy.ops.object.delete()
    low = light_copy()
    fine = surface(0.00055)
    print("GLOVE light", len(low.data.polygons), "faces", sum(len(p.vertices) - 2 for p in low.data.polygons), "tris; fine", len(fine.data.polygons))
    made = []
    for work in (False, True):
        light, rough = displaced(low, work, 4.0)
        full, _ = displaced(fine, work, 1.0)
        colour, normal = bake(light, full, "Work" if work else "Suit")
        stem = "work_gloves" if work else "suit_gloves"
        folder = MAPS if args[1] == "1" else os.path.dirname(args[0])
        made.append((save(colour, os.path.join(folder, stem + "_d.png")), save(normal, os.path.join(folder, stem + "_n.png")), light, rough))
        bpy.data.objects.remove(full)
    if args[0] != "-":
        preview(made[0][2], [m[:2] for m in made], args[0])
    if args[1] == "1":
        write(made)


if __name__ == "__main__":
    main()
