# The suit's surfaces and markings. Run after build_gear.py, in the same namespace.
#
# Materials: each full-detail part gets a bake material in its role -- the woven fabric, rubber grain, composite plastic or painted
# metal from Assets/Textures (projected from the object's own axes, so no UVs are needed), turned into a fine bump, and a "detail"
# value (the texture's light and dark, ambient occlusion, a little grime) given off as light, which game.py bakes onto the game mesh.
# Markings: blank patches the game prints on -- the CIRRA logo on the left chest and sleeve, the wearer's name, the crew number.

TEX = r"C:\Dev\Project-Predation\Assets\Textures"
# By what a part is made of: its texture set, how many times it repeats a metre, how strong its bump is, how much its light and dark
# shows in the detail.
# (Coarse and soft enough for the atlas to hold: a weave finer than its texels came out as noise up close.)
SURFACE = {
    "SuitCloth": ("suit_fabric", 4.0, 0.2, 0.14), "Pad": ("suit_fabric", 5.0, 0.22, 0.12), "Strap": ("suit_fabric", 8.0, 0.25, 0.12),
    "Glove": ("glove_rubber", 6.0, 0.2, 0.1), "Rubber": ("glove_rubber", 6.0, 0.2, 0.1), "BootSole": ("glove_rubber", 6.0, 0.25, 0.1),
    "Hose": ("glove_rubber", 8.0, 0.2, 0.1), "HardShell": ("helmet_composite", 3.0, 0.08, 0.1), "HardDark": ("helmet_composite", 3.0, 0.08, 0.1),
    "HardAccent": ("helmet_composite", 3.0, 0.08, 0.1), "Tank": ("helmet_composite", 3.0, 0.08, 0.1), "Patch": ("suit_fabric", 8.0, 0.1, 0.08),
    "Overall": ("suit_fabric", 5.0, 0.2, 0.14), "WorkTrim": ("suit_fabric", 8.0, 0.25, 0.12), "WorkHard": ("helmet_composite", 3.0, 0.08, 0.1),
    "WorkBoot": ("glove_rubber", 6.0, 0.2, 0.1), "WorkGlove": ("glove_rubber", 6.0, 0.2, 0.1), "WorkKnit": ("suit_fabric", 10.0, 0.3, 0.12), "WorkWarm": ("suit_fabric", 7.0, 0.4, 0.14), "WorkFrame": ("glove_rubber", 8.0, 0.1, 0.06), "Fitting": ("helmet_composite", 5.0, 0.1, 0.12),
}


def image(name):
    # (Loaded under its file's name: looked for by that, or each material made loads it again.)
    img = bpy.data.images.get(name + ".jpg")
    if img is None:
        img = bpy.data.images.load(os.path.join(TEX, name.rsplit("_", 1)[0], name + ".jpg"), check_existing=True)
    return img


def bake_material(role):
    # The full-detail part's material for baking: its surface's bump into the normal, its detail into the light it gives off.
    name = "SuitBake_" + role
    m = bpy.data.materials.get(name) or bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    nt.nodes.clear()
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    if role not in SURFACE:
        em = nt.nodes.new("ShaderNodeEmission")
        em.inputs["Color"].default_value = (1, 1, 1, 1)
        nt.links.new(em.outputs[0], out.inputs["Surface"])
        return m
    tex, scale, bump, contrast = SURFACE[role]
    tc = nt.nodes.new("ShaderNodeTexCoord")
    mp = nt.nodes.new("ShaderNodeMapping")
    mp.inputs["Scale"].default_value = (scale, scale, scale)
    nt.links.new(tc.outputs["Object"], mp.inputs["Vector"])
    col = nt.nodes.new("ShaderNodeTexImage")
    col.image = image(tex + "_BaseColor")
    col.projection = 'BOX'
    col.projection_blend = 0.3
    nt.links.new(mp.outputs["Vector"], col.inputs["Vector"])
    bw = nt.nodes.new("ShaderNodeRGBToBW")
    nt.links.new(col.outputs["Color"], bw.inputs["Color"])
    bp = nt.nodes.new("ShaderNodeBump")
    bp.inputs["Strength"].default_value = bump
    bp.inputs["Distance"].default_value = 0.0015
    nt.links.new(bw.outputs["Val"], bp.inputs["Height"])
    # Detail: the texture's light and dark about its middle, times ambient occlusion (softened), times a little grime in patches.
    mid = nt.nodes.new("ShaderNodeMath")
    mid.operation = 'MULTIPLY_ADD'
    mid.inputs[1].default_value = contrast * 2.0
    mid.inputs[2].default_value = 1.0 - contrast
    nt.links.new(bw.outputs["Val"], mid.inputs[0])
    ao = nt.nodes.new("ShaderNodeAmbientOcclusion")
    ao.inputs["Distance"].default_value = 0.05
    ao.samples = 16
    aop = nt.nodes.new("ShaderNodeMath")
    aop.operation = 'POWER'
    aop.inputs[1].default_value = 1.3
    nt.links.new(ao.outputs["AO"], aop.inputs[0])
    # Never to black: what is tucked under something else (a plate's underside, the ring under the helmet) would bleed dark round every
    # edge it meets, and a crease is shaded, not a hole.
    aof = nt.nodes.new("ShaderNodeMath")
    aof.operation = 'MULTIPLY_ADD'
    aof.inputs[1].default_value = 0.55
    aof.inputs[2].default_value = 0.45
    nt.links.new(aop.outputs[0], aof.inputs[0])
    nz = nt.nodes.new("ShaderNodeTexNoise")
    nz.inputs["Scale"].default_value = 6.0
    nz.inputs["Detail"].default_value = 4.0
    gr = nt.nodes.new("ShaderNodeMapRange")
    gr.inputs["From Min"].default_value = 0.45
    gr.inputs["From Max"].default_value = 0.75
    gr.inputs["To Min"].default_value = 1.0
    gr.inputs["To Max"].default_value = 0.82
    nt.links.new(tc.outputs["Object"], nz.inputs["Vector"])
    nt.links.new(nz.outputs["Fac"], gr.inputs["Value"])
    m1 = nt.nodes.new("ShaderNodeMath")
    m1.operation = 'MULTIPLY'
    nt.links.new(mid.outputs[0], m1.inputs[0])
    nt.links.new(aof.outputs[0], m1.inputs[1])
    m2 = nt.nodes.new("ShaderNodeMath")
    m2.operation = 'MULTIPLY'
    nt.links.new(m1.outputs[0], m2.inputs[0])
    nt.links.new(gr.outputs["Result"], m2.inputs[1])
    em = nt.nodes.new("ShaderNodeEmission")
    nt.links.new(m2.outputs[0], em.inputs["Color"])
    # The bump reaches the normal bake through a diffuse surface added to the emission.
    df = nt.nodes.new("ShaderNodeBsdfDiffuse")
    nt.links.new(bp.outputs["Normal"], df.inputs["Normal"])
    ad = nt.nodes.new("ShaderNodeAddShader")
    nt.links.new(em.outputs[0], ad.inputs[0])
    nt.links.new(df.outputs[0], ad.inputs[1])
    nt.links.new(ad.outputs[0], out.inputs["Surface"])
    return m


def role_of(ob):
    return ob.data.materials[0].name if ob.data.materials else ""


def assign_bake_materials():
    # Keeps each part's own (preview) material as its role, and gives it the bake material on top for the bake.
    for ob in COLL.objects:
        if "suit_part" not in ob or ob.type != 'MESH':
            continue
        role = ob.get("suit_role_name") or role_of(ob)
        ob["suit_role_name"] = role
        ob.data.materials.clear()
        ob.data.materials.append(bake_material(role))


def restore_materials():
    # Each part its own (preview) material again, after a bake: by its role, which the bake kept.
    for ob in COLL.objects:
        role = ob.get("suit_role_name") or ""
        if "suit_part" in ob and ob.type == 'MESH' and role in bpy.data.materials:
            ob.data.materials.clear()
            ob.data.materials.append(bpy.data.materials[role])


def build_markings(M):
    # The patches the game prints on (suit_print): the CIRRA logo high on the left chest and on the left sleeve -- the game's own mark,
    # as its signs draw it (KestrelStation's DrawLogo) -- the wearer's name high on the right chest (both clear of the straps, and of
    # the chest plate's rounded edge: out on it, the name's end sank into the plate; and low enough that the harness does not cross the
    # CIRRA mark -- you, 2026-12-07), the crew number on the helmet. Here only their blank patches; each is its own whole square of its own texture.
    patch = material("Patch", (0.55, 0.55, 0.53), 0.8)
    cp = plate("ChestPatch", outline(-0.108, 1.36, 0.022, 0.0098, 6.0), Y_, 0.03, 0.4, 0.001, 0.0014, patch, source="ChestPlate", bevel=0.0005)
    tag(cp, "hard", "spine")
    cp["suit_print"] = "logo"
    nt_ = plate("NameTape", outline(0.108, 1.36, 0.022, 0.0098, 6.0), Y_, 0.03, 0.4, 0.001, 0.0014, patch, source="ChestPlate", bevel=0.0005)
    tag(nt_, "hard", "spine")
    nt_["suit_print"] = "name"
    sp = plate("SleevePatch", outline(0, 1.245, 0.03, 0.022, 5.0, u=Y_, v=Z_), Vector((-1, 0, 0)), 0.2, 0.3, 0.004, 0.0015, patch, post=posed_arm(-1), bevel=0.0005)
    tag(sp, "hard", "upper_arm_left")
    sp["suit_print"] = "logo"
    hn = plate("HelmetNumber", [Vector((0, y, z)) for y, z in ((-0.06, 1.725), (-0.015, 1.725), (-0.015, 1.755), (-0.06, 1.755))], Vector((-1, 0, 0)), 0.05, 0.3,
               0.0008, 0.0014, patch, source="HelmetCage", bevel=0.0005)
    tag(hn, "hard", "head")
    hn["suit_print"] = "number"
    return [cp, nt_, sp, hn]
