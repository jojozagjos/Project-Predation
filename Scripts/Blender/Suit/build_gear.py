# The suit's gear, over the body (build_body.py): plates, harness, belt and pouches, chest unit and pack, boots, gloves, the helmet,
# and the parts upgrades add. Each piece tagged (suitlib.tag) for the export: its material group, the bone that carries it when it
# is rigid, the upgrade and tier that show it. Run after build_body.py, in the same namespace.

from mathutils import Quaternion

X_ = Vector((1, 0, 0))
Y_ = Vector((0, 1, 0))
Z_ = Vector((0, 0, 1))
G = 0.0479 - 0.0702  # the sole: where the ground is when the game stands the body up
SIDES = ((-1, "left"), (1, "right"))


def posed_arm(s, w=1.0):
    return lambda p, *_: pose_arm(p, s, w)


def posed_leg(s):
    return lambda p, *_: pose_leg(p, s)


def plate(name, pts, axis, start, length, lift, thick, mat, post=None, source="SuitSmooth", bevel=0.0012, holes=(), self_cut=True, relax=0):
    c = cutter_prism("Cutter_" + name, pts, axis, start, length, post=post)
    return plate_cut(name, c, lift, thick, mat, source, bevel=bevel, holes=holes, self_cut=self_cut, relax=relax)


# --- Plates -------------------------------------------------------------------------------------------------------------------------
def build_plates(M):
    pts = outline(0, 1.305, 0.135, 0.135, 4.0)
    pts = [Vector((p.x * (0.105 + (p.z - 1.17) * 0.25) / 0.135, 0, p.z)) for p in pts]
    tag(plate("ChestPlate", pts, Y_, 0.03, 0.4, 0.006, 0.014, M["hard"]), "hard", "spine")
    tag(plate("BackPlate", outline(0, 1.275, 0.15, 0.15, 4.0), -Y_, 0.04, 0.4, 0.004, 0.01, M["hard_dark"]), "hard", "spine")
    for s, side in SIDES:
        kx = s * 0.099
        # Shoulder caps: small, issued; the plating upgrade's pauldrons go over them.
        cap = prim("uv_sphere", "Cutter_ShoulderCap_" + side, M["hard"], location=(s * 0.205, 0, 1.455), scale=(0.085, 0.095, 0.08), segments=48, ring_count=24)
        apply_transform(cap)
        pose_mesh(cap, lambda p, s=s: pose_arm(p, s, 0.6))
        cap.hide_viewport = True
        cap.hide_render = True
        tag(plate_cut("ShoulderCap_" + side, cap, 0.008, 0.01, M["hard"], "SuitSmooth", bevel=0.003, self_cut=False, relax=14), "hard")
        tag(plate("KneeCup_" + side, outline(kx, 0.51, 0.058, 0.07, 2.5), Y_, 0.0, 0.3, 0.004, 0.014, M["hard_dark"], post=posed_leg(s)), "hard", "lower_leg_" + side)
        d = Vector((s * 0.75, 0.66, 0)).normalized()
        u = Z_.cross(d).normalized()
        tag(plate("ThighPad_" + side, outline(0, 0, 0.07, 0.1, 4.0, u=u, v=Z_, centre=Vector((kx, 0, 0.72))), d, 0.0, 0.3, 0.006, 0.018, M["pad"], post=posed_leg(s)),
            "hard", "upper_leg_" + side)


# --- Harness, belt, pouches, chest unit ----------------------------------------------------------------------------------------------
def build_harness(M):
    # (The torso only: with the arms out, casting in at the belt hit the arms first.)
    bvh = bvh_masked("SuitHigh", lambda x, y, z: abs(x) < 0.28)
    # The harness lies on whatever is on top -- the cloth, or the chest and back plates over it -- a little off it, and runs from the belt
    # at the back (under the pack), over the shoulder, across the chest and down into the belt at the front. (Lifted clear of the
    # plate everywhere, it stood off the cloth a hand's width round the sides, and stopped short of the belt.)
    over = bvh_layers([("SuitHigh", lambda x, y, z: abs(x) < 0.28), ("ChestPlate", None), ("BackPlate", None)])
    ax_sh = lambda p: Vector((p.x * 0.2, 0, p.z - (0.2 if p.z > 1.43 else 0.0)))
    for s, side in SIDES:
        tag(strap("Harness_" + side, over, [(s * 0.09, -0.15, 1.085), (s * 0.088, -0.14, 1.25), (s * 0.085, -0.1, 1.43), (s * 0.095, -0.03, 1.49),
                                            (s * 0.09, 0.08, 1.46), (s * 0.045, 0.15, 1.37), (-s * 0.02, 0.17, 1.29), (-s * 0.07, 0.16, 1.21),
                                            (-s * 0.09, 0.15, 1.085)], ax_sh, 0.045, 0.006, 0.004, M["strap"], samples=90), "strap")
    ring = [(0.22 * math.cos(a), 0.17 * math.sin(a), 1.09) for a in np.linspace(math.pi / 2 + 0.13, math.pi / 2 + 2 * math.pi - 0.13, 48)]
    tag(strap("Belt", bvh, ring, lambda p: Vector((0, 0, p.z)), 0.058, 0.007, 0.004, M["strap"], samples=110), "strap", "pelvis")

    def onto_belt(px, py, z):
        hp, hn = onto(bvh, (px * 1.5, py * 1.5, z), (0, 0, z))
        out = Vector((hn.x, hn.y, 0)).normalized()
        return hp, out, Z_.cross(out).normalized()

    hp, out, across = onto_belt(0, 0.3, 1.09)
    b = prim("cube", "Buckle", M["metal"], location=hp + out * 0.019, scale=(0.035, 0.008, 0.025))
    b.rotation_euler = out.to_track_quat('Y', 'Z').to_euler()
    bv = b.modifiers.new("Bevel", "BEVEL")
    bv.width = 0.003
    bv.segments = 3
    apply_transform(bake_modifiers(b))
    tag(b, "metal", "pelvis")
    pouches = [((0.13, 0.25), (0.028, 0.02, 0.036)), ((-0.13, 0.25), (0.028, 0.02, 0.036)), ((0.25, 0.05), (0.035, 0.025, 0.043)), ((-0.25, 0.05), (0.035, 0.025, 0.043)),
               ((0.18, -0.2), (0.03, 0.023, 0.038)), ((-0.18, -0.2), (0.03, 0.023, 0.038)), ((0.06, -0.26), (0.026, 0.018, 0.03))]
    for i, ((px, py), (hw, hd, hh)) in enumerate(pouches):
        hp, out, across = onto_belt(px, py, 1.075)
        c = hp + out * (hd + 0.012)
        bm = bmesh.new()
        loft(bm, [(c + Vector((0, 0, zz)), hw * k, hd * k, hd * k, 3.0) for zz, k in ((-hh, 0.85), (-hh * 0.8, 0.97), (hh * 0.5, 1.0), (hh, 0.95))], fwd=tuple(out), side=tuple(across))
        po = solid(obj_from_bm("Pouch_%d" % i, bm, M["pad"]), voxel=0.0016, smooth=4)
        cp, np_ = arrays(po.data)
        push(po.data, cp, np_, -0.0008 * np.exp(-((cp[:, 2] - c.z - hh * 0.15) / 0.0012) ** 2))
        tag(po, "pad", "pelvis")
        bm = bmesh.new()
        loft(bm, [(c + Vector((0, 0, zz)) + out * 0.002, hw * 1.06, hd * 1.12, hd * 1.12, 3.0) for zz in (hh * 0.12, hh * 1.02)], fwd=tuple(out), side=tuple(across))
        tag(solid(obj_from_bm("PouchFlap_%d" % i, bm, M["strap"]), voxel=0.0016, smooth=3), "strap", "pelvis")
    # The chest unit: a round regulator where the harness crosses, on the chest plate.
    cb = bvh_of("ChestPlate")
    hp, hn = cb.ray_cast(Vector((0, 0.6, 1.29)), Vector((0, -1, 0)))[:2]
    bm = bmesh.new()
    loft(bm, [(hp + hn * o, r, r, r, 2.0) for o, r in ((0.0, 0.058), (0.012, 0.06), (0.026, 0.056), (0.03, 0.05))], fwd=(0, 0, 1))
    unit = solid(obj_from_bm("ChestUnit", bm, M["hard_dark"]), voxel=0.0014, smooth=3)
    co, nr = arrays(unit.data)
    rel = co - np.array(hp)
    rad = np.linalg.norm(rel - np.outer(rel @ np.array(hn), np.array(hn)), axis=1)
    front = (nr @ np.array(hn)) > 0.7
    push(unit.data, co, nr, front * (-0.0018 * (np.sin(rad * 2 * np.pi / 0.008) > 0) * (rad < 0.035)) - 0.0012 * np.exp(-((rad - 0.042) / 0.0015) ** 2) * front)
    tag(unit, "hard", "spine")
    return hp, hn


# --- The pack and its hose to the helmet -----------------------------------------------------------------------------------------------
def build_pack(M):
    bm = bmesh.new()
    loft(bm, [((0, -0.186, z), 0.138, 0.052, 0.05, 4.0) for z in (1.07, 1.10, 1.40, 1.435)])
    for s in (-1, 1):
        loft(bm, [((s * 0.112, -0.23, z), 0.034, 0.034, 0.034, 2.0) for z in (1.1, 1.13, 1.37, 1.40)])
    loft(bm, [((0, -0.18, z), 0.09, 0.04, 0.04, 4.0) for z in (1.43, 1.465)])
    pk = solid(obj_from_bm("Pack", bm, M["pad"]), voxel=0.0025, smooth=4)
    co, nr = arrays(pk.data)
    x, y, z = co[:, 0], co[:, 1], co[:, 2]
    d = -0.0012 * np.exp(-((z - 1.25) / 0.0015) ** 2) * (y < -0.21)
    for k in range(6):
        d = d - 0.0016 * (np.abs(x) < 0.05) * np.exp(-((z - (1.15 + k * 0.016)) / 0.0022) ** 2) * (y < -0.222)
    push(pk.data, co, nr, d)
    tag(pk, "hard", "spine")
    bm = bmesh.new()
    for s in (-1, 1):
        loft(bm, [((s * 0.112, -0.232, z), 0.0345, 0.0345, 0.0345, 2.0) for z in (1.115, 1.135, 1.365, 1.385)])
    tag(solid(obj_from_bm("PackTanks", bm, M["tank"]), voxel=0.0018, smooth=3), "accent", "spine")


def hose(name, pts, radius, mat, ribs=0.0012):
    path = []
    for i in range(32):
        u = i / 31 * (len(pts) - 1)
        k = min(int(u), len(pts) - 2)
        path.append(Vector(pts[k]).lerp(Vector(pts[k + 1]), u - k))
    for _ in range(3):
        path = [path[0]] + [(path[i - 1] + path[i] * 2 + path[i + 1]) / 4 for i in range(1, len(path) - 1)] + [path[-1]]
    bm = bmesh.new()
    loft(bm, [(p, radius, radius, radius, 2.0) for p in path])
    ho = solid(obj_from_bm(name, bm, mat), voxel=0.0012, smooth=2)
    co, nr = arrays(ho.data)
    P = np.array([list(p) for p in path])
    along = np.argmin(((co[:, None, :] - P[None, :, :]) ** 2).sum(-1), axis=1).astype(np.float32)
    push(ho.data, co, nr, ribs * np.sin(along * 2 * np.pi / 1.0 * 1.5))
    return ho


# --- Boots ---------------------------------------------------------------------------------------------------------------------------
FOOT = [(-0.075, 0.036, 0.03, 0.045), (-0.055, 0.044, 0.04, 0.065), (-0.02, 0.047, 0.043, 0.075), (0.03, 0.049, 0.043, 0.06), (0.08, 0.051, 0.042, 0.042),
        (0.12, 0.05, 0.04, 0.03), (0.15, 0.046, 0.037, 0.024), (0.175, 0.036, 0.03, 0.02), (0.19, 0.022, 0.02, 0.014)]


def lift(y):
    return max(0.0, y - 0.12) * 0.18


def wrap_cap(name, target, centre, radius, half_angle, z0, z1, gap, thick, mat, post=None, cols=40, rows=12):
    # A cap wrapped round a rounded end (a boot's heel): a strip of a cylinder round the centre (upright), from the back (-y) out
    # half_angle either way and between the heights, its corners rounded; laid on the target's nearest surface, gap off it, and
    # given its thickness outward. A clean grid to start with, so unlike a cut plate it never tears where the surface curves in.
    bm = bmesh.new()
    grid = []
    for j in range(rows + 1):
        # Its corners rounded: the outer rows a little shorter, along a quarter circle (never to nothing, or a row is one point).
        t = abs(2.0 * j / rows - 1.0)
        k = max(0.0, (t - 0.7) / 0.3)
        span = half_angle * (1.0 - 0.22 * (1.0 - math.sqrt(max(0.0, 1.0 - k * k))))
        z = z0 + (z1 - z0) * j / rows
        row = []
        for i in range(cols + 1):
            a = -span + 2.0 * span * i / cols
            p = Vector((centre[0] + radius * math.sin(a), centre[1] - radius * math.cos(a), z))
            row.append(bm.verts.new(post(p) if post else p))
        grid.append(row)
    for j in range(rows):
        for i in range(cols):
            bm.faces.new((grid[j][i], grid[j + 1][i], grid[j + 1][i + 1], grid[j][i + 1]))
    ob = obj_from_bm(name, bm, mat)
    # Each point laid on the target straight in towards the centre line, across (not to the nearest point, which slides the rows
    # up and down where the surface curves in, waving the edges and lifting them off it).
    bvh = bvh_of(target.name)
    for v in ob.data.vertices:
        axis = Vector((centre[0], centre[1], v.co.z))
        axis = post(axis) if post else axis
        inward = axis - v.co
        inward.z = 0.0
        inward.normalize()
        hit = bvh.ray_cast(v.co - inward * 0.03, inward, 0.2)[0]
        if hit is not None:
            v.co = hit - inward * gap
    # Facing out, away from the end it wraps.
    me = ob.data
    f0 = me.polygons[len(me.polygons) // 2]
    axis = Vector((centre[0], centre[1], f0.center.z))
    if f0.normal.dot(f0.center - (post(axis) if post else axis)) < 0:
        for p in me.polygons:
            p.flip()
    so = ob.modifiers.new("Solid", "SOLIDIFY")
    so.thickness = thick
    so.offset = 1.0
    so.use_rim = True
    bv = ob.modifiers.new("Bevel", "BEVEL")
    bv.width = 0.0012
    bv.segments = 2
    bv.limit_method = 'ANGLE'
    bv.angle_limit = 0.7
    bake_modifiers(ob)
    return ob


def build_boots(M):
    for s, side in SIDES:
        X = s * 0.099
        bm = bmesh.new()
        loft(bm, [((X, y, G + 0.043 + lift(y)), w, dn, up, 2.3) for y, w, dn, up in FOOT], fwd=(0, 0, -1), side=(1, 0, 0))
        loft(bm, [((X, -0.012, z), w, f, b, 2.1) for z, w, f, b in ((G + 0.06, 0.052, 0.058, 0.06), (G + 0.14, 0.058, 0.062, 0.066), (G + 0.21, 0.062, 0.064, 0.072), (G + 0.27, 0.066, 0.066, 0.076))])
        boot = solid(obj_from_bm("Boot_" + side, bm, M["rubber"]), voxel=0.0026, smooth=8)
        co, nr = arrays(boot.data)
        x, y, z = co[:, 0], co[:, 1], co[:, 2]
        lx = x - X
        d = np.zeros(len(x), np.float32)
        d -= (z < G + 0.08) * 0.0012 * np.exp(-((y - (0.118 + 0.25 * np.abs(lx))) / 0.0012) ** 2)
        d -= (y < 0) * (z < G + 0.09) * (nr[:, 1] < 0.2) * 0.0012 * np.exp(-((y - (-0.035 + 0.3 * (z - G - 0.02))) / 0.0012) ** 2)
        front = (nr[:, 1] > 0.35) & (np.abs(lx) < 0.026) & (z > G + 0.065) & (z < G + 0.25)
        for k in range(8):
            ez = G + 0.075 + k * 0.022
            for e in (-0.014, 0.014):
                d += front * 0.0018 * np.exp(-(((lx - e) / 0.0028) ** 2 + ((z - ez) / 0.0028) ** 2))
            u = (z - ez) / 0.022
            for sg in (-1, 1):
                line = lx - sg * 0.014 * (1 - 2 * np.clip(u, 0, 1))
                d += front * (u > 0) * (u < 1) * 0.0014 * np.exp(-(line / 0.0018) ** 2)
        d += 0.0035 * np.exp(-((z - (G + 0.262)) / 0.006) ** 2)
        push(boot.data, co, nr, d)
        bm = bmesh.new()
        loft(bm, [((X, y, G + 0.009 + lift(y)), w + 0.003, 0.009, 0.014 if y < -0.01 else 0.008, 3.2) for y, w, dn, up in FOOT], fwd=(0, 0, -1), side=(1, 0, 0))
        so = solid(obj_from_bm("BootSole_" + side, bm, M["sole"]), voxel=0.0016, smooth=3)
        co, nr = arrays(so.data)
        y, lx = co[:, 1], co[:, 0] - X
        under = smoothstep(-nr[:, 2], 0.5, 0.8)
        inner = smoothstep(lx * -s, -0.01, 0.03)   # the inside of the foot, towards the other
        # The arch: the underside lifted off the ground between the heel and the ball of the foot, most on the inside.
        arch = smoothstep(y, -0.03, 0.0) * (1 - smoothstep(y, 0.045, 0.075))
        d = -0.0045 * arch * (0.45 + 0.55 * inner) * under
        # The heel's front edge: a deep groove across.
        d -= 0.0022 * np.exp(-((y + 0.036) / 0.0018) ** 2) * under
        # A groove round the tread, a few millimetres in from the sole's edge.
        half = np.interp(y, [f[0] for f in FOOT], [f[1] + 0.003 for f in FOOT])
        edge = half - np.abs(lx)
        d -= 0.0011 * np.exp(-((edge - 0.0045) / 0.0009) ** 2) * under
        # Tread: chevron lugs under the ball and toes, bars across the heel; none in the arch.
        ball = smoothstep(y, 0.07, 0.085) * smoothstep(edge, 0.006, 0.008)
        heel = (1 - smoothstep(y, -0.042, -0.038)) * smoothstep(edge, 0.006, 0.008)
        chevron = np.sin((y - np.abs(lx) * 0.55) * 2 * np.pi / 0.011) > 0.35
        bars = np.sin(y * 2 * np.pi / 0.009) > 0.4
        d -= 0.0019 * (ball * chevron + heel * bars) * under
        # A line round the sole's side, as moulded soles have.
        side_ = 1 - smoothstep(np.abs(nr[:, 2]), 0.3, 0.6)
        d -= 0.0006 * np.exp(-((co[:, 2] - (G + 0.011 + np.array([lift(v) for v in y]))) / 0.0008) ** 2) * side_
        push(so.data, co, nr, d)
        bm = bmesh.new()
        loft(bm, [((X, -0.012, z), 0.067, 0.069, 0.079, 2.1) for z in (G + 0.225, G + 0.245)])
        st = solid(obj_from_bm("BootStrap_" + side, bm, M["strap"]), voxel=0.0018, smooth=2)
        bk = prim("cube", "BootBuckle_" + side, M["metal"], location=(X + s * 0.069, -0.012, G + 0.235), scale=(0.003, 0.01, 0.008))
        apply_transform(bk)
        caps = [plate("ToeCap_" + side, outline(X, G + 0.054, 0.08, 0.021, 6.0), Y_, 0.128, 0.2, 0.003, 0.006, M["accent"], source="Boot_" + side, self_cut=False, relax=3),
                wrap_cap("HeelCap_" + side, boot, (X, -0.03), 0.06, math.radians(70), G + 0.031, G + 0.07, 0.002, 0.005, M["accent"])]
        for ob, part in ((boot, "rubber"), (so, "rubber"), (st, "strap"), (bk, "metal"), (caps[0], "accent"), (caps[1], "accent")):
            pose_mesh(ob, lambda p, s=s: pose_leg(p, s))
            tag(ob, part, "foot_" + side)


# --- Gloves --------------------------------------------------------------------------------------------------------------------------
# A work glove on a relaxed hand, modelled from the hand out: the palm (wider than thick, its end rounded under the fingers), four
# fingers rooted inside it at the knuckles (as a hand's are: the knuckle is two centimetres back from the web), each tapering, rounded
# at the tip, and curled a little more than the one before it towards the little finger, the thumb from a fleshy base at the heel; the
# joins filleted, a sewn palm patch, moulded pads over the knuckles.
#
# Per finger (index, middle, ring, little): where its knuckle is across the hand (y) and down it (z), its three bones' lengths, its
# thickness at the knuckle, how far it fans out (degrees, about the hand's thickness) and how much each joint is bent (degrees).
FINGERS = [(0.0275, 0.783, (0.038, 0.023, 0.018), 0.0098, 5.0, (14, 28, 14)),
           (0.0092, 0.779, (0.042, 0.026, 0.019), 0.0101, 0.0, (18, 34, 16)),
           (-0.0090, 0.781, (0.039, 0.025, 0.018), 0.0096, -5.0, (22, 40, 18)),
           (-0.0258, 0.789, (0.031, 0.019, 0.016), 0.0085, -11.0, (27, 46, 20))]
# The palm, wrist to knuckles (as long as the middle finger, near enough): height, half its thickness, half its width towards the
# thumb and away from it, how square.
PALM = [(0.890, 0.0175, 0.028, 0.028, 2.0), (0.865, 0.0170, 0.036, 0.034, 2.1), (0.840, 0.0160, 0.041, 0.039, 2.2), (0.815, 0.0152, 0.043, 0.041, 2.25),
        (0.7925, 0.0138, 0.043, 0.040, 2.25), (0.7775, 0.0108, 0.040, 0.036, 2.15), (0.7675, 0.0072, 0.033, 0.028, 2.0)]


def catmull(pts, per=7):
    # A smooth curve through the points (the bones' ends), `per` samples a bone: rounded through every joint, not kinked.
    p = [pts[0] * 2 - pts[1]] + list(pts) + [pts[-1] * 2 - pts[-2]]
    out = []
    for i in range(1, len(p) - 2):
        p0, p1, p2, p3 = p[i - 1], p[i], p[i + 1], p[i + 2]
        for k in range(per):
            t = k / per
            out.append(0.5 * ((2 * p1) + (-p0 + p2) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t * t + (-p0 + 3 * p1 - 3 * p2 + p3) * t ** 3))
    out.append(pts[-1].copy())
    return out


def digit(bm, joints, radii, flat=0.9):
    # A finger (or the thumb) through its joints: thick at each knuckle, thinner between, a rounded tip. radii: at each joint.
    path = catmull(joints)
    lengths = [0.0]
    for a, b in zip(path, path[1:]):
        lengths.append(lengths[-1] + (b - a).length)
    at_joint = [0.0]
    for a, b in zip(joints, joints[1:]):
        at_joint.append(at_joint[-1] + (b - a).length)
    scale = lengths[-1] / at_joint[-1]
    at_joint = [t * scale for t in at_joint]
    specs = []
    for p, t in zip(path, lengths):
        r = float(np.interp(t, at_joint, radii))
        r *= 1.0 + 0.06 * max(math.exp(-((t - j) / 0.005) ** 2) for j in at_joint[1:-1])  # the knuckles
        specs.append((p, r * flat, r, r, 2.0))
    # The tip: a dome, the last bone's way on.
    tip, d = path[-1], (path[-1] - path[-2]).normalized()
    r = specs[-1][2]
    for phi in (30, 55, 75, 88):
        a = math.radians(phi)
        specs.append((tip + d * r * math.sin(a) * 0.85, r * math.cos(a) * flat, r * math.cos(a), r * math.cos(a), 2.0))
    loft(bm, specs)


def ellipsoid(bm, centre, radii, rotation=None):
    m = Matrix.Translation(Vector(centre)) @ (rotation.to_matrix().to_4x4() if rotation else Matrix()) @ Matrix.Diagonal((*radii, 1.0))
    bmesh.ops.create_uvsphere(bm, u_segments=24, v_segments=14, radius=1.0, matrix=m)


def build_gloves(M):
    for s, side in SIDES:
        X = s * 0.207
        inward = Vector((-s, 0, 0))   # the palm faces the leg
        down = Vector((0, 0, -1))
        bm = bmesh.new()
        loft(bm, [((X, 0.002, z), w, df, db, n) for z, w, df, db, n in PALM])
        bends = []   # each finger's middle and end joints, and which way the finger runs there
        digits = []  # every digit's joints, knuckle to tip, the thumb last (the game's grip curls them: game.py)
        for fy, fz, lengths, rad, spread, curls in FINGERS:
            d0 = (Quaternion(Vector((1, 0, 0)), math.radians(spread)) @ down).normalized()
            joints = [Vector((X + s * 0.0025, fy, fz))]   # (to the back a little: the back of the hand runs on into the fingers')
            ang = 0.0
            for L, c in zip(lengths, curls):
                ang += math.radians(c)
                joints.append(joints[-1] + (d0 * math.cos(ang) + inward * math.sin(ang)).normalized() * L)
            digit(bm, joints, [rad, rad * 0.92, rad * 0.86, rad * 0.8])
            bends += [(joints[k], (joints[k + 1] - joints[k - 1]).normalized(), k) for k in (1, 2)]
            digits.append(joints)
        # The thumb as a hand's is: its first bone inside the palm, from the heel of the hand by the wrist down to its knuckle at the palm's
        # edge a third of the way down (the thumb leaves the palm there, not at the wrist: you, 2026-12-06, the thumb way too far back), then
        # out and down beside the index finger and turned in a little towards it, its tip about level with the index finger's knuckle.
        joints = [Vector((X + inward.x * 0.004, 0.016, 0.868)), Vector((X + inward.x * 0.011, 0.036, 0.821))]
        for L, dv in ((0.031, (0.85, 0.12, 0.5)), (0.025, (0.78, -0.08, 0.62))):
            joints.append(joints[-1] + (down * dv[0] + Vector((0, 1, 0)) * dv[1] + inward * dv[2]).normalized() * L)
        digit(bm, joints, [0.011, 0.0118, 0.0106, 0.0093])
        digits.append(joints)
        # Its fleshy base, low and broad: over its first bone and in across the palm's face, mostly inside the palm, so it swells the palm
        # there rather than sitting on it (stood out as a ball of its own, it was a lump). Laid in the palm's plane. Nothing on the other
        # edge: the heel of the hand under the little finger is the palm's own width (an egg there stood out as a second lump).
        along = joints[1] - joints[0]
        along = Vector((0.0, along.y, along.z)).normalized()
        base = Vector((X + inward.x * 0.006, 0.016, (joints[0].z + joints[1].z) * 0.5))
        ellipsoid(bm, tuple(base), (0.0105, 0.02, 0.028), Vector((0, 0, 1)).rotation_difference(along))
        thenar = (base, 0.03)
        gl = solid(obj_from_bm("Glove_" + side, bm, M["glove"]), voxel=0.0009, smooth=6)
        # The gauntlet over the sleeve's end, cinched where the glove goes in, a strap round it, a rolled lip at its top: a piece of its
        # own (in one with the hand, the game's light copy spent its triangles on the cuff and left the fingers square).
        bm = bmesh.new()
        loft(bm, [((X, 0.002, z), w, df, db, 2.0) for z, w, df, db in ((0.858, 0.021, 0.03, 0.03), (0.868, 0.026, 0.035, 0.035), (0.885, 0.034, 0.041, 0.041),
                                                                     (0.91, 0.041, 0.046, 0.046), (0.932, 0.045, 0.049, 0.05), (0.94, 0.047, 0.05, 0.051))])
        ga = solid(obj_from_bm("Gauntlet_" + side, bm, M["glove"]), voxel=0.0011, smooth=4)
        gc, gn = arrays(ga.data)
        gz = gc[:, 2]
        push(ga.data, gc, gn, 0.0022 * ((gz > 0.874) & (gz < 0.886)) + 0.0018 * np.exp(-((gz - 0.938) / 0.003) ** 2) - 0.0009 * np.exp(-((gz - 0.862) / 0.0014) ** 2))
        # The fingers' roots filleted into the palm, as skin is (a plain join leaves a crease all round each).
        co, nr = arrays(gl.data)
        vg = gl.vertex_groups.new(name="Web")
        web = np.exp(-((co[:, 2] - 0.777) / 0.008) ** 2)
        # (And the thumb's mound into the palm round it, the same: a join, not a crease.)
        web = np.maximum(web, 0.8 * np.exp(-(np.linalg.norm(co - np.array(thenar[0]), axis=1) / thenar[1]) ** 2))
        for i in np.nonzero(web > 0.05)[0]:
            vg.add([int(i)], float(web[i]), 'REPLACE')
        sm = gl.modifiers.new("Web", "SMOOTH")
        sm.vertex_group = "Web"
        sm.factor = 0.6
        sm.iterations = 12
        bake_modifiers(gl)
        gl.vertex_groups.clear()
        co, nr = arrays(gl.data)
        x, y, z = co[:, 0], co[:, 1], co[:, 2]
        # A reinforced patch sewn on the palm: raised a little, a stitched seam round its edge.
        facing = smoothstep((nr[:, 0] * -s), 0.3, 0.6)
        patch = facing * smoothstep(z, 0.792, 0.802) * (1 - smoothstep(z, 0.866, 0.874)) * (1 - smoothstep(np.abs(y - 0.004), 0.036, 0.042))
        d = 0.0005 * patch - 0.00045 * np.exp(-((patch - 0.5) / 0.14) ** 2) * facing
        # Creases across the back of each finger where it bends, the glove bunched there: soft, uneven and wavering, as material folds
        # (even rings read as a machine's joints) -- a few over the middle joint, one over the end joint.
        back = smoothstep(nr[:, 0] * s, 0.2, 0.5)
        rng = np.random.default_rng(7 if s < 0 else 11)
        for j, t, k in bends:
            rel = co - np.array(j)
            along = rel @ np.array(t)
            side_ = rel - np.outer(along, t)
            near = np.exp(-(np.linalg.norm(side_, axis=1) / 0.011) ** 4)
            lateral = side_ @ np.array(Vector((0, 1, 0)).cross(Vector(t)).normalized().cross(Vector(t)))
            for off in ((-0.0026, 0.0003, 0.0024) if k == 1 else (0.0004,)):
                wave = off + rng.uniform(-0.0004, 0.0004) + 0.0005 * np.sin(lateral * rng.uniform(250, 420) + rng.uniform(0, 6.3))
                d -= rng.uniform(0.00012, 0.00028) * back * near * np.exp(-((along - wave) / 0.0009) ** 2)
        push(gl.data, co, nr, d)
        # A moulded bar over the knuckles (as on a work glove): low, along the knuckles' line, its ends rounded.
        bm = bmesh.new()
        line = [(FINGERS[0][0] + 0.006, FINGERS[0][1])] + [(f[0], f[1]) for f in FINGERS] + [(FINGERS[-1][0] - 0.006, FINGERS[-1][1] + 0.002)]
        ys = np.linspace(line[0][0], line[-1][0], 15)
        zs = np.interp(-ys, [-p[0] for p in line], [p[1] for p in line])
        loft(bm, [((X + s * (0.0123 - 0.004 * ((yy - 0.001) / 0.036) ** 2), yy, zz + 0.003), 0.0026, 0.0075, 0.0075, 2.6) for yy, zz in zip(ys, zs)],
             fwd=(0, 0, 1), side=(1, 0, 0))
        kn = solid(obj_from_bm("KnuckleGuard_" + side, bm, M["hard_dark"]), voxel=0.0007, smooth=4)
        bk = prim("cube", "GauntletBuckle_" + side, M["metal"], location=(X + s * 0.033, 0.0, 0.88), scale=(0.003, 0.009, 0.008))
        apply_transform(bk)
        for ob, part in ((gl, "glove"), (ga, "glove"), (kn, "hard"), (bk, "metal")):
            pose_mesh(ob, lambda p, s=s: pose_arm(p, s))
            tag(ob, part, "hand_" + side)
        # (Where the digits are, as modelled with the arm hanging: on the glove, for its grip.)
        gl["suit_digits"] = [c for joints in digits for j in joints for c in j]
        gl["suit_side"] = s


# --- The helmet --------------------------------------------------------------------------------------------------------------------
HELMET_RINGS = [(1.495, 0.118, 0.12, 0.122), (1.53, 0.13, 0.14, 0.13), (1.58, 0.137, 0.152, 0.134), (1.63, 0.141, 0.158, 0.136), (1.68, 0.142, 0.16, 0.136),
                (1.73, 0.137, 0.155, 0.131), (1.775, 0.122, 0.139, 0.118), (1.81, 0.097, 0.11, 0.094), (1.836, 0.062, 0.07, 0.06), (1.849, 0.022, 0.024, 0.022)]
VISOR = [(-0.108, 1.748), (0, 1.758), (0.108, 1.748), (0.122, 1.70), (0.12, 1.64), (0.062, 1.592), (0, 1.572), (-0.062, 1.592), (-0.12, 1.64), (-0.122, 1.70)]


def helmet_cage(name):
    old_n = globals()["N"]
    globals()["N"] = 24
    bm = bmesh.new()
    loft(bm, [((0, 0.006, z), w, f, b, 2.5) for z, w, f, b in HELMET_RINGS])
    globals()["N"] = old_n
    for v in bm.verts:   # the back coming down over the nape
        if v.co.y < 0 and v.co.z < 1.56:
            v.co.z -= 0.022 * min(1.0, -v.co.y / 0.12) * (1.56 - v.co.z) / 0.065
    return subdivided(obj_from_bm(name, bm), 3)


def helmet_base(M, jaw="HelmetJaw", name="HelmetBase"):
    # The helmet's foot closed underneath: a rubber neck seal from just inside the band round its foot in to the gaiter -- from under
    # the chin there was nothing there but the band's and the shell's edges cut through each other, ragged black holes up into the
    # helmet (you, 2026-12-07: make under the helmet and the neck look better). Its underside a little under the band's foot and the
    # shell's, so neither shows through it.
    jb = bvh_of(jaw)
    z0, z1, inner, n = 1.4835, 1.4895, 0.093, 72
    bm = bmesh.new()
    # (How far out the band's outer face is at each angle: the furthest of it at the seal's two heights -- its foot is not level, and
    # cast at one height alone, where it rose over that height the cast went in under it to something further in. Only casts that hit
    # count: one that passes under the band's foot hits nothing, and taken as where it started, 0.4 m out, the seal stood out past the
    # shoulders as a great flat disc.)
    reach = []
    for k in range(n):
        a = 2 * math.pi * k / n
        way = Vector((math.cos(a), math.sin(a), 0.0))
        far = 0.0
        for z in (z0, z1):
            start = Vector((way.x * 0.4, 0.004 + way.y * 0.4, z))
            d = (Vector((0.0, 0.004, z)) - start).normalized()
            hit = jb.ray_cast(start - d * 0.5, d)[0]
            if hit is not None:
                far = max(far, Vector((hit.x, hit.y - 0.004, 0.0)).length)
        reach.append(max(far - 0.003, inner + 0.02))
    rings = []
    for z in (z0, z1):
        outer_ring, inner_ring = [], []
        for k in range(n):
            a = 2 * math.pi * k / n
            way = Vector((math.cos(a), math.sin(a), 0.0))
            outer_ring.append(bm.verts.new((way.x * reach[k], 0.004 + way.y * reach[k], z)))
            inner_ring.append(bm.verts.new((way.x * inner, 0.004 + way.y * inner, z)))
        rings.append((outer_ring, inner_ring))
    (ob_, ib_), (ot_, it_) = rings
    for k in range(n):
        j = (k + 1) % n
        bm.faces.new((ot_[k], ot_[j], it_[j], it_[k]))    # its top, up inside the helmet
        bm.faces.new((ob_[k], ib_[k], ib_[j], ob_[j]))    # its underside, seen from below
        bm.faces.new((ob_[k], ob_[j], ot_[j], ot_[k]))    # its outer edge, inside the band
        bm.faces.new((ib_[k], it_[k], it_[j], ib_[j]))    # its inner edge, round the gaiter
    bm.normal_update()
    base = obj_from_bm(name, bm, M["rubber"])
    tag(base, "rubber", "head")
    return base


def build_helmet(M):
    cage = helmet_cage("HelmetCage")
    cage.hide_viewport = True
    cage.hide_render = True
    shell = helmet_cage("Helmet")
    shell.data.materials.append(M["hard"])
    hole = cutter_prism("Cutter_Visor", chaikin([Vector((x, 0, z)) for x, z in VISOR]), Y_, 0.03, 0.3)
    bo = shell.modifiers.new("Hole", "BOOLEAN")
    bo.operation = 'DIFFERENCE'
    bo.solver = 'EXACT'
    bo.object = hole
    bo.use_hole_tolerant = True
    bake_modifiers(shell)
    gl = prim("uv_sphere", "Visor", M["visor"], location=(0, 0.004, 1.668), scale=(0.134, 0.151, 0.136), segments=96, ring_count=48)
    apply_transform(gl)
    gc = cutter_prism("Cutter_VisorGlass", chaikin([Vector((x * 1.02, 0, 1.668 + (z - 1.668) * 1.02)) for x, z in VISOR]), Y_, 0.0, 0.3)
    bo = gl.modifiers.new("Cut", "BOOLEAN")
    bo.operation = 'INTERSECT'
    bo.solver = 'EXACT'
    bo.object = gc
    bo.use_hole_tolerant = True
    bake_modifiers(gl)
    # The brow, ending in points before the ears (it stood out past them, square-ended), just clear above the visor's gasket (laid
    # across it, the gasket came through it -- you, 2026-12-07: the top of the visor).
    top = [(-0.124, 1.748), (-0.105, 1.772), (-0.05, 1.784), (0, 1.787), (0.05, 1.784), (0.105, 1.772), (0.124, 1.748)]
    bot = [(0.118, 1.745), (0.10, 1.757), (0.05, 1.7665), (0, 1.768), (-0.05, 1.7665), (-0.10, 1.757), (-0.118, 1.745)]
    brow = plate("HelmetBrow", [Vector((x, 0, z)) for x, z in top + bot], Y_, 0.0, 0.3, 0.002, 0.009, M["hard_dark"], source="HelmetCage", bevel=0.0022)
    # The band round the helmet's foot, in one piece (you, 2026-12-01: everything should connect -- a jaw guard and a separate neck guard
    # met under the ear in a lump): high at the chin, sweeping back under the ears and round the nape.
    cb0 = bvh_of("HelmetCage")
    # A rubber gasket round the visor, over the edge of the opening (the cut edge showed, ragged, between the glass and the band).
    gpts = chaikin([Vector((x, 0, z)) for x, z in VISOR])
    # (Laid straight back onto the shell along the outline: cast at the helmet's middle, it came out a small loop on the glass.)
    guide = [Vector((p.x, 0.4, p.z)) for p in gpts]
    guide.append(guide[0])
    gasket = strap("VisorGasket", cb0, guide, lambda p: Vector((p.x, 0.0, p.z)), 0.017, 0.0035, 0.0008, M["rubber"], samples=160)
    tag(gasket, "rubber", "head")

    def band_top(a):
        # Its top edge by where round the helmet: high at the chin (+y), sweeping down under the ears, level round the nape.
        y = math.sin(a)
        return float(np.interp(y, [-1.0, -0.25, 0.1, 0.55, 0.85, 1.0], [1.598, 1.602, 1.62, 1.618, 1.585, 1.565]))

    jaw = band_around("HelmetJaw", cb0, (0.0, 0.006), 1.487, band_top, 0.003, 0.011, M["hard_dark"])
    # The stripe laid over the crown as a strap: cut, it frayed where the shell's rings meet at the top.
    cb = bvh_of("HelmetCage")
    stripe = strap("HelmetStripe", cb, [(0, 0.12, 1.79), (0, 0.06, 1.835), (0, 0.0, 1.85), (0, -0.06, 1.835), (0, -0.11, 1.79)], lambda p: Vector((0, 0.006, 1.66)),
                   0.022, 0.0025, 0.0008, M["accent"], samples=50)
    # The back (you, 2026-12-01: did not like it): a neck guard wrapping the nape from ear to ear (with the jaw guard, a band right round the helmet's
    # foot), a recessed vent high on the back, and the port the pack's air comes into on the neck guard.
    # (The shell tucked in a little under the guard: its surface showed through the guard's thin top edge.)
    co, nr = arrays(shell.data)
    band_top = np.interp(co[:, 1], [-0.2, -0.05, 0.02, 0.11, 0.2], [1.598, 1.603, 1.622, 1.617, 1.56])
    under = (co[:, 2] < band_top - 0.003)
    push(shell.data, co, nr, -0.004 * under)
    vent = plate("HelmetVent", outline(0, 1.675, 0.036, 0.022, 5.0), -Y_, 0.0, 0.3, 0.0012, 0.004, M["hard_dark"], source="HelmetCage", bevel=0.0008)
    tag(vent, "hard", "head")
    # Its slots cut into it (each a thin box through its face, taken away).
    vb = bvh_of("HelmetVent")
    for k in range(4):
        vz = 1.664 + k * 0.0075
        vp, vn = onto(vb, (0, -0.4, vz), (0, 0, vz))
        cut = prim("cube", "Cutter_VentSlot%d" % k, M["metal"], location=vp, scale=(0.024, 0.0025, 0.0014))
        cut.rotation_euler = vn.to_track_quat("Y", "Z").to_euler()
        apply_transform(cut)
        cut.hide_viewport = True
        cut.hide_render = True
        bo = vent.modifiers.new("Slot%d" % k, "BOOLEAN")
        bo.operation = 'DIFFERENCE'
        bo.solver = 'EXACT'
        bo.object = cut
    bake_modifiers(vent)
    rb = bvh_of("HelmetJaw")
    hp, hn = onto(rb, (0, -0.4, 1.548), (0, 0, 1.548))
    bm = bmesh.new()
    loft(bm, [(hp + hn * o, r, r, r, 2.0) for o, r in ((-0.004, 0.02), (0.008, 0.021), (0.02, 0.019), (0.024, 0.015))], fwd=(0, 0, 1))
    port = solid(obj_from_bm("HelmetPort", bm, M["metal"]), voxel=0.001, smooth=2)
    ears = []
    for s, side in SIDES:
        bm = bmesh.new()
        loft(bm, [((s * xx, -0.012, 1.655), r, r, r, 2.0) for xx, r in ((0.126, 0.046), (0.14, 0.047), (0.154, 0.043), (0.158, 0.036))], fwd=(0, 0, 1), side=(0, 1, 0))
        ear = solid(obj_from_bm("EarModule_" + side, bm, M["hard_dark"]), voxel=0.0012, smooth=3)
        co, nr = arrays(ear.data)
        rr = np.sqrt((co[:, 1] + 0.012) ** 2 + (co[:, 2] - 1.655) ** 2)
        o_ = (nr[:, 0] * s) > 0.7
        push(ear.data, co, nr, o_ * (-0.0015 * np.exp(-((rr - 0.025) / 0.0015) ** 2) - 0.001 * (np.sin(rr * 2 * np.pi / 0.006) > 0) * (rr < 0.018)))
        dvec = Vector((s * 0.45, 0.85, -0.3)).normalized()
        base = Vector((s * 0.062, 0.15, 1.554))
        bm = bmesh.new()
        loft(bm, [(base + dvec * o, r, r, r, 2.0) for o, r in ((0.0, 0.021), (0.012, 0.024), (0.026, 0.024), (0.03, 0.02))], fwd=(0, 0, 1), side=(1, 0, 0))
        fl = solid(obj_from_bm("ChinFilter_" + side, bm, M["hard_dark"]), voxel=0.001, smooth=2)
        co, nr = arrays(fl.data)
        tip = (nr @ np.array(dvec)) > 0.7
        rel = co - np.array(base + dvec * 0.03)
        rr = np.linalg.norm(rel - np.outer(rel @ np.array(dvec), np.array(dvec)), axis=1)
        push(fl.data, co, nr, tip * (-0.0012 * (np.sin(rr * 2 * np.pi / 0.005) > 0)))
        ears += [ear, fl]
    # The neck: a ribbed rubber gaiter from the collar up into the helmet's ring, so the helmet can turn and nod with the head (the
    # game's neck and head bones follow the aim) with the seal bending between -- its foot on the chest, its top on the head.
    bm = bmesh.new()
    loft(bm, [((0, 0.004, z), r_, r_ * 1.04, r_ * 1.06, 2.0) for z, r_ in ((1.455, 0.092), (1.47, 0.09), (1.5, 0.086), (1.53, 0.082), (1.55, 0.08))])
    gaiter = solid(obj_from_bm("NeckGaiter", bm, M["rubber"]), voxel=0.0015, smooth=3)
    co, nr = arrays(gaiter.data)
    push(gaiter.data, co, nr, 0.0022 * (0.5 + 0.5 * np.sin((co[:, 2] - 1.455) * 2 * np.pi / 0.012)) * _smooth(1.458, 1.468, co[:, 2]))
    tag(gaiter, "rubber")
    gaiter["suit_weights"] = "neck"
    ring = prim("torus", "NeckRing", M["metal"], location=(0, 0.004, 1.505), scale=(1, 1.06, 0.8), major_radius=0.113, minor_radius=0.014, major_segments=64, minor_segments=16)
    apply_transform(ring)
    helmet_base(M)
    for ob, part in ((shell, "hard"), (gl, "visor"), (brow, "hard"), (jaw, "hard"), (stripe, "accent"), (port, "metal"), (ring, "metal")):
        tag(ob, part, "head")
    for ob in ears:
        tag(ob, "hard", "head")
    # The pack's air, up into the port.
    p0 = Vector((0, -0.18, 1.452))
    tag(hose("AirHose", [p0, p0 + Vector((0, -0.02, 0.04)), hp + hn * 0.06 + Vector((0, 0, -0.01)), hp + hn * 0.022], 0.012, M["hose"]), "rubber")


# --- Lamps ----------------------------------------------------------------------------------------------------------------------------
def lamp(name, side_x, y, z, radius, length, M):
    s = 1 if side_x > 0 else -1
    bm = bmesh.new()
    loft(bm, [((side_x, y + yy, z), r, r, r, 2.0) for yy, r in ((-length * 0.6, radius * 0.8), (-length * 0.3, radius * 0.9), (length * 0.3, radius), (length * 0.4, radius * 1.05))], fwd=(0, 0, 1), side=(1, 0, 0))
    loft(bm, [((x_, y - length * 0.2, z), 0.009, 0.011, 0.011, 3.0) for x_ in (side_x - s * 0.026, side_x)], fwd=(0, 1, 0), side=(0, 1, 0))
    body = solid(obj_from_bm(name, bm, M["hard_dark"]), voxel=0.0012, smooth=3)
    lens = prim("cylinder", name + "Lens", M["lens"], location=(side_x, y + length * 0.41, z), rotation=(math.pi / 2, 0, 0), radius=radius * 0.85, depth=0.004, vertices=32)
    apply_transform(lens)
    return body, lens


# --- Upgrades -----------------------------------------------------------------------------------------------------------------------
def build_upgrades(M):
    made = []

    def up(ob, part, upgrade, tier, bone=None, tier_max=None):
        tag(ob, part, bone, upgrade, tier, tier_max)
        made.append(ob.name)
        return ob

    # Lamp head: issued (0) and 1 a small lamp on the right temple, 2 a larger one in its place, 3 a second on the left.
    for name, lo, hi_, (r, L) in (("LampHead1", 0, 1, (0.017, 0.07)), ("LampHead2", 2, None, (0.022, 0.085))):
        b, l = lamp(name, 0.153, 0.03, 1.722, r, L, M)
        up(b, "hard", "lamp_head", lo, "head", hi_)
        up(l, "lens", "lamp_head", lo, "head", hi_)
    b, l = lamp("LampHead3_L", -0.153, 0.03, 1.722, 0.022, 0.085, M)
    up(b, "hard", "lamp_head", 3, "head")
    up(l, "lens", "lamp_head", 3, "head")
    # Lamp cell: 2 a cell canister on the pack's left, 3 another on its right.
    for tier, s in ((2, -1), (3, 1)):
        bm = bmesh.new()
        loft(bm, [((s * 0.165, -0.19, z), 0.022, 0.022, 0.022, 2.6) for z in (1.16, 1.18, 1.32, 1.34)])
        up(solid(obj_from_bm("LampCell%d" % tier, bm, M["hard_dark"]), voxel=0.0014, smooth=3), "hard", "lamp_cell", tier, "spine")
        band = prim("torus", "LampCellBand%d" % tier, M["accent"], location=(s * 0.165, -0.19, 1.3), major_radius=0.024, minor_radius=0.004, major_segments=32, minor_segments=8)
        apply_transform(band)
        up(band, "accent", "lamp_cell", tier, "spine")
    # Plating: 1 shin guards and forearm guards, 2 pauldrons and upper-arm plates, 3 armour over the chest and the thighs.
    for s, side in SIDES:
        kx = s * 0.099
        for i, zc in enumerate((0.425, 0.376, 0.327)):
            up(plate("ShinGuard_%s%d" % (side, i), outline(kx, zc, 0.046, 0.02, 4.0), Y_, 0.0, 0.3, 0.003, 0.008, M["hard"], post=posed_leg(s)), "hard", "plating", 1, "lower_leg_" + side)
        up(plate("ForearmGuard_" + side, outline(0, 1.015, 0.04, 0.062, 4.0, u=Y_, v=Z_), Vector((s, 0, 0)), 0.205, 0.2, 0.004, 0.009, M["hard"], post=posed_arm(s)),
           "hard", "plating", 1, "lower_arm_" + side)
        pa = prim("uv_sphere", "Cutter_Pauldron_" + side, M["hard"], location=(s * 0.205, 0, 1.452), scale=(0.1, 0.112, 0.096), segments=48, ring_count=24)
        apply_transform(pa)
        pose_mesh(pa, lambda p, s=s: pose_arm(p, s, 0.6))
        pa.hide_viewport = True
        pa.hide_render = True
        up(plate_cut("Pauldron_" + side, pa, 0.02, 0.012, M["hard"], "SuitSmooth", bevel=0.003, self_cut=False, relax=14), "hard", "plating", 2)
        up(plate("UpperArmPlate_" + side, outline(0, 1.3, 0.052, 0.045, 4.0, u=Y_, v=Z_), Vector((s, 0, 0)), 0.2, 0.2, 0.009, 0.008, M["accent"], post=posed_arm(s)),
           "accent", "plating", 2, "upper_arm_" + side)
        d = Vector((s * 0.75, 0.66, 0)).normalized()
        u = Z_.cross(d).normalized()
        up(plate("ThighArmour_" + side, outline(0, 0, 0.06, 0.085, 4.0, u=u, v=Z_, centre=Vector((kx, 0, 0.72))), d, 0.0, 0.3, 0.026, 0.008, M["hard"], post=posed_leg(s)),
           "hard", "plating", 3, "upper_leg_" + side)
        up(plate("RibArmour_" + side, outline(0, 1.23, 0.05, 0.075, 4.0, u=Y_, v=Z_), Vector((s, 0, 0)), 0.1, 0.2, 0.006, 0.01, M["hard"]), "hard", "plating", 3, "spine")
    # Insulation: quilted thermal panels -- 1 over the torso's sides and back, 2 the upper arms, 3 the thighs at the back.
    def quilt(ob):
        co, nr = arrays(ob.data)
        q = np.abs(np.sin((co[:, 0] + co[:, 1]) * 2 * np.pi / 0.03) * np.sin(co[:, 2] * 2 * np.pi / 0.03))
        push(ob.data, co, nr, 0.0018 * q)
        return ob
    for s, side in SIDES:
        up(quilt(plate("InsulationSide_" + side, outline(0, 1.16, 0.06, 0.14, 4.0, u=Y_, v=Z_), Vector((s, 0, 0)), 0.1, 0.2, 0.003, 0.008, M["pad"])), "pad", "insulation", 1)
        up(quilt(plate("InsulationArm_" + side, chaikin([Vector((0, -0.09, 1.2)), Vector((0, 0.09, 1.2)), Vector((0, 0.09, 1.36)), Vector((0, -0.09, 1.36))], 3),
                       Vector((s, 0, 0)), 0.1, 0.4, 0.004, 0.008, M["pad"], post=posed_arm(s))), "pad", "insulation", 2, "upper_arm_" + side)
        up(quilt(plate("InsulationThigh_" + side, outline(s * 0.099, 0.72, 0.07, 0.11, 4.0), -Y_, 0.0, 0.3, 0.004, 0.008, M["pad"], post=posed_leg(s))), "pad", "insulation", 3, "upper_leg_" + side)
    up(quilt(plate("InsulationBack", outline(0, 1.12, 0.14, 0.06, 4.0), -Y_, 0.03, 0.4, 0.003, 0.008, M["pad"])), "pad", "insulation", 1, "spine")
    # Seals: 1 locking rings at the wrists, 2 at the boots, 3 a sealed collar and a rebreather on the chest.
    for s, side in SIDES:
        rw = prim("torus", "SealWrist_" + side, M["metal"], location=(s * 0.207, 0, 0.93), major_radius=0.061, minor_radius=0.006, major_segments=48, minor_segments=10)
        apply_transform(rw)
        pose_mesh(rw, lambda p, s=s: pose_arm(p, s))
        up(rw, "metal", "seals", 1, "hand_" + side)
        ra = prim("torus", "SealAnkle_" + side, M["metal"], location=(s * 0.099, -0.012, G + 0.27), scale=(1.0, 1.08, 1.0), major_radius=0.068, minor_radius=0.006, major_segments=48, minor_segments=10)
        apply_transform(ra)
        pose_mesh(ra, lambda p, s=s: pose_leg(p, s))
        up(ra, "metal", "seals", 2, "foot_" + side)
    col = prim("torus", "SealCollar", M["metal"], location=(0, 0.004, 1.488), scale=(1.15, 1.2, 1.0), major_radius=0.118, minor_radius=0.012, major_segments=64, minor_segments=12)
    apply_transform(col)
    up(col, "metal", "seals", 3, "chest")
    bm = bmesh.new()
    loft(bm, [((0.1, 0.165, z), 0.03, 0.022, 0.02, 3.5) for z in (1.17, 1.19, 1.25, 1.27)])
    up(solid(obj_from_bm("Rebreather", bm, M["hard_dark"]), voxel=0.0014, smooth=3), "hard", "seals", 3, "spine")
    return made


def build_gear(M):
    build_plates(M)
    build_harness(M)
    build_pack(M)
    build_boots(M)
    build_gloves(M)
    build_helmet(M)
    return build_upgrades(M)
