"""Renders a model's .blend from a few sides, for looking at it without the game.

    blender --background <file.blend> --python preview.py -- <out_prefix> [x y z tx ty tz] ...   (game frame: y up, bow -z)

Every slot holds a module, one of each in turn ($SLOTS: the key to show in them all instead, "empty" for none).
"""
import math
import os
import re
import sys

import bpy
from mathutils import Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import shiplib as s  # noqa: E402

argv = s.args()
prefix = argv[0]
views = [list(map(float, argv[i:i + 6])) for i in range(1, len(argv), 6)]
scene = bpy.context.scene
scene.render.engine = "BLENDER_EEVEE"
scene.render.resolution_x = 1200
scene.render.resolution_y = 700
world = bpy.data.worlds.new("w")
world.use_nodes = True
world.node_tree.nodes["Background"].inputs[0].default_value = (0.5, 0.56, 0.64, 1.0)
world.node_tree.nodes["Background"].inputs[1].default_value = 1.6
scene.world = world
sun = bpy.data.objects.new("sun", bpy.data.lights.new("sun", "SUN"))
sun.data.energy = 3.0
sun.rotation_euler = (math.radians(50), math.radians(10), math.radians(35))
scene.collection.objects.link(sun)
fill = bpy.data.objects.new("fill", bpy.data.lights.new("fill", "SUN"))
fill.data.energy = 3.0
fill.rotation_euler = (math.radians(55), math.radians(0), math.radians(160))
scene.collection.objects.link(fill)
KEYS = ("drive", "sensors", "cargo", "medbay", "workshop", "lab", "armoury", "quarters")
for o in scene.objects:
    slot = re.match(r"slot(\d+)_([a-z]+)_", o.name)
    if slot and slot.group(2) != os.environ.get("SLOTS", KEYS[(int(slot.group(1)) - 1) % len(KEYS)]):
        o.hide_render = True
    if o.name.startswith("solid_") or "_solid_" in o.name:
        o.hide_render = True
cam = bpy.data.objects.new("cam", bpy.data.cameras.new("cam"))
cam.data.lens = float(os.environ.get("LENS", "28"))
scene.collection.objects.link(cam)
scene.camera = cam
for i, v in enumerate(views):
    eye = s.b(v[0:3])
    target = s.b(v[3:6])
    cam.location = eye
    cam.rotation_euler = (target - eye).to_track_quat("-Z", "Y").to_euler()
    scene.render.filepath = "%s_%d.png" % (prefix, i)
    bpy.ops.render.render(write_still=True)
