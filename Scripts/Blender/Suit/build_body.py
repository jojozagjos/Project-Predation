# The suit's body: its volume (lofted, posed, fused), a smooth copy for the plates to be cut from (SuitSmooth), and the worn
# surface (SuitHigh): fabric folds, seams, the legs tucked into the boots and the sleeves into the gauntlets, the colour panels.
# Run after suitlib.py, in the same namespace.

KEEP = {"SuitRig", "SuitCam", "SuitKey", "SuitFill", "SuitRim"}


def clear_suit():
    for ob in list(COLL.objects):
        if ob.name not in KEEP:
            bpy.data.objects.remove(ob, do_unlink=True)
    for me in list(bpy.data.meshes):
        if me.users == 0:
            bpy.data.meshes.remove(me)


def materials():
    M = {}
    M["cloth"] = material("SuitCloth", (0.25, 0.26, 0.27), 0.88)
    M["hard"] = material("HardShell", (0.2, 0.22, 0.25), 0.4)
    M["hard_dark"] = material("HardDark", (0.07, 0.075, 0.08), 0.45)
    M["accent"] = material("HardAccent", (0.62, 0.24, 0.03), 0.45)
    M["rubber"] = material("Rubber", (0.045, 0.045, 0.048), 0.7)
    M["sole"] = material("BootSole", (0.018, 0.018, 0.02), 0.9)
    M["strap"] = material("Strap", (0.025, 0.026, 0.03), 0.6)
    M["pad"] = material("Pad", (0.1, 0.115, 0.14), 0.55)
    M["glove"] = material("Glove", (0.055, 0.052, 0.05), 0.75)
    M["metal"] = material("Fitting", (0.35, 0.35, 0.36), 0.35, 1.0)
    M["visor"] = material("Visor", (0.03, 0.022, 0.008), 0.03)
    M["lens"] = material("LampLens", (0.9, 0.9, 0.85), 0.1, emit=2.0)
    M["tank"] = material("Tank", (0.55, 0.2, 0.03), 0.5)
    M["hose"] = material("Hose", (0.03, 0.03, 0.032), 0.7)
    # The cloth's colours from its "Panel" vertex colour: red the dark panels, green the accent lines (the game's customisable
    # secondary and accent).
    m = M["cloth"]
    nt = m.node_tree
    for nd in list(nt.nodes):
        if nd.type not in ('BSDF_PRINCIPLED', 'OUTPUT_MATERIAL'):
            nt.nodes.remove(nd)
    b = nt.nodes["Principled BSDF"]
    at = nt.nodes.new("ShaderNodeVertexColor")
    at.layer_name = "Panel"
    sep = nt.nodes.new("ShaderNodeSeparateColor")
    nt.links.new(at.outputs["Color"], sep.inputs[0])
    m1 = nt.nodes.new("ShaderNodeMix")
    m1.data_type = 'RGBA'
    m1.inputs[6].default_value = (0.25, 0.26, 0.27, 1)
    m1.inputs[7].default_value = (0.06, 0.065, 0.07, 1)
    nt.links.new(sep.outputs[0], m1.inputs[0])
    m2 = nt.nodes.new("ShaderNodeMix")
    m2.data_type = 'RGBA'
    nt.links.new(m1.outputs[2], m2.inputs[6])
    m2.inputs[7].default_value = (0.62, 0.24, 0.03, 1)
    nt.links.new(sep.outputs[1], m2.inputs[0])
    nt.links.new(m2.outputs[2], b.inputs["Base Color"])
    return M


TORSO = [(0.86, 0.128, 0.093, 0.103, 2.2), (0.92, 0.17, 0.106, 0.126, 2.3), (1.00, 0.176, 0.108, 0.12, 2.3), (1.08, 0.16, 0.108, 0.104, 2.2),
         (1.16, 0.165, 0.114, 0.104, 2.2), (1.25, 0.183, 0.124, 0.114, 2.3), (1.33, 0.193, 0.128, 0.12, 2.35), (1.40, 0.183, 0.118, 0.116, 2.3),
         (1.45, 0.138, 0.1, 0.106, 2.2), (1.49, 0.088, 0.078, 0.08, 2.0), (1.56, 0.07, 0.068, 0.068, 2.0)]
# The sleeve, from the collar over the shoulder and down the arm: centre (rest), across, front, back; and how much of the arm's pose
# each ring takes (none at the collar).
ARM = [((0.08, 0, 1.44), 0.076, 0.086, 0.091, 0.0), ((0.14, 0, 1.455), 0.081, 0.091, 0.094, 0.25), ((0.185, 0, 1.435), 0.081, 0.086, 0.088, 0.7),
       ((0.205, 0, 1.38), 0.078, 0.078, 0.08, 1.0), ((0.207, 0, 1.30), 0.072, 0.072, 0.074, 1.0), ((0.207, 0, 1.21), 0.066, 0.066, 0.068, 1.0),
       ((0.207, 0, 1.14), 0.062, 0.063, 0.066, 1.0), ((0.207, 0, 1.05), 0.06, 0.06, 0.061, 1.0), ((0.207, 0, 0.96), 0.049, 0.05, 0.05, 1.0),
       ((0.207, 0, 0.905), 0.037, 0.04, 0.04, 1.0)]
# The leg: a thigh tapering to the knee, the calf full at the back, a slim ankle.
LEG = [((0.07, 0, 1.02), 0.094, 0.094, 0.104, 0.0), ((0.095, 0, 0.95), 0.1, 0.1, 0.106, 0.3), ((0.1, 0, 0.86), 0.097, 0.096, 0.1, 1.0),
       ((0.1, 0, 0.74), 0.09, 0.088, 0.09, 1.0), ((0.1, 0, 0.62), 0.08, 0.079, 0.08, 1.0), ((0.099, 0, 0.535), 0.071, 0.074, 0.069, 1.0),
       ((0.099, 0, 0.48), 0.07, 0.074, 0.068, 1.0), ((0.099, 0, 0.42), 0.067, 0.067, 0.072, 1.0), ((0.099, 0, 0.34), 0.064, 0.064, 0.077, 1.0),
       ((0.099, 0, 0.26), 0.058, 0.059, 0.066, 1.0), ((0.099, 0, 0.18), 0.053, 0.054, 0.056, 1.0), ((0.099, 0, 0.11), 0.051, 0.052, 0.053, 1.0)]


def build_volume(M):
    bm = bmesh.new()
    loft(bm, [((0, 0, z), w, df, db, n) for z, w, df, db, n in TORSO])
    for s in (-1, 1):
        specs = [((s * c[0], c[1], c[2]), w, df, db, 2.0) for c, w, df, db, _ in ARM]
        weights = [k for *_, k in ARM]
        loft(bm, specs, post=lambda p, i, s=s, weights=weights: pose_arm(p, s, weights[i]))
        specs = [((s * c[0], c[1], c[2]), w, df, db, 2.0) for c, w, df, db, _ in LEG]
        weights = [k for *_, k in LEG]
        loft(bm, specs, post=lambda p, i, s=s, weights=weights: pose_leg(p, s, weights[i]))
    vol = obj_from_bm("SuitSmooth", bm, M["cloth"])
    solid(vol, voxel=0.0035, smooth=16)
    vol.hide_viewport = True
    vol.hide_render = True
    hi = bpy.data.objects.new("SuitHigh", vol.data.copy())
    COLL.objects.link(hi)
    hi.data.name = "SuitHigh"
    return hi


def detail(hi):
    rng = np.random.default_rng(7)
    me = hi.data
    co, nr = arrays(me)
    r = to_rest(co)
    x, y, z = r[:, 0], r[:, 1], r[:, 2]
    ax = np.abs(x)
    s = np.sign(x)
    n = len(x)
    d = np.zeros(n, np.float32)

    def folds(region, ang, centre_z, spread, count, bend_dir, amp=(0.0025, 0.0045), width=(0.006, 0.011), wrap=(1.5, 3.0)):
        out = np.zeros(n, np.float32)
        for i in range(count):
            zc = centre_z + rng.uniform(-spread, spread)
            a = rng.uniform(*amp)
            w = rng.uniform(*width)
            tilt = rng.uniform(-0.025, 0.025)
            phi = bend_dir + rng.uniform(-0.9, 0.9)
            p = rng.uniform(*wrap)
            zz = zc + tilt * np.sin(ang - phi) + 0.004 * np.sin(ang * 2 + i)
            ridge = np.exp(-((z - zz) / w) ** 2) - 0.35 * np.exp(-((z - zz - w * 1.6) / (w * 0.6)) ** 2)
            out += region * a * ridge * ((0.5 + 0.5 * np.cos(ang - phi)) ** p)
        return out

    arm = (ax > 0.15) & (z < 1.43) & (z > 0.86)
    leg = (ax < 0.2) & (z < 0.93)
    torso = (ax < 0.2) & (z > 0.9) & (z < 1.5)
    arm_ang = np.arctan2(y, (x - s * 0.207) * s)
    leg_ang = np.arctan2(y, (x - s * 0.099) * s)
    for side in (-1, 1):
        A = arm & (s == side)
        Lg = leg & (s == side)
        d += folds(A, arm_ang, 1.14, 0.04, 5, np.pi / 2)
        d += folds(A, arm_ang, 1.36, 0.05, 3, np.pi / 2, amp=(0.0015, 0.003))
        d += folds(Lg, leg_ang, 0.50, 0.035, 4, -np.pi / 2)
        d += folds(Lg, leg_ang, 0.56, 0.06, 2, np.pi / 2, amp=(0.0015, 0.0028), wrap=(2.5, 4))
        d += folds(Lg, leg_ang, 0.30, 0.03, 3, 0.0, amp=(0.002, 0.0035), wrap=(0.6, 1.2))
        d += folds(Lg, leg_ang, 0.88, 0.04, 3, np.pi / 2, amp=(0.0015, 0.003))
    tor_ang = np.arctan2(y, x)
    d += folds(torso, tor_ang, 1.13, 0.025, 3, np.pi / 2, amp=(0.0018, 0.003), wrap=(1.0, 2.0))
    d += folds(torso, tor_ang, 1.13, 0.025, 3, -np.pi / 2, amp=(0.0018, 0.003), wrap=(1.0, 2.0))
    for fx, fy, fz, ph, a in [(9, 4, 6, 0.3, 0.0007), (5, 11, 3, 1.7, 0.0006), (13, 7, 10, 2.9, 0.0005), (23, 19, 17, 0.8, 0.0003)]:
        d += a * np.sin((fx * x + fy * y + fz * z) * 2 * np.pi + ph)

    def seam(dist, mask, depth=0.0013, width=0.0018):
        return mask * (-depth * np.exp(-(dist / width) ** 2) + 0.00045 * np.exp(-((np.abs(dist) - 0.0042) / 0.0016) ** 2))

    d += seam(np.abs(x), (y > 0.03) & (z > 0.92) & (z < 1.48), 0.0018, 0.0022)
    d += seam(np.abs(y), leg & (ax > 0.13) & (z > 0.3) & ((x - s * 0.099) * s > 0.03))
    d += seam(np.abs(y), arm & ((x - s * 0.207) * s > 0.03) & (z < 1.38))
    d += seam(z - 1.385, torso & (ax < 0.15))
    push(me, co, nr, d)

    # The trouser legs tucked into the boots, the sleeves into the gauntlets: pulled in, in the rest pose, and posed back.
    co, nr = arrays(me)
    r = to_rest(co)
    G = 0.0479 - 0.0702
    top = G + 0.262
    out = co.copy()
    for side in (-1, 1):
        sel = (np.sign(r[:, 0]) == side) & (r[:, 2] < top + 0.01) & (np.abs(r[:, 0]) < 0.2)
        cx, cy = side * 0.099, -0.012
        rx, ry = r[:, 0] - cx, r[:, 1] - cy
        rad = np.sqrt(rx * rx + ry * ry) + 1e-6
        t = np.clip((r[:, 2] - (G + 0.06)) / (top - (G + 0.06)), 0, 1)
        allowed = 0.048 + t * 0.012
        k = np.where(sel & (rad > allowed), allowed / rad, 1.0)
        rest = np.stack([cx + rx * k, cy + ry * k, r[:, 2]], 1)
        L = np.array(leg_matrix(side))
        posed = np.array(HIP[side]) + (rest - np.array(HIP[side])) @ L.T
        out[sel] = posed[sel]
        # (Only what is out on the arm as posed: in the rest pose the hips are as far out as the wrists.)
        sel = (np.sign(co[:, 0]) == side) & (np.abs(co[:, 0]) > 0.3) & (r[:, 2] < 0.95) & (r[:, 2] > 0.8)
        ax_, ay_ = r[:, 0] - side * 0.207, r[:, 1]
        rad = np.sqrt(ax_ * ax_ + ay_ * ay_) + 1e-6
        allowed = 0.044
        k = np.where(sel & (rad > allowed), allowed / rad, 1.0)
        rest = np.stack([side * 0.207 + ax_ * k, ay_ * k, r[:, 2]], 1)
        R = np.array(arm_matrix(side))
        posed = np.array(SHOULDER[side]) + (rest - np.array(SHOULDER[side])) @ R.T
        out[sel] = posed[sel]
    me.vertices.foreach_set("co", out.ravel())
    me.update()


def panels(hi):
    me = hi.data
    co, nr = arrays(me)
    r = to_rest(co)
    x, y, z = r[:, 0], r[:, 1], r[:, 2]
    ax = np.abs(x)
    s = np.sign(x)
    ss = _smooth
    arm_w = ss(0.148, 0.156, ax) * ss(0.86, 0.87, z) * (1 - ss(1.41, 1.43, z))
    leg_w = (1 - ss(0.195, 0.2, ax)) * (1 - ss(0.925, 0.94, z))
    tor_w = (1 - arm_w) * (1 - leg_w)
    arm_rel = (x - s * 0.207) * s
    leg_rel = (x - s * 0.099) * s
    dark = np.maximum.reduce([tor_w * ss(0.131, 0.136, ax) * ss(0.955, 0.962, z) * (1 - ss(1.355, 1.362, z)),
                              arm_w * (1 - ss(-0.03, -0.026, arm_rel)),
                              leg_w * (1 - ss(-0.04, -0.036, leg_rel)) * ss(0.3, 0.32, z) * (1 - ss(0.78, 0.8, z))])
    acc = np.maximum.reduce([arm_w * ss(0.015, 0.018, arm_rel) * (1 - ss(0.006, 0.0075, np.abs(y))) * (1 - ss(1.36, 1.37, z)),
                             leg_w * ss(0.015, 0.018, leg_rel) * (1 - ss(0.006, 0.0075, np.abs(y))) * ss(0.3, 0.31, z),
                             tor_w * (1 - ss(0.104, 0.108, ax)) * ss(1.429, 1.432, z) * (1 - ss(1.467, 1.47, z))])
    if "Panel" in me.color_attributes:
        me.color_attributes.remove(me.color_attributes["Panel"])
    attr = me.color_attributes.new("Panel", 'FLOAT_COLOR', 'POINT')
    cols = np.zeros((len(x), 4), np.float32)
    cols[:, 0] = dark
    cols[:, 1] = acc
    cols[:, 3] = 1
    attr.data.foreach_set("color", cols.ravel())
    me.update()


def build_body():
    clear_suit()
    M = materials()
    hi = build_volume(M)
    detail(hi)
    panels(hi)
    tag(hi, "cloth")
    return M
