# The work clothes: what is worn aboard before the suit goes on (Phase 9). A coverall tucked into work boots, gloves, a belt, knee pads;
# a soft hood over the head, and goggles. Grey, the gloves and the boots black (you, 2026-12-14). Run after build_options.py, in the same namespace.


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


def work_hood(M):
    # The head covered by what is worn under the suit's helmet: a soft hood over all of it, a neck warmer pulled up and a pair of
    # goggles on that (you, 2026-12-14: the bare head was "kind of scary", and a helmet here "doesn't make sense", one
    # under another). Each one smooth surface from a field: how far each point is from each of these shapes, blended into one another.
    import openvdb
    h = 0.0014
    lo = np.array([-0.104, -0.135, 1.42])
    n = np.ceil((np.array([0.104, 0.145, 1.84]) - lo) / h).astype(int)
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

    def both(a, b, k):
        return -join(-a, -b, k)

    def surface(name, f, mat, part, bone=None):
        grid = openvdb.FloatGrid(background=0.05)
        grid.copyFromArray(np.clip(f, -0.05, 0.05))
        points, quads = grid.convertToQuads(0.0)
        # (A little larger, and down into the collar.)
        middle = np.array([0.0, -0.016, 1.62])
        me = bpy.data.meshes.new(name)
        me.from_pydata(((points * h + lo - middle) * 1.1 + middle - np.array([0.0, 0.0, 0.024])).tolist(), [], quads.tolist())
        replace(name)
        ob = bpy.data.objects.new(name, me)
        COLL.objects.link(ob)
        bm = bmesh.new()
        bm.from_mesh(me)
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
        bm.to_mesh(me)
        bm.free()
        me.materials.append(mat)
        s = ob.modifiers.new("Smooth", "SMOOTH")
        s.factor = 0.5
        s.iterations = 3
        bake_modifiers(ob)
        return worn(ob, part, bone)

    # A head, as soft cloth drawn over one shows it: round, full in the cheek, the nose and the chin no more than rises.
    f = ball((0, -0.014, 1.722), (0.083, 0.104, 0.094))
    f = join(f, ball((0, 0.026, 1.73), (0.069, 0.07, 0.068)), 0.035)
    f = join(f, ball((0, 0.03, 1.655), (0.067, 0.068, 0.078)), 0.04)
    f = join(f, ball((0, 0.052, 1.606), (0.04, 0.042, 0.034)), 0.045)
    f = join(f, rod((0, 0.084, 1.7), (0, 0.094, 1.672), 0.008, 0.011), 0.03)
    for s in (-1, 1):
        f = join(f, ball((s * 0.079, -0.014, 1.688), (0.009, 0.021, 0.029)), 0.018)     # (an ear, flat under the cloth)
    f = join(f, rod((0, 0.004, 1.43), (0, -0.014, 1.62), 0.054, 0.064), 0.034)
    head = f
    # The cloth gathered at the neck, and its seams: one over the crown, one down behind each ear.
    f = f - 0.0016 * np.exp(-((Z - 1.53) / 0.035) ** 2) * np.sin((Z + 0.12 * np.abs(X)) * 560)
    f = f + 0.0014 * np.exp(-(X / 0.0016) ** 2) * ((Y < 0.0) | (Z > 1.765))
    f = f + 0.0014 * np.exp(-((Y + 0.042 + 0.2 * (Z - 1.72)) / 0.0016) ** 2) * (Z > 1.6)
    surface("WorkHood", f, M["work_knit"], "cloth")["suit_weights"] = "neck"
    # A neck warmer pulled up over the nose, loose folds in it.
    hem = 1.672 + 0.1 * np.minimum(Y - 0.06, 0)
    folds = 0.0019 * np.sin((Z - 0.42 * np.abs(X + 0.012) + 0.25 * Y) * 250 + 2.6 * np.sin(X * 31 + 1) + 1.7 * np.sin(Y * 43 + X * 22)) * np.clip((1.64 - Z) / 0.05, 0.12, 1)
    warmer = both(join(head, ball((0, 0.04, 1.6), (0.058, 0.06, 0.05)), 0.03) - 0.0065 - folds, Z - hem, 0.004)
    surface("WorkWarmer", warmer, M["work_warm"], "cloth")["suit_weights"] = "neck"
    # The goggles over it: a wide soft frame standing off the face, the lens across it, and the strap round the back of the head.
    across = np.abs(X)
    dip = 0.02 * np.exp(-(X / 0.014) ** 2)
    shape = ((across / 0.08) ** 3.4 + (np.abs(Z - 1.702) / (0.037 - 0.1 * np.maximum(across - 0.05, 0))) ** 3.4) ** (1 / 3.4)
    shape = np.maximum(shape, 1.0 + (1.665 + dip - Z) / 0.037)
    bow = np.sqrt((X * 0.92) ** 2 + (Y + 0.006) ** 2)      # (how far out: the front of them bowed as the face is)
    frame = both(both((shape - 1.0) * 0.03, bow - 0.1225, 0.005), 0.01 - Y, 0.004)
    frame = both(frame, -np.maximum((shape - 0.86) * 0.03, 0.1175 - bow), 0.0015)
    surface("WorkGoggles", frame, M["work_frame"], "hard", "head")
    lens = np.maximum(np.maximum((shape - 0.9) * 0.03, np.abs(bow - 0.1172) - 0.002), 0.02 - Y)
    surface("WorkLens", lens, M["work_glass"], "hard", "head")
    strap_ = both(both(head - 0.0042, np.abs(Z - 1.702 - 0.1 * np.minimum(Y, 0)) - 0.0135, 0.0015), Y - 0.07, 0.002)
    surface("WorkGoggleStrap", strap_, M["work_frame"], "strap", "head")


def build_clothes(M):
    cover = material("Overall", (0.22, 0.225, 0.23), 0.9)
    M["work_trim"] = material("WorkTrim", (0.07, 0.07, 0.075), 0.8)
    M["work_hard"] = material("WorkHard", (0.09, 0.09, 0.095), 0.5)
    M["work_boot"] = material("WorkBoot", (0.03, 0.03, 0.03), 0.7)
    M["work_glove"] = material("WorkGlove", (0.03, 0.03, 0.03), 0.75)
    M["work_glass"] = material("WorkGlass", (0.3, 0.13, 0.02), 0.1)
    M["work_frame"] = material("WorkFrame", (0.035, 0.035, 0.04), 0.6)
    M["work_knit"] = material("WorkKnit", (0.16, 0.165, 0.17), 0.95)
    M["work_warm"] = material("WorkWarm", (0.05, 0.052, 0.056), 0.95)
    coverall(M, cover)
    work_belt(M)
    work_limbs(M, cover)
    work_collar(M, cover)
    work_hood(M)
