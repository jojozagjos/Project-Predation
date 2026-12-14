# The work clothes: what is worn aboard before the suit goes on (Phase 9). A coverall tucked into work boots, gloves, a belt, knee pads;
# the helmet with them is the suit's own. Run after build_options.py, in the same namespace.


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


def work_collar(M, cover):
    # The collar, up round the neck. (No head of their own: the suit's helmet is worn with them -- a hood, goggles and a mask read as a head
    # too small for the body, "like a bean more than a human": you, 2026-12-13.)
    bm = bmesh.new()
    loft(bm, [((0, -0.004, z), w, f, b, 2.1) for z, w, f, b in ((1.43, 0.112, 0.095, 0.1), (1.455, 0.1, 0.09, 0.094), (1.485, 0.092, 0.087, 0.088), (1.512, 0.089, 0.085, 0.086))])
    worn(solid(obj_from_bm("WorkCollar", bm, cover), voxel=0.0018, smooth=4), "cloth")["suit_weights"] = "neck"


def build_clothes(M):
    cover = material("Overall", (0.16, 0.18, 0.2), 0.9)
    coverall(M, cover)
    work_belt(M)
    work_limbs(M, cover)
    work_collar(M, cover)
