"""A door's control"""

import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import shiplib as s

WIDE, HIGH = 0.21, 0.36   # the back plate

def materials():
    return dict(
        plate=s.mat("control_plate", (0.3, 0.31, 0.32), 0.45, 0.85, surface="helmet_composite", surface_scale=0.8, surface_on_thing=1, surface_keep=0.0),
        case=s.mat("control_case", (0.62, 0.46, 0.09), 0.55, 0.25, surface="helmet_composite", surface_scale=0.8, surface_on_thing=1, surface_keep=0.0),
        dark=s.mat("control_dark", (0.045, 0.047, 0.05), 0.6, 0.3),
        steel=s.mat("control_steel", (0.5, 0.51, 0.52), 0.35, 0.95),
        green=s.mat("control_green", (0.06, 0.32, 0.12), 0.45, 0.0, glow=(0.1, 0.9, 0.25), glow_strength=0.5),
        red=s.mat("control_red", (0.4, 0.05, 0.035), 0.45, 0.0, glow=(1.0, 0.15, 0.08), glow_strength=0.5),
        lamp=s.mat("control_lamp", (0.9, 0.55, 0.15), 0.35, 0.0, glow=(1.0, 0.6, 0.15), glow_strength=2.0),
    )

def build(at=(0.0, 0.0, 0.0), yaw=0.0, number="", m=None):
    """The control on a wall at `at`, facing as a socket of that yaw does (0: +z, -90: +x, 90: -x); `number` ends its parts' names."""
    m = m or materials()
    made = []

    def box(name, lo, hi, material, bevel=0.0, segments=1):
        made.append(s.box(name, lo, hi, material, bevel, segments))

    def cyl(name, centre, radius, length, axis, material, segments=14, bevel=0.0, **kw):
        made.append(s.cyl(name, centre, radius, length, axis, material, segments, bevel, **kw))

    w, h = WIDE / 2, HIGH / 2
    # Let a little into the wall
    box("door_plate", (-w, -h, -0.012), (w, h, 0.008), m["plate"], 0.004)
    for x in (-1, 1):
        for y in (-1, 1):
            cyl("door_screw", (x * (w - 0.013), y * (h - 0.013), 0.0095), 0.0062, 0.005, "z", m["steel"], 6, smooth=False)
    # The housing
    box("door_case", (-0.083, -0.148, 0.004), (0.083, 0.138, 0.05), m["case"], 0.013, 2)
    box("door_face", (-0.066, -0.132, 0.046), (0.066, 0.066, 0.0525), m["dark"], 0.003)
    # The lamp under its hood
    box("door_lamp_seat", (-0.05, 0.084, 0.046), (0.05, 0.118, 0.053), m["dark"], 0.003)
    box("fx_door_lamp" + number, (-0.042, 0.09, 0.05), (0.042, 0.112, 0.061), m["lamp"], 0.005, 2)
    box("door_hood", (-0.062, 0.12, 0.046), (0.062, 0.13, 0.078), m["case"], 0.004)
    for x in (-1, 1):
        a, b = sorted((x * 0.062, x * 0.054))
        box("door_hood_cheek", (a, 0.088, 0.046), (b, 0.124, 0.072), m["case"], 0.003)
    # The keys, each in a guard, and an arrow standing on it
    for key, y, way in (("open", 0.018, 1), ("shut", -0.083, -1)):
        colour = m["green"] if key == "open" else m["red"]
        box("door_guard", (-0.053, y - 0.042, 0.05), (0.053, y + 0.042, 0.0585), m["steel"], 0.004)
        box("fx_door_%s%s" % (key, number), (-0.045, y - 0.034, 0.055), (0.045, y + 0.034, 0.07), colour, 0.006, 2)
        # The arrow: a wedge of three corners, and the bar under it
        tip, base = y + way * 0.02, y - way * 0.004
        corners = [(-0.024, base, 0.0695), (0.024, base, 0.0695), (0.0, tip, 0.0695)]
        made.append(prism("door_arrow", corners if way > 0 else corners[::-1], 0.003, m["steel"]))
        a, b = sorted((y - way * 0.02, y - way * 0.012))
        box("door_arrow_bar", (-0.024, a, 0.0695), (0.024, b, 0.0725), m["steel"])
    # A seal behind the housing, its two halves' seam, its screws, and ribs down its sides
    box("door_seal", (-0.088, -0.153, 0.007), (0.088, 0.143, 0.0125), m["dark"], 0.002)
    box("door_seam", (-0.0838, -0.1488, 0.026), (0.0838, 0.1388, 0.0285), m["dark"], 0.0008)
    for x in (-1, 1):
        for y in (-0.14, 0.076):
            cyl("door_case_screw", (x * 0.0735, y, 0.051), 0.0052, 0.003, "z", m["steel"], 14, bevel=0.0008)
            box("door_case_slot", (x * 0.0735 - 0.0036, y - 0.0006, 0.0522), (x * 0.0735 + 0.0036, y + 0.0006, 0.0528), m["dark"])
        for k in range(6):
            a, b = sorted((x * 0.082, x * 0.0855))
            box("door_rib", (a, -0.112 + k * 0.03, 0.031), (b, -0.1 + k * 0.03, 0.045), m["case"], 0.0012)
    # Two bars over the lamp, a key switch for the yard, and its number stamped on a plate
    for x in (-0.016, 0.016):
        box("door_lamp_bar", (x - 0.0018, 0.086, 0.06), (x + 0.0018, 0.121, 0.0645), m["steel"], 0.0008)
    cyl("door_lock", (0.047, 0.076, 0.053), 0.0088, 0.007, "z", m["steel"], 18, bevel=0.0012)
    box("door_lock_slot", (0.046, 0.0712, 0.0563), (0.048, 0.0808, 0.0572), m["dark"])
    box("door_tag", (-0.055, 0.0705, 0.0522), (0.012, 0.0815, 0.0536), m["steel"], 0.0006)
    for k in range(7):
        box("door_tag_mark", (-0.05 + k * 0.0082, 0.0735, 0.0534), (-0.0455 + k * 0.0082, 0.0785, 0.0539), m["dark"])
    for x in (-0.024, 0.024):
        box("door_saddle_foot", (x - 0.007, h + 0.05, 0.0), (x + 0.007, h + 0.066, 0.004), m["steel"], 0.001)
        cyl("door_saddle_screw", (x, h + 0.058, 0.005), 0.004, 0.003, "z", m["steel"], 6, smooth=False)
    box("door_saddle", (-0.018, h + 0.05, 0.002), (0.018, h + 0.066, 0.0262), m["steel"], 0.006, 3)
    # The cable, up the wall
    cyl("door_gland", (0.0, h + 0.012, 0.016), 0.015, 0.034, "y", m["steel"], 8, smooth=False)
    cyl("door_cable", (0.0, h + 0.06, 0.016), 0.0085, 0.08, "y", m["dark"], 10)
    cyl("door_elbow", (0.0, h + 0.103, 0.008), 0.0125, 0.034, "z", m["steel"], 10, bevel=0.002)
    for o in made:
        s.place(o, at, yaw)

def prism(name, corners, thick, material):
    """A three-cornered plate standing on a face towards +z."""
    import bmesh
    import bpy
    me = bpy.data.meshes.new(name)
    bm = bmesh.new()
    low = [bm.verts.new(s.b(c)) for c in corners]
    high = [bm.verts.new(s.b((c[0], c[1], c[2] + thick))) for c in corners]
    bm.faces.new(low[::-1])
    bm.faces.new(high)
    for i in range(3):
        bm.faces.new((low[i], low[(i + 1) % 3], high[(i + 1) % 3], high[i]))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(me)
    bm.free()
    return s._object(name, me, material)

if __name__ == "__main__":
    s.reset()
    build()
    print("CONTROL TRIANGLES", s.finish(s.args()[0], s.args()[1]))
