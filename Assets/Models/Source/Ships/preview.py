"""Renders a model's .blend from a few sides, for looking at it without the game.

    blender --background <file.blend> --python preview.py -- <out_prefix> [x y z tx ty tz] ...   (game frame: y up, bow -z)
"""
import math
import os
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
world.color = (0.35, 0.38, 0.42)
scene.world = world
sun = bpy.data.objects.new("sun", bpy.data.lights.new("sun", "SUN"))
sun.data.energy = 3.0
sun.rotation_euler = (math.radians(50), math.radians(10), math.radians(35))
scene.collection.objects.link(sun)
fill = bpy.data.objects.new("fill", bpy.data.lights.new("fill", "SUN"))
fill.data.energy = 1.0
fill.rotation_euler = (math.radians(-60), math.radians(0), math.radians(-150))
scene.collection.objects.link(fill)
cam = bpy.data.objects.new("cam", bpy.data.cameras.new("cam"))
cam.data.lens = 28
scene.collection.objects.link(cam)
scene.camera = cam
for i, v in enumerate(views):
    eye = s.b(v[0:3])
    target = s.b(v[3:6])
    cam.location = eye
    cam.rotation_euler = (target - eye).to_track_quat("-Z", "Y").to_euler()
    scene.render.filepath = "%s_%d.png" % (prefix, i)
    bpy.ops.render.render(write_still=True)
