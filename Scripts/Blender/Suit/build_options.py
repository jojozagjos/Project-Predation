# The suit locker's other kinds of each part (Phase 9; SuitChoice in the game): two more helmets, torsos, packs, pairs of gloves and of
# boots, over the suit as issued. Run after suitlib.py, build_body.py, build_gear.py, surface.py and game.py, in the same namespace, on
# suit.blend as it is; export_options.py does all of it, in the background, and never saves over suit.blend.
#
# A part's kind is an upgrade's tier as the game sees it: 0 as issued, 1 and 2 these. A piece tagged (part, 1, 1) is in the first other
# kind only; what it takes the place of is tagged (part, 0, 0) -- REPLACED. They share an atlas of their own (suit_extra), the work
# clothes (build_clothes.py) another (suit_clothes), so the suit's own atlases are left as they are.

# What of the suit as issued the other kinds take the place of: the light piece, its part, the last kind it is still in.
REPLACED = {"Helmet": ("helmet", 1), "Visor": ("helmet", 1), "VisorGasket": ("helmet", 1), "HelmetBrow": ("helmet", 1), "HelmetJaw": ("helmet", 1),
            "HelmetBase": ("helmet", 1), "HelmetNumber": ("helmet", 1), "HelmetStripe": ("helmet", 0),
            "ChestPlate": ("torso", 1), "BackPlate": ("torso", 1),
            "Pack": ("pack", 0), "PackTanks": ("pack", 0),
            "Gauntlet_left": ("gloves", 1), "Gauntlet_right": ("gloves", 1), "GauntletBuckle_left": ("gloves", 1), "GauntletBuckle_right": ("gloves", 1),
            "ToeCap_left": ("boots", 1), "ToeCap_right": ("boots", 1),
            # (Under the second insulation's sleeves -- insulation_sleeves.)
            "SleevePatch": ("insulation", 1)}
EXTRA, CLOTHES = 2, 3   # their atlases


def option(ob, role_part, part, kind, bone=None, like=None, stiff=0.0):
    # A piece of one kind of a part; `like`: the light piece whose weights it takes (stiff 1: all of it as one block).
    tag(ob, role_part, bone, part, kind, kind)
    ob["suit_to_atlas"] = EXTRA
    if like:
        ob["suit_like"] = like
        ob["suit_stiff"] = stiff
    return ob


def rounded(name, boxes, mat, voxel=0.0018, smooth=3):
    # Upright rounded blocks, fused: (centre, half-width, front, back, half-height, squareness) each.
    bm = bmesh.new()
    for c, w, f, b, h, n in boxes:
        c = Vector(c)
        e = min(0.008, h * 0.3)
        loft(bm, [(c + Vector((0, 0, zz)), w * k, f * k, b * k, n) for zz, k in ((-h, 0.93), (-h + e, 1.0), (h - e, 1.0), (h, 0.93))])
    return solid(obj_from_bm(name, bm, mat), voxel=voxel, smooth=smooth)


def tube(bm, pts, r):
    # A bent pipe through points.
    loft(bm, [(Vector(p), r, r, r, 2.0) for p in pts], fwd=(0, 1, 0.01), side=(1, 0, 0))


# --- Helmets ---------------------------------------------------------------------------------------------------------------------------
# The angular shell: flats with their edges eased, as a hard hat is pressed. (height, half-width, front, back)
FACETS = [(1.493, 0.118, 0.124, 0.114), (1.565, 0.139, 0.157, 0.126), (1.665, 0.144, 0.168, 0.1275), (1.765, 0.131, 0.152, 0.117), (1.832, 0.086, 0.1, 0.074),
          (1.846, 0.07, 0.08, 0.058)]
VISOR_A = [(-0.088, 1.757), (0.088, 1.757), (0.123, 1.718), (0.117, 1.642), (0.052, 1.584), (-0.052, 1.584), (-0.117, 1.642), (-0.123, 1.718)]


def angular_cage(name):
    bm = bmesh.new()
    rings = []
    for z, w, f, b in FACETS:
        pts = [(0.52 * w, f), (w, 0.42 * f), (w, -0.5 * b), (0.56 * w, -b), (-0.56 * w, -b), (-w, -0.5 * b), (-w, 0.42 * f), (-0.52 * w, f)]
        rings.append([bm.verts.new((x, y, z - (0.02 * min(1.0, -y / 0.12) if y < 0 and z < 1.5 else 0.0))) for x, y in pts])
    for A, B in zip(rings, rings[1:]):
        for i in range(8):
            bm.faces.new((A[i], B[i], B[(i + 1) % 8], A[(i + 1) % 8]))
    bm.faces.new(rings[0])
    bm.faces.new(rings[-1][::-1])
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    ob = obj_from_bm(name, bm)
    bv = ob.modifiers.new("Bevel", "BEVEL")
    bv.width = 0.009
    bv.segments = 4
    sd = ob.modifiers.new("Sub", "SUBSURF")
    sd.subdivision_type = 'SIMPLE'
    sd.levels = 4
    return bake_modifiers(ob)


def helmet_heavy(M):
    # The issued shell with a reinforced crown over it, guards beside the visor and bars across it.
    side = [Vector((0, y, z)) for y, z in ((0.24, 1.812), (0.1, 1.798), (-0.02, 1.77), (-0.24, 1.762), (-0.24, 1.95), (0.24, 1.95))]
    crown = plate("HelmetCrown", side, X_, -0.3, 0.6, 0.001, 0.011, M["hard_dark"], source="HelmetCage", bevel=0.003)
    option(crown, "hard", "helmet", 1, "head")
    ridge = strap("HelmetStripe_1", bvh_of("HelmetCrown"), [(0, 0.1, 1.83), (0, 0.06, 1.85), (0, 0.0, 1.87), (0, -0.06, 1.85), (0, -0.12, 1.79)], lambda p: Vector((0, 0.006, 1.66)),
                  0.034, 0.005, 0.0, M["accent"], samples=40)
    option(ridge, "accent", "helmet", 1, "head")
    for s, sd in SIDES:
        g = plate("CheekGuard_" + sd, chaikin([Vector((0, y, z)) for y, z in ((0.042, 1.612), (0.084, 1.606), (0.094, 1.64), (0.09, 1.716), (0.06, 1.728), (0.042, 1.71))], 2),
                  Vector((s, 0, 0)), 0.05, 0.3, 0.001, 0.012, M["hard_dark"], source="HelmetCage", bevel=0.003)
        option(g, "hard", "helmet", 1, "head")
    bm = bmesh.new()
    glass = bvh_of("Visor")
    for x in (-0.046, 0.046):
        pts = []
        for z in np.linspace(1.772, 1.572, 15):
            hit = glass.ray_cast(Vector((x, 0.5, z)), Vector((0, -1, 0)))[0]
            y = hit.y if hit else 0.128
            t = min((z - 1.572) / 0.03, (1.772 - z) / 0.03, 1.0)
            pts.append(Vector((x, max(y, 0.128) + 0.012 + 0.016 * t, z)))
        for _ in range(4):
            pts = [pts[0]] + [(a + b * 2 + c) / 4 for a, b, c in zip(pts, pts[1:], pts[2:])] + [pts[-1]]
        tube(bm, pts, 0.0042)
    option(solid(obj_from_bm("VisorBars", bm, M["metal"]), voxel=0.0012, smooth=2), "metal", "helmet", 1, "head")


def helmet_angular(M):
    # A shell of its own, and everything that lies on it.
    cage = angular_cage("HelmetCageA")
    cage.hide_viewport = True
    cage.hide_render = True
    shell = angular_cage("Helmet_2")
    shell.data.materials.append(M["hard"])
    hole = cutter_prism("Cutter_VisorA", chaikin([Vector((x, 0, z)) for x, z in VISOR_A], 2), Y_, 0.03, 0.3)
    bo = shell.modifiers.new("Hole", "BOOLEAN")
    bo.operation = 'DIFFERENCE'
    bo.solver = 'EXACT'
    bo.object = hole
    bake_modifiers(shell)
    gl = prim("uv_sphere", "Visor_2", M["visor"], location=(0, 0.006, 1.668), scale=(0.1375, 0.153, 0.138), segments=96, ring_count=48)
    apply_transform(gl)
    gc = cutter_prism("Cutter_VisorGlassA", chaikin([Vector((x * 1.03, 0, 1.668 + (z - 1.668) * 1.03)) for x, z in VISOR_A], 2), Y_, 0.0, 0.3)
    bo = gl.modifiers.new("Cut", "BOOLEAN")
    bo.operation = 'INTERSECT'
    bo.solver = 'EXACT'
    bo.object = gc
    bake_modifiers(gl)
    cb = bvh_of("HelmetCageA")
    guide = [Vector((p.x, 0.4, p.z)) for p in chaikin([Vector((x, 0, z)) for x, z in VISOR_A], 3)]
    guide.append(guide[0])
    gasket = strap("VisorGasket_2", cb, guide, lambda p: Vector((p.x, 0.0, p.z)), 0.016, 0.0035, 0.0008, M["rubber"], samples=160)
    top = [(-0.132, 1.742), (-0.094, 1.79), (0.094, 1.79), (0.132, 1.742)]
    bot = [(0.124, 1.734), (0.09, 1.769), (-0.09, 1.769), (-0.124, 1.734)]
    brow = plate("HelmetBrow_2", [Vector((x, 0, z)) for x, z in top + bot], Y_, 0.0, 0.3, 0.001, 0.012, M["hard_dark"], source="HelmetCageA", bevel=0.0022)

    def band_top(a):
        return float(np.interp(math.sin(a), [-1.0, -0.4, 0.15, 0.6, 0.85, 1.0], [1.602, 1.602, 1.618, 1.618, 1.572, 1.572]))
    jaw = band_around("HelmetJaw_2", cb, (0.0, 0.006), 1.485, band_top, 0.002, 0.012, M["hard_dark"])
    stripe = strap("HelmetStripe_2", cb, [(0, 0.125, 1.8), (0, 0.06, 1.86), (0, 0.0, 1.87), (0, -0.05, 1.86), (0, -0.12, 1.78)], lambda p: Vector((0, 0.006, 1.66)),
                   0.044, 0.0025, 0.0008, M["accent"], samples=50)
    base = helmet_base(M, "HelmetJaw_2", "HelmetBase_2")
    number = plate("HelmetNumber_2", [Vector((0, y, z)) for y, z in ((-0.053, 1.718), (-0.008, 1.718), (-0.008, 1.748), (-0.053, 1.748))], Vector((-1, 0, 0)), 0.05, 0.3,
                   0.0008, 0.0014, bpy.data.materials["Patch"], source="HelmetCageA", bevel=0.0005)
    number["suit_print"] = "number"
    for ob, part in ((shell, "hard"), (gl, "visor"), (gasket, "rubber"), (brow, "hard"), (jaw, "hard"), (stripe, "accent"), (base, "rubber"), (number, "hard")):
        option(ob, part, "helmet", 2, "head")


# --- Torsos ----------------------------------------------------------------------------------------------------------------------------
def torso_rig(M):
    # A chest rig: a row of pouches across the belly, under the regulator, on a web of their own over the harness.
    body = lambda x, y, z: abs(x) < 0.28
    over = bvh_layers([("SuitHigh", body), ("ChestPlate", None), ("BackPlate", None), ("Harness_left", None), ("Harness_right", None)])
    web = strap("RigWeb", over, [(0.19 * math.cos(a), 0.17 * math.sin(a), 1.172) for a in np.linspace(math.radians(-58), math.radians(238), 48)],   # (its ends under the pack)
                lambda p: Vector((0, 0, p.z)), 0.05, 0.004, 0.003, M["strap"], samples=140)
    option(web, "strap", "torso", 1)
    on = bvh_of("RigWeb")
    for i, (a, hw, hd, hh) in enumerate(((128, 0.027, 0.016, 0.043), (90, 0.034, 0.018, 0.037), (52, 0.027, 0.016, 0.043))):
        way = Vector((math.cos(math.radians(a)), math.sin(math.radians(a)), 0.0))
        hp, hn = onto(on, Vector((way.x * 0.3, way.y * 0.3, 1.172)), (0, 0, 1.172))
        out = Vector((hn.x, hn.y, 0)).normalized()
        c = hp + out * (hd + 0.0005) + Vector((0, 0, -0.006))
        bm = bmesh.new()
        loft(bm, [(c + Vector((0, 0, zz)), hw * k, hd * k, hd * k, 3.4) for zz, k in ((-hh, 0.86), (-hh * 0.8, 0.98), (hh * 0.6, 1.0), (hh, 0.96))], fwd=tuple(out), side=tuple(Z_.cross(out)))
        option(solid(obj_from_bm("RigPouch_%d" % i, bm, M["pad"]), voxel=0.0016, smooth=4), "pad", "torso", 1, like="LP_ChestPlate", stiff=1.0)
        bm = bmesh.new()
        loft(bm, [(c + Vector((0, 0, zz)) + out * 0.0015, hw * 1.05, hd * 1.1, hd * 1.02, 3.4) for zz in (hh * 0.25, hh * 1.04)], fwd=tuple(out), side=tuple(Z_.cross(out)))
        option(solid(obj_from_bm("RigFlap_%d" % i, bm, M["strap"]), voxel=0.0016, smooth=3), "strap", "torso", 1, like="LP_ChestPlate", stiff=1.0)
        tab = prim("cube", "RigTab_%d" % i, M["accent"], location=c + out * (hd * 1.1 + 0.0018) + Vector((0, 0, hh * 0.22)), scale=(0.006, 0.0016, 0.011))
        tab.rotation_euler = out.to_track_quat('Y', 'Z').to_euler()
        apply_transform(tab)
        option(tab, "accent", "torso", 1, like="LP_ChestPlate", stiff=1.0)


def sewn(ob, rows, face):
    # Rows of webbing sewn across a panel: a groove at each, on its outer face (+1 its front, -1 its back, 0 all round).
    co, nr = arrays(ob.data)
    out_ = smoothstep(nr[:, 1] * face, 0.3, 0.6) if face else 1.0
    d = np.zeros(len(co), np.float32)
    for z in rows:
        d -= 0.0016 * np.exp(-((co[:, 2] - z) / 0.0016) ** 2)
    push(ob.data, co, nr, d * out_)
    return ob


def torso_vest(M):
    # Quilted armour cloth in place of the plates -- as thick as they are where the marks and the harness lie on it -- and panels strapped
    # down the sides.
    pts = outline(0, 1.305, 0.135, 0.135, 3.0)
    pts = [Vector((p.x * (0.112 + (p.z - 1.17) * 0.25) / 0.135, 0, p.z)) for p in pts]
    front = sewn(plate("ChestPlate_2", pts, Y_, 0.03, 0.4, 0.002, 0.018, M["pad"], bevel=0.006), [1.2 + k * 0.026 for k in range(6)], 1)
    option(front, "pad", "torso", 2, "spine", like="LP_ChestPlate", stiff=1.0)
    back = sewn(plate("BackPlate_2", outline(0, 1.275, 0.155, 0.155, 3.0), -Y_, 0.04, 0.4, 0.002, 0.012, M["pad"], bevel=0.004), [1.16 + k * 0.026 for k in range(9)], -1)
    option(back, "pad", "torso", 2, "spine", like="LP_BackPlate", stiff=1.0)
    for s, sd in SIDES:
        wing = sewn(plate("VestSide_" + sd, outline(-0.005, 1.2, 0.07, 0.075, 4.0, u=Y_, v=Z_), Vector((s, 0, 0)), 0.1, 0.2, 0.002, 0.012, M["pad"], bevel=0.004),
                    [1.15 + k * 0.025 for k in range(5)], 0)
        option(wing, "pad", "torso", 2)
        for k, z in enumerate((1.165, 1.235)):
            b = strap("VestStrap_%s%d" % (sd, k), bvh_of("VestSide_" + sd), [(s * 0.3, y, z) for y in np.linspace(-0.066, 0.056, 12)], lambda p: Vector((0, p.y, p.z)), 0.022, 0.003, 0.0,
                      M["strap"], samples=24)
            option(b, "strap", "torso", 2)


# --- Packs -----------------------------------------------------------------------------------------------------------------------------
def on_pack(ob, role_part, kind):
    return option(ob, role_part, "pack", kind, "spine", like="LP_Pack", stiff=1.0)


def pack_compact(M):
    # One flat hard case, its lid's edge and two latches, a rail either side (for the lamp's cells to hang on).
    pk = rounded("Pack_1", [((0, -0.168, 1.265), 0.128, 0.03, 0.036, 0.165, 5.0), ((0, -0.18, 1.2), 0.1, 0.02, 0.04, 0.075, 5.0)], M["hard"], voxel=0.0022, smooth=3)
    co, nr = arrays(pk.data)
    d = -0.0018 * np.exp(-((co[:, 2] - 1.342) / 0.0018) ** 2)
    for k in range(5):
        d = d - 0.0016 * (np.abs(co[:, 0]) < 0.07) * np.exp(-((co[:, 2] - (1.17 + k * 0.014)) / 0.002) ** 2) * (co[:, 1] < -0.2)
    push(pk.data, co, nr, d)
    on_pack(pk, "hard", 1)
    on_pack(rounded("PackRails_1", [((s * 0.134, -0.18, 1.26), 0.0085, 0.011, 0.011, 0.12, 3.0) for s in (-1, 1)], M["hard_dark"], voxel=0.0014, smooth=2), "hard", 1)
    on_pack(rounded("PackCap_1", [((0, -0.18, 1.438), 0.07, 0.028, 0.028, 0.016, 4.0)], M["hard_dark"], voxel=0.0014, smooth=2), "hard", 1)
    on_pack(rounded("PackLatches_1", [((s * 0.06, -0.2045, 1.342), 0.011, 0.004, 0.004, 0.017, 4.0) for s in (-1, 1)], M["accent"], voxel=0.0009, smooth=1), "accent", 1)


def pack_frame(M):
    # Bent pipe round a canvas sack, two bottles strapped low across it, a roll on top.
    across = dict(fwd=(0, 1, 0), side=(0, 0, 1))
    bm = bmesh.new()
    for s in (-1, 1):
        tube(bm, [(s * 0.132, -0.15, 1.075), (s * 0.137, -0.165, 1.09), (s * 0.137, -0.17, 1.2), (s * 0.137, -0.17, 1.4), (s * 0.134, -0.17, 1.45), (s * 0.118, -0.17, 1.475), (0, -0.17, 1.481)], 0.0085)
    for z in (1.095, 1.27):
        tube(bm, [(x, -0.172, z) for x in np.linspace(-0.137, 0.137, 5)], 0.007)
    on_pack(solid(obj_from_bm("PackFrame_2", bm, M["metal"]), voxel=0.0017, smooth=2), "metal", 2)
    sack = rounded("Pack_2", [((0, -0.172, 1.3), 0.12, 0.034, 0.058, 0.115, 3.2)], M["pad"], voxel=0.0024, smooth=6)
    co, nr = arrays(sack.data)
    d = 0.0022 * np.sin(co[:, 0] * 75 + 2.0 * np.sin(co[:, 2] * 38)) * np.sin(co[:, 2] * 52 + 1.0) * smoothstep(-nr[:, 1], 0.0, 0.5)
    push(sack.data, co, nr, d - 0.002 * np.exp(-((co[:, 2] - 1.372) / 0.002) ** 2))
    on_pack(sack, "pad", 2)
    bm = bmesh.new()
    for z in (1.12, 1.178):
        loft(bm, [((x, -0.205, z), r, r, r, 2.0) for x, r in ((-0.12, 0.01), (-0.1165, 0.019), (-0.109, 0.0255), (-0.098, 0.028), (0.098, 0.028), (0.109, 0.0255), (0.1165, 0.019), (0.12, 0.01))], **across)
    on_pack(solid(obj_from_bm("PackTanks_2", bm, M["tank"]), voxel=0.0018, smooth=3), "accent", 2)
    bm = bmesh.new()
    for x in (-0.06, 0.06):
        loft(bm, [((x + dx, -0.2, 1.149), 0.0585, 0.0345, 0.034, 4.0) for dx in (-0.011, 0.011)], **across)
        loft(bm, [((x + dx, -0.172, 1.3), 0.119, 0.037, 0.0615, 3.2) for dx in (-0.009, 0.009)], **across)
    on_pack(solid(obj_from_bm("PackStraps_2", bm, M["strap"]), voxel=0.0016, smooth=2), "strap", 2)
    bm = bmesh.new()
    loft(bm, [((x, -0.198, 1.442), r, r, r, 2.0) for x, r in ((-0.112, 0.02), (-0.11, 0.0275), (-0.04, 0.0285), (0.04, 0.0285), (0.11, 0.0275), (0.112, 0.02))], **across)
    on_pack(solid(obj_from_bm("PackRoll_2", bm, M["glove"]), voxel=0.0018, smooth=3), "pad", 2)


# --- Gloves ----------------------------------------------------------------------------------------------------------------------------
def gloves_padded(M):
    # A moulded shield on the back of the hand, a pad on the first bone of each finger, and a band in the trim round the gauntlet's waist.
    for s, sd in SIDES:
        X = s * 0.207
        hand = "LP_Glove_" + sd
        bm = bmesh.new()
        loft(bm, [((X + s * 0.0165, 0.001, z), 0.005, w, w, 3.0) for z, w in ((0.802, 0.026), (0.806, 0.031), (0.83, 0.033), (0.856, 0.027), (0.861, 0.02))], fwd=(0, 1, 0), side=(1, 0, 0))
        shield = solid(obj_from_bm("HandShield_" + sd, bm, M["hard_dark"]), voxel=0.0008, smooth=4)
        bm = bmesh.new()
        for fy, fz, lengths, rad, spread, curls in FINGERS:
            d0 = (Quaternion(Vector((1, 0, 0)), math.radians(spread)) @ Vector((0, 0, -1))).normalized()
            a = math.radians(curls[0])
            run = (d0 * math.cos(a) + Vector((-s, 0, 0)) * math.sin(a)).normalized()
            up = (Vector((s, 0, 0)) * math.cos(a) + d0 * math.sin(a)).normalized()
            j = Vector((X + s * 0.0025, fy, fz)) + up * (rad * 0.86)
            loft(bm, [(j + run * (lengths[0] * t), rad * 0.72 * k, 0.0036 * k, 0.0036, 3.0) for t, k in ((0.34, 0.8), (0.42, 1.0), (0.76, 1.0), (0.84, 0.8))], fwd=tuple(up), side=(0, 1, 0))
        pads = solid(obj_from_bm("FingerPads_" + sd, bm, M["pad"]), voxel=0.0006, smooth=3)
        bm = bmesh.new()
        loft(bm, [((X, 0.002, z), 0.0375, 0.0445, 0.0445, 2.0) for z in (0.889, 0.893, 0.903, 0.907)])
        band = solid(obj_from_bm("WristBand_" + sd, bm, M["accent"]), voxel=0.0011, smooth=2)
        for ob in (shield, pads, band):
            pose_mesh(ob, lambda p, s=s: pose_arm(p, s))
        option(shield, "hard", "gloves", 1, "hand_" + sd, like=hand, stiff=0.6)
        option(pads, "pad", "gloves", 1, "hand_" + sd, like=hand)
        option(band, "accent", "gloves", 1, "hand_" + sd, like="LP_Gauntlet_" + sd)
        # (The fingers' pads close with the fingers: the glove's own digits, for its grip.)
        pads["suit_digits"] = bpy.data.objects["Glove_" + sd]["suit_digits"]
        pads["suit_side"] = s


def gloves_gauntlet(M):
    # A stiff flared cuff, ribbed where it bends, with a guard along its back and two straps.
    for s, sd in SIDES:
        X = s * 0.207
        bm = bmesh.new()
        loft(bm, [((X, 0.002, z), w, d, d, 2.1) for z, w, d in ((0.852, 0.021, 0.031), (0.864, 0.027, 0.037), (0.878, 0.034, 0.042), (0.9, 0.042, 0.047), (0.92, 0.05, 0.054), (0.944, 0.057, 0.06),
                                                                (0.95, 0.056, 0.059))])
        cuff = solid(obj_from_bm("Gauntlet_2" + sd, bm, M["glove"]), voxel=0.0011, smooth=4)
        co, nr = arrays(cuff.data)
        z = co[:, 2]
        push(cuff.data, co, nr, 0.0013 * np.sin((z - 0.856) * 2 * np.pi / 0.0085) * smoothstep(z, 0.856, 0.862) * (1 - smoothstep(z, 0.882, 0.888)) + 0.0022 * np.exp(-((z - 0.944) / 0.003) ** 2))
        bm = bmesh.new()
        loft(bm, [((X + s * x, 0.002, z), 0.004, w, w, 3.2) for z, x, w in ((0.893, 0.0405, 0.02), (0.897, 0.0425, 0.026), (0.934, 0.0565, 0.032), (0.938, 0.0575, 0.027))], fwd=(0, 1, 0), side=(1, 0, 0))
        guard = solid(obj_from_bm("CuffGuard_" + sd, bm, M["hard"]), voxel=0.0009, smooth=3)
        bm = bmesh.new()
        for z0, w, d in ((0.903, 0.0455, 0.0495), (0.926, 0.054, 0.0575)):
            loft(bm, [((X, 0.002, z0 + dz), w + dz * 0.35, d + dz * 0.3, d + dz * 0.3, 2.1) for dz in (-0.005, 0.005)])
        ties = solid(obj_from_bm("CuffStraps_" + sd, bm, M["strap"]), voxel=0.0011, smooth=2)
        for ob, part, stiff in ((cuff, "glove", 0.0), (guard, "hard", 0.8), (ties, "strap", 0.0)):
            pose_mesh(ob, lambda p, s=s: pose_arm(p, s))
            option(ob, part, "gloves", 2, "hand_" + sd, like="LP_Gauntlet_" + sd, stiff=stiff)


def laid(name, bvh, middle, half, gap, thick, mat, post, cells=28):
    # A plate laid on the front of something (seen from +y): a grid with its corners rounded, each point put on the surface straight back
    # from the front, `gap` off it, evened out, then given its thickness. (Cut with a boolean from a boot, whose laces stand up in
    # loops, it came out as the cutter itself.)
    ys = []
    for j in range(cells + 1):
        for i in range(cells + 1):
            u, v = 2.0 * i / cells - 1.0, 2.0 * j / cells - 1.0
            ru, rv = u * math.sqrt(1.0 - 0.28 * v * v * v * v), v * math.sqrt(1.0 - 0.28 * u * u * u * u)
            p = post(Vector((middle[0] + ru * half[0], 0.3, middle[1] + rv * half[1])))
            ys.append((p, bvh.ray_cast(p, Vector((0, -1, 0)))[0].y + gap))
    y = np.array([q[1] for q in ys]).reshape(cells + 1, cells + 1)
    for _ in range(80):   # (over the laces, not into them: never nearer than it was laid)
        e = np.pad(y, 1, mode='edge')
        y = np.maximum((e[:-2, 1:-1] + e[2:, 1:-1] + e[1:-1, :-2] + e[1:-1, 2:]) / 4.0, y)
    bm = bmesh.new()
    vs = [bm.verts.new((p.x, yy, p.z)) for (p, _), yy in zip(ys, y.ravel())]
    n = cells + 1
    for j in range(cells):
        for i in range(cells):
            bm.faces.new((vs[j * n + i], vs[(j + 1) * n + i], vs[(j + 1) * n + i + 1], vs[j * n + i + 1]))
    bm.normal_update()
    if sum(f.normal.y for f in bm.faces) < 0:
        bmesh.ops.reverse_faces(bm, faces=bm.faces)
    ob = obj_from_bm(name, bm, mat)
    so = ob.modifiers.new("Solid", "SOLIDIFY")
    so.thickness = thick
    so.offset = 1.0
    bv = ob.modifiers.new("Bevel", "BEVEL")
    bv.width = 0.0018
    bv.segments = 3
    bv.limit_method = 'ANGLE'
    bv.angle_limit = 0.7
    return bake_modifiers(ob)


# --- Boots -----------------------------------------------------------------------------------------------------------------------------
def boots(M):
    for s, sd in SIDES:
        X = s * 0.099
        # Gaiter: a canvas cover from over the instep to under the boot's strap, closed down the outside.
        bm = bmesh.new()
        loft(bm, [((X, y, G + z), w, f, b, 2.1) for z, y, w, f, b in ((0.078, 0.004, 0.0585, 0.082, 0.072), (0.092, -0.004, 0.0595, 0.074, 0.069), (0.115, -0.011, 0.0605, 0.066, 0.068),
                                                                      (0.15, -0.012, 0.0635, 0.067, 0.0715), (0.19, -0.012, 0.0665, 0.069, 0.076), (0.222, -0.012, 0.0685, 0.0705, 0.0795))])
        g = solid(obj_from_bm("Gaiter_" + sd, bm, M["pad"]), voxel=0.0018, smooth=3)
        co, nr = arrays(g.data)
        z = co[:, 2] - G
        ang = np.arctan2(co[:, 1] + 0.012, (co[:, 0] - X) * s)
        d = 0.0016 * np.sin(z * 2 * np.pi / 0.04 + 1.3 * np.sin(ang * 2)) * smoothstep(z, 0.085, 0.1) * (1 - smoothstep(z, 0.2, 0.215))
        d = d - 0.0016 * np.exp(-(ang / 0.028) ** 2) + 0.0014 * np.exp(-((z - 0.216) / 0.004) ** 2)
        push(g.data, co, nr, d)
        bm = bmesh.new()
        for zz, w, f, b in ((0.128, 0.0635, 0.0685, 0.0715), (0.182, 0.0675, 0.07, 0.0765)):
            loft(bm, [((X, -0.0115, G + zz + dz), w, f, b, 2.1) for dz in (-0.007, 0.007)])
        st = solid(obj_from_bm("GaiterStraps_" + sd, bm, M["strap"]), voxel=0.0016, smooth=2)
        # Heavy: a steel toe over the boot's (the issued cap's shape, thicker), guards over the ankles and a plate up the front of the shaft.
        # (The boot and its cap are posed already.)
        cap = bpy.data.objects["ToeCap_" + sd]
        toe = bpy.data.objects.new("ToeCap_2" + sd, cap.data.copy())
        COLL.objects.link(toe)
        toe.data.materials.clear()
        toe.data.materials.append(M["metal"])
        co, nr = arrays(toe.data)
        push(toe.data, co, nr, np.full(len(co), 0.0028, np.float32))
        shaft = laid("ShaftPlate_" + sd, bvh_of("Boot_" + sd), (X, G + 0.17), (0.034, 0.05), 0.0025, 0.007, M["hard_dark"], posed_leg(s))
        bm = bmesh.new()
        for side_ in (-1, 1):
            loft(bm, [((X + side_ * x, -0.014, G + 0.112), r, r, r, 2.0) for x, r in ((0.048, 0.029), (0.0625, 0.029), (0.067, 0.023), (0.069, 0.015))], fwd=(0, 0, 1), side=(0, 1, 0))
        disc = solid(obj_from_bm("AnkleGuards_" + sd, bm, M["hard"]), voxel=0.0014, smooth=3)
        for ob, part, kind, stiff in ((g, "pad", 1, 0.0), (st, "strap", 1, 0.0), (toe, "metal", 2, 0.5), (shaft, "hard", 2, 0.5), (disc, "hard", 2, 0.0)):
            if ob not in (toe, shaft):
                pose_mesh(ob, lambda p, s=s: pose_leg(p, s))
            option(ob, part, "boots", kind, "foot_" + sd, like="LP_Boot_" + sd, stiff=stiff)


# --- Insulation sleeves ------------------------------------------------------------------------------------------------------------------
def insulation_sleeves(M):
    # The second insulation's: a quilted sleeve round each upper arm, open under the arm, laid on the cloth from all round the arm's middle --
    # each point of it put where the cloth is there, a little off it. (Cut with a boolean from the cloth, the left one came out torn, the
    # cloth up through it: those are put aside.)
    ROUND, ALONG = 44, 26
    for s, sd in SIDES:
        middle = pose_arm((s * 0.207, 0, 1.29), s)
        cloth = bvh_masked("SuitHigh", lambda *p, m=middle: (Vector(p) - m).length < 0.16)
        reach = np.zeros((ALONG + 1, ROUND + 1))
        axis, out = [], []
        for j in range(ALONG + 1):
            z = 1.205 + 0.155 * j / ALONG
            for i in range(ROUND + 1):
                # (From in front, over the outside, to behind; its corners rounded.)
                u, v = 2.0 * i / ROUND - 1.0, 2.0 * j / ALONG - 1.0
                a = math.radians(128.0) * u * math.sqrt(1.0 - 0.16 * v ** 8)
                zz = 1.2825 + 0.0775 * v * math.sqrt(1.0 - 0.2 * u ** 8)
                c = pose_arm((s * 0.207, 0, zz), s)
                d = (pose_arm((s * (0.207 + math.cos(a)), math.sin(a), zz), s) - c).normalized()
                hit = cloth.ray_cast(c + d * 0.15, -d, 0.15)[0]
                reach[j, i] = (hit - c).length if hit else 0.07
                axis.append(c)
                out.append(d)
        lay = reach + 0.0035
        for _ in range(60):   # (evened out over the cloth's folds, never nearer than it was laid)
            e = np.pad(lay, 1, mode='edge')
            lay = np.maximum((e[:-2, 1:-1] + e[2:, 1:-1] + e[1:-1, :-2] + e[1:-1, 2:]) / 4.0, reach + 0.0035)
        bm = bmesh.new()
        vs = [bm.verts.new(c + d * float(r)) for c, d, r in zip(axis, out, lay.ravel())]
        n = ROUND + 1
        for j in range(ALONG):
            for i in range(ROUND):
                bm.faces.new((vs[j * n + i], vs[j * n + i + 1], vs[(j + 1) * n + i + 1], vs[(j + 1) * n + i]))
        bm.normal_update()
        bm.faces.ensure_lookup_table()
        f = bm.faces[len(bm.faces) // 2]
        if f.normal.dot(f.calc_center_median() - middle) < 0:
            bmesh.ops.reverse_faces(bm, faces=bm.faces)
        ob = obj_from_bm("InsulationSleeve_" + sd, bm, M["pad"])
        so = ob.modifiers.new("Solid", "SOLIDIFY")
        so.thickness = 0.0075
        so.offset = 1.0
        bv = ob.modifiers.new("Bevel", "BEVEL")
        bv.width = 0.0022
        bv.segments = 3
        bv.limit_method = 'ANGLE'
        bv.angle_limit = 0.7
        sb = ob.modifiers.new("Fine", "SUBSURF")
        sb.levels = sb.render_levels = 2
        ob = bake_modifiers(ob)
        # Quilted on the slant, its edge bound.
        co, nr = arrays(ob.data)
        r = to_rest(co)
        ang = np.arctan2(r[:, 1], (r[:, 0] * s - 0.207)) * 0.075
        q = np.abs(np.sin((ang + r[:, 2]) * np.pi / 0.026) * np.sin((ang - r[:, 2]) * np.pi / 0.026))
        push(ob.data, co, nr, 0.0024 * np.sqrt(q))
        option(ob, "pad", "insulation", 2, like="LP_SuitHigh")
        ob["suit_tier_max"] = 99


def build_options(M):
    helmet_heavy(M)
    helmet_angular(M)
    torso_rig(M)
    torso_vest(M)
    pack_compact(M)
    pack_frame(M)
    gloves_padded(M)
    gloves_gauntlet(M)
    boots(M)
    insulation_sleeves(M)


def mark_replaced(obs, prefix=""):
    # The suit's own pieces that another kind takes the place of: in the issued kind (and up to the last they are still in) only.
    for name, (part, last) in REPLACED.items():
        ob = obs[prefix + name]
        ob["suit_upgrade"] = part
        ob["suit_tier"] = 0
        ob["suit_tier_max"] = last
    for sd in ("left", "right"):   # (insulation_sleeves has their place)
        bpy.data.objects.remove(obs[prefix + "InsulationArm_" + sd], do_unlink=True)


def shows(ob, tiers, clothes=False):
    # Whether the game shows a piece: by the kinds and tiers asked for, and only the work clothes without the suit.
    if (ob.get("suit_to_atlas", 0) == CLOTHES) != clothes:
        return False
    upg = ob.get("suit_upgrade")
    return not upg or int(ob.get("suit_tier", 0)) <= tiers.get(upg, 0) <= int(ob.get("suit_tier_max", 99))
