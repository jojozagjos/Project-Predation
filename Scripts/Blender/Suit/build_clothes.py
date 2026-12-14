# The work clothes: what is worn aboard before the suit goes on (Phase 9). A coverall tucked into work boots, gloves, a belt, knee pads;
# bare-headed, and all of it white (you, 2026-12-14). Run after build_options.py, in the same namespace.


def worn(ob, part, bone=None, like=None, stiff=0.0):
    tag(ob, part, bone)
    ob["suit_to_atlas"] = CLOTHES
    if like:
        ob["suit_like"] = like
        ob["suit_stiff"] = stiff
    return ob


def coverall(M, cover):
    # By the suit's own way of making its cloth (build_volume, detail), its folds with it: the suit's own size but at the waist (a
    # tenth and more slimmer everywhere, it was "way too skinny": you, 2026-12-14). (They make it under the suit's own
    # names: the suit's put aside while they do.)
    kept = {n: bpy.data.objects[n] for n in ("SuitSmooth", "SuitHigh")}
    for n, ob in kept.items():
        ob.name = n + "Kept"
    was = {k: globals()[k] for k in ("TORSO", "ARM", "LEG")}
    # (Wide but no deeper at the top, its shoulders sloping up into the collar: deep there, its front stood up into your own view. And the
    # sleeves' tops lower and closer, not the suit's padded ones.)
    trunk = ((z, (w, f, b), n, (0.95, 0.95) if z < 1.2 else (1.02, 1.02) if z < 1.39 else (1.06, 0.92) if z < 1.42 else (1.16, 0.88)) for z, w, f, b, n in was["TORSO"] if z < 1.5)
    globals()["TORSO"] = [(z, w * kw, f * kd, b * kd, n) for z, (w, f, b), n, (kw, kd) in trunk]
    top = [(0.028, 0.8), (0.026, 0.84), (0.014, 0.9), (0.0, 0.95)]
    globals()["ARM"] = [((c[0] - dz * 0.4, c[1], c[2] - dz), a * n, b * n, d * n, k) for (c, a, b, d, k), (dz, n) in zip(was["ARM"], top + [(0.0, 0.98)] * 9)]
    globals()["LEG"] = [(c, a * 0.97, b * 0.97, d * 0.97, k) for c, a, b, d, k in was["LEG"]]
    cloth = build_volume(M)
    detail(cloth)
    globals().update(was)
    bpy.data.objects.remove(bpy.data.objects["SuitSmooth"], do_unlink=True)
    cloth.name = "WorkCloth"
    cloth.data.name = "WorkCloth"
    for n, ob in kept.items():
        ob.name = n
    # Two chest pockets and their flaps, and the yoke's seam across the back.
    co, nr = arrays(cloth.data)
    r = to_rest(co)
    x, y, z = r[:, 0], r[:, 1], r[:, 2]
    trunk = (np.abs(co[:, 0]) < 0.2) & (z > 1.0)
    d = np.zeros(len(co), np.float32)
    for s in (-1, 1):
        across = smoothstep(x * s, 0.03, 0.033) * (1 - smoothstep(x * s, 0.112, 0.115))
        d += trunk * (y > 0.03) * across * smoothstep(z, 1.235, 1.238) * (1 - smoothstep(z, 1.332, 1.335)) * 0.0022
        d += trunk * (y > 0.03) * across * smoothstep(z, 1.305, 1.307) * (1 - smoothstep(z, 1.336, 1.338)) * 0.0022
    d -= 0.0014 * trunk * (y < -0.03) * np.exp(-((z - 1.38) / 0.0018) ** 2)
    push(cloth.data, co, nr, d)
    cloth.data.materials.clear()
    cloth.data.materials.append(cover)
    return worn(cloth, "cloth")


def work_belt(M):
    bvh = bvh_masked("WorkCloth", lambda x, y, z: abs(x) < 0.26)
    ring = [(0.2 * math.cos(a), 0.16 * math.sin(a), 1.075) for a in np.linspace(math.pi / 2 + 0.05, math.pi / 2 + 2 * math.pi - 0.05, 48)]
    worn(strap("WorkBelt", bvh, ring, lambda p: Vector((0, 0, p.z)), 0.042, 0.005, 0.002, M["work_trim"], samples=110), "strap", "pelvis", like="LP_WorkCloth")
    hp, hn = onto(bvh, (0, 0.3, 1.075), (0, 0, 1.075))
    bk = prim("cube", "WorkBuckle", M["metal"], location=hp + Vector((0, 0.009, 0)), scale=(0.026, 0.005, 0.019))
    apply_transform(bk)
    worn(bk, "metal", "pelvis", like="LP_WorkCloth", stiff=1.0)
    for i, a in enumerate((20, 160, 235)):
        way = Vector((math.cos(math.radians(a)), math.sin(math.radians(a)), 0))
        hp, hn = onto(bvh, (way.x * 0.35, way.y * 0.35, 1.065), (0, 0, 1.065))
        out = Vector((hn.x, hn.y, 0)).normalized()
        c = hp + out * 0.024
        bm = bmesh.new()
        loft(bm, [(c + Vector((0, 0, zz)), 0.03 * k, 0.019 * k, 0.019 * k, 3.2) for zz, k in ((-0.05, 0.86), (-0.042, 0.97), (0.024, 1.0), (0.03, 0.95))], fwd=tuple(out), side=tuple(Z_.cross(out)))
        worn(solid(obj_from_bm("WorkPouch_%d" % i, bm, M["work_trim"]), voxel=0.0017, smooth=3), "pad", "pelvis", like="LP_WorkCloth", stiff=1.0)


def work_limbs(M, cover):
    for s, sd in SIDES:
        pad = plate("WorkKnee_" + sd, outline(s * 0.099, 0.505, 0.05, 0.07, 2.8), Y_, 0.0, 0.3, 0.001, 0.011, M["work_hard"], post=posed_leg(s), source="WorkCloth", bevel=0.003)
        worn(pad, "hard", "lower_leg_" + sd, like="LP_WorkCloth", stiff=0.6)
        # The boots and the gloves are the suit's own, plain.
        for n, src, mat in (("WorkBoot_", "Boot_", "work_boot"), ("WorkSole_", "BootSole_", "sole"), ("WorkGlove_", "Glove_", "work_glove")):
            from_ = bpy.data.objects[src + sd]
            ob = bpy.data.objects.new(n + sd, from_.data.copy())
            COLL.objects.link(ob)
            for k in ("suit_digits", "suit_side"):
                if k in from_:
                    ob[k] = from_[k]
            ob.data.materials.clear()
            ob.data.materials.append(M[mat])
            worn(ob, "rubber", None, like=("LP_Glove_" if "Glove" in n else "LP_Boot_") + sd)
        # Bands in the trim, to be seen by: round the upper arm and the shin.
        for n, x, z, pose, bone in (("WorkBandArm_", 0.207, 1.29, pose_arm, "upper_arm_"), ("WorkBandLeg_", 0.099, 0.36, pose_leg, "lower_leg_")):
            round_ = [pose((s * x + 0.13 * math.cos(a), 0.13 * math.sin(a), z), s) for a in np.linspace(-math.pi / 2, 1.5 * math.pi, 40)]
            middle = pose((s * x, 0, z), s)
            cloth = bvh_masked("WorkCloth", lambda *p, m=middle: (Vector(p) - m).length < 0.11)
            worn(strap(n + sd, cloth, round_, lambda p, m=middle: m, 0.03, 0.0015, 0.0006, M["accent"], samples=56), "accent", bone + sd, like="LP_WorkCloth")
        # The sleeve's cuff, gathered over the glove's top.
        bm = bmesh.new()
        loft(bm, [((s * 0.207, 0.002, zz), w, dd, dd, 2.0) for zz, w, dd in ((0.872, 0.0245, 0.0345), (0.878, 0.0305, 0.038), (0.9, 0.0385, 0.0425), (0.922, 0.0435, 0.0465), (0.945, 0.0455, 0.048))])
        cuff = solid(obj_from_bm("WorkCuff_" + sd, bm, cover), voxel=0.0012, smooth=3)
        pose_mesh(cuff, lambda p, s=s: pose_arm(p, s))
        worn(cuff, "cloth", "hand_" + sd, like="LP_Gauntlet_" + sd)


def work_collar(M, cover):
    # The collar, up round the neck.
    bm = bmesh.new()
    loft(bm, [((0, -0.004, z), w, f, b, 2.1) for z, w, f, b in ((1.43, 0.112, 0.095, 0.1), (1.455, 0.1, 0.09, 0.094), (1.485, 0.092, 0.087, 0.088), (1.512, 0.089, 0.085, 0.086))])
    worn(solid(obj_from_bm("WorkCollar", bm, cover), voxel=0.0018, smooth=4), "cloth")["suit_weights"] = "neck"


def work_head(M):
    # The head: plain, a person's shape and size (a hood, goggles and a mask read as a head too small for the body, "like a bean more then a
    # human": you, 2026-12-13). One smooth surface from a field: how far each point is from each of these, blended into one another.
    import openvdb
    h = 0.0016
    lo = np.array([-0.104, -0.13, 1.43])
    n = np.ceil((np.array([0.104, 0.15, 1.84]) - lo) / h).astype(int)
    X, Y, Z = np.meshgrid(*[(lo[i] + h * np.arange(n[i])).astype(np.float32) for i in range(3)], indexing="ij")

    def ball(c, r):
        p = [(X - c[0]) / r[0], (Y - c[1]) / r[1], (Z - c[2]) / r[2]]
        k0 = np.sqrt(sum(v * v for v in p)) + 1e-6
        k1 = np.sqrt(sum((v / q) ** 2 for v, q in zip(p, r))) + 1e-6
        return k0 * (k0 - 1) / k1

    def rod(a, b, ra, rb):
        a, b = np.array(a), np.array(b)
        d = b - a
        u = np.clip(((X - a[0]) * d[0] + (Y - a[1]) * d[1] + (Z - a[2]) * d[2]) / d.dot(d), 0, 1)
        return np.sqrt((X - a[0] - d[0] * u) ** 2 + (Y - a[1] - d[1] * u) ** 2 + (Z - a[2] - d[2] * u) ** 2) - (ra + (rb - ra) * u)

    def join(a, b, k):
        u = np.clip(0.5 + 0.5 * (b - a) / k, 0, 1)
        return b + (a - b) * u - k * u * (1 - u)

    def cut(a, b, k):
        return -join(-a, b, k)

    f = ball((0, -0.014, 1.722), (0.0775, 0.099, 0.09))                              # the skull
    f = join(f, ball((0, 0.03, 1.735), (0.064, 0.064, 0.06)), 0.03)                   # the forehead
    f = join(f, ball((0, 0.034, 1.66), (0.06, 0.058, 0.075)), 0.03)                   # the face
    for s in (-1, 1):
        f = join(f, rod((s * 0.053, 0.0, 1.638), (s * 0.02, 0.07, 1.593), 0.0175, 0.016), 0.028)   # the jaw
        f = join(f, ball((s * 0.044, 0.056, 1.672), (0.021, 0.024, 0.015)), 0.022)                 # a cheekbone
        f = join(f, rod((s * 0.012, 0.083, 1.7145), (s * 0.044, 0.07, 1.7125), 0.0085, 0.007), 0.016)  # the brow
    f = join(f, ball((0, 0.078, 1.59), (0.02, 0.017, 0.015)), 0.02)                   # the chin
    f = join(f, rod((0, -0.026, 1.43), (0, -0.016, 1.64), 0.0585, 0.054), 0.026)      # the neck
    for s in (-1, 1):
        f = join(f, rod((s * 0.02, 0.022, 1.46), (s * 0.05, -0.022, 1.61), 0.009, 0.01), 0.032)  # (the muscle down each side of it)
        f = cut(f, ball((s * 0.0315, 0.103, 1.694), (0.019, 0.0185, 0.0125)), 0.014)               # a socket
        f = join(f, ball((s * 0.031, 0.0715, 1.693), (0.0145, 0.0155, 0.0125)), 0.004)             # the eye in it, its lids shut
        f = cut(f, rod((s * 0.02, 0.0885, 1.6905), (s * 0.042, 0.083, 1.6905), 0.0011, 0.0009), 0.0025)
    f = join(f, rod((0, 0.087, 1.706), (0, 0.1085, 1.667), 0.0065, 0.0098), 0.011)    # the nose
    f = join(f, ball((0, 0.103, 1.6595), (0.0085, 0.0095, 0.0075)), 0.006)
    for s in (-1, 1):
        f = join(f, ball((s * 0.0105, 0.094, 1.6605), (0.0062, 0.0085, 0.0062)), 0.0095)
    f = join(f, ball((0, 0.079, 1.629), (0.026, 0.017, 0.016)), 0.014)                # the mouth
    for dz, y, r in ((0.0052, 0.0945, 0.0042), (-0.0058, 0.0925, 0.0052)):
        for s in (-1, 1):
            f = join(f, rod((0, y, 1.6285 + dz), (s * 0.021, y - 0.0115, 1.6285 + dz * 0.4), r, r * 0.55), 0.005)
    for s in (-1, 1):
        f = cut(f, rod((0, 0.0995, 1.6285), (s * 0.0205, 0.0875, 1.6278), 0.0012, 0.0006), 0.004)
        # An ear: a shell stood off the head, hollowed.
        ear = join(rod((s * 0.08, -0.022, 1.7035), (s * 0.08, -0.014, 1.704), 0.0165, 0.0155), rod((s * 0.08, -0.014, 1.69), (s * 0.078, -0.007, 1.665), 0.0125, 0.0075), 0.012)
        ear = -join(-ear, -(np.abs(X - s * (0.0795 - (Y + 0.014) * 0.36)) - 0.0034), 0.004)
        ear = cut(ear, rod((s * 0.0875, -0.019, 1.702), (s * 0.0835, -0.008, 1.681), 0.0095, 0.0065), 0.004)
        f = join(f, ear, 0.009)
    grid = openvdb.FloatGrid(background=0.05)
    grid.copyFromArray(np.clip(f, -0.05, 0.05))
    points, quads = grid.convertToQuads(0.0)
    # (A little larger, and down into the collar.)
    middle = np.array([0.0, -0.016, 1.62])
    points = (points * h + lo - middle) * 1.08 + middle - np.array([0.0, 0.0, 0.022])
    me = bpy.data.meshes.new("WorkHead")
    me.from_pydata(points.tolist(), [], quads.tolist())
    replace("WorkHead")
    ob = bpy.data.objects.new("WorkHead", me)
    COLL.objects.link(ob)
    bm = bmesh.new()
    bm.from_mesh(me)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(me)
    bm.free()
    me.materials.append(material("WorkSkin", (0.8, 0.8, 0.8), 0.6))
    s = ob.modifiers.new("Smooth", "SMOOTH")
    s.factor = 0.5
    s.iterations = 3
    bake_modifiers(ob)
    worn(ob, "cloth")["suit_weights"] = "neck"


def build_clothes(M):
    cover = material("Overall", (0.8, 0.8, 0.8), 0.9)
    M["work_trim"] = material("WorkTrim", (0.6, 0.6, 0.6), 0.8)
    M["work_hard"] = material("WorkHard", (0.62, 0.62, 0.62), 0.5)
    M["work_boot"] = material("WorkBoot", (0.5, 0.5, 0.5), 0.7)
    M["work_glove"] = material("WorkGlove", (0.7, 0.7, 0.7), 0.75)
    coverall(M, cover)
    work_belt(M)
    work_limbs(M, cover)
    work_collar(M, cover)
    work_head(M)
