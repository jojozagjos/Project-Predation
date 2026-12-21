# The suit made ready for the game, light: run after suitlib.py, build_body.py, build_gear.py and surface.py, in the same namespace.
#
#   rig_apose()   the rig's bones where the model's limbs are (the A-pose)
#   make_low()    a light copy of every full-detail part, to a budget
#   unwrap_all()  UVs: every gear piece in one atlas, the cloth in its own
#   bake_all()    from the full detail onto the light copies: normals (shape and the material's grain) and detail (light and dark,
#                 ambient occlusion, grime), and the cloth's colour panels
#   export_suit() the pieces merged into a few meshes -- by the bone they ride (or bent by the bones), and by the upgrade tiers that
#                 show them -- each corner carrying what it is made of (its colour, which the game sets) and how rough it is; the lamp's
#                 lens (lit), the visor (glass) and the printed patches each on their own
#
# Budget: about fifteen thousand triangles issued and a dozen-odd meshes (it was forty thousand and seventy-four).

import struct, os

GAME_DIR = r"C:\Dev\Project-Predation\Assets\Models\Suit"
TEX_DIR = r"C:\Dev\Project-Predation\Assets\Textures\suit"
BONES = ["pelvis", "spine", "chest", "neck", "head",
         "shoulder_left", "upper_arm_left", "lower_arm_left", "hand_left",
         "shoulder_right", "upper_arm_right", "lower_arm_right", "hand_right",
         "upper_leg_left", "lower_leg_left", "foot_left",
         "upper_leg_right", "lower_leg_right", "foot_right"]
ROLES = ["SuitCloth", "HardShell", "HardDark", "HardAccent", "Tank", "Rubber", "BootSole", "Strap", "Pad", "Glove", "Fitting", "Visor", "LampLens", "Hose", "Patch", "Overall",
         "WorkTrim", "WorkHard", "WorkBoot", "WorkGlove", "WorkGlass", "WorkKnit", "WorkFrame", "WorkWarm"]
ROUGH = {"SuitCloth": 0.88, "HardShell": 0.4, "HardDark": 0.45, "HardAccent": 0.45, "Tank": 0.5, "Rubber": 0.7, "BootSole": 0.9, "Strap": 0.6, "Pad": 0.55,
         "Glove": 0.75, "Fitting": 0.35, "Visor": 0.03, "LampLens": 0.1, "Hose": 0.7, "Patch": 0.8, "Overall": 0.9,
         "WorkTrim": 0.8, "WorkHard": 0.5, "WorkBoot": 0.7, "WorkGlove": 0.75, "WorkGlass": 0.1, "WorkKnit": 0.95, "WorkFrame": 0.6, "WorkWarm": 0.95}
# How a piece's surface is finished, past its role's colour: 1 lit (the lamp's lens), 2 glass (the visor).
FINISH = {"LampLens": 1, "Visor": 2}
ATLAS = 2048
RAYS = ("visible_camera", "visible_diffuse", "visible_glossy", "visible_transmission", "visible_volume_scatter", "visible_shadow")
# The light copies' budget (the whole suit about fifteen thousand triangles as issued, a game's crew member): the big soft parts -- the
# cloth, the hands, the gauntlets, the boots -- remeshed to an even grid of quads this many (as a game's model is built, not the tangle a
# reducer leaves), every other part reduced to a share of triangles by its size, the helmet's shell (hard and open) by its own.
QUADS = {"SuitHigh": 1900, "Gauntlet": 170, "Boot": 330, "WorkCloth": 1600, "WorkBoot": 330}
# (The hands reduced, not remeshed: at the grain a remesh can close, the fingers' gaps closed and two fingers ran into one.)
# (The thin rims and caps their own: by size, the visor's rim kept 88 of its 3900 and its inner edge went jagged, the toe cap 72 and the boot
# poked through it, the neck's gaiter a ribbed tube with a hole in it -- you, 2026-12-06.)
TRIS = {"Helmet": 1800, "Glove": 2000, "VisorGasket": 900, "ToeCap": 360, "HeelCap": 260, "NeckGaiter": 1100, "NeckRing": 360, "SealCollar": 360, "HelmetBase": 300,
        # (The printed patches fine enough to follow the curve under them: at forty triangles a patch was its rim and its middle, flat
        # between, and across the arm the sleeve came up through all of it but the middle -- you, 2026-12-07.)
        "ChestPatch": 500, "NameTape": 500, "SleevePatch": 600, "HelmetNumber": 200,
        # (The suit locker's other kinds -- build_options.py -- and the work clothes.)
        "HelmetCrown": 500, "VisorBars": 320, "PackFrame": 1000, "PackTanks": 700, "PackStraps": 500, "Gaiter": 600, "GaiterStraps": 400, "ShaftPlate": 220,
        "HandShield": 220, "FingerPads": 480, "CuffStraps": 420, "WorkGlove": 2000, "WorkCollar": 320, "WorkHood": 1500, "WorkWarmer": 1500, "WorkGoggles": 900, "WorkLens": 300, "WorkGoggleStrap": 500, "InsulationSleeve": 620}
PER_M2 = 3000
# How near a part's bake reaches, where the usual reach would catch the next surface: between the fingers, under a thin rim, at a strap's edge.
CAGE = {"Glove": 0.003, "HelmetJaw": 0.004, "HelmetBrow": 0.004, "VisorGasket": 0.004, "Harness": 0.005, "Belt": 0.005, "WorkGlove": 0.003, "WorkBelt": 0.005,
        "RigWeb": 0.005, "VestStrap": 0.004, "CuffStraps": 0.004, "FingerPads": 0.002}

LP = bpy.data.collections.get("SuitGame") or bpy.data.collections.new("SuitGame")
if LP.name not in bpy.context.scene.collection.children:
    bpy.context.scene.collection.children.link(LP)


def rig_apose():
    rig = bpy.data.objects["SuitRig"]
    for o in bpy.context.selected_objects:
        o.select_set(False)
    bpy.context.view_layer.objects.active = rig
    rig.select_set(True)
    bpy.ops.object.mode_set(mode='EDIT')
    eb = rig.data.edit_bones
    h = H
    sh_z = SHOULDER[1].z
    elbow, wrist, finger = sh_z - 0.186 * h, sh_z - 0.332 * h, sh_z - 0.422 * h
    knee, ankle = 0.53 * h - 0.2512 * h, 0.53 * h - 0.5034 * h
    for s, side in ((-1, "left"), (1, "right")):
        x = s * 0.115 * h
        for name, a, b in (("upper_arm_", sh_z, elbow), ("lower_arm_", elbow, wrist), ("hand_", wrist, finger)):
            eb[name + side].head = pose_arm((x, 0, a), s)
            eb[name + side].tail = pose_arm((x, 0, b), s)
        hx = s * 0.055 * h
        for name, a, b in (("upper_leg_", 0.53 * h, knee), ("lower_leg_", knee, ankle)):
            eb[name + side].head = pose_leg((hx, 0, a), s)
            eb[name + side].tail = pose_leg((hx, 0, b), s)
        eb["foot_" + side].head = pose_leg((hx, 0, ankle), s)
        eb["foot_" + side].tail = pose_leg((hx, 0.15, 0.02), s)
    bpy.ops.object.mode_set(mode='OBJECT')


def tris(me):
    return sum(len(p.vertices) - 2 for p in me.polygons)


def area(me):
    return sum(p.area for p in me.polygons)


def decimate_to(low, target):
    t = tris(low.data)
    if t > target:
        dm = low.modifiers.new("Dec", "DECIMATE")
        dm.ratio = target / t
        bake_modifiers(low)
    if tris(low.data) > target * 1.3:
        # (A boolean's tangle of slivers will not collapse: made one clean surface first, then reduced.)
        r = low.modifiers.new("Remesh", "REMESH")
        r.mode = 'VOXEL'
        r.voxel_size = 0.001 if max(low.dimensions) < 0.15 else 0.002
        bake_modifiers(low)
        t = tris(low.data)
        if t > target:
            dm = low.modifiers.new("Dec", "DECIMATE")
            dm.ratio = target / t
            bake_modifiers(low)


def remesh_quads(low, faces):
    # An even grid of quads over the part, this many: made one clean closed surface first (QuadriFlow will have nothing else), reduced
    # instead if it still will not.
    r = low.modifiers.new("Remesh", "REMESH")
    r.mode = 'VOXEL'
    r.voxel_size = 0.002
    s = low.modifiers.new("Smooth", "SMOOTH")
    s.iterations = 2
    bake_modifiers(low)
    for o in bpy.context.selected_objects:
        o.select_set(False)
    low.select_set(True)
    bpy.context.view_layer.objects.active = low
    done = bpy.ops.object.quadriflow_remesh(target_faces=faces, use_mesh_symmetry=False, use_preserve_sharp=False, use_preserve_boundary=False,
                                            mode='FACES', seed=0)
    if done != {'FINISHED'}:
        decimate_to(low, faces * 2)


def make_low_one(ob):
    # A full-detail part's light copy, to its budget.
    replace("LP_" + ob.name)
    me = ob.data.copy()
    me.transform(ob.matrix_world)
    low = bpy.data.objects.new("LP_" + ob.name, me)
    LP.objects.link(low)
    for k in ("suit_part", "suit_bone", "suit_upgrade", "suit_tier", "suit_tier_max", "suit_weights", "suit_print", "suit_role_name", "suit_digits", "suit_side", "suit_like",
              "suit_stiff", "suit_to_atlas"):
        if k in ob:
            low[k] = ob[k]
    # (What it is made of, from its own material -- before the bake gives the full-detail part a bake material in its place.)
    low["suit_role_name"] = ob.get("suit_role_name") or role_of(ob)
    low["suit_sources"] = ob.name
    kind = ob.name.split("_")[0]
    if kind in CAGE:
        low["suit_cage"] = CAGE[kind]
    if kind in QUADS:
        remesh_quads(low, QUADS[kind])
    else:
        decimate_to(low, TRIS.get(kind) or int(np.clip(area(me) * PER_M2, 40, 450)))
    # Shaded smooth, its hard edges (the plates' rims, the sole's edge) kept sharp: flat, every face showed.
    low.data.shade_smooth()
    low.data.set_sharp_from_angle(angle=math.radians(48))
    low["suit_atlas"] = 1 if ob.name == "SuitHigh" else int(ob.get("suit_to_atlas", 0))
    return low


def make_low():
    # A light copy of every full-detail part.
    for ob in list(LP.objects):
        bpy.data.objects.remove(ob, do_unlink=True)
    made = []
    for ob in list(COLL.objects):
        if "suit_part" in ob and ob.type == 'MESH':
            low = make_low_one(ob)
            made.append((low.name, tris(low.data)))
    lift_prints()
    return made


# What each printed patch lies on, in the game's copy, and how far clear of it it is kept.
PRINTS_ON = {"ChestPatch": ("LP_ChestPlate", 0.0016), "NameTape": ("LP_ChestPlate", 0.0016), "SleevePatch": ("LP_SuitHigh", 0.003),
             "HelmetNumber": ("LP_Helmet", 0.0012), "HelmetNumber_2": ("LP_Helmet_2", 0.0012)}


def lift_prints(names=None):
    # The printed patches lifted clear of the light copy of what they lie on: that is coarser than the full-detail surface they were laid
    # on, and bulged up through them -- the end of the CIRRA mark sank into the chest plate (you, 2026-12-06). Each corner is lifted as far
    # as the furthest-sunk corner within a patch's thickness of it, so the patch's face and back go up together.
    from mathutils.bvhtree import BVHTree
    from mathutils.kdtree import KDTree
    dg = bpy.context.evaluated_depsgraph_get()
    for name, (under, clear) in PRINTS_ON.items():
        if names is not None and name not in names:
            continue
        ob, src = LP.objects.get("LP_" + name), LP.objects.get(under)
        if ob is None or src is None:
            continue
        tree = BVHTree.FromObject(src, dg)
        vs = ob.data.vertices
        need, normal = np.zeros(len(vs)), [Vector((0, 0, 0))] * len(vs)
        for v in vs:
            p, n, _, _ = tree.find_nearest(v.co)
            if p is not None:
                need[v.index] = max(0.0, clear - (v.co - p).dot(n))
                normal[v.index] = n
        kd = KDTree(len(vs))
        for v in vs:
            kd.insert(v.co, v.index)
        kd.balance()
        lifts = [max(need[i] for _, i, _ in kd.find_range(v.co, 0.003)) for v in vs]
        for v, lift_ in zip(vs, lifts):
            v.co = v.co + normal[v.index] * lift_


def remake_prints():
    # The printed patches' light copies made again (after they are moved on the model): they take no part of the baked atlases (the
    # game prints them), so nothing need be baked again for them.
    for ob in [o for o in COLL.objects if "suit_print" in o]:
        low = make_low_one(ob)
        lift_prints()
        print_uv(low)
        # (An atlas place it never uses, nought wide: a new layer copies the print's, which is the whole square.)
        uv = low.data.uv_layers.new(name="UV")
        for loop_uv in uv.data:
            loop_uv.uv = (0.0, 0.0)


def unwrap(obs):
    if bpy.context.object and bpy.context.object.mode != 'OBJECT':
        bpy.ops.object.mode_set(mode='OBJECT')
    for o in bpy.context.selected_objects:
        o.select_set(False)
    for ob in obs:
        ob.hide_viewport = False
        ob.select_set(True)
        for layer in list(ob.data.uv_layers):
            ob.data.uv_layers.remove(layer)
        ob.data.uv_layers.new(name="UV")
    bpy.context.view_layer.objects.active = obs[0]
    bpy.ops.object.mode_set(mode='EDIT')
    bpy.ops.mesh.select_all(action='SELECT')
    bpy.ops.uv.smart_project(angle_limit=math.radians(60), island_margin=0.003)
    bpy.ops.uv.pack_islands(margin=0.002)
    bpy.ops.object.mode_set(mode='OBJECT')


def unwrap_all():
    gear = [ob for ob in LP.objects if ob["suit_atlas"] == 0]
    cloth = [ob for ob in LP.objects if ob["suit_atlas"] == 1]
    unwrap(gear)
    unwrap(cloth)
    for ob in LP.objects:
        if "suit_print" in ob:
            print_uv(ob)


def print_uv(ob):
    # A printed patch: its own whole square of its own texture, the game's print on it -- laid the right way round as one looks at the
    # patch (its right across, its top up), and how wide it is for its height, so the game prints it unstretched.
    arm_out, arm_up = arm_matrix(-1, 1) @ Vector((-1, 0, 0)), arm_matrix(-1, 1) @ Z_
    frames = {"ChestPatch": (Y_, Z_), "NameTape": (Y_, Z_), "SleevePatch": (arm_out, arm_up), "HelmetNumber": (-X_, Z_)}
    out_, up = frames[ob.name[3:].split("_")[0]]
    right = np.array(up.cross(out_))
    up = np.array(up)
    co = np.array([v.co for v in ob.data.vertices])
    u, v = co @ right, co @ up
    u = (u - u.min()) / max(np.ptp(u), 1e-6)
    v_ = (v - v.min()) / max(np.ptp(v), 1e-6)
    ob["suit_print_aspect"] = float(np.ptp(co @ right) / max(np.ptp(v), 1e-6))
    uv = ob.data.uv_layers.new(name="Print")
    for li, loop in enumerate(ob.data.loops):
        uv.data[li].uv = (u[loop.vertex_index], v_[loop.vertex_index])


def new_image(name, colour):
    img = bpy.data.images.get(name)
    if img:
        bpy.data.images.remove(img)
    img = bpy.data.images.new(name, ATLAS, ATLAS, alpha=False, float_buffer=False)
    img.pixels[:] = list(colour) * (ATLAS * ATLAS)
    return img


def target_material(img):
    m = bpy.data.materials.get("BakeTarget") or bpy.data.materials.new("BakeTarget")
    m.use_nodes = True
    nt = m.node_tree
    node = nt.nodes.get("Target") or nt.nodes.new("ShaderNodeTexImage")
    node.name = "Target"
    node.image = img
    nt.nodes.active = node
    return m


def select_only(obs, active):
    for o in bpy.context.selected_objects:
        o.select_set(False)
    for o in obs:
        o.hide_viewport = False
        o.hide_render = False
        o.select_set(True)
    bpy.context.view_layer.objects.active = active


def bake_one(ob, img, kind):
    # One light piece, from its full-detail part, into its atlas.
    ob.data.materials.clear()
    ob.data.materials.append(target_material(img))
    bk = bpy.context.scene.render.bake
    bk.use_selected_to_active = True
    bk.cage_extrusion = ob.get("suit_cage", 0.012)
    bk.max_ray_distance = ob.get("suit_cage", 0.012) * 3.3
    bk.margin = 4
    bk.use_clear = False
    sources = [bpy.data.objects[n] for n in ob["suit_sources"].split(",")]
    select_only(sources + [ob], ob)
    if kind == 'NORMAL':
        bpy.ops.object.bake(type='NORMAL', normal_space='TANGENT')
        return
    # The detail's shade (ambient occlusion) only from what is worn with it: not from the light copies lying over everything, nor from
    # the other upgrades' parts (a pauldron over the shoulder cap would darken the cap for everybody who has not got one).
    # (The work clothes are worn without the suit, and it without them.)
    clothes = 3
    worn_with = lambda o: (o.get("suit_to_atlas", 0) == clothes) == (ob["suit_atlas"] == clothes)
    unseen = [o for o in LP.objects] + [o for o in COLL.objects if o.type == 'MESH' and o not in sources and (o.get("suit_upgrade") or not worn_with(o))]
    for o in unseen:
        for r in RAYS:
            setattr(o, r, False)
    try:
        bpy.ops.object.bake(type='EMIT')
    finally:
        for o in unseen:
            for r in RAYS:
                setattr(o, r, True)


def save(img, name):
    os.makedirs(TEX_DIR, exist_ok=True)
    img.filepath_raw = os.path.join(TEX_DIR, name + ".png")
    img.file_format = 'PNG'
    img.save()


def panel_material():
    # The cloth's colour panels, from its full-detail vertex colours, given off as light.
    em = bpy.data.materials.get("PanelEmit") or bpy.data.materials.new("PanelEmit")
    em.use_nodes = True
    nt = em.node_tree
    nt.nodes.clear()
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    vc = nt.nodes.new("ShaderNodeVertexColor")
    vc.layer_name = "Panel"
    es = nt.nodes.new("ShaderNodeEmission")
    nt.links.new(vc.outputs["Color"], es.inputs["Color"])
    nt.links.new(es.outputs[0], out.inputs["Surface"])
    return em


def bake_steps(which=("gear", "cloth"), kinds=("NORMAL", "EMIT")):
    # The bake, a piece at a time: yields what it has just done, so a timer can run it (bake_in_background) a step a tick, or
    # bake_all straight through.
    sc = bpy.context.scene
    sc.render.engine = 'CYCLES'
    sc.cycles.samples = 16
    sc.cycles.device = 'CPU'
    # The whole full-detail suit in the render, whatever a preview left hidden: the shade each part takes is from the parts round it.
    for ob in COLL.objects:
        if ob.type == 'MESH' and "suit_part" in ob:
            ob.hide_render = False
    assign_bake_materials()
    for atlas, key in (("gear", 0), ("cloth", 1), ("extra", 2), ("clothes", 3)):
        if atlas not in which:
            continue
        # (Not the printed patches: they take nothing from the atlases, and baked, they would paint over them.)
        obs = [ob for ob in LP.objects if ob["suit_atlas"] == key and "suit_print" not in ob]
        for kind, suffix, fill in (("NORMAL", "n", (0.5, 0.5, 1.0, 1.0)), ("EMIT", "d", (1.0, 1.0, 1.0, 1.0))):
            if kind not in kinds:
                continue
            name = "suit_%s_%s" % (atlas, suffix)
            img = new_image(name, fill)
            for i, ob in enumerate(obs):
                bake_one(ob, img, kind)
                yield "%s %d/%d %s" % (name, i + 1, len(obs), ob.name)
            save(img, name)
            yield "saved " + name
    if "cloth" in which:
        hi = bpy.data.objects["SuitHigh"]
        hi.data.materials.clear()
        hi.data.materials.append(panel_material())
        p = new_image("suit_cloth_panel", (0.0, 0.0, 0.0, 1.0))
        bake_one(bpy.data.objects["LP_SuitHigh"], p, 'EMIT')
        save(p, "suit_cloth_panel")
        yield "saved suit_cloth_panel"
    # (Every part its own material again: SuitHigh's panels too.)
    restore_materials()


def bake_all(which=("gear", "cloth")):
    for _ in bake_steps(which):
        pass


def game_steps(remake=True, kinds=("NORMAL", "EMIT")):
    # The light copies made again and unwrapped (when remake), then the bake, a step at a time.
    if remake:
        made = make_low()
        yield "made %d light pieces, %d triangles" % (len(made), sum(t for _, t in made))
        unwrap_all()
        yield "unwrapped"
        yield "weighted %d pieces" % assign_weights()
    yield from bake_steps(kinds=kinds)


def model_steps():
    # The whole suit built again from these scripts, a part at a time: the body, its gear, its markings, the rig in its pose.
    M = build_body()
    yield "built the body"
    build_gear(M)
    yield "built the gear"
    build_markings(M)
    yield "built the markings"
    rig_apose()
    yield "posed the rig"


def run_in_background(log_path, steps, then_export=False):
    # Steps (a generator: each yields what it has just done) run by a timer, a step a tick, so Blender -- and whoever asked it -- is
    # never left waiting on one long call: each step, and any error, written to log_path as it happens; the export after, when asked.
    with open(log_path, "w") as f:
        f.write("started\n")

    def note(text):
        with open(log_path, "a") as f:
            f.write(text + "\n")

    def tick():
        try:
            note(next(steps))
            return 0.01
        except StopIteration:
            # (A failure in the export written down too: raised from here, it went unseen and the log simply stopped.)
            try:
                if then_export:
                    note("exported %s" % (export_suit(),))
                note("done")
            except Exception:
                import traceback
                note("FAILED\n" + traceback.format_exc())
        except Exception:
            import traceback
            note("FAILED\n" + traceback.format_exc())
        return None

    bpy.app.timers.register(tick, first_interval=0.1)


def bake_in_background(log_path, then_export=True, remake=False, kinds=("NORMAL", "EMIT")):
    # The bake (remake: the light copies made again first), in the background, the export after.
    run_in_background(log_path, game_steps(remake, kinds), then_export)


# --- Weights and export ------------------------------------------------------------------------------------------------------------------
def bone_segments():
    rig = bpy.data.objects["SuitRig"]
    return [(np.array(rig.matrix_world @ rig.data.bones[n].head_local), np.array(rig.matrix_world @ rig.data.bones[n].tail_local)) for n in BONES]


def distance_weights(co, segs, bones=None, power=6.0):
    # Each point to its nearest bones (of `bones`, all if none), by distance to each bone's length, the nearest weighing most: only
    # where Blender's own weights found nothing.
    d = np.full((len(co), len(segs)), 1e3, np.float32)
    for j, (a, b) in enumerate(segs):
        if bones and BONES[j] not in bones:
            continue
        ab = b - a
        t = np.clip(((co - a) @ ab) / max(float(ab @ ab), 1e-9), 0, 1)
        d[:, j] = np.linalg.norm(co - (a + np.outer(t, ab)), axis=1)
    return 1.0 / np.maximum(d, 0.004) ** power


# --- How each piece bends -------------------------------------------------------------------------------------------------------------------
# The cloth, the gloves and their gauntlets weighted by Blender (bone heat: as a skin, smooth across each joint), the boots by height; the
# boots and gloves only by the bones of their own leg or arm (the shaft and the gauntlet bending with the shin and the forearm, so they
# stay with the trouser and the sleeve). Everything else on the body takes the weights of the surface it lies on -- the harness, the
# plates, the pack, the pouches, the pads -- so nothing comes away from it however the body bends. A hard part takes partly one set over
# it all (how much: STIFF), so it moves much as one piece with the surface under it; a strap follows it point by point. The helmet rides
# the head; the hose runs from the pack's weights at one end to the head's at the other.
RIGID = {"head"}
# (Only half stiff even for a plate: wholly stiff, a plate over a joint -- a thigh pad over the hip -- took a movement halfway between the
# bones under it and stood off both. A patch follows what it is printed on point by point. The pack and its tanks: one block, on the
# trunk -- assign_weights.)
STIFF = {"HardShell": 0.5, "HardDark": 0.5, "HardAccent": 0.5, "Tank": 1.0, "Fitting": 1.0, "Patch": 0.0, "Pad": 0.3, "Glove": 0.0, "Rubber": 0.3,
         "BootSole": 0.6, "Visor": 1.0, "LampLens": 1.0}
WEIGHTS = {}   # by light piece: (vertices, bones) weights


def vertex_coords(ob):
    co = np.empty(len(ob.data.vertices) * 3, np.float32)
    ob.data.vertices.foreach_get("co", co)
    return co.reshape(-1, 3)


def heat_weights(ob, bones):
    # Blender's bone heat weights for a closed mesh, from `bones` only (the rest set not to deform for it); a point it could not reach
    # weighted by distance to those bones instead.
    rig = bpy.data.objects["SuitRig"]
    deform = {b.name: b.use_deform for b in rig.data.bones}
    for b in rig.data.bones:
        b.use_deform = b.name in bones
    ob.vertex_groups.clear()
    for o in bpy.context.selected_objects:
        o.select_set(False)
    ob.hide_viewport = False
    rig.hide_viewport = False
    ob.select_set(True)
    rig.select_set(True)
    bpy.context.view_layer.objects.active = rig
    bpy.ops.object.parent_set(type='ARMATURE_AUTO')
    for b in rig.data.bones:
        b.use_deform = deform[b.name]
    W = np.zeros((len(ob.data.vertices), len(BONES)), np.float32)
    index = {vg.index: BONES.index(vg.name) for vg in ob.vertex_groups if vg.name in BONES}
    for v in ob.data.vertices:
        for g in v.groups:
            if g.group in index:
                W[v.index, index[g.group]] = g.weight
    # (The weights kept, the armature let go: the game does the bending.)
    for m in [m for m in ob.modifiers if m.type == 'ARMATURE']:
        ob.modifiers.remove(m)
    matrix = ob.matrix_world.copy()
    ob.parent = None
    ob.matrix_world = matrix
    missing = W.sum(1) < 1e-4
    if missing.any():
        W[missing] = distance_weights(vertex_coords(ob)[missing], bone_segments(), bones)
    return W


def surface_weights(ob, sources, stiff, near=1):
    # The weights of the nearest point on any of `sources`' surfaces (light pieces already weighted: the cloth, the plates over it),
    # blended from the corners of the face it lies in -- or of the `near` nearest corners, the nearer counting the more, for a piece
    # that has to bend evenly along its length -- drawn together over the piece by `stiff`. (From the one nearest corner, a print on
    # the sleeve moved as that corner did while the cloth under it moved as its face did, and the two went through each other --
    # you, 2026-12-07: the CIRRA mark on the arm.)
    from mathutils.kdtree import KDTree
    if near <= 1:
        at = surface_sampler(sources)
        W = np.array([at(p)[0] for p in vertex_coords(ob)], np.float32)
    else:
        src_co = np.concatenate([vertex_coords(src) for src in sources])
        src_W = np.concatenate([WEIGHTS[src.name] for src in sources])
        tree = KDTree(len(src_co))
        for i, p in enumerate(src_co):
            tree.insert(p, i)
        tree.balance()
        W = np.zeros((len(ob.data.vertices), src_W.shape[1]), np.float32)
        for v, p in enumerate(vertex_coords(ob)):
            found = tree.find_n(p, near)
            share = np.array([1.0 / max(d, 1e-4) for _, _, d in found], np.float32)
            W[v] = (share[:, None] * src_W[[i for _, i, _ in found]]).sum(0) / share.sum()
    return stiff * W.mean(0, keepdims=True) + (1.0 - stiff) * W


def surface_sampler(sources):
    # A lookup for the nearest point on any of `sources`' faces: the weights there (its corners' blended by where in the face it
    # lies) and how far it is.
    from mathutils import Vector
    from mathutils.bvhtree import BVHTree
    from mathutils.interpolate import poly_3d_calc
    surfaces = []
    for src in sources:
        co = vertex_coords(src)
        faces = [tuple(p.vertices) for p in src.data.polygons]
        surfaces.append((BVHTree.FromPolygons([Vector(c) for c in co], faces), co, faces, WEIGHTS[src.name]))

    def at(p):
        best = None
        for tree, co, faces, W in surfaces:
            hit, _, face, d = tree.find_nearest(Vector(p))
            if hit is not None and (best is None or d < best[0]):
                corners = faces[face]
                share = np.array(poly_3d_calc([Vector(co[i]) for i in corners], hit), np.float32)
                best = (d, (share[:, None] * W[list(corners)]).sum(0))
        return best[1], best[0]
    return at


TRUNK = ("pelvis", "spine", "chest")


def trunk_only(W):
    # One set of weights, the trunk's bones' only (the pack would warp with the shoulders and the arms the back's cloth also follows).
    keep = np.zeros(len(BONES), np.float32)
    for name in TRUNK:
        keep[BONES.index(name)] = 1.0
    w = W.mean(0) * keep
    return (w / max(float(w.sum()), 1e-9))[None, :]


# What is fixed to the chest plate, and moves as it does, not with the cloth.
PLATE_BORNE = ("LP_ChestPatch", "LP_NameTape", "LP_ChestUnit", "LP_Rebreather")


def under_plates(cloth, plates):
    # The cloth's points behind a plate (straight in from the front or the back) take its weights, and those near its edge some of them,
    # so the plate and the cloth under it never move apart and the cloth never comes up through it.
    from mathutils import Vector
    from mathutils.bvhtree import BVHTree
    W = WEIGHTS[cloth.name]
    co = vertex_coords(cloth)
    trees = [(BVHTree.FromPolygons([Vector(c) for c in vertex_coords(p)], [tuple(f.vertices) for f in p.data.polygons]), WEIGHTS[p.name][0])
             for p in plates]
    for v, p in enumerate(co):
        p = Vector(p)
        best = None
        for tree, row in trees:
            hit, _, _, d = tree.find_nearest(p)
            if hit is not None and (best is None or d < best[0]):
                ahead = Vector((0.0, 1.0 if hit.y > p.y else -1.0, 0.0))
                best = (d, row, tree.ray_cast(p, ahead, 0.05)[0] is not None)
        d, row, behind = best
        t = 1.0 if behind and d < 0.03 else 1.0 - float(smoothstep(np.array([d]), 0.01, 0.06)[0])
        W[v] = t * row + (1.0 - t) * W[v]


def legs_off_the_waist(W, co):
    # The thighs' pull on the cloth let go of by the belt, the hips' instead: bone heat carried it up past the waist, and with the knees
    # drawn up (swimming's kick) the waist was pulled in from under the belt's pouches, which hung in the water round it (you, 2026-12-13).
    keep = 1.0 - smoothstep(co[:, 2], 0.94, 1.05)
    for side in ("left", "right"):
        leg = BONES.index("upper_leg_" + side)
        W[:, BONES.index("pelvis")] += W[:, leg] * (1.0 - keep)
        W[:, leg] *= keep
    return W


def assign_weights():
    # Every light piece's weights (WEIGHTS), the surfaces first, then what lies on them.
    WEIGHTS.clear()
    cloth = LP.objects["LP_SuitHigh"]
    WEIGHTS[cloth.name] = legs_off_the_waist(heat_weights(cloth, set(BONES)), vertex_coords(cloth))
    for side in ("left", "right"):
        # A boot by height: its shaft with the shin, its foot with the foot, the one into the other across the ankle (weighted by heat,
        # the shaft went with the foot -- the foot's bone is the one inside it -- and lying down, with the foot pointed back, it swung away
        # from the trouser).
        boot = LP.objects["LP_Boot_" + side]
        z = vertex_coords(boot)[:, 2]
        W = np.zeros((len(z), len(BONES)), np.float32)
        W[:, BONES.index("lower_leg_" + side)] = smoothstep(z, 0.07, 0.12)
        W[:, BONES.index("foot_" + side)] = 1.0 - W[:, BONES.index("lower_leg_" + side)]
        WEIGHTS[boot.name] = W
        glove = LP.objects["LP_Glove_" + side]
        WEIGHTS[glove.name] = heat_weights(glove, {"lower_arm_" + side, "hand_" + side})
        gauntlet = LP.objects["LP_Gauntlet_" + side]
        WEIGHTS[gauntlet.name] = heat_weights(gauntlet, {"lower_arm_" + side, "hand_" + side})
    pack = LP.objects.get("LP_Pack")
    # What lies on the body takes the weights of the outermost surface under it: the cloth, or the plates over the cloth (the plates
    # first, from the cloth), so the patches, the regulator and the harness move with the plate they lie on.
    plates = [LP.objects[n] for n in ("LP_ChestPlate", "LP_BackPlate") if n in LP.objects]
    # Each plate one hard block on the trunk, and the cloth under it with it (half-stiff, the plate bent with the cloth, the name tape on
    # it and the regulator moving about -- you, 2026-12-07), eased back to the cloth's own over a few centimetres past its edge.
    for plate in plates:
        WEIGHTS[plate.name] = np.repeat(trunk_only(surface_weights(plate, [cloth], 1.0)), len(plate.data.vertices), axis=0)
    if plates:
        under_plates(cloth, plates)
    for name in PLATE_BORNE:
        piece = LP.objects.get(name)
        if piece is not None:
            WEIGHTS[name] = np.repeat(WEIGHTS["LP_ChestPlate"][:1], len(piece.data.vertices), axis=0)
    # The pack and its tanks as one block on the trunk (each with its own weights, they moved apart, the one through the other).
    if pack is not None:
        WEIGHTS[pack.name] = np.repeat(trunk_only(surface_weights(pack, [cloth], 1.0)), len(pack.data.vertices), axis=0)
        for piece in [o for o in LP.objects if o.name == "LP_PackTanks" or o.name.startswith("LP_LampCell")]:
            WEIGHTS[piece.name] = np.repeat(WEIGHTS[pack.name][:1], len(piece.data.vertices), axis=0)
    # Each pouch on the belt, and its flap with it, as one block on the hips: weighted corner by corner from the cloth, it stretched as the
    # body moved (you, 2026-12-06: the pouches at the back).
    for pouch in [o for o in LP.objects if o.name.startswith("LP_Pouch_")]:
        row = trunk_only(surface_weights(pouch, [cloth], 1.0))
        for piece in (pouch, LP.objects.get(pouch.name.replace("Pouch_", "PouchFlap_"))):
            if piece is not None:
                WEIGHTS[piece.name] = np.repeat(row, len(piece.data.vertices), axis=0)
    clothes = LP.objects.get("LP_WorkCloth")
    if clothes is not None:
        WEIGHTS[clothes.name] = legs_off_the_waist(heat_weights(clothes, set(BONES)), vertex_coords(clothes))
    for ob in LP.objects:
        if ob.name in WEIGHTS:
            continue
        if ob.get("suit_like") and ob.get("suit_bone", "") not in RIGID:
            # (One of the locker's other kinds, or the work clothes': as what it takes the place of, or lies on, is weighted.)
            WEIGHTS[ob.name] = surface_weights(ob, [LP.objects[ob["suit_like"]]], ob.get("suit_stiff", 0.0))
            continue
        bone = ob.get("suit_bone", "")
        n = len(ob.data.vertices)
        W = np.zeros((n, len(BONES)), np.float32)
        if bone in RIGID:
            W[:, BONES.index(bone)] = 1.0
        elif ob.get("suit_weights") == "neck":
            t = np.clip((vertex_coords(ob)[:, 2] - 1.46) / 0.08, 0, 1)
            W[:, BONES.index("chest")] = np.clip(1 - 2 * t, 0, 1)
            W[:, BONES.index("head")] = np.clip(2 * t - 1, 0, 1)
            W[:, BONES.index("neck")] = 1 - W[:, BONES.index("chest")] - W[:, BONES.index("head")]
        elif ob.name == "LP_AirHose" and pack is not None:
            # From the pack's weights where it leaves the pack to the head's where it goes into the helmet, along its length.
            co = vertex_coords(ob)
            t = smoothstep(co[:, 2], 1.47, 1.53)[:, None]
            head = np.zeros((1, len(BONES)), np.float32)
            head[0, BONES.index("head")] = 1.0
            W = (1 - t) * WEIGHTS[pack.name][:1] + t * head
        else:
            role = ob.get("suit_role_name", "")
            if bone.startswith("foot_"):
                source = LP.objects["LP_Boot_" + bone[5:]]
            elif bone.startswith("hand_"):
                source = LP.objects["LP_Glove_" + bone[5:]]
            else:
                source = cloth
            if ob.name.startswith(("LP_Harness", "LP_Belt")):
                # A strap: from the cloth alone, a few points' worth at a time. (From the nearest point of the cloth or the plates, one
                # point each, its weights went from the plate's to the cloth's and back along it, and it bent in a zigzag.)
                W = surface_weights(ob, [cloth], STIFF.get(role, 0.0), near=12)
            else:
                W = surface_weights(ob, [source] if source is not cloth else [cloth] + plates, STIFF.get(role, 0.0))
        WEIGHTS[ob.name] = W
    return len(WEIGHTS)


# --- The hands' grip -----------------------------------------------------------------------------------------------------------------------
# A glove's fingers curled round a handle, as a blend shape over its relaxed hand (the game takes each hand between the two by what it is
# doing: holding a weapon or a thing, on a ladder, empty). Each joint bends this much further, knuckle first (degrees); the thumb less.
GRIP_FINGER = (38.0, 48.0, 32.0)
GRIP_THUMB = (10.0, 30.0, 26.0)


def rotate_about(p, axis, angle):
    # Points (rows) turned about an axis through the origin by an angle each (Rodrigues).
    k = axis / np.linalg.norm(axis)
    c, s_ = np.cos(angle)[:, None], np.sin(angle)[:, None]
    return p * c + np.cross(k, p) * s_ + np.outer(p @ k, k) * (1 - c)


def grip_positions(ob, owners=None):
    # The glove's points with its hand closed: each point to the digit it belongs to (the nearest), turned about each of that digit's
    # joints it lies past -- smoothly across the joint -- as the joints before it carry the rest along. owners, a list, is given which
    # digit each point went to.
    s = ob["suit_side"]
    J = np.array(ob["suit_digits"], np.float64).reshape(-1, 4, 3)
    piv = np.array(SHOULDER[s], np.float64)
    R = np.array(arm_matrix(s), np.float64)
    rest = (vertex_coords(ob).astype(np.float64) - piv) @ R + piv   # (the arm hanging, as the digits were measured)
    inward = np.array([-s, 0.0, 0.0])
    dist = np.full((len(rest), len(J)), 1e9)
    for d, jj in enumerate(J):
        for k in range(3):
            a, ab = jj[k], jj[k + 1] - jj[k]
            t = np.clip(((rest - a) @ ab) / (ab @ ab), 0, 1)
            dist[:, d] = np.minimum(dist[:, d], np.linalg.norm(rest - (a + np.outer(t, ab)), axis=1))
    owner = np.argmin(dist, axis=1)
    if owners is not None:
        owners.append(owner)
    out = rest.copy()
    for d, jj in enumerate(J):
        sel = owner == d
        if not sel.any():
            continue
        p = rest[sel]
        q = p.copy()
        angles = GRIP_THUMB if d == len(J) - 1 else GRIP_FINGER
        joints = jj.copy()
        for k in range(3):
            bone = jj[k + 1] - jj[k]
            along = (p - jj[k]) @ (bone / np.linalg.norm(bone))
            w = smoothstep(along, -0.005, 0.004)
            axis = np.cross(joints[k + 1] - joints[k], inward)
            full = np.radians(angles[k])
            q = rotate_about(q - joints[k], axis, full * w) + joints[k]
            joints[k + 1:] = rotate_about(joints[k + 1:] - joints[k], axis, np.full(len(joints) - k - 1, full)) + joints[k]
        out[sel] = q
    return (out - piv) @ R.T + piv


def grip_normals(ob, grip):
    # The closed hand's corner normals: the glove's mesh, copied, its points moved there.
    me = ob.data.copy()
    me.vertices.foreach_set("co", grip.astype(np.float32).ravel())
    me.update()
    ln = np.empty(len(me.loops) * 3, np.float32)
    me.corner_normals.foreach_get("vector", ln)
    bpy.data.meshes.remove(me)
    return ln.reshape(-1, 3)


def top4(W):
    # The four bones that weigh most at each point, their weights to 255 between them.
    idx = np.argsort(-W, axis=1)[:, :4]
    ww = np.take_along_axis(W, idx, axis=1)
    ww = ww / np.maximum(ww.sum(1, keepdims=True), 1e-9)
    Wi = np.round(ww * 255).astype(np.int32)
    Wi[:, 0] += 255 - Wi.sum(1)
    return idx.astype(np.uint8), Wi.astype(np.uint8)


def to_game(v):
    # Blender (x right, y forward, z up) to the game's (x right, y up, -z forward).
    return np.stack([v[:, 0], v[:, 2], -v[:, 1]], 1)


def piece_arrays(ob):
    # A piece's corners as the game's vertices: position, normal, atlas uv (or, printed, its own), what it is made of, its bones.
    me = ob.data
    # (A mesh still held in edit mode gives no corner data: its UVs read as none. Its edits written back first.)
    if me.is_editmode:
        ob.update_from_editmode()
    me.calc_loop_triangles()
    n_loops = len(me.loops)
    pos = np.empty(len(me.vertices) * 3, np.float32)
    me.vertices.foreach_get("co", pos)
    pos = pos.reshape(-1, 3)
    lv = np.empty(n_loops, np.int32)
    me.loops.foreach_get("vertex_index", lv)
    ln = np.empty(n_loops * 3, np.float32)
    me.corner_normals.foreach_get("vector", ln)
    ln = ln.reshape(-1, 3)
    layer = me.uv_layers.get("Print") if "suit_print" in ob else me.uv_layers.get("UV")
    luv = np.empty(n_loops * 2, np.float32)
    layer.data.foreach_get("uv", luv)
    luv = luv.reshape(-1, 2)
    key = np.concatenate([lv[:, None].astype(np.float32), np.round(ln, 3), np.round(luv, 5)], 1)
    _, first, inverse = np.unique(key, axis=0, return_index=True, return_inverse=True)
    vidx = lv[first]
    uv = luv[first].copy()
    uv[:, 1] = 1.0 - uv[:, 1]
    role = ob.get("suit_role_name", "SuitCloth")
    count = len(first)
    J, W = top4(WEIGHTS[ob.name][vidx])
    C = np.zeros((count, 4), np.uint8)
    C[:, 0] = ROLES.index(role) if role in ROLES else 0
    C[:, 1] = int(ROUGH.get(role, 0.8) * 255)
    # The grip (a hand's glove only): how far each corner moves, and its normal turns, with the hand closed; which hand (1 left, 2
    # right) closes it; and which of its digits each corner is on (1 the index finger, 2 the other three, 3 the thumb), so the game can
    # close them apart.
    morph = np.zeros((count, 6), np.float32)
    if "suit_digits" in ob:
        owners = []
        grip = grip_positions(ob, owners)
        digits = len(ob["suit_digits"]) // 12
        owner = owners[0][vidx]
        C[:, 3] = np.where(owner == 0, 1, np.where(owner == digits - 1, 3, 2)).astype(np.uint8)
        morph[:, :3] = to_game(grip[vidx].astype(np.float32) - pos[vidx])
        morph[:, 3:] = to_game(grip_normals(ob, grip)[first] - ln[first])
        C[:, 2] = 1 if ob["suit_side"] < 0 else 2
    tri = np.empty(len(me.loop_triangles) * 3, np.int32)
    me.loop_triangles.foreach_get("loops", tri)
    return to_game(pos[vidx]), to_game(ln[first]), uv, C, J, W, inverse.reshape(-1)[tri].astype(np.uint32), morph


def export_suit(path=None):
    # The pieces merged into a few meshes -- by atlas, by the bone they ride (or bent), by the upgrade tiers that show them; the lamp's
    # lens (lit), the visor (glass) and the printed patches (each its own print) on their own.
    path = path or os.path.join(GAME_DIR, "suit.psuit")
    if len(WEIGHTS) != len(LP.objects):
        assign_weights()
    groups = {}
    for ob in LP.objects:
        role = ob.get("suit_role_name", "")
        finish = FINISH.get(role, 0)
        own = "suit_print" in ob or finish != 0
        bone = ob.get("suit_bone", "")
        key = (ob["suit_atlas"], bone if bone in RIGID else "", ob.get("suit_upgrade") or "", int(ob.get("suit_tier", 0)), int(ob.get("suit_tier_max", 99)),
               finish, ob.get("suit_print", ""), ob.name if own else "")
        groups.setdefault(key, []).append(ob)
    out = bytearray()

    def s_(text):
        b = text.encode("utf-8")
        out.extend(struct.pack("<B", len(b)))
        out.extend(b)

    out.extend(b"PSUT")
    out.extend(struct.pack("<I", 4))
    out.extend(struct.pack("<I", len(BONES)))
    for n in BONES:
        s_(n)
    out.extend(struct.pack("<ff", math.degrees(ARM_ANGLE), math.degrees(LEG_ANGLE)))
    out.extend(struct.pack("<I", len(ROLES)))
    for r_ in ROLES:
        s_(r_)
    out.extend(struct.pack("<I", len(groups)))
    total = 0
    for key, obs in groups.items():
        atlas, bone, upg, tmin, tmax, finish, prt, _ = key
        P, Nn, UV, C, J, W, I, MO = [], [], [], [], [], [], [], []
        base = 0
        for ob in obs:
            p, n, uv, c, j, w, i, mo = piece_arrays(ob)
            P.append(p); Nn.append(n); UV.append(uv); C.append(c); J.append(j); W.append(w); I.append(i + base); MO.append(mo)
            base += len(p)
        P, Nn, UV, C, J, W, I, MO = (np.concatenate(a) for a in (P, Nn, UV, C, J, W, I, MO))
        name = obs[0].name[3:] if len(obs) == 1 else "%s_%s%s%d" % (bone or "skinned", "cloth_" if atlas else "", (upg + "_") if upg else "", tmin)
        s_(name)
        out.extend(struct.pack("<BB", atlas, finish))
        out.extend(struct.pack("<i", BONES.index(bone) if bone else -1))
        s_(upg)
        out.extend(struct.pack("<ii", tmin, tmax))
        s_(prt)
        out.extend(struct.pack("<f", float(obs[0].get("suit_print_aspect", 1.0))))
        out.extend(struct.pack("<II", len(P), len(I)))
        V = np.zeros(len(P), dtype=[("p", "<f4", 3), ("n", "<f4", 3), ("uv", "<f4", 2), ("c", "u1", 4), ("j", "u1", 4), ("w", "u1", 4)])
        V["p"], V["n"], V["uv"], V["c"], V["j"], V["w"] = P, Nn, UV, C, J, W
        out.extend(V.tobytes())
        out.extend(I.astype("<u4").tobytes())
        # The grip's blend shape, where the group has a hand in it: each corner's move and its normal's turn.
        gripped = bool(np.any(C[:, 2]))
        out.extend(struct.pack("<B", 1 if gripped else 0))
        if gripped:
            out.extend(MO.astype("<f4").tobytes())
        total += len(I) // 3
    os.makedirs(GAME_DIR, exist_ok=True)
    with open(path, "wb") as f:
        f.write(out)
    return len(groups), total, len(out)


# --- The game copy as the game draws it ---------------------------------------------------------------------------------------------------
# The company's issue (SuitLook::Issued in Game/Player/SuitAsset.h), by what each part is made of; the cloth's from its panels.
LOOK = {"cloth": (0.25, 0.26, 0.27), "panel": (0.06, 0.065, 0.07), "accent": (0.62, 0.24, 0.03), "plate": (0.2, 0.22, 0.25),
        "plateDark": (0.07, 0.075, 0.08), "visor": (0.03, 0.022, 0.008)}
ROLE_COLOUR = {"HardShell": LOOK["plate"], "HardDark": LOOK["plateDark"], "HardAccent": LOOK["accent"], "Tank": LOOK["accent"],
               "Visor": LOOK["visor"], "Rubber": (0.045, 0.045, 0.048), "BootSole": (0.018, 0.018, 0.02), "Strap": (0.025, 0.026, 0.03),
               "Pad": (0.1, 0.115, 0.14), "Glove": (0.055, 0.052, 0.05), "Fitting": (0.35, 0.35, 0.36), "LampLens": (0.9, 0.9, 0.85),
               "Hose": (0.03, 0.03, 0.032), "Patch": (0.12, 0.125, 0.13)}


def baked(name, colour=True):
    path = os.path.join(TEX_DIR, name + ".png")
    img = bpy.data.images.load(path, check_existing=True)
    img.reload()
    img.colorspace_settings.name = 'sRGB' if colour else 'Non-Color'
    return img


def preview_material(role, atlas):
    # As the game draws a corner: the atlas's detail times its role's colour (the cloth: its panels coloured), rough as its role, the
    # atlas's normal map.
    name = "Game_%s_%s" % (atlas, role)
    m = bpy.data.materials.get(name) or bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    nt.nodes.clear()
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    bs = nt.nodes.new("ShaderNodeBsdfPrincipled")
    nt.links.new(bs.outputs[0], out.inputs["Surface"])
    uv = nt.nodes.new("ShaderNodeUVMap")
    uv.uv_map = "UV"
    det = nt.nodes.new("ShaderNodeTexImage")
    det.image = baked("suit_%s_d" % atlas)
    nt.links.new(uv.outputs[0], det.inputs["Vector"])
    mul = nt.nodes.new("ShaderNodeMix")
    mul.data_type = 'RGBA'
    mul.blend_type = 'MULTIPLY'
    mul.inputs["Factor"].default_value = 1.0
    nt.links.new(det.outputs["Color"], mul.inputs[6])
    if role == "SuitCloth":
        pan = nt.nodes.new("ShaderNodeTexImage")
        pan.image = baked("suit_cloth_panel", colour=False)
        nt.links.new(uv.outputs[0], pan.inputs["Vector"])
        sep = nt.nodes.new("ShaderNodeSeparateColor")
        nt.links.new(pan.outputs["Color"], sep.inputs[0])
        dark = nt.nodes.new("ShaderNodeMix")
        dark.data_type = 'RGBA'
        dark.inputs[6].default_value = (*LOOK["cloth"], 1)
        dark.inputs[7].default_value = (*LOOK["panel"], 1)
        nt.links.new(sep.outputs[0], dark.inputs["Factor"])
        acc = nt.nodes.new("ShaderNodeMix")
        acc.data_type = 'RGBA'
        acc.inputs[7].default_value = (*LOOK["accent"], 1)
        nt.links.new(dark.outputs[2], acc.inputs[6])
        nt.links.new(sep.outputs[1], acc.inputs["Factor"])
        nt.links.new(acc.outputs[2], mul.inputs[7])
    else:
        mul.inputs[7].default_value = (*ROLE_COLOUR.get(role, (0.3, 0.3, 0.3)), 1)
    nt.links.new(mul.outputs[2], bs.inputs["Base Color"])
    bs.inputs["Roughness"].default_value = ROUGH.get(role, 0.8)
    if role == "Visor":
        bs.inputs["Metallic"].default_value = 0.6
    if role == "LampLens":
        bs.inputs["Emission Color"].default_value = (0.6, 0.6, 0.55, 1)
        bs.inputs["Emission Strength"].default_value = 1.0
    nm = nt.nodes.new("ShaderNodeTexImage")
    nm.image = baked("suit_%s_n" % atlas, colour=False)
    nt.links.new(uv.outputs[0], nm.inputs["Vector"])
    nmap = nt.nodes.new("ShaderNodeNormalMap")
    nmap.uv_map = "UV"
    nt.links.new(nm.outputs["Color"], nmap.inputs["Color"])
    nt.links.new(nmap.outputs[0], bs.inputs["Normal"])
    return m


def preview_game(tiers=None):
    # The game copy in its look, the full detail hidden: each piece shown when its upgrade's tier (tiers: {upgrade: tier}, 0 if not
    # given) shows it, as the game does.
    tiers = tiers or {}
    for ob in LP.objects:
        role = ob.get("suit_role_name", "SuitCloth")
        atlas = "cloth" if ob["suit_atlas"] == 1 else "gear"
        ob.data.materials.clear()
        ob.data.materials.append(preview_material(role, atlas))
        upg = ob.get("suit_upgrade")
        tier = tiers.get(upg, 0) if upg else 0
        shown = not upg or int(ob.get("suit_tier", 0)) <= tier <= int(ob.get("suit_tier_max", 99))
        ob.hide_render = not shown
        ob.hide_viewport = not shown
    for ob in COLL.objects:
        if ob.type == 'MESH':
            ob.hide_render = True


def build_game():
    rig_apose()
    made = make_low()
    unwrap_all()
    bake_all()
    return export_suit(), made
