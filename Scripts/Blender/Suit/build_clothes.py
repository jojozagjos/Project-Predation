# The work clothes: what is worn aboard before the suit goes on (Phase 9). A coverall tucked into work boots, gloves, a belt, knee pads --
# and for the head, a hood, goggles, a half-mask and a hard hat, as on any job with bad air in it. Run after build_options.py, in the
# same namespace.


def worn(ob, part, bone=None, like=None, stiff=0.0):
    tag(ob, part, bone)
    ob["suit_to_atlas"] = CLOTHES
    if like:
        ob["suit_like"] = like
        ob["suit_stiff"] = stiff
    return ob


def coverall(M, cover):
    # By the suit's own way of making its cloth (build_volume, detail), slimmer, its folds with it. (They make it under the suit's own
    # names: the suit's put aside while they do.)
    kept = {n: bpy.data.objects[n] for n in ("SuitSmooth", "SuitHigh")}
    for n, ob in kept.items():
        ob.name = n + "Kept"
    was = {k: globals()[k] for k in ("TORSO", "ARM", "LEG")}
    globals()["TORSO"] = [(z, w * k, f * k * 0.95, b * k * 0.95, n) for (z, w, f, b, n), k in ((r, 0.9 if r[0] < 1.42 else 0.86) for r in was["TORSO"])]
    globals()["ARM"] = [(c, a * 0.8, b * 0.8, d * 0.8, k) for c, a, b, d, k in was["ARM"]]
    globals()["LEG"] = [(c, a * 0.86, b * 0.86, d * 0.86, k) for c, a, b, d, k in was["LEG"]]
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
    worn(strap("WorkBelt", bvh, ring, lambda p: Vector((0, 0, p.z)), 0.042, 0.005, 0.002, M["strap"], samples=110), "strap", "pelvis", like="LP_WorkCloth")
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
        worn(solid(obj_from_bm("WorkPouch_%d" % i, bm, M["glove"]), voxel=0.0017, smooth=3), "pad", "pelvis", like="LP_WorkCloth", stiff=1.0)


def work_limbs(M, cover):
    for s, sd in SIDES:
        pad = plate("WorkKnee_" + sd, outline(s * 0.099, 0.505, 0.05, 0.07, 2.8), Y_, 0.0, 0.3, 0.001, 0.011, M["hard_dark"], post=posed_leg(s), source="WorkCloth", bevel=0.003)
        worn(pad, "hard", "lower_leg_" + sd, like="LP_WorkCloth", stiff=0.6)
        # The boots and the gloves are the suit's own, plain.
        for n, src, mat in (("WorkBoot_", "Boot_", "strap"), ("WorkSole_", "BootSole_", "sole"), ("WorkGlove_", "Glove_", "glove")):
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
        loft(bm, [((s * 0.207, 0.002, zz), w, dd, dd, 2.0) for zz, w, dd in ((0.872, 0.0225, 0.0335), (0.878, 0.0265, 0.036), (0.9, 0.031, 0.0385), (0.922, 0.035, 0.041), (0.94, 0.037, 0.042))])
        cuff = solid(obj_from_bm("WorkCuff_" + sd, bm, cover), voxel=0.0012, smooth=3)
        pose_mesh(cuff, lambda p, s=s: pose_arm(p, s))
        worn(cuff, "cloth", "hand_" + sd, like="LP_Gauntlet_" + sd)


def work_head(M, cover):
    # The collar, up round the neck; the hood over the head: a skull with its brow, its nose's bridge and its jaw under the cloth.
    bm = bmesh.new()
    loft(bm, [((0, -0.004, z), w, f, b, 2.1) for z, w, f, b in ((1.43, 0.098, 0.08, 0.088), (1.455, 0.082, 0.074, 0.08), (1.485, 0.069, 0.066, 0.07), (1.505, 0.067, 0.065, 0.069))])
    worn(solid(obj_from_bm("WorkCollar", bm, cover), voxel=0.0018, smooth=4), "cloth")["suit_weights"] = "neck"
    bm = bmesh.new()
    loft(bm, [((0, y, z), w, f, b, n) for z, y, w, f, b, n in ((1.44, 0.0, 0.05, 0.05, 0.052, 2.0), (1.5, 0.0, 0.053, 0.054, 0.056, 2.0), (1.535, 0.012, 0.056, 0.068, 0.07, 2.1), (1.56, 0.018, 0.063, 0.078, 0.082, 2.2),
                                                               (1.6, 0.016, 0.07, 0.083, 0.096, 2.25), (1.645, 0.012, 0.0745, 0.084, 0.103, 2.2), (1.69, 0.008, 0.077, 0.086, 0.104, 2.15),
                                                               (1.73, 0.004, 0.074, 0.079, 0.098, 2.1), (1.765, 0.0, 0.06, 0.063, 0.08, 2.05), (1.787, -0.002, 0.034, 0.036, 0.045, 2.0))])
    hood = solid(obj_from_bm("WorkHood", bm, M["strap"]), voxel=0.0018, smooth=6)
    co, nr = arrays(hood.data)
    push(hood.data, co, nr, 0.0012 * np.sin(co[:, 2] * 2 * np.pi / 0.021 + 2.2 * np.sin(co[:, 0] * 30)) * (1 - smoothstep(co[:, 2], 1.53, 1.57)))
    worn(hood, "cloth")["suit_weights"] = "neck"
    face = bvh_of("WorkHood")
    # Goggles: a rubber body round both eyes, one lens across, a strap round the hood.
    bm = bmesh.new()
    loft(bm, [((0, 0.05, z), w, f, 0.02, 3.0) for z, w, f in ((1.627, 0.05, 0.043), (1.633, 0.062, 0.05), (1.645, 0.0685, 0.052), (1.678, 0.0695, 0.052), (1.69, 0.065, 0.049), (1.695, 0.055, 0.042))])
    worn(solid(obj_from_bm("WorkGoggles", bm, M["rubber"]), voxel=0.0012, smooth=4), "rubber", "head")
    bm = bmesh.new()
    loft(bm, [((0, 0.05, z), w, f, 0.0, 3.4) for z, w, f in ((1.637, 0.054, 0.0505), (1.64, 0.0585, 0.0545), (1.682, 0.0595, 0.0545), (1.685, 0.055, 0.0505))])
    worn(solid(obj_from_bm("WorkLens", bm, M["visor"]), voxel=0.001, smooth=3), "visor", "head")
    loop = [(0.14 * math.cos(a), 0.16 * math.sin(a), 1.662) for a in np.linspace(math.radians(40), math.radians(-220), 40)]
    worn(strap("WorkGoggleStrap", face, loop, lambda p: Vector((0, 0.0, p.z)), 0.02, 0.0025, 0.0006, M["hard_dark"], samples=60), "strap", "head")
    # The half-mask over the nose and mouth, with a filter either side and an outlet in the middle.
    bm = bmesh.new()
    loft(bm, [((0, y, z), w, f, 0.03, 2.2) for z, y, w, f in ((1.548, 0.072, 0.026, 0.018), (1.558, 0.076, 0.037, 0.028), (1.585, 0.08, 0.043, 0.036), (1.612, 0.08, 0.036, 0.034), (1.632, 0.078, 0.022, 0.026),
                                                              (1.642, 0.076, 0.012, 0.02))])
    worn(solid(obj_from_bm("WorkMask", bm, M["rubber"]), voxel=0.0012, smooth=4), "rubber", "head")
    bm = bmesh.new()
    for s in (-1, 1):
        dv = Vector((s * 0.78, 0.6, -0.16)).normalized()
        at = Vector((s * 0.034, 0.094, 1.58))
        loft(bm, [(at + dv * o, rr, rr, rr, 2.0) for o, rr in ((0.0, 0.02), (0.012, 0.0215), (0.015, 0.0265), (0.033, 0.0265), (0.036, 0.023))], fwd=(0, 0, 1), side=(1, 0, 0))
    worn(solid(obj_from_bm("WorkFilters", bm, M["hard_dark"]), voxel=0.0011, smooth=2), "hard", "head")
    bm = bmesh.new()
    loft(bm, [((0, yy, 1.577), rr, rr, rr, 2.0) for yy, rr in ((0.108, 0.013), (0.12, 0.0135), (0.124, 0.011))], fwd=(0, 0, 1), side=(1, 0, 0))
    worn(solid(obj_from_bm("WorkOutlet", bm, M["metal"]), voxel=0.0008, smooth=2), "metal", "head")
    # The hard hat: a ribbed shell with a short brim.
    bm = bmesh.new()
    loft(bm, [((0, -0.002, z), w, f, b, 2.1) for z, w, f, b in ((1.712, 0.088, 0.104, 0.116), (1.73, 0.0885, 0.103, 0.1165), (1.762, 0.083, 0.094, 0.109), (1.79, 0.069, 0.078, 0.092), (1.81, 0.046, 0.053, 0.063),
                                                                (1.818, 0.02, 0.024, 0.028))])
    loft(bm, [((0, -0.002, z), w, f, b, 2.1) for z, w, f, b in ((1.708, 0.095, 0.134, 0.122), (1.714, 0.096, 0.136, 0.123), (1.719, 0.092, 0.118, 0.12))])
    hat = solid(obj_from_bm("WorkHat", bm, M["hard"]), voxel=0.0016, smooth=3)
    co, nr = arrays(hat.data)
    up = smoothstep(co[:, 2], 1.735, 1.755)
    d = 0.0042 * up * np.exp(-(co[:, 0] / 0.011) ** 4)
    for s in (-1, 1):
        d += 0.0026 * up * np.exp(-((co[:, 0] - s * 0.036) / 0.0055) ** 4)
    push(hat.data, co, nr, d)
    worn(hat, "hard", "head")
    worn(strap("WorkHatBand", bvh_of("WorkHat"), [(0.2 * math.cos(a), 0.2 * math.sin(a), 1.731) for a in np.linspace(0, 2 * math.pi, 48)], lambda p: Vector((0, 0, p.z)), 0.011, 0.001, 0.0004,
               M["accent"], samples=90), "accent", "head")


def build_clothes(M):
    cover = material("Overall", (0.16, 0.18, 0.2), 0.9)
    coverall(M, cover)
    work_belt(M)
    work_limbs(M, cover)
    work_head(M, cover)
