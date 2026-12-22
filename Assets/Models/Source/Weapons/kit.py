# What the guns are built with. In the game's own frame: z down the barrel, y up, the right-hand side at -x. Metres.
# blender -b --factory-startup -P <gun>.py -- preview <out.png> [part,part..]   or   -- build <model.json> <texture.png> <texture's name> <size>   or   -- clips <model.json>
import bpy, bmesh, json, math, os, struct, sys, zlib
import numpy as np
from mathutils import Euler, Matrix, Vector

# colour (linear), metallic, roughness, and the colour its worn edges show
FINISH = {
    'steel':  ((0.066, 0.068, 0.072), 0.45, 0.46, (0.27, 0.27, 0.28)),   # parkerised
    'enamel': ((0.150, 0.158, 0.150), 0.10, 0.50, (0.30, 0.30, 0.30)),   # machine grey paint
    'dark':   ((0.030, 0.031, 0.033), 0.35, 0.44, (0.20, 0.20, 0.21)),   # blackened
    'bare':   ((0.420, 0.420, 0.430), 0.80, 0.32, (0.60, 0.60, 0.61)),
    'rubber': ((0.021, 0.021, 0.022), 0.00, 0.78, (0.045, 0.045, 0.046)),
    'resin':  ((0.105, 0.052, 0.026), 0.00, 0.58, (0.17, 0.09, 0.05)),   # brown phenolic
    'orange': ((0.560, 0.150, 0.016), 0.10, 0.48, (0.45, 0.40, 0.36)),
    'brass':  ((0.560, 0.370, 0.120), 0.80, 0.34, (0.75, 0.55, 0.25)),
    'hull':   ((0.420, 0.050, 0.020), 0.00, 0.50, (0.55, 0.12, 0.06)),   # a shell's plastic
    'print':  ((0.520, 0.520, 0.500), 0.00, 0.60, (0.52, 0.52, 0.50)),
    'smoke':  ((0.060, 0.050, 0.038), 0.00, 0.22, (0.14, 0.12, 0.10)),   # tinted plastic
    'dot':    ((0.900, 0.900, 0.860), 0.00, 0.40, (0.90, 0.90, 0.86)),
}

# How far its edges wear, how metallic and how rough it is where they have, and its grain: what kind, how fine (a metre), how deep (metres)
SURFACE = {
    'steel':  (0.75, 0.90, 0.34, 'cast', 900, 0.000035),
    'enamel': (0.80, 0.90, 0.36, 'cast', 520, 0.000022),
    'dark':   (0.65, 0.90, 0.32, 'turned', 1100, 0.000022),
    'bare':   (0.30, 0.95, 0.24, 'turned', 1300, 0.000018),
    'rubber': (0.20, 0.00, 0.62, 'stipple', 620, 0.000170),
    'resin':  (0.55, 0.00, 0.42, 'weave', 700, 0.000040),
    'orange': (0.80, 0.85, 0.38, 'cast', 520, 0.000022),
    'brass':  (0.30, 0.95, 0.24, 'turned', 1300, 0.000012),
    'hull':   (0.35, 0.00, 0.42, 'ribs', 560, 0.000060),
    'print':  (0.00, 0.00, 0.60, None, 1, 0),
    'smoke':  (0.20, 0.00, 0.20, None, 1, 0),
    'dot':    (0.00, 0.00, 0.40, None, 1, 0),
}

bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
pieces = []


def link(me, name='piece'):
    ob = bpy.data.objects.new(name, me)
    scene.collection.objects.link(ob)
    return ob


def from_bm(bm, name='piece'):
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    return link(me, name)


def prof(points, x0, x1):
    # A side view (z, y) given thickness across
    bm = bmesh.new()
    a = [bm.verts.new((x0, y, z)) for z, y in points]
    b = [bm.verts.new((x1, y, z)) for z, y in points]
    bm.faces.new(a)
    bm.faces.new(b)
    for i in range(len(points)):
        j = (i + 1) % len(points)
        bm.faces.new((a[i], a[j], b[j], b[i]))
    return from_bm(bm)


def box(lo, hi):
    return prof([(lo[2], lo[1]), (hi[2], lo[1]), (hi[2], hi[1]), (lo[2], hi[1])], lo[0], hi[0])


def lathe(rings, at=(0, 0, 0), axis='z', seg=32, turn=0.0):
    # (along, radius) rings, closed at the ends; a ring list that comes back on itself makes a tube
    bm = bmesh.new()
    rows = []
    for t, r in rings:
        if r < 1e-6:
            rows.append([bm.verts.new((0, 0, t))])
        else:
            rows.append([bm.verts.new((r * math.cos(turn + k * math.tau / seg), r * math.sin(turn + k * math.tau / seg), t)) for k in range(seg)])
    for a, b in zip(rows, rows[1:]):
        for k in range(seg):
            q = [a[k % len(a)], a[(k + 1) % len(a)], b[(k + 1) % len(b)], b[k % len(b)]]
            q = list(dict.fromkeys(q))
            if len(q) > 2:
                bm.faces.new(q)
    for row in (rows[0], rows[-1]):
        if len(row) > 1:
            bm.faces.new(row)
    m = {'z': Matrix.Identity(4), 'x': Matrix.Rotation(math.pi / 2, 4, 'Y'), 'y': Matrix.Rotation(-math.pi / 2, 4, 'X')}[axis]
    bmesh.ops.transform(bm, matrix=Matrix.Translation(at) @ m, verts=bm.verts)
    return from_bm(bm)


def cyl(z0, z1, r, y=0.0, x=0.0, seg=32):
    return lathe([(z0, r), (z1, r)], (x, y, 0), 'z', seg)


def tube(z0, z1, outer, inner, y=0.0, x=0.0, seg=32):
    bm = bmesh.new()
    rows = []
    for z, r in ((z0, outer), (z1, outer), (z1, inner), (z0, inner)):
        rows.append([bm.verts.new((x + r * math.cos(k * math.tau / seg), y + r * math.sin(k * math.tau / seg), z)) for k in range(seg)])
    for i in range(4):
        a, b = rows[i], rows[(i + 1) % 4]
        for k in range(seg):
            bm.faces.new((a[k], a[(k + 1) % seg], b[(k + 1) % seg], b[k]))
    return from_bm(bm)


def pin(at, r, long, axis='x', seg=16):
    return lathe([(-long / 2, r), (long / 2, r)], at, axis, seg)


def loft(sections, seg=24):
    # (z, y, half wide, half high, lean, squareness) rings, each square to its own way (lean, degrees, from straight down the barrel)
    bm = bmesh.new()
    rows = []
    for z, y, w, h, lean, sq in sections:
        c, s = math.cos(math.radians(lean)), math.sin(math.radians(lean))
        row = []
        for k in range(seg):
            a = (k + 0.5) * math.tau / seg
            ca, sa = math.cos(a), math.sin(a)
            u = w * math.copysign(abs(ca) ** (2 / sq), ca)
            v = h * math.copysign(abs(sa) ** (2 / sq), sa)
            row.append(bm.verts.new((u, y + v * c, z - v * s)))
        rows.append(row)
    for a, b in zip(rows, rows[1:]):
        for k in range(seg):
            bm.faces.new((a[k], a[(k + 1) % seg], b[(k + 1) % seg], b[k]))
    bm.faces.new(rows[0])
    bm.faces.new(rows[-1])
    return from_bm(bm)


def turned(ob, angle, axis, about=(0, 0, 0)):
    ob.data.transform(Matrix.Translation(about) @ Matrix.Rotation(math.radians(angle), 4, axis) @ Matrix.Translation([-v for v in about]))
    return ob


def moved(ob, by):
    ob.data.transform(Matrix.Translation(by))
    return ob


def copy(ob):
    return link(ob.data.copy())


def apply(ob):
    deps = bpy.context.evaluated_depsgraph_get()
    me = bpy.data.meshes.new_from_object(ob.evaluated_get(deps), preserve_all_data_layers=True, depsgraph=deps)
    ob.modifiers.clear()
    old = ob.data
    ob.data = me
    bpy.data.meshes.remove(old)
    return ob


def boolean(ob, others, how):
    for other in others:
        m = ob.modifiers.new('b', 'BOOLEAN')
        m.operation = how
        m.solver = 'EXACT'
        m.object = other
        apply(ob)
        bpy.data.objects.remove(other)
    return ob


def cut(ob, *others):
    return boolean(ob, others, 'DIFFERENCE')


def join(ob, *others):
    return boolean(ob, others, 'UNION')


def eased(ob, width, steps=2, angle=30):
    # Rounded before it is cut into
    bm = bmesh.new()
    bm.from_mesh(ob.data)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(ob.data)
    bm.free()
    m = ob.modifiers.new('bevel', 'BEVEL')
    m.width = width
    m.segments = steps
    m.limit_method = 'ANGLE'
    m.angle_limit = math.radians(angle)
    return apply(ob)


def add(ob, part, finish, bevel=0.0012, steps=2, angle=30, smooth=35):
    # Its edges rounded, its shading even across the flats
    bm = bmesh.new()
    bm.from_mesh(ob.data)
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=1e-6)
    bmesh.ops.dissolve_limit(bm, angle_limit=math.radians(0.5), verts=bm.verts, edges=bm.edges)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(ob.data)
    bm.free()
    if bevel > 0:
        m = ob.modifiers.new('bevel', 'BEVEL')
        m.width = bevel
        m.segments = steps
        m.limit_method = 'ANGLE'
        m.angle_limit = math.radians(angle)
        m.use_clamp_overlap = True
        m.miter_outer = 'MITER_ARC'
        apply(ob)
    ob.data.polygons.foreach_set('use_smooth', [True] * len(ob.data.polygons))
    ob.data.set_sharp_from_angle(angle=math.radians(smooth))
    m = ob.modifiers.new('wn', 'WEIGHTED_NORMAL')
    m.keep_sharp = True
    m.weight = 100
    apply(ob)
    pieces.append((ob, part, finish))
    return ob


def screw(part, side, y, z, r=0.0034, finish='dark', deep=0.0014, x=0.0):
    # A socket-head screw let into a flat: side +1 the left of the gun, -1 the right; x how far out the flat is
    head = lathe([(-0.002, r), (deep, r)], (0, 0, 0), 'z', 14)
    cut(head, lathe([(deep - 0.0012, r * 0.52), (deep + 0.002, r * 0.52)], (0, 0, 0), 'z', 6))
    head.data.transform(Matrix.Translation((side * x, y, z)) @ Matrix.Rotation(side * math.pi / 2, 4, 'Y'))
    return add(head, part, finish, 0.0003, 1)


def words(text, part, side, y, z, high, finish='print', x=0.0):
    # Printed on a flat, reading the right way round from that side
    cu = bpy.data.curves.new('t', 'FONT')
    cu.body = text
    cu.size = high / 0.7
    cu.extrude = 0.00012
    cu.resolution_u = 2
    cu.space_character = 1.08
    cu.align_x = 'CENTER'
    ob = bpy.data.objects.new('t', cu)
    scene.collection.objects.link(ob)
    deps = bpy.context.evaluated_depsgraph_get()
    me = bpy.data.meshes.new_from_object(ob.evaluated_get(deps))
    bpy.data.objects.remove(ob)
    made = link(me)
    # Its x along the gun, its y up, facing out
    along = Vector((0, 0, -side))
    up = Vector((0, 1, 0))
    out = Vector((side, 0, 0))
    m = Matrix((along, up, out)).transposed().to_4x4()
    made.data.transform(Matrix.Translation((side * x, y - high / 2, z)) @ m)
    pieces.append((made, part, finish))
    return made


def key(time, pos=(0, 0, 0), rot=(0, 0, 0), visible=1, held=None, ease='smooth'):
    k = {'ease': ease, 'position': list(pos), 'rotation': list(rot), 'time': time, 'visible': visible}
    if held:
        k['held'] = held
    return k


def clip(name, duration, loop=False, **tracks):
    return {'duration': duration, 'loop': loop, 'name': name, 'tracks': [{'part': p, 'keys': k} for p, k in tracks.items()]}


def socket(name, pos, rot=(0, 0, 0)):
    return {'name': name, 'position': list(pos), 'rotation': list(rot)}


def handle(y=0.0, z=0.0, grip='rubber', part='stock', body='receiver'):
    # The firing hand's grip, the trigger and its guard, as far from the shotgun's as asked
    first = len(pieces)
    frame = prof([(-0.268, 0.052), (-0.180, 0.034), (-0.180, 0.024), (-0.236, 0.024), (-0.268, 0.030)], -0.0140, 0.0140)
    add(frame, body, 'dark', 0.0014, 2)
    hand = loft([(-0.246, 0.036, 0.0145, 0.0250, 72, 2.7), (-0.254, 0.016, 0.0150, 0.0225, 72, 2.7), (-0.263, -0.010, 0.0165, 0.0225, 72, 2.6), (-0.272, -0.036, 0.0170, 0.0235, 72, 2.6),
                 (-0.281, -0.060, 0.0165, 0.0240, 74, 2.7), (-0.284, -0.070, 0.0150, 0.0225, 78, 2.7)], 28)
    add(hand, part, grip, 0.0008, 2, 40, 50)
    add(loft([(-0.2835, -0.0695, 0.0158, 0.0232, 78, 2.8), (-0.2850, -0.0750, 0.0158, 0.0232, 78, 2.8)], 28), part, 'steel', 0.0010, 2)
    for s in (-1, 1):
        screw(part, s, -0.020, -0.267, 0.0048, 'steel', 0.0012, 0.0163)
    bow = prof([(-0.236, 0.026), (-0.236, 0.010), (-0.228, -0.006), (-0.190, -0.006), (-0.176, 0.006), (-0.170, 0.026)], -0.0062, 0.0062)
    cut(bow, prof([(-0.232, 0.030), (-0.232, 0.011), (-0.226, -0.0025), (-0.192, -0.0025), (-0.180, 0.0075), (-0.175, 0.030)], -0.02, 0.02))
    add(bow, body, 'steel', 0.0008, 2)
    add(prof([(-0.2160, 0.028), (-0.2085, 0.028), (-0.2090, 0.014), (-0.2050, 0.0025), (-0.2085, 0.0020), (-0.2145, 0.012)], -0.0034, 0.0034), 'trigger', 'bare', 0.0010, 2)
    add(pin((0, 0.0305, -0.196), 0.0036, 0.0330), 'safety', 'orange', 0.0006, 1)
    for ob, _, _ in pieces[first:]:
        moved(ob, (0, y, z))


class Hands:
    # Works out a clip's hand and held-part keys from where they are wanted in the gun's own frame
    # support: the socket a held part is measured from; the rest as PlayerBody::UpdateWeaponHold has it
    def __init__(self, support, under=None, cup=None, fire=None, wide=0.034):
        self.support = Vector(support)
        if cup:
            # The other hand on a pistol, over the firing one
            self.under = Vector((wide * 0.5 + 0.014, cup[1] - 0.018, cup[2] + 0.012))
            self.rest = self.basis((-0.9, 0, -0.6), (-0.6, -0.35, 0.9))
        elif fire:
            # The firing hand
            self.under = Vector((-wide * 0.5 + 0.007, fire[1] + 0.012, fire[2] - 0.014))
            self.rest = self.basis((1, 0, -0.1), (0.1, -0.25, 1))
        else:
            self.under = Vector(under) + Vector((0.025, 0, 0))
            self.rest = self.basis((0.3 / 1.044, 1 / 1.044, 0), (-1, 0, 0.5))

    @staticmethod
    def basis(palm, along):
        p = Vector(palm).normalized()
        a = Vector(along)
        a = (a - p * a.dot(p)).normalized()
        return Matrix((a, p, a.cross(p))).transposed()

    def turn(self, palm, along):
        return self.basis(palm, along) @ self.rest.inverted()

    def at(self, spot, palm, along):
        # The palm against a spot: the hand's track
        t = self.turn(palm, along)
        return tuple(Vector(spot) - self.under), tuple(math.degrees(v) for v in t.to_euler('XYZ'))

    def pinch(self, spot, palm, along, reach=0.060, lift=0.022):
        # The fingers round a spot
        p = Vector(palm).normalized()
        a = Vector(along)
        a = (a - p * a.dot(p)).normalized()
        return self.at(Vector(spot) - a * reach - p * lift, palm, along)

    def holding(self, hand, spot, turn=(0, 0, 0)):
        # A part in that hand, wanted at a spot and turned so
        pos, rot = hand
        t = Euler([math.radians(v) for v in rot], 'XYZ').to_matrix()
        want = Euler([math.radians(v) for v in turn], 'XYZ').to_matrix()
        local = t.inverted() @ (Vector(spot) - self.support - Vector(pos))
        return tuple(local), tuple(math.degrees(v) for v in (t.inverted() @ want).to_euler('XYZ'))


def triangles():
    n = 0
    for ob, _, _ in pieces:
        ob.data.calc_loop_triangles()
        n += len(ob.data.loop_triangles)
    return n


def emission_material(name):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    nt = mat.node_tree
    nt.nodes.clear()
    out = nt.nodes.new('ShaderNodeOutputMaterial')
    emit = nt.nodes.new('ShaderNodeEmission')
    nt.links.new(emit.outputs[0], out.inputs[0])
    tex = nt.nodes.new('ShaderNodeTexImage')
    tex.name = 'target'
    nt.nodes.active = tex
    bevel = nt.nodes.new('ShaderNodeBevel')
    bevel.samples = 8
    bevel.inputs['Radius'].default_value = 0.0018
    geo = nt.nodes.new('ShaderNodeNewGeometry')
    dot = nt.nodes.new('ShaderNodeVectorMath')
    dot.operation = 'DOT_PRODUCT'
    nt.links.new(bevel.outputs[0], dot.inputs[0])
    nt.links.new(geo.outputs['Normal'], dot.inputs[1])
    sub = nt.nodes.new('ShaderNodeMath')
    sub.operation = 'SUBTRACT'
    sub.inputs[0].default_value = 1.0
    nt.links.new(dot.outputs['Value'], sub.inputs[1])
    mul = nt.nodes.new('ShaderNodeMath')
    mul.name = 'edge'
    mul.operation = 'MULTIPLY'
    mul.inputs[1].default_value = 16.0
    mul.use_clamp = True
    nt.links.new(sub.outputs[0], mul.inputs[0])

    def noise(scale, detail, stretch=(1, 1, 1)):
        at = nt.nodes.new('ShaderNodeTexCoord')
        m = nt.nodes.new('ShaderNodeMapping')
        m.inputs['Scale'].default_value = stretch
        n = nt.nodes.new('ShaderNodeTexNoise')
        n.inputs['Scale'].default_value = scale
        n.inputs['Detail'].default_value = detail
        nt.links.new(at.outputs['Object'], m.inputs[0])
        nt.links.new(m.outputs[0], n.inputs['Vector'])
        return n.outputs[0], m.outputs[0]

    # Where the wear breaks up, and where hands and oil have been
    both = nt.nodes.new('ShaderNodeCombineColor')
    both.name = 'uneven'
    nt.links.new(noise(230, 4)[0], both.inputs[0])
    nt.links.new(noise(34, 3)[0], both.inputs[1])
    # Its relief: rounded edges, and the grain of what it is made of
    lit = nt.nodes.new('ShaderNodeBsdfDiffuse')
    lit.name = 'lit'
    round_ = nt.nodes.new('ShaderNodeBevel')
    round_.samples = 8
    round_.inputs['Radius'].default_value = 0.0005
    _, _, _, kind, fine, deep = SURFACE[name]
    if kind is None:
        nt.links.new(round_.outputs[0], lit.inputs['Normal'])
        return mat
    if kind == 'turned':
        height = noise(1, 2, (90, 90, fine))[0]
    elif kind == 'stipple':
        _, at = noise(1, 0)
        cells = nt.nodes.new('ShaderNodeTexVoronoi')
        cells.feature = 'SMOOTH_F1'
        cells.inputs['Scale'].default_value = fine
        nt.links.new(at, cells.inputs['Vector'])
        height = cells.outputs['Distance']
    elif kind in ('weave', 'ribs'):
        _, at = noise(1, 0)
        split = nt.nodes.new('ShaderNodeSeparateXYZ')
        nt.links.new(at, split.inputs[0])
        waves = []
        for axis in ((1, 2) if kind == 'weave' else (0,)):
            by = nt.nodes.new('ShaderNodeMath')
            by.operation = 'MULTIPLY'
            by.inputs[1].default_value = fine * math.tau
            nt.links.new(split.outputs[axis], by.inputs[0])
            s = nt.nodes.new('ShaderNodeMath')
            s.operation = 'SINE'
            nt.links.new(by.outputs[0], s.inputs[0])
            waves.append(s.outputs[0])
        height = waves[0]
        if len(waves) > 1:
            m = nt.nodes.new('ShaderNodeMath')
            m.operation = 'MULTIPLY'
            nt.links.new(waves[0], m.inputs[0])
            nt.links.new(waves[1], m.inputs[1])
            height = m.outputs[0]
    else:
        height = noise(fine, 2)[0]
    bump = nt.nodes.new('ShaderNodeBump')
    bump.inputs['Distance'].default_value = deep * (1 if kind == 'stipple' else 2)
    nt.links.new(height, bump.inputs['Height'])
    nt.links.new(round_.outputs[0], bump.inputs['Normal'])
    nt.links.new(bump.outputs[0], lit.inputs['Normal'])
    return mat


def write_png(path, rgba):
    # All four kept exactly as they are; the first row at the bottom
    rows = (np.clip(rgba, 0, 1) * 255 + 0.5).astype(np.uint8)[::-1]
    raw = b''.join(b'\0' + r.tobytes() for r in rows)
    chunk = lambda kind, data: struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', rgba.shape[1], rgba.shape[0], 8, 6, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(raw, 7)) + chunk(b'IEND', b''))


def preview(path, only=None, views=None, wide=1500, high=560, samples=24):
    scene.render.engine = 'CYCLES'
    scene.cycles.device = 'CPU'
    scene.cycles.samples = samples
    scene.cycles.use_denoising = True
    scene.render.resolution_x, scene.render.resolution_y = wide, high
    scene.view_settings.view_transform = 'Standard'
    world = bpy.data.worlds.new('w')
    world.use_nodes = True
    world.node_tree.nodes['Background'].inputs[0].default_value = (0.42, 0.46, 0.52, 1)
    world.node_tree.nodes['Background'].inputs[1].default_value = 1.0
    scene.world = world
    mats = {}
    for ob, part, finish in pieces:
        ob.hide_render = bool(only) and part not in only
        if finish not in mats:
            m = bpy.data.materials.new(finish)
            m.use_nodes = True
            b = m.node_tree.nodes['Principled BSDF']
            c, metal, rough, _ = FINISH[finish]
            b.inputs['Base Color'].default_value = (*c, 1)
            b.inputs['Metallic'].default_value = metal
            b.inputs['Roughness'].default_value = rough
            mats[finish] = m
        ob.data.materials.clear()
        ob.data.materials.append(mats[finish])
    sun = bpy.data.objects.new('sun', bpy.data.lights.new('sun', 'SUN'))
    sun.data.energy = 3.0
    sun.data.angle = 0.2
    scene.collection.objects.link(sun)
    cam = bpy.data.objects.new('cam', bpy.data.cameras.new('cam'))
    scene.collection.objects.link(cam)
    scene.camera = cam
    base, ext = os.path.splitext(path)
    for i, (eye, at, lens) in enumerate(views):
        e, a = Vector(eye), Vector(at)
        f = (a - e).normalized()
        r = f.cross(Vector((0, 1, 0))).normalized()
        u = r.cross(f)
        cam.matrix_world = Matrix.Translation(e) @ Matrix((r, u, -f)).transposed().to_4x4()
        cam.data.lens = lens
        light = (f * 0.7 - u * 0.9 + r * 0.35).normalized()
        sun.matrix_world = light.to_track_quat('-Z', 'Y').to_matrix().to_4x4()
        scene.render.filepath = f'{base}_{i}{ext}'
        bpy.ops.render.render(write_still=True)
    count = {}
    for ob, part, _ in pieces:
        ob.data.calc_loop_triangles()
        count[part] = count.get(part, 0) + len(ob.data.loop_triangles)
    print('TRIANGLES', triangles(), count, flush=True)


def build(out_json, out_png, texture, size, name, sockets, clips, rest=None):
    rest = rest or {}
    scene.render.engine = 'CYCLES'
    scene.cycles.device = 'CPU'
    scene.cycles.samples = 48
    world = bpy.data.worlds.new('w')
    scene.world = world
    world.light_settings.distance = 0.035
    images = {}
    kinds = ('col', 'worn', 'shine', 'wears', 'edge', 'uneven', 'ao', 'normal')
    for k in kinds:
        images[k] = bpy.data.images.new(k, size, size, float_buffer=True, alpha=True)
        images[k].colorspace_settings.name = 'Non-Color'
    # One mesh of it all, so it bakes in one go; what moves away from the rest is laid well apart, to be shaded on its own
    names = sorted({p for _, p, _ in pieces})
    used = sorted({f for _, _, f in pieces})
    mats = {f: emission_material(f) for f in used}
    for ob, part, finish in pieces:
        me = ob.data
        n = np.zeros(len(me.loops) * 3, np.float32)
        me.corner_normals.foreach_get('vector', n)
        me.attributes.new('onrm', 'FLOAT_VECTOR', 'CORNER').data.foreach_set('vector', n)
        me.attributes.new('part', 'INT', 'FACE').data.foreach_set('value', [names.index(part)] * len(me.polygons))
        me.materials.clear()
        me.materials.append(mats[finish])
        if WITH.get(part, part) in LOOSE:
            me.transform(Matrix.Translation((0, 0, 3.0 * (1 + names.index(WITH.get(part, part))))))
    bpy.ops.object.select_all(action='DESELECT')
    for ob, _, _ in pieces:
        ob.select_set(True)
    whole = pieces[0][0]
    bpy.context.view_layer.objects.active = whole
    bpy.ops.object.join()
    bpy.ops.object.mode_set(mode='EDIT')
    bpy.ops.mesh.select_all(action='SELECT')
    bpy.ops.uv.smart_project(angle_limit=math.radians(55), island_margin=0.002, area_weight=0.0, correct_aspect=True, scale_to_bounds=False)
    bpy.ops.uv.select_all(action='SELECT')
    bpy.ops.uv.pack_islands(rotate=True, margin=0.002)
    bpy.ops.object.mode_set(mode='OBJECT')
    for kind in kinds:
        scene.cycles.samples = 32 if kind == 'ao' else 8 if kind in ('edge', 'normal') else 1
        for finish, mat in mats.items():
            nt = mat.node_tree
            nt.nodes['target'].image = images[kind]
            colour = nt.nodes['Emission'].inputs['Color']
            for l in list(colour.links):
                nt.links.remove(l)
            if kind in ('col', 'worn'):
                colour.default_value = (*FINISH[finish][0 if kind == 'col' else 3], 1)
            elif kind == 'shine':
                colour.default_value = (FINISH[finish][1], FINISH[finish][2], 0, 1)
            elif kind == 'wears':
                colour.default_value = (*SURFACE[finish][:3], 1)
            elif kind in ('edge', 'uneven'):
                nt.links.new(nt.nodes[kind].outputs[0], colour)
            nt.links.new(nt.nodes['lit' if kind == 'normal' else 'Emission'].outputs[0], nt.nodes['Material Output'].inputs[0])
        bpy.ops.object.bake(type={'ao': 'AO', 'normal': 'NORMAL'}.get(kind, 'EMIT'), margin=6, use_clear=True)
    px = lambda im: np.array(im.pixels[:], dtype=np.float32).reshape(size, size, 4)
    col, worn = px(images['col'])[..., :3], px(images['worn'])[..., :3]
    ao, edge = px(images['ao'])[..., 0:1], px(images['edge'])[..., 0:1]
    shine, wears, uneven, normal = (px(images[k])[..., :3] for k in ('shine', 'wears', 'uneven', 'normal'))
    ease = lambda a, b, v: (lambda t: t * t * (3 - 2 * t))(np.clip((v - a) / (b - a), 0, 1))
    # Worn through on the edges that stand proud, unevenly; dirt and oil down in the corners
    e = ease(0.30, 0.72, np.clip(edge, 0, 1) * (0.1 + 1.5 * uneven[..., 0:1])) * ease(0.45, 0.85, ao) * wears[..., 0:1]
    dirt = np.clip(1 - ao, 0, 1) ** 1.4
    albedo = np.clip(col * (0.35 + 0.65 * ao) * (0.94 + 0.12 * uneven[..., 1:2]) * (1 - e) + worn * e, 0, 1)
    metal = shine[..., 0:1] * (1 - 0.5 * dirt) * (1 - e) + np.maximum(wears[..., 1:2], shine[..., 0:1]) * e
    rough = (shine[..., 1:2] + 0.16 * dirt + 0.30 * (uneven[..., 1:2] - 0.5)) * (1 - e) + wears[..., 2:3] * e
    write_png(os.path.splitext(out_png)[0] + '_surface.png', np.concatenate([normal[..., :2], metal, np.clip(rough, 0.08, 0.95)], axis=2))
    srgb = np.where(albedo <= 0.0031308, albedo * 12.92, 1.055 * np.power(np.maximum(albedo, 1e-6), 1 / 2.4) - 0.055)
    done = bpy.data.images.new('out', size, size, alpha=False)
    done.pixels = np.concatenate([srgb, np.ones((size, size, 1), np.float32)], axis=2).ravel().tolist()
    done.filepath_raw = out_png
    done.file_format = 'PNG'
    done.save()
    # Pieces of a part that shine alike go out as one
    me = whole.data
    on, uvl = me.attributes['onrm'].data, me.uv_layers.active.data
    part_of = me.attributes['part'].data
    groups = {}
    me.calc_loop_triangles()
    for tri in me.loop_triangles:
        if tri.area < 1e-11:
            continue
        groups.setdefault((names[part_of[tri.polygon_index].value], 1.0, 1.0), []).append(tri)
    count = len(me.loop_triangles)
    parts = []
    for (part, metal, rough), tris in sorted(groups.items(), key=lambda g: g[0]):
        at, kept = rest.get(part, ((0, 0, 0), (0, 0, 0)))
        if WITH.get(part, part) in LOOSE:
            at = (at[0], at[1], at[2] + 3.0 * (1 + names.index(WITH.get(part, part))))
        keys, pos, nrm, uvs, idx = {}, [], [], [], []
        for tri in tris:
            for li in tri.loops:
                v = me.loops[li].vertex_index
                u, n = uvl[li].uv, on[li].vector
                k = (v, round(u[0], 6), round(u[1], 6), round(n[0], 3), round(n[1], 3), round(n[2], 3))
                if k not in keys:
                    keys[k] = len(keys)
                    c = me.vertices[v].co
                    pos += [round(c[a] - at[a], 5) for a in range(3)]
                    nrm += [round(x, 4) for x in n]
                    uvs += [round(u[0], 6), round(1.0 - u[1], 6)]
                idx.append(keys[k])
        parts.append({'color': [1, 1, 1], 'emissive': 0, 'mesh': {'indices': idx, 'normals': nrm, 'positions': pos, 'uvs': uvs}, 'metallic': metal, 'name': part,
                      'position': list(kept), 'rotation': [0, 0, 0], 'roughness': rough, 'shape': 'mesh', 'size': [1, 1, 1], 'source': '', 'texture': texture, 'visible': True})
    for p in parts:
        if p['name'] in WITH:
            p['parent'] = WITH[p['name']]
    parts += [dict(p, name=p['name'] + '_new') for p in parts if p['name'] in TWICE] + [dict(p, name=p['name'] + '_new', parent=p['parent'] + '_new') for p in parts if p.get('parent') in TWICE]
    json.dump({'clips': clips, 'name': name, 'parts': parts, 'sockets': sockets}, open(out_json, 'w'), separators=(',', ':'))
    print('BUILT', name, 'triangles', count, 'parts', len(parts), flush=True)


# Parts that leave their place, and those a reload needs two of (the second goes out as <name>_new)
LOOSE = set()
TWICE = set()
# Parts that go with another
WITH = {}


def main(name, sockets, clips, views, rest=None):
    a = sys.argv[sys.argv.index('--') + 1:]
    if a[0] == 'preview':
        preview(a[1], a[2].split(',') if len(a) > 2 else None, views)
    elif a[0] == 'clips':
        # Only its movements and sockets, into the model already made
        made = json.load(open(a[1]))
        made['clips'], made['sockets'] = clips, sockets
        json.dump(made, open(a[1], 'w'), separators=(',', ':'))
        print('CLIPS', name, flush=True)
    else:
        build(a[1], a[2], a[3], int(a[4]), name, sockets, clips, rest)
