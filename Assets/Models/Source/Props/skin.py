"""A model's own painted picture: laid out, baked for its shading, edges and grain, and painted by where each point of it is"""

import math
import os
import struct
import zlib

import bpy
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "..", "..", "Textures")
APART = 3.0

def ease(a, b, v):
    t = np.clip((v - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)

def write_png(path, rgba):
    rows = (np.clip(rgba, 0, 1) * 255 + 0.5).astype(np.uint8)[::-1]
    raw = b"".join(b"\0" + r.tobytes() for r in rows)

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    head = struct.pack(">IIBBBBB", rgba.shape[1], rgba.shape[0], 8, 6 if rgba.shape[2] == 4 else 2, 0, 0, 0)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", head) + chunk(b"IDAT", zlib.compress(raw, 7)) + chunk(b"IEND", b""))

def lettering(text, high=96):
    """What is written, as a picture of how much ink there is (rows from the bottom), and how wide it is for a height of 1."""
    curve = bpy.data.curves.new("words", "FONT")
    curve.body = text
    curve.size = 1.0
    curve.space_character = 1.08
    curve.offset = 0.012
    obj = bpy.data.objects.new("words", curve)
    bpy.context.scene.collection.objects.link(obj)
    mesh = bpy.data.meshes.new_from_object(obj.evaluated_get(bpy.context.evaluated_depsgraph_get()))
    mesh.calc_loop_triangles()
    at = np.array([v.co[:2] for v in mesh.vertices])
    low, top = at.min(0), at.max(0)
    size = top - low
    scale = high / size[1]
    w = int(math.ceil(size[0] * scale))
    ink = np.zeros((high, w), np.float32)
    for tri in mesh.loop_triangles:
        a, b, c = ((at[i] - low) * scale for i in tri.vertices)
        x0, y0 = np.floor(np.minimum(np.minimum(a, b), c)).astype(int)
        x1, y1 = np.ceil(np.maximum(np.maximum(a, b), c)).astype(int)
        x0, y0, x1, y1 = max(x0, 0), max(y0, 0), min(x1, w), min(y1, high)
        if x1 <= x0 or y1 <= y0:
            continue
        gx, gy = np.meshgrid(np.arange(x0, x1) + 0.5, np.arange(y0, y1) + 0.5)
        side = lambda p, q: (q[0] - p[0]) * (gy - p[1]) - (q[1] - p[1]) * (gx - p[0])
        s0, s1, s2 = side(a, b), side(b, c), side(c, a)
        ink[y0:y1, x0:x1][((s0 >= 0) & (s1 >= 0) & (s2 >= 0)) | ((s0 <= 0) & (s1 <= 0) & (s2 <= 0))] = 1.0
    bpy.data.objects.remove(obj)
    bpy.data.meshes.remove(mesh)
    return ink, w / high

class Skin:
    def __init__(self, made):
        self.names = [name for name, _ in made]
        self.objects = [(i, o) for i, (_, objs) in enumerate(made) for o in objs]
        self.finishes = {}

    def finish(self, kind, colour, metal, rough, worn=None, wear=0.0, worn_metal=0.0, worn_rough=0.5, grain=None):
        self.finishes[kind] = (colour, metal, rough, worn or colour, wear, worn_metal, worn_rough, grain)

    def material(self, kind):
        """Made only to be baked."""
        mat = bpy.data.materials.new("skin_" + kind)
        mat.use_nodes = True
        nt = mat.node_tree
        nt.nodes.clear()
        new, link = nt.nodes.new, nt.links.new
        out = new("ShaderNodeOutputMaterial")
        emit = new("ShaderNodeEmission")
        lit = new("ShaderNodeBsdfDiffuse")
        tex = new("ShaderNodeTexImage")
        nt.nodes.active = tex
        at = new("ShaderNodeTexCoord")
        geo = new("ShaderNodeNewGeometry")

        def offset(vector):
            add = new("ShaderNodeVectorMath")
            add.operation = "MULTIPLY_ADD"
            add.inputs[1].default_value = (0.25, 0.25, 0.25)
            add.inputs[2].default_value = (0.5, 0.5, 0.5)
            link(vector, add.inputs[0])
            return add.outputs[0]

        # How far its edges stand proud
        bevel = new("ShaderNodeBevel")
        bevel.samples = 8
        bevel.inputs["Radius"].default_value = 0.0016
        dot = new("ShaderNodeVectorMath")
        dot.operation = "DOT_PRODUCT"
        link(bevel.outputs[0], dot.inputs[0])
        link(geo.outputs["Normal"], dot.inputs[1])
        sub = new("ShaderNodeMath")
        sub.operation = "SUBTRACT"
        sub.inputs[0].default_value = 1.0
        link(dot.outputs["Value"], sub.inputs[1])
        edge = new("ShaderNodeMath")
        edge.operation = "MULTIPLY"
        edge.inputs[1].default_value = 16.0
        edge.use_clamp = True
        link(sub.outputs[0], edge.inputs[0])
        uneven = new("ShaderNodeTexNoise")
        uneven.inputs["Scale"].default_value = 230
        uneven.inputs["Detail"].default_value = 4
        link(at.outputs["Object"], uneven.inputs["Vector"])
        which = new("ShaderNodeAttribute")
        which.attribute_name = "skin_part"
        part = new("ShaderNodeMath")
        part.operation = "DIVIDE"
        part.inputs[1].default_value = 1000.0
        link(which.outputs["Fac"], part.inputs[0])
        home = new("ShaderNodeAttribute")
        home.attribute_name = "skin_home"
        round_ = new("ShaderNodeBevel")
        round_.samples = 8
        round_.inputs["Radius"].default_value = 0.0005
        normal = round_.outputs[0]
        grain = self.finishes[kind][7]
        if grain:
            how, fine, deep = grain
            if how == "stipple":
                cells = new("ShaderNodeTexVoronoi")
                cells.feature = "SMOOTH_F1"
                cells.inputs["Scale"].default_value = fine
                link(at.outputs["Object"], cells.inputs["Vector"])
                height = cells.outputs["Distance"]
            else:
                stretch = new("ShaderNodeMapping")
                stretch.inputs["Scale"].default_value = (90, 90, fine)
                link(at.outputs["Object"], stretch.inputs[0])
                n = new("ShaderNodeTexNoise")
                n.inputs["Scale"].default_value = 1
                link(stretch.outputs[0], n.inputs["Vector"])
                height = n.outputs[0]
            bump = new("ShaderNodeBump")
            bump.inputs["Distance"].default_value = deep
            link(height, bump.inputs["Height"])
            link(normal, bump.inputs["Normal"])
            normal = bump.outputs[0]
        link(normal, lit.inputs["Normal"])
        self.wires[kind] = (nt, out, emit, lit, tex, {"where": offset(home.outputs["Vector"]), "way": offset(geo.outputs["Normal"]), "edge": edge.outputs[0],
                                                      "uneven": uneven.outputs[0], "part": part.outputs[0]})
        return mat

    def bake(self, size, reach=0.035):
        self.size = size
        scene = bpy.context.scene
        scene.render.engine = "CYCLES"
        scene.cycles.device = "CPU"
        world = bpy.data.worlds.new("skin")
        scene.world = world
        world.light_settings.distance = reach
        kinds = sorted(self.finishes)
        self.wires = {}
        mats = {k: self.material(k) for k in kinds}
        bpy.ops.object.select_all(action="DESELECT")
        for i, o in self.objects:
            kind = o.name.split("-")[1].split("@")[0]
            while o.data.uv_layers:
                o.data.uv_layers.remove(o.data.uv_layers[0])
            o.data.uv_layers.new(name="UVMap")
            o.select_set(True)
        bpy.context.view_layer.objects.active = self.objects[0][1]
        bpy.ops.object.mode_set(mode="EDIT")
        bpy.ops.mesh.select_all(action="SELECT")
        bpy.ops.uv.smart_project(angle_limit=math.radians(55), island_margin=0.001, area_weight=0.0, correct_aspect=True, scale_to_bounds=False)
        bpy.ops.uv.select_all(action="SELECT")
        bpy.ops.uv.average_islands_scale()
        bpy.ops.uv.pack_islands(rotate=True, margin=0.0015)
        bpy.ops.object.mode_set(mode="OBJECT")
        # Baked as one, each model well away from the next
        copies = []
        for i, o in self.objects:
            kind = o.name.split("-")[1].split("@")[0]
            mesh = o.data.copy()
            points = np.zeros(len(mesh.vertices) * 3, np.float32)
            mesh.vertices.foreach_get("co", points)
            mesh.attributes.new("skin_home", "FLOAT_VECTOR", "POINT").data.foreach_set("vector", points)
            mesh.attributes.new("skin_part", "FLOAT", "POINT").data.foreach_set("value", np.full(len(mesh.vertices), (i + 1) * 20 + kinds.index(kind), np.float32))
            mesh.materials.clear()
            mesh.materials.append(mats[kind])
            copy = bpy.data.objects.new("skin", mesh)
            scene.collection.objects.link(copy)
            copy.location.x = APART * i
            copies.append(copy)
        bpy.ops.object.select_all(action="DESELECT")
        for _, o in self.objects:
            o.hide_render = True
        for copy in copies:
            copy.select_set(True)
        bpy.context.view_layer.objects.active = copies[0]
        bpy.ops.object.join()
        whole = copies[0]
        got = {}
        for what in ("where", "way", "edge", "uneven", "part", "ao", "normal"):
            image = bpy.data.images.new(what, size, size, float_buffer=True, alpha=True)
            image.colorspace_settings.name = "Non-Color"
            scene.cycles.samples = 32 if what == "ao" else 8 if what in ("edge", "normal") else 1
            for nt, out, emit, lit, tex, wires in self.wires.values():
                tex.image = image
                if what in wires:
                    nt.links.new(wires[what], emit.inputs["Color"])
                nt.links.new((lit if what == "normal" else emit).outputs[0], out.inputs[0])
            bpy.ops.object.bake(type={"ao": "AO", "normal": "NORMAL"}.get(what, "EMIT"), margin=8, use_clear=True)
            got[what] = np.array(image.pixels[:], dtype=np.float32).reshape(size, size, 4)
        bpy.data.objects.remove(whole)
        for _, o in self.objects:
            o.hide_render = False
        where, way = (got["where"][..., :3] - 0.5) * 4, (got["way"][..., :3] - 0.5) * 4
        # In the game's frame
        self.x, self.y, self.z = where[..., 0], where[..., 2], -where[..., 1]
        self.nx, self.ny, self.nz = way[..., 0], way[..., 2], -way[..., 1]
        self.edge, self.uneven, self.ao = got["edge"][..., 0], got["uneven"][..., 0], got["ao"][..., 0]
        self.normal = got["normal"][..., :2]
        index = np.rint(got["part"][..., 0] * 1000).astype(int)
        self.part, self.of = index // 20 - 1, index % 20
        self.kinds = kinds
        shape = (size, size)
        self.colour = np.zeros((*shape, 3), np.float32)
        self.worn = np.zeros((*shape, 3), np.float32)
        self.metal, self.rough, self.wear, self.worn_metal, self.worn_rough = (np.zeros(shape, np.float32) for _ in range(5))
        self.dusty = np.zeros(shape, np.float32)
        for k in kinds:
            on = self.kind(k)
            colour, metal, rough, worn, wear, worn_metal, worn_rough, _ = self.finishes[k]
            self.colour[on], self.worn[on] = colour, worn
            self.metal[on], self.rough[on], self.wear[on], self.worn_metal[on], self.worn_rough[on] = metal, rough, wear, worn_metal, worn_rough

    # Where
    def piece(self, name):
        return self.part == self.names.index(name)

    def kind(self, kind):
        return self.of == self.kinds.index(kind)

    # What is painted there
    def fill(self, on, colour):
        self.colour[on] = colour

    def line(self, on, off, wide):
        """A shut line where `off` is 0, dark and dull."""
        share = np.where(on, 1 - ease(wide * 0.35, wide, np.abs(off)), 0)[..., None]
        self.colour = self.colour * (1 - 0.8 * share)
        self.rough = self.rough + 0.3 * share[..., 0]

    def stripes(self, on, along, pitch, a, b):
        t = np.mod(along / pitch, 1.0)
        self.colour[on & (t < 0.5)] = a
        self.colour[on & (t >= 0.5)] = b

    def words(self, on, text, spot, high, colour):
        """Written `high` tall about where `spot`(x, y, z) is (0, 0), its first number to the reader's right."""
        ink, wide = lettering(text)
        right, up = spot(self.x, self.y, self.z)
        h, w = ink.shape
        px = (right / high + wide * 0.5) * h
        py = (up / high + 0.5) * h
        inside = on & (px >= 0) & (px < w - 1) & (py >= 0) & (py < h - 1)
        share = np.zeros(on.shape, np.float32)
        xi, yi = np.clip(px, 0, w - 1).astype(int), np.clip(py, 0, h - 1).astype(int)
        share[inside] = ink[yi[inside], xi[inside]]
        self.colour = self.colour * (1 - share[..., None]) + np.array(colour, np.float32) * share[..., None]

    def dust(self, on, top, bottom, most):
        self.dusty = np.where(on, np.maximum(self.dusty, most * ease(top, bottom, self.y) if top > bottom else 0), self.dusty)

    def save(self, name):
        proud = ease(0.30, 0.72, np.clip(self.edge, 0, 1) * (0.1 + 1.5 * self.uneven)) * ease(0.45, 0.85, self.ao) * self.wear
        e = proud[..., None]
        deep = np.clip(1 - self.ao, 0, 1) ** 1.4
        dust = np.clip(self.dusty * (0.55 + 0.9 * deep), 0, 1)[..., None]
        colour = self.colour * (0.4 + 0.6 * self.ao[..., None]) * (1 - e) + self.worn * e
        colour = np.clip(colour * (1 - dust) + np.array((0.2, 0.165, 0.12), np.float32) * dust, 0, 1)
        metal = (self.metal * (1 - 0.5 * deep) * (1 - proud) + np.maximum(self.worn_metal, self.metal) * proud) * (1 - dust[..., 0])
        rough = (self.rough + 0.16 * deep) * (1 - proud) + self.worn_rough * proud
        rough = rough * (1 - dust[..., 0]) + 0.92 * dust[..., 0]
        write_png(os.path.join(OUT, name + "_surface.png"), np.concatenate([self.normal, metal[..., None], np.clip(rough, 0.06, 0.95)[..., None]], axis=2))
        write_png(os.path.join(OUT, name + ".png"), np.where(colour <= 0.0031308, colour * 12.92, 1.055 * np.power(np.maximum(colour, 1e-6), 1 / 2.4) - 0.055))
        print("SKIN", name, self.size)
