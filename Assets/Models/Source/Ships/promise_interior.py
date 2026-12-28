"""MV Halloran's Promise"""

import math
import os
import sys

import bpy

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fittings as fit  # noqa: E402
import hullkit  # noqa: E402
import kit  # noqa: E402
import shiplib as s  # noqa: E402

s.reset()
box, cyl, socket, turned = s.box, s.cyl, s.socket, s.turned_box

# Materials
furniture = s.mat("furniture", (0.27, 0.29, 0.3), 0.6, 0.5, surface="helmet_composite", surface_scale=0.8, surface_keep=0.0)
casing = s.mat("console_casing", (0.24, 0.25, 0.27), 0.55, 0.5, surface="helmet_composite", surface_scale=0.8, surface_keep=0.0)
bare = s.mat("bare_steel", (0.45, 0.45, 0.46), 0.45, 0.85, surface="pipe_steel", surface_scale=1.0, surface_keep=0.1)
dark = s.mat("frame_dark", (0.13, 0.13, 0.14), 0.55, 0.8, surface="helmet_composite", surface_scale=0.8, surface_keep=0.0)
pipe = s.mat("pipe", (0.42, 0.42, 0.43), 0.45, 0.85, surface="pipe_steel", surface_scale=1.0, surface_keep=0.3)
pipe_red = s.mat("pipe_red", (0.45, 0.1, 0.08), 0.55, 0.4, surface="helmet_composite", surface_scale=0.8, surface_keep=0.0)
pipe_blue = s.mat("pipe_blue", (0.1, 0.2, 0.42), 0.55, 0.4, surface="helmet_composite", surface_scale=0.8, surface_keep=0.0)
tray = s.mat("cable_tray", (0.22, 0.23, 0.24), 0.5, 0.7, surface="metal_grate", surface_scale=0.6, surface_keep=0.4)
cable = s.mat("cable", (0.05, 0.05, 0.055), 0.8, 0.0)
cable_y = s.mat("cable_yellow", (0.55, 0.42, 0.06), 0.7, 0.0)
top = s.mat("tabletop", (0.46, 0.45, 0.42), 0.6, 0.0, surface="tabletop", surface_scale=1.0, surface_keep=0.0)
cushion = s.mat("cushion", (0.22, 0.25, 0.30), 0.95, 0.0, surface="fabric_cushion", surface_scale=0.8, surface_keep=0.3)
seat_leather = s.mat("seat", (0.13, 0.12, 0.11), 0.8, 0.0, surface="fabric_cushion", surface_scale=0.5, surface_keep=0.25)
mattress = s.mat("mattress", (0.52, 0.52, 0.49), 0.95, 0.0, surface="fabric_cushion", surface_scale=0.8, surface_keep=0.3)
blankets = [s.mat("blanket_%d" % i, c, 0.95, 0.0, surface="fabric_cushion", surface_scale=0.6, surface_keep=0.35)
            for i, c in enumerate(((0.22, 0.26, 0.32), (0.34, 0.18, 0.14), (0.2, 0.28, 0.2), (0.3, 0.3, 0.33)))]
curtain = s.mat("curtain", (0.24, 0.27, 0.22), 0.95, 0.0, surface="fabric_cushion", surface_scale=0.7, surface_keep=0.35)
hazard = s.mat("hazard", (0.72, 0.55, 0.10), 0.7, 0.1, surface="helmet_composite", surface_scale=0.8, surface_keep=0.0)
rubber = s.mat("rubber", (0.05, 0.05, 0.05), 0.95, 0.0)
white_paint = s.mat("white_paint", (0.7, 0.7, 0.66), 0.6, 0.2, surface="helmet_composite", surface_scale=0.8, surface_keep=0.0)
glow_green = s.mat("glow_green", (0.2, 0.9, 0.4), 0.4, 0.0, glow=(0.2, 0.9, 0.4), glow_strength=2.0)
glow_amber = s.mat("glow_amber", (1.0, 0.6, 0.15), 0.4, 0.0, glow=(1.0, 0.6, 0.15), glow_strength=2.0)
glow_red = s.mat("glow_red", (1.0, 0.15, 0.1), 0.4, 0.0, glow=(1.0, 0.15, 0.1), glow_strength=2.0)
glow_blue = s.mat("glow_blue", (0.12, 0.3, 0.7), 0.4, 0.0, glow=(0.12, 0.3, 0.7), glow_strength=0.35)
glow_warm = s.mat("glow_warm", (1.0, 0.85, 0.6), 0.4, 0.0, glow=(1.0, 0.85, 0.6), glow_strength=1.5)
gauge_face = s.mat("gauge_face", (0.82, 0.8, 0.72), 0.5, 0.0)
strap = s.mat("strap", (0.2, 0.19, 0.16), 0.9, 0.0, surface="fabric_cushion", surface_scale=0.12, surface_keep=0.25)
mug = s.mat("mug", (0.72, 0.55, 0.10), 0.5, 0.0)

TOP = 2.7
HALF = 3.4
BAY_HALF = 5.4

def solid(lo, hi):
    """What is walked into: a box that is never drawn."""
    return box("solid_", lo, hi, None)

def switches(x0, x1, y, z, rows=2, facing="z", colour=None):
    """A strip of toggles and lit buttons across a panel's face (at z, facing +z; or at x facing +-x)."""
    n = max(2, int((x1 - x0) / 0.07))
    for r in range(rows):
        for i in range(n):
            t = x0 + (x1 - x0) * (i + 0.5) / n
            m = (glow_green if (i + r) % 5 == 0 else glow_amber if (i * 7 + r) % 11 == 0 else dark) if colour is None else colour
            yy = y + r * 0.06
            if facing == "z":
                box("switch", (t - 0.012, yy - 0.012, z), (t + 0.012, yy + 0.012, z + 0.02), m)
            else:
                sg = 1.0 if facing == "+x" else -1.0
                box("switch", (z, yy - 0.012, t - 0.012), (z + sg * 0.02, yy + 0.012, t + 0.012), m)

def on_wall(side, at, u, y, d0, d1, name, material, bevel=0.0):
    """A box on a face that looks across the ship: `side` the way it looks (1 +x, -1 -x), `at` where it is in x, u its (z0, z1),
    y its (y0, y1), out from d0 to d1."""
    return box(name, (at + side * d0, y[0], u[0]), (at + side * d1, y[1], u[1]), material, bevel=bevel)

def bolts(side, at, places, r=0.009):
    for y, z in places:
        cyl("bolt", (at + side * 0.004, y, z), r, 0.01, "x", bare, segments=6)

def door(side, at, u, y, material, name="unit_door", pull="bar", hinge=0, vents=0):
    """A pressed steel door or drawer front on such a face: a fold round it, a panel in it, its pull."""
    (z0, z1), (y0, y1) = u, y
    on_wall(side, at, (z0, z1), (y0, y1), -0.004, 0.02, name, material, 0.005)
    if z1 - z0 > 0.2 and y1 - y0 > 0.2:
        for a, c, e, f in ((z0 + 0.045, z1 - 0.045, y0 + 0.045, y0 + 0.055), (z0 + 0.045, z1 - 0.045, y1 - 0.055, y1 - 0.045),
                           (z0 + 0.045, z0 + 0.055, y0 + 0.045, y1 - 0.045), (z1 - 0.055, z1 - 0.045, y0 + 0.045, y1 - 0.045)):
            on_wall(side, at, (a, c), (e, f), 0.017, 0.025, name + "_fold", material, 0.003)
    m = (z0 + z1) / 2
    if pull == "bar":  # Along its top
        w = min(0.11, (z1 - z0) * 0.3)
        cyl(name + "_pull", (at + side * 0.05, y1 - 0.085, m), 0.007, w * 2, "z", bare, segments=8)
        for z in (m - w + 0.012, m + w - 0.012):
            cyl(name + "_pull", (at + side * 0.034, y1 - 0.085, z), 0.005, 0.034, "x", bare, segments=6)
    elif pull == "latch":  # Up the edge away from its hinges
        z = z1 - 0.07 if hinge < 0 else z0 + 0.07
        y_ = (y0 + y1) / 2
        on_wall(side, at, (z - 0.022, z + 0.022), (y_ - 0.08, y_ + 0.08), 0.018, 0.026, name + "_latch", bare, 0.004)
        cyl(name + "_latch", (at + side * 0.038, y_, z), 0.008, 0.1, "y", bare, segments=8)
        for yy in (y_ - 0.04, y_ + 0.04):
            cyl(name + "_latch", (at + side * 0.03, yy, z), 0.006, 0.02, "x", bare, segments=6)
    if hinge:
        z = z0 if hinge < 0 else z1
        for yy in (y0 + 0.12, y1 - 0.12):
            cyl(name + "_hinge", (at + side * 0.018, yy, z), 0.009, 0.07, "y", dark, segments=8)
    for k in range(vents):
        on_wall(side, at, (z0 + 0.09, z1 - 0.09), (y1 - 0.13 - 0.035 * k, y1 - 0.118 - 0.035 * k), 0.015, 0.023, name + "_vent", dark)

def gauge(at, facing_yaw, radius=0.06):
    """A round dial with its needle, a real gauge (not a screen), its face towards facing_yaw (the game's: 0 -z, 90 +x, 180 +z)."""
    rim = cyl("gauge_rim", at, radius + 0.012, 0.03, "z", dark, segments=16)
    face = cyl("gauge_face", (at[0], at[1], at[2] + 0.016), radius, 0.005, "z", gauge_face, segments=16)
    needle = box("gauge_needle", (at[0] - 0.004, at[1] - 0.004, at[2] + 0.02), (at[0] + 0.004, at[1] + radius * 0.8, at[2] + 0.024), dark)
    turn = 180.0 - facing_yaw
    if abs(turn) > 1e-3:
        for o in (rim, face, needle):
            o.data.transform(s.G2B @ s.Matrix.Translation(at) @ s.Matrix.Rotation(math.radians(turn), 4, "Y") @
                             s.Matrix.Translation((-at[0], -at[1], -at[2])) @ s.G2B.inverted())
    return face

def pipe_run(points, radius, material, segments=10):
    """A pipe along straight runs between points (each run along one axis), with a joint at each bend."""
    for a, c in zip(points, points[1:]):
        axis = "x" if abs(a[0] - c[0]) > 1e-4 else ("y" if abs(a[1] - c[1]) > 1e-4 else "z")
        length = abs({"x": a[0] - c[0], "y": a[1] - c[1], "z": a[2] - c[2]}[axis])
        mid = ((a[0] + c[0]) / 2, (a[1] + c[1]) / 2, (a[2] + c[2]) / 2)
        cyl("pipe", mid, radius, length, axis, material, segments=segments)
    for p in points[1:-1]:
        cyl("pipe_joint", p, radius * 1.25, radius * 2.6, "y", material, segments=segments)

def clamps(axis, fixed, along, radius, material=dark):
    """Brackets holding a pipe to its wall, along one axis at the given places."""
    for t in along:
        p = list(fixed)
        idx = {"x": 0, "y": 1, "z": 2}[axis]
        p[idx] = t
        cyl("clamp", tuple(p), radius * 1.4, 0.05, axis, material, segments=8)

def cable_tray(x0, x1, y, z0, z1, ceiling=TOP):
    """A tray of cables along the ceiling (from x0..x1 across, z0..z1 along) on hangers up to it."""
    box("tray", (x0, y - 0.06, z0), (x1, y - 0.05, z1), tray)
    box("tray_lip", (x0, y - 0.06, z0), (x0 + 0.01, y - 0.003, z1), tray)
    box("tray_lip", (x1 - 0.01, y - 0.06, z0), (x1, y - 0.003, z1), tray)
    w = x1 - x0
    for k, m in enumerate((cable, cable, cable_y, cable)):
        cx = x0 + w * (k + 0.5) / 4
        cyl("cable", (cx, y - 0.035, (z0 + z1) / 2), 0.018, z1 - z0, "z", m, segments=6)
    n = max(1, int((z1 - z0) / 1.2))
    for i in range(n + 1):
        z = z0 + (z1 - z0) * i / n
        box("hanger", (x0 - 0.01, y - 0.065, z - 0.015), (x1 + 0.01, ceiling, z + 0.015), dark)

def seat(x, z, yaw, tall=False):
    kit.seat((x, z), yaw, dict(dark=dark, frame=casing, seat=seat_leather, trim=cable_y), tall=tall)

NOSE = -17.0
NOSE_FLOOR = -19.05

def nose_outline(half, low, high, top_cut, bottom_cut):
    """promise_hull.py's outline: eight points round a section across the ship."""
    return [(-half + bottom_cut, low), (-half, low + bottom_cut), (-half, high - top_cut), (-half + top_cut, high),
            (half - top_cut, high), (half, high - top_cut), (half, low + bottom_cut), (half - bottom_cut, low)]

def drawn_in(points, by):
    mid = (min(y for _, y in points) + max(y for _, y in points)) / 2.0
    return [(x - by * (1 if x > 0 else -1), y - by * (1 if y > mid else -1)) for x, y in points]

# The hull's nose sections (promise_hull.py's NOSE), the lining 0.12 inside them
HULL_NOSE = [(-20.1, nose_outline(2.75, -0.4, 0.85, 0.2, 0.5)), (-19.4, nose_outline(3.35, -0.65, 1.74, 0.35, 0.8)),
             (-18.4, nose_outline(3.75, -0.9, 3.0, 0.6, 0.7))]
nose_lining = s.mat("nose_lining", (0.30, 0.33, 0.33), 0.8, 0.0, surface="ship_panel", surface_scale=5.0, surface_keep=0.1)
nose_deck = s.mat("nose_deck", (0.16, 0.17, 0.18), 0.9, 0.0, surface="deck_plate", surface_scale=1.6, surface_keep=0.6)
room = nose_outline(HALF, -0.3, TOP, 0.02, 0.02)
lining = s.loft("nose_lining", [(z, drawn_in(o, 0.12)) for z, o in HULL_NOSE] + [(NOSE, room)], nose_lining, closed=True, cap_start=True)
lining.data.flip_normals()  # Seen from inside
thick = lining.modifiers.new("thick", "SOLIDIFY")
thick.thickness = 0.03
thick.offset = 1.0
for i, (lo, hi) in enumerate((((-2.6, 0.95, -20.2), (-0.98, 2.9, -18.35)), ((-0.9, 0.95, -20.2), (0.9, 2.9, -18.35)),
                              ((0.98, 0.95, -20.2), (2.6, 2.9, -18.35)))):
    pane = box("pane_cutter_%d" % i, lo, hi, None)
    cut = lining.modifiers.new("pane_%d" % i, "BOOLEAN")
    cut.operation = "DIFFERENCE"
    cut.solver = "EXACT"
    cut.object = pane
bpy.context.view_layer.objects.active = lining
for m in list(lining.modifiers):
    bpy.ops.object.modifier_apply(modifier=m.name)
for o in [o for o in bpy.context.scene.objects if o.name.startswith("pane_cutter_")]:
    bpy.data.objects.remove(o, do_unlink=True)
# Its floor, out to the lining at the deck's height
floor = lambda half: [(-half, -0.1), (half, -0.1), (half, 0.0), (-half, 0.0)]  # noqa: E731
s.loft("nose_deck", [(NOSE_FLOOR - 0.05, floor(3.1)), (-18.4, floor(3.66)), (NOSE, floor(HALF + 0.02))], nose_deck, closed=True, cap_start=True,
       cap_end=True)
# The windscreen's mullions and its sill, inside
for x in (-0.94, 0.94):
    s.plate("windscreen_mullion", [(x - 0.045, 0.9, -20.0), (x + 0.045, 0.9, -20.0), (x + 0.045, 2.88, -18.44), (x - 0.045, 2.88, -18.44)], 0.04, dark)

# The helm: a console under the glass, its top level where the screens lie in it
HELM_FRONT, HELM_BACK, HELM_HALF = -19.5, -18.75, 1.75
box("helm_body", (-HELM_HALF, 0.12, HELM_FRONT), (HELM_HALF, 0.78, HELM_BACK), casing, bevel=0.02)
box("helm_kick", (-HELM_HALF + 0.05, 0.0, HELM_FRONT + 0.05), (HELM_HALF - 0.05, 0.12, HELM_BACK - 0.1), dark)
box("helm_ledge", (-HELM_HALF, 0.78, HELM_FRONT), (HELM_HALF, 0.95, HELM_FRONT + 0.2), casing, bevel=0.015)
box("helm_edge", (-HELM_HALF - 0.02, 0.75, HELM_BACK - 0.08), (HELM_HALF + 0.02, 0.79, HELM_BACK + 0.01), rubber, bevel=0.01)
switches(-1.6, -1.0, 0.83, HELM_FRONT + 0.2, rows=2)
switches(-0.5, 0.5, 0.83, HELM_FRONT + 0.2, rows=2)
switches(1.0, 1.6, 0.83, HELM_FRONT + 0.2, rows=2)
solid((-HELM_HALF, 0.0, HELM_FRONT), (HELM_HALF, 0.95, HELM_BACK + 0.01))
socket("helm", (0.0, 0.795, -19.08))
socket("panel_nav", (-1.16, 0.782 + 0.23 * math.sin(math.radians(25.0)), -19.08), 0.0, -65.0)
socket("panel_comms", (1.16, 0.782 + 0.23 * math.sin(math.radians(25.0)), -19.08), 0.0, -65.0)
# The two pilots' seats
for x in (-1.0, 1.0):
    seat(x, -17.75, 0.0, tall=True)
# A station either side behind the seats
for sgn in (-1.0, 1.0):
    x0, x1 = (-HALF, -HALF + 0.6) if sgn < 0 else (HALF - 0.6, HALF)
    box("station", (x0, 0.0, -12.9), (x1, 0.85, -11.75), casing, bevel=0.02)
    bx0, bx1 = (-HALF, -HALF + 0.22) if sgn < 0 else (HALF - 0.22, HALF)
    box("station_back", (bx0, 0.85, -12.85), (bx1, 1.45, -11.8), casing, bevel=0.015)
    face_x = bx1 if sgn < 0 else bx0
    for k in range(3):
        for i in range(8):
            z = -12.75 + i * 0.13
            m = glow_amber if (i + k) % 4 == 0 else dark
            box("station_switch", (face_x - 0.005 if sgn < 0 else face_x - 0.015, 0.95 + k * 0.1, z), (face_x + 0.015 if sgn < 0 else face_x + 0.005, 0.98 + k * 0.1, z + 0.05), m)
    gauge((face_x + (0.016 if sgn < 0 else -0.016), 1.3, -12.05), 90.0 if sgn < 0 else -90.0, 0.06)
    solid((x0, 0.0, -12.9), (x1, 1.45, -11.75))
    # Cable bundles along the ceiling's edges
    cable_tray(sgn * 3.0 - 0.15, sgn * 3.0 + 0.15, TOP, NOSE + 0.1, -11.8)
# The chart table behind the pilots
NAV_Z = -14.4
box("nav_base", (-0.5, 0.0, NAV_Z - 0.22), (0.5, 0.12, NAV_Z + 0.22), dark, bevel=0.02)
box("nav_pedestal", (-0.32, 0.12, NAV_Z - 0.15), (0.32, 0.85, NAV_Z + 0.15), casing, bevel=0.02)
box("nav_top", (-0.62, 0.85, NAV_Z - 0.32), (0.62, 1.05, NAV_Z + 0.32), casing, bevel=0.025)
box("nav_rail", (-0.66, 0.98, NAV_Z - 0.36), (0.66, 1.0, NAV_Z + 0.36), bare, bevel=0.008)
switches(-0.5, 0.5, 0.9, NAV_Z + 0.32, rows=2)
solid((-0.62, 0.0, NAV_Z - 0.32), (0.62, 1.05, NAV_Z + 0.32))
socket("console", (0.0, 0.0, NAV_Z), 180.0)
socket("anchor_cockpit", (0.0, 0.0, -16.0))
s.socket("lamp_wall_0", (-1.8, TOP - 0.14, -15.0))
s.socket("lamp_wall_1", (1.8, TOP - 0.14, -15.0))

# The ops room
OPS_FRONT = -11.375
# The crew's meeting room
kit.meeting_table(0.0, -8.5, dict(top=top, frame=dark, dark=rubber, glow_a=glow_amber, casing=casing, bare=bare, seat=seat_leather))
socket("anchor_briefing", (0.0, 0.0, -6.4))
for i in range(2):  # Beside the cockpit's door
    socket("briefing_screen_%d" % i, (-2.03, 1.6, OPS_FRONT + 0.05))
# The contract terminal's desk on the starboard wall, its screen over it (the game's)
box("desk", (HALF - 0.55, 0.09, -10.0), (HALF, 0.88, -9.2), furniture, bevel=0.01)
box("desk_plinth", (HALF - 0.5, 0.0, -9.98), (HALF, 0.09, -9.22), dark)
box("desk_end", (HALF - 0.55, 0.0, -8.45), (HALF, 0.88, -8.4), furniture, bevel=0.008)
box("desk_back", (HALF - 0.03, 0.3, -9.2), (HALF, 0.88, -8.45), casing)
box("desk_stretcher", (HALF - 0.12, 0.1, -9.2), (HALF - 0.08, 0.16, -8.45), dark)
box("desk_top", (HALF - 0.6, 0.88, -10.05), (HALF, 0.92, -8.35), top, bevel=0.01)
box("desk_nosing", (HALF - 0.606, 0.876, -10.04), (HALF - 0.594, 0.9, -8.36), rubber, bevel=0.004)
box("desk_upstand", (HALF - 0.025, 0.918, -10.04), (HALF, 0.99, -8.36), bare, bevel=0.004)
for y0, y1 in ((0.11, 0.42), (0.43, 0.65), (0.66, 0.865)):
    door(-1, HALF - 0.55, (-9.985, -9.215), (y0, y1), furniture, "desk_drawer")
socket("terminal_screen", (HALF - 0.035, 1.62, -9.2), 90.0)
solid((HALF - 0.6, 0.0, -10.05), (HALF, 0.92, -8.35))
# Jump seats along the port wall forward of the hatch
for i in range(2):
    z = -11.0 + i * 0.85
    m = z + 0.3
    # Two rails up the wall, the back's pads on a pan between them
    for zz in (m - 0.25, m + 0.25):
        box("jump_rail", (-HALF, 0.3, zz - 0.02), (-HALF + 0.035, 1.56, zz + 0.02), dark, bevel=0.004)
        for y in (0.36, 0.95, 1.5):
            cyl("jump_bolt", (-HALF + 0.038, y, zz), 0.01, 0.008, "x", bare, segments=6)
    box("jump_shell", (-HALF + 0.03, 0.56, m - 0.265), (-HALF + 0.05, 1.54, m + 0.265), casing, bevel=0.008)
    for y0, y1, w in ((0.6, 0.86, 0.23), (0.875, 1.2, 0.23), (1.25, 1.5, 0.15)):
        box("jump_back", (-HALF + 0.045, y0, m - w), (-HALF + 0.115, y1, m + w), cushion, bevel=0.028, segments=3)
    for zz in (m - 0.243, m + 0.243):  # Its sides, holding a back in
        box("jump_side", (-HALF + 0.045, 0.62, zz - 0.022), (-HALF + 0.15, 1.18, zz + 0.022), seat_leather, bevel=0.018, segments=3)
    # The seat, let down on its hinge, two struts back to the rails
    cyl("jump_hinge", (-HALF + 0.07, 0.45, m), 0.018, 0.54, "z", bare, segments=12)
    box("jump_pan", (-HALF + 0.06, 0.445, m - 0.24), (-HALF + 0.47, 0.475, m + 0.24), casing, bevel=0.008)
    box("jump_cushion", (-HALF + 0.08, 0.47, m - 0.225), (-HALF + 0.3, 0.565, m + 0.225), cushion, bevel=0.03, segments=3)
    box("jump_cushion", (-HALF + 0.29, 0.47, m - 0.225), (-HALF + 0.48, 0.575, m + 0.225), cushion, bevel=0.035, segments=3)
    for zz in (m - 0.236, m + 0.236):
        turned("jump_strut", (-HALF + 0.22, 0.385, zz), (0.42, 0.022, 0.014), 0.0, bare, roll=20.0)
    # Its straps: over the shoulders to a buckle, and across from either side
    for zz, k in ((m - 0.09, 1), (m + 0.09, -1)):
        box("jump_strap", (-HALF + 0.112, 0.66, zz - 0.02), (-HALF + 0.118, 1.24, zz + 0.02), strap)
        box("jump_strap_slot", (-HALF + 0.1, 1.225, zz - 0.028), (-HALF + 0.122, 1.25, zz + 0.028), bare, bevel=0.003)
        box("jump_adjuster", (-HALF + 0.112, 0.9, zz - 0.026), (-HALF + 0.126, 0.945, zz + 0.026), bare, bevel=0.003)
        box("jump_tongue", (-HALF + 0.112, 0.61, zz - 0.022), (-HALF + 0.124, 0.665, zz + 0.022), bare, bevel=0.003)
        box("jump_lap", (-HALF + 0.12, 0.571, min(m - k * 0.03, m - k * 0.2)), (-HALF + 0.165, 0.576, max(m - k * 0.03, m - k * 0.2)), strap)
    box("jump_buckle", (-HALF + 0.115, 0.572, m - 0.034), (-HALF + 0.17, 0.592, m + 0.034), dark, bevel=0.006)
    socket("sit", (-HALF + 0.27, 0.57, m), 90.0)
solid((-HALF, 0.0, -11.05), (-HALF + 0.5, 0.57, -9.4))
# A bench along the starboard wall, aft, across from the hatch
box("bench", (HALF - 0.4, 0.09, -6.88), (HALF, 0.42, -4.42), furniture, bevel=0.01)
box("bench_plinth", (HALF - 0.35, 0.0, -6.86), (HALF, 0.09, -4.44), dark)
box("bench_pan", (HALF - 0.46, 0.41, -6.9), (HALF, 0.445, -4.4), casing, bevel=0.008)
box("bench_backing", (HALF - 0.03, 0.445, -6.9), (HALF, 1.08, -4.4), casing, bevel=0.008)
for k in range(3):
    z0 = -6.89 + k * 0.827
    s.soft("bench_pad", (HALF - 0.46, 0.435, z0), (HALF - 0.09, 0.535, z0 + 0.82), cushion, k=9.0, sag=0.012, wrinkle=0.004, seed=k * 3.1)
    s.soft("bench_back", (HALF - 0.13, 0.5, z0), (HALF - 0.02, 1.06, z0 + 0.82), cushion, k=9.0, wrinkle=0.0, seed=k * 5.3)
    door(-1, HALF - 0.4, (z0 + 0.01, z0 + 0.81), (0.105, 0.405), furniture, "bench_locker", hinge=0)
for z in (-6.45, -5.65, -4.85):
    socket("sit", (HALF - 0.24, 0.52, z), -90.0)
solid((HALF - 0.45, 0.0, -6.9), (HALF, 0.52, -4.4))
# Everybody arriving
for p in range(8):
    socket("spawn_%d" % p, (-1.3 + (p % 4) * 1.0, 0.1, -5.6 + (p // 4) * 0.9))
s.socket("lamp_ceiling_0", (0.0, TOP - 0.04, -9.5))
s.socket("lamp_ceiling_1", (0.0, TOP - 0.04, -6.0))
cable_tray(HALF - 0.35, HALF - 0.05, TOP, -11.3, -4.2)
# The boarding hatch (the game's, ShipMap)
socket("hatch_control_0", (-HALF, 1.3, -5.75), -90.0)
socket("hatch_control_1", (-HALF - 0.25 - 0.3, 1.3, -5.85), 90.0)

# The crew section
CREW_FRONT = -3.875
CREW_BACK = 3.25
cable_tray(0.44, 0.74, TOP, CREW_FRONT, CREW_BACK)
s.socket("lamp_ceiling_3", (0.0, TOP - 0.04, -1.8))
s.socket("lamp_ceiling_4", (0.0, TOP - 0.04, 1.9))

# The bunks: two stacks of two along the hull, curtains, reading lamps, a shelf each
BUNK_ROOM_BACK = 0.45
for b_i, (z0, z1) in enumerate(((-3.8, -1.8), (-1.72, 0.28))):
    x1 = -HALF + 0.97
    for zp in (z0 + 0.04, z1 - 0.04):
        for x in (-HALF + 0.03, x1 - 0.03):
            box("bunk_post", (x - 0.025, 0.012, zp - 0.025), (x + 0.025, 2.3, zp + 0.025), dark, bevel=0.007)
            box("bunk_foot", (x - 0.03, 0.0, zp - 0.04), (x + 0.045, 0.014, zp + 0.04), dark, bevel=0.003)
        for y in (2.24, 1.0):
            box("bunk_tie", (-HALF + 0.05, y, zp - 0.016), (x1 - 0.05, y + 0.032, zp + 0.016), dark, bevel=0.004)
    box("bunk_top_rail", (x1 - 0.045, 2.24, z0 + 0.06), (x1 - 0.015, 2.275, z1 - 0.06), dark, bevel=0.006)
    for l_i, level in enumerate((0.35, 1.45)):
        box("bunk_pan", (-HALF, level + 0.03, z0 + 0.01), (x1 - 0.02, level + 0.06, z1 - 0.01), casing)
        box("bunk_rail", (x1 - 0.024, level, z0), (x1, level + 0.13, z1), dark, bevel=0.008)
        box("bunk_rail_lip", (x1 - 0.05, level + 0.115, z0 + 0.01), (x1 - 0.01, level + 0.133, z1 - 0.01), dark, bevel=0.005)
        for zz in (z0, z1 - 0.02):
            box("bunk_rail", (-HALF, level, zz), (x1 - 0.01, level + 0.12, zz + 0.02), dark, bevel=0.005)
        bolts(1, x1, [(level + yy, zz) for yy in (0.035, 0.09) for zz in (z0 + 0.04, z1 - 0.04)])
        s.soft("mattress", (-HALF + 0.03, level + 0.05, z0 + 0.03), (x1 - 0.05, level + 0.235, z1 - 0.03), mattress, k=10.0, cuts=7, sag=0.012, wrinkle=0.006, seed=b_i + l_i * 2)
        # Tucked in, turned down at the head
        s.soft("blanket", (-HALF + 0.02, level + 0.085, z0 + 0.024), (x1 - 0.042, level + 0.262, z1 - 0.62), blankets[(b_i * 2 + l_i) % 4], k=11.0, cuts=11, sag=0.014, wrinkle=0.016, seed=b_i * 4 + l_i)
        s.soft("blanket_turned", (-HALF + 0.022, level + 0.2, z1 - 0.8), (x1 - 0.044, level + 0.27, z1 - 0.6), mattress, k=13.0, cuts=8, wrinkle=0.012, seed=b_i + l_i)
        s.soft("pillow", (-HALF + 0.17, level + 0.2, z1 - 0.52), (-HALF + 0.8, level + 0.38, z1 - 0.1), mattress, k=4.0, cuts=8, pinch=0.45, sag=0.035, wrinkle=0.012, seed=7.0 + b_i * 3 + l_i)
        # The curtain on its rail, drawn back to the head
        cyl("curtain_rail", (x1 - 0.005, level + 1.0 if l_i == 0 else level + 0.77, (z0 + z1) / 2), 0.009, z1 - z0 - 0.1, "z", bare, segments=8)
        hang = level + 0.985 if l_i == 0 else level + 0.755
        s.skin("curtain", 44, 5, lambda u, v: (x1 + 0.004 + math.sin(u * math.pi * 11) * (0.02 + 0.014 * v) + 0.004 * math.sin(u * 37.0),
                                               hang - v * (hang - level - 0.17) + 0.004 * math.sin(u * 23.0) * v, z1 - 0.07 - u * (0.36 + 0.04 * v)), curtain, 0.004)
        for k in range(6):
            s.ring("curtain_ring", (x1 - 0.005, hang + 0.012, z1 - 0.09 - k * 0.065), 0.014, 0.0025, "z", bare, segments=10, sides=5)
        # A lamp over the pillow on the hull, a shelf with a lip
        cyl("reading_lamp_plate", (-HALF + 0.008, level + 0.72, z1 - 0.3), 0.04, 0.016, "x", dark, segments=16, bevel=0.003)
        hullkit.pipe([(-HALF + 0.01, level + 0.72, z1 - 0.3), (-HALF + 0.07, level + 0.74, z1 - 0.3), (-HALF + 0.12, level + 0.7, z1 - 0.3)], 0.006, bare, "reading_lamp_arm", 8)
        cyl("reading_lamp", (-HALF + 0.125, level + 0.675, z1 - 0.3), 0.026, 0.06, "y", dark, segments=16, radius2=0.018)
        cyl("fx_reading_lamp", (-HALF + 0.125, level + 0.6445, z1 - 0.3), 0.021, 0.004, "y", glow_warm, segments=12)
        box("bunk_shelf", (-HALF, level + 0.55, z0 + 0.3), (-HALF + 0.15, level + 0.565, z0 + 0.95), furniture, bevel=0.003)
        box("bunk_shelf_lip", (-HALF + 0.14, level + 0.55, z0 + 0.3), (-HALF + 0.15, level + 0.6, z0 + 0.95), furniture, bevel=0.003)
        for zz in (z0 + 0.38, z0 + 0.87):
            box("bunk_shelf_bracket", (-HALF, level + 0.47, zz - 0.008), (-HALF + 0.01, level + 0.55, zz + 0.008), dark)
            box("bunk_shelf_bracket", (-HALF, level + 0.54, zz - 0.008), (-HALF + 0.12, level + 0.551, zz + 0.008), dark)
        for k, (w, h) in enumerate(((0.03, 0.17), (0.022, 0.15), (0.036, 0.18))):
            z = z0 + 0.34 + k * 0.04
            box("book", (-HALF + 0.015, level + 0.565, z), (-HALF + 0.125, level + 0.565 + h, z + w), blankets[(b_i + l_i + k) % 4], bevel=0.003)
            box("book_pages", (-HALF + 0.02, level + 0.569, z + 0.004), (-HALF + 0.121, level + 0.5675 + h, z + w - 0.004), mattress)
    # What keeps the one on top in, and the way up to them
    for y in (1.78,):
        cyl("bunk_guard", (x1 - 0.03, y, z0 + 0.98), 0.012, 0.66, "z", bare, segments=10)
        for zz in (z0 + 0.66, z0 + 1.3):
            cyl("bunk_guard", (x1 - 0.03, y - 0.1, zz), 0.012, 0.2, "y", bare, segments=10)
    for zz in (z0 + 0.14, z0 + 0.46):
        cyl("bunk_ladder", (x1 + 0.03, 1.08, zz), 0.014, 1.52, "y", bare, segments=10)
        for y in (0.42, 1.52):
            cyl("bunk_ladder", (x1 + 0.014, y, zz), 0.011, 0.034, "x", bare, segments=8)
    for y in (0.62, 0.88, 1.14, 1.4, 1.66):
        cyl("bunk_rung", (x1 + 0.03, y, z0 + 0.3), 0.012, 0.32, "z", bare, segments=8)
    # Drawers under the lower one
    box("bunk_drawers", (-HALF + 0.02, 0.05, z0 + 0.08), (x1 - 0.06, 0.345, z1 - 0.08), casing)
    for k in range(2):
        za = z0 + 0.09 + k * 0.915
        door(1, x1 - 0.06, (za, za + 0.905), (0.06, 0.335), furniture, "bunk_drawer")
    solid((-HALF, 0.0, z0), (-HALF + 0.97, 0.47, z1))
    solid((-HALF, 1.45, z0), (-HALF + 0.97, 1.57, z1))
s.socket("lamp_wall_2", (-2.1, TOP - 0.14, -1.8))

# The galley
G0, G1 = 0.55, CREW_BACK
F = -HALF + 0.58
box("counter_kick", (-HALF, 0.0, G0 + 0.07), (F - 0.06, 0.1, 2.59), dark)
box("counter", (-HALF, 0.1, G0 + 0.05), (F, 0.7, 2.6), furniture)
box("counter_rail", (F - 0.03, 0.7, G0 + 0.05), (F, 0.88, 2.6), furniture)
for z in (G0 + 0.05, 2.58):
    box("counter_end", (-HALF, 0.7, z), (F - 0.03, 0.88, z + 0.02), furniture)
SX0, SX1, SZ0, SZ1 = -HALF + 0.14, -HALF + 0.5, 0.88, 1.36
for lo, hi in (((-HALF, G0 + 0.03), (-HALF + 0.64, SZ0)), ((-HALF, SZ1), (-HALF + 0.64, 2.62)), ((-HALF, SZ0), (SX0, SZ1)), ((SX1, SZ0), (-HALF + 0.64, SZ1))):
    box("counter_top", (lo[0], 0.88, lo[1]), (hi[0], 0.92, hi[1]), top)
box("counter_nosing", (-HALF + 0.63, 0.874, G0 + 0.03), (-HALF + 0.648, 0.923, 2.62), bare, bevel=0.005)
box("splashback", (-HALF, 0.92, G0 + 0.05), (-HALF + 0.012, 1.24, 2.6), bare)
# The sink let into it
box("sink_floor", (SX0 - 0.004, 0.735, SZ0 - 0.004), (SX1 + 0.004, 0.745, SZ1 + 0.004), bare)
for lo, hi in (((SX0 - 0.006, SZ0 - 0.006), (SX0 + 0.004, SZ1 + 0.006)), ((SX1 - 0.004, SZ0 - 0.006), (SX1 + 0.006, SZ1 + 0.006)),
               ((SX0 + 0.004, SZ0 - 0.006), (SX1 - 0.004, SZ0 + 0.004)), ((SX0 + 0.004, SZ1 - 0.004), (SX1 - 0.004, SZ1 + 0.006))):
    box("sink", (lo[0], 0.74, lo[1]), (hi[0], 0.918, hi[1]), bare)
for lo, hi in (((SX0 - 0.02, SZ0 - 0.02), (SX0 + 0.003, SZ1 + 0.02)), ((SX1 - 0.003, SZ0 - 0.02), (SX1 + 0.02, SZ1 + 0.02)),
               ((SX0 + 0.003, SZ0 - 0.02), (SX1 - 0.003, SZ0 + 0.003)), ((SX0 + 0.003, SZ1 - 0.003), (SX1 - 0.003, SZ1 + 0.02))):
    box("sink_rim", (lo[0], 0.918, lo[1]), (hi[0], 0.925, hi[1]), bare)
cyl("sink_drain", ((SX0 + SX1) / 2, 0.7465, (SZ0 + SZ1) / 2), 0.032, 0.006, "y", dark, segments=16)
ZT = (SZ0 + SZ1) / 2
cyl("tap_foot", (-HALF + 0.08, 0.932, ZT), 0.026, 0.024, "y", bare, segments=16, bevel=0.004)
hullkit.pipe([(-HALF + 0.08, 0.93, ZT)] + [(-HALF + 0.155 - 0.075 * math.cos(a), 1.12 + 0.075 * math.sin(a), ZT) for a in [math.pi * k / 7 for k in range(8)]] +
             [(-HALF + 0.23, 1.08, ZT)], 0.011, bare, "tap", 10)
for z, m in ((ZT - 0.07, pipe_blue), (ZT + 0.07, pipe_red)):
    cyl("tap_valve", (-HALF + 0.08, 0.945, z), 0.013, 0.05, "y", bare, segments=10)
    cyl("tap_handle", (-HALF + 0.08, 0.976, z), 0.022, 0.014, "y", m, segments=12, bevel=0.004)
n = 4
for k in range(n):
    w = (2.6 - G0 - 0.05) / n
    a = G0 + 0.05 + k * w
    door(1, F, (a + 0.006, a + w - 0.006), (0.115, 0.69), furniture, "counter_door", hinge=-1 if k % 2 else 1, pull="latch")
    if k != 1:
        door(1, F, (a + 0.006, a + w - 0.006), (0.705, 0.868), furniture, "counter_drawer")
# The hotplate: two rings on a steel top, its knobs along the front
box("hotplate", (-HALF + 0.08, 0.92, 1.83), (-HALF + 0.55, 0.945, 2.46), bare, bevel=0.006)
box("hotplate_glass", (-HALF + 0.1, 0.944, 1.85), (-HALF + 0.46, 0.949, 2.44), rubber)
for zc in (2.0, 2.29):
    cyl("hotplate_pan", (-HALF + 0.28, 0.951, zc), 0.108, 0.006, "y", bare, segments=28)
    for r in (0.09, 0.066, 0.042, 0.018):
        s.ring("hotplate_coil", (-HALF + 0.28, 0.96, zc), r, 0.0085, "y", dark, segments=24, sides=6)
for z in (1.95, 2.08, 2.21, 2.34):
    cyl("hotplate_knob", (-HALF + 0.505, 0.955, z), 0.016, 0.024, "y", dark, segments=12, bevel=0.003)
# The coffee machine: its tank, its spout over a jug on the plate
CZ, CX = 1.6, -HALF + 0.05
box("coffee_back", (CX, 0.92, CZ - 0.13), (CX + 0.11, 1.32, CZ + 0.13), dark, bevel=0.012)
box("coffee_head", (CX, 1.19, CZ - 0.13), (CX + 0.32, 1.32, CZ + 0.13), dark, bevel=0.018)
box("coffee_plate", (CX, 0.92, CZ - 0.13), (CX + 0.32, 0.95, CZ + 0.13), dark, bevel=0.01)
cyl("coffee_warmer", (CX + 0.2, 0.953, CZ), 0.085, 0.008, "y", bare, segments=20)
cyl("coffee_basket", (CX + 0.2, 1.165, CZ), 0.075, 0.06, "y", rubber, segments=20, radius2=0.09)
cyl("coffee_jug", (CX + 0.2, 1.01, CZ), 0.08, 0.105, "y", bare, segments=20, radius2=0.066, bevel=0.008)
cyl("coffee_jug_lid", (CX + 0.2, 1.071, CZ), 0.06, 0.018, "y", dark, segments=20, bevel=0.004)
hullkit.pipe([(CX + 0.268, 1.05, CZ), (CX + 0.315, 1.045, CZ), (CX + 0.315, 0.985, CZ), (CX + 0.276, 0.975, CZ)], 0.008, dark, "coffee_jug_handle", 8)
box("fx_coffee_light", (CX + 0.32, 1.24, CZ - 0.09), (CX + 0.325, 1.255, CZ - 0.06), glow_red)
cyl("coffee_switch", (CX + 0.324, 1.247, CZ + 0.05), 0.014, 0.012, "x", bare, segments=12)
for zz, zz1, k in ((G0 + 0.05, 1.45, 2), (2.15, 2.6, 1)):
    box("cupboard", (-HALF, 1.55, zz), (-HALF + 0.36, 2.3, zz1), furniture, bevel=0.006)
    w = (zz1 - zz) / k
    for i in range(k):
        door(1, -HALF + 0.36, (zz + i * w + 0.005, zz + (i + 1) * w - 0.005), (1.56, 2.29), furniture, "cupboard_door", hinge=1 if i or k == 1 else -1, pull="latch")
    box("cupboard_light", (-HALF + 0.12, 1.535, zz + 0.08), (-HALF + 0.2, 1.552, zz1 - 0.08), dark, bevel=0.003)
    box("fx_cupboard_light", (-HALF + 0.13, 1.531, zz + 0.1), (-HALF + 0.19, 1.536, zz1 - 0.1), glow_warm)
# The fridge: a freezer over it, both in their seals
FZ0, FZ1, FX = 2.63, G1 - 0.02, -HALF + 0.57
box("fridge", (-HALF, 0.09, FZ0), (FX, 1.95, FZ1), white_paint, bevel=0.012)
box("fridge_plinth", (-HALF, 0.0, FZ0 + 0.02), (FX - 0.03, 0.09, FZ1 - 0.02), dark)
for k in range(4):
    box("fridge_vent", (FX - 0.034, 0.02 + k * 0.017, FZ0 + 0.06), (FX - 0.026, 0.028 + k * 0.017, FZ1 - 0.06), bare)
for y0, y1 in ((0.1, 1.33), (1.345, 1.945)):
    box("fridge_seal", (FX - 0.002, y0 + 0.01, FZ0 + 0.01), (FX + 0.014, y1 - 0.01, FZ1 - 0.01), rubber)
    box("fridge_door", (FX + 0.012, y0, FZ0 + 0.002), (FX + 0.05, y1, FZ1 - 0.002), white_paint, bevel=0.012, segments=3)
    m = y1 - 0.3 if y0 < 1.0 else y0 + 0.2
    cyl("fridge_handle", (FX + 0.085, m, FZ0 + 0.05), 0.01, 0.34, "y", bare, segments=10)
    for y in (m - 0.14, m + 0.14):
        cyl("fridge_handle", (FX + 0.066, y, FZ0 + 0.05), 0.008, 0.036, "x", bare, segments=8)
    for y in (y0 + 0.03, y1 - 0.03):
        cyl("fridge_hinge", (FX + 0.03, y, FZ1 + 0.002), 0.012, 0.05, "y", dark, segments=10)
solid((-HALF, 0.0, G0 + 0.03), (-HALF + 0.64, 0.92, 2.62))
solid((-HALF, 0.0, 2.62), (-HALF + 0.62, 1.95, G1 - 0.02))
# The table folds down from the aft bulkhead on a strut
box("galley_table", (-2.55, 0.725, G1 - 0.6), (-1.25, 0.76, G1 - 0.02), top, bevel=0.008)
box("galley_table_edge", (-2.555, 0.722, G1 - 0.607), (-1.245, 0.75, G1 - 0.594), bare, bevel=0.004)
box("galley_table_ledger", (-2.5, 0.64, G1 - 0.05), (-1.3, 0.73, G1), dark, bevel=0.006)
cyl("galley_table_hinge", (-1.9, 0.72, G1 - 0.055), 0.01, 1.16, "x", bare, segments=8)
for x in (-2.35, -1.45):
    box("galley_table_bearer", (x - 0.02, 0.69, G1 - 0.55), (x + 0.02, 0.727, G1 - 0.05), dark, bevel=0.004)
    hullkit.pipe([(x, 0.7, G1 - 0.42), (x, 0.3, G1 - 0.02)], 0.012, bare, "galley_table_stay", 10)
    box("galley_table_shoe", (x - 0.03, 0.25, G1 - 0.02), (x + 0.03, 0.35, G1), dark, bevel=0.004)
solid((-2.55, 0.0, G1 - 0.6), (-1.25, 0.76, G1 - 0.02))
for x in (-2.25, -1.55):
    zs = G1 - 0.95
    cyl("stool_post", (x, 0.24, zs), 0.032, 0.44, "y", bare, segments=16)
    cyl("stool_sleeve", (x, 0.12, zs), 0.045, 0.2, "y", dark, segments=16, bevel=0.005)
    cyl("stool_pan", (x, 0.463, zs), 0.1, 0.03, "y", dark, segments=20, radius2=0.165)
    cyl("stool_rim", (x, 0.488, zs), 0.178, 0.024, "y", bare, segments=28, bevel=0.005)
    s.turned_box("stool_lever", (x + 0.12, 0.44, zs + 0.05), (0.1, 0.012, 0.012), 0.0, bare)
    s.soft("stool_seat", (x - 0.176, 0.486, zs - 0.176), (x + 0.176, 0.55, zs + 0.176), cushion, k=2.4, cuts=7, sag=0.006)
    for k in range(4):
        a = math.pi * (k + 0.5) / 2
        cyl("stool_bolt", (x + 0.115 * math.cos(a), 0.033, zs + 0.115 * math.sin(a)), 0.011, 0.014, "y", bare, segments=6)
    socket("sit", (x, 0.545, G1 - 0.95), 180.0)
    cyl("stool_foot", (x, 0.014, G1 - 0.95), 0.15, 0.028, "y", dark, segments=24, bevel=0.006)
    solid((x - 0.17, 0.0, G1 - 1.12), (x + 0.17, 0.55, G1 - 0.78))
box("porthole_frame", (-HALF, 1.28, 1.48), (-HALF + 0.05, 1.35, 2.12), dark)
box("porthole_frame", (-HALF, 1.85, 1.48), (-HALF + 0.05, 1.92, 2.12), dark)
box("porthole_frame", (-HALF, 1.35, 1.48), (-HALF + 0.05, 1.85, 1.55), dark)
box("porthole_frame", (-HALF, 1.35, 2.05), (-HALF + 0.05, 1.85, 2.12), dark)
bolts(1, -HALF + 0.05, [(y, z) for y in (1.315, 1.885) for z in (1.515, 1.7, 1.9, 2.085)])
s.socket("lamp_ceiling_5", (-2.1, TOP - 0.04, 1.9))
pipe_run([(-HALF + 0.08, 0.6, 0.9), (-HALF + 0.08, 0.6, 0.62), (-HALF + 0.08, TOP - 0.1, 0.62)], 0.03, pipe)

# The loadout room
LX = HALF - 0.55
box("loadout", (LX, 0.09, -1.85), (HALF, 2.4, -0.15), furniture, bevel=0.012)
box("loadout_plinth", (LX + 0.03, 0.0, -1.83), (HALF, 0.09, -0.17), dark)
for z0, z1, hinge in ((-1.835, -1.004, -1), (-0.996, -0.165, 1)):
    on_wall(-1, LX, (z0, z1), (0.1, 2.08), -0.004, 0.02, "loadout_door", dark, 0.006)
    for a, c, y0, y1 in ((z0 + 0.05, z1 - 0.05, 0.16, 0.95), (z0 + 0.05, z1 - 0.05, 1.98, 2.03)):
        on_wall(-1, LX, (a, c), (y0, y1), 0.016, 0.03, "loadout_panel", furniture, 0.008)
    for k in range(5):
        on_wall(-1, LX, (z0 + 0.15, z1 - 0.15), (0.26 + k * 0.045, 0.275 + k * 0.045), 0.026, 0.033, "loadout_vent", dark)
    z = z0 if hinge < 0 else z1
    for y in (0.3, 1.1, 1.9):
        cyl("loadout_hinge", (LX - 0.018, y, z), 0.012, 0.11, "y", bare, segments=10)
    m = -1.0 + hinge * 0.075
    cyl("loadout_bar", (LX - 0.05, 0.74, m), 0.011, 0.3, "y", bare, segments=10)
    for y in (0.62, 0.86):
        cyl("loadout_bar", (LX - 0.032, y, m), 0.008, 0.036, "x", bare, segments=8)
on_wall(-1, LX, (-1.7, -0.3), (2.12, 2.34), 0.0, 0.016, "loadout_sign", hazard, 0.005)
bolts(-1, LX - 0.016, [(y, z) for y in (2.15, 2.31) for z in (-1.66, -0.34)])
for z in (-1.9, -0.1):
    box("loadout_line", (HALF - 1.6, 0.0, z - 0.04), (HALF - 0.55, 0.004, z + 0.04), hazard)
box("loadout_line", (HALF - 1.68, 0.0, -1.9), (HALF - 1.6, 0.004, -0.1), hazard)
socket("loadout_screen", (HALF - 0.6, 1.5, -1.0), 90.0)
solid((HALF - 0.55, 0.0, -1.85), (HALF, 2.4, -0.15))
ZB = CREW_FRONT + 0.7
for x in (1.1, HALF - 0.16):
    for z in (CREW_FRONT + 0.02, ZB - 0.06):
        box("gear_leg", (x, 0.012, z), (x + 0.06, 0.88, z + 0.06), furniture, bevel=0.006)
        box("gear_leg_foot", (x - 0.012, 0.0, z - 0.012), (x + 0.072, 0.014, z + 0.072), dark, bevel=0.003)
    box("gear_leg_tie", (x + 0.01, 0.2, CREW_FRONT + 0.08), (x + 0.05, 0.25, ZB - 0.06), furniture, bevel=0.004)
box("gear_rail", (1.16, 0.8, ZB - 0.05), (HALF - 0.16, 0.88, ZB - 0.01), furniture, bevel=0.005)
box("gear_shelf", (1.12, 0.245, CREW_FRONT + 0.04), (HALF - 0.12, 0.27, ZB - 0.05), casing, bevel=0.004)
box("gear_back", (1.16, 0.27, CREW_FRONT + 0.0), (HALF - 0.16, 0.88, CREW_FRONT + 0.02), casing)
box("gear_bench_top", (1.05, 0.88, CREW_FRONT), (HALF - 0.05, 0.92, CREW_FRONT + 0.75), top, bevel=0.008)
box("gear_bench_edge", (1.045, 0.874, CREW_FRONT + 0.742), (HALF - 0.045, 0.924, CREW_FRONT + 0.754), bare, bevel=0.004)
# Its drawers at one end
box("gear_drawers", (HALF - 0.78, 0.31, CREW_FRONT + 0.05), (HALF - 0.17, 0.882, ZB - 0.02), furniture, bevel=0.006)
for y0, y1 in ((0.325, 0.55), (0.56, 0.71), (0.72, 0.865)):
    box("gear_drawer", (HALF - 0.77, y0, ZB - 0.022), (HALF - 0.18, y1, ZB + 0.002), furniture, bevel=0.005)
    cyl("gear_pull", (HALF - 0.475, y1 - 0.05, ZB + 0.032), 0.007, 0.24, "x", bare, segments=8)
    for x in (HALF - 0.575, HALF - 0.375):
        cyl("gear_pull", (x, y1 - 0.05, ZB + 0.016), 0.005, 0.034, "z", bare, segments=6)
# A vice on its corner
VX, VZ = 1.4, CREW_FRONT + 0.6
cyl("vice_base", (VX, 0.935, VZ), 0.075, 0.03, "y", pipe_blue, segments=20, bevel=0.004)
box("vice_body", (VX - 0.045, 0.945, VZ - 0.12), (VX + 0.045, 1.03, VZ + 0.05), pipe_blue, bevel=0.012)
box("vice_jaw", (VX - 0.07, 1.0, VZ + 0.0), (VX + 0.07, 1.07, VZ + 0.045), pipe_blue, bevel=0.008)
box("vice_jaw_face", (VX - 0.068, 1.03, VZ + 0.043), (VX + 0.068, 1.068, VZ + 0.052), bare)
box("vice_jaw", (VX - 0.07, 0.97, VZ + 0.075), (VX + 0.07, 1.07, VZ + 0.12), pipe_blue, bevel=0.008)
box("vice_jaw_face", (VX - 0.068, 1.03, VZ + 0.068), (VX + 0.068, 1.068, VZ + 0.077), bare)
box("vice_slide", (VX - 0.022, 0.965, VZ - 0.16), (VX + 0.022, 1.0, VZ + 0.1), bare, bevel=0.004)
cyl("vice_screw", (VX, 0.985, VZ + 0.15), 0.013, 0.08, "z", bare, segments=12)
cyl("vice_bar", (VX, 0.985, VZ + 0.18), 0.006, 0.2, "x", bare, segments=8)
for x in (VX - 0.1, VX + 0.1):
    cyl("vice_bar_end", (x, 0.985, VZ + 0.18), 0.011, 0.016, "x", bare, segments=10)
# The rack over it: a back between two uprights, rails with clips and a shelf
RX0, RX1 = 1.3, HALF - 0.4
box("gear_rack", (RX0, 1.3, CREW_FRONT), (RX1, 2.2, CREW_FRONT + 0.03), casing, bevel=0.004)
for x in (RX0, (RX0 + RX1) / 2 - 0.02, RX1 - 0.04):
    box("rack_upright", (x, 1.28, CREW_FRONT + 0.02), (x + 0.04, 2.22, CREW_FRONT + 0.06), dark, bevel=0.005)
    s.plate("rack_bracket", [(x + 0.02, 1.98, CREW_FRONT + 0.05), (x + 0.02, 2.17, CREW_FRONT + 0.05), (x + 0.02, 2.17, CREW_FRONT + 0.27), (x + 0.02, 2.15, CREW_FRONT + 0.27)], 0.008, dark)
box("rack_shelf", (RX0, 2.17, CREW_FRONT), (RX1, 2.19, CREW_FRONT + 0.3), casing, bevel=0.004)
box("rack_shelf_lip", (RX0, 2.17, CREW_FRONT + 0.29), (RX1, 2.23, CREW_FRONT + 0.3), casing, bevel=0.004)
for y in (1.42, 1.82):
    box("rack_slot", (RX0 + 0.02, y, CREW_FRONT + 0.055), (RX1 - 0.02, y + 0.045, CREW_FRONT + 0.07), bare, bevel=0.003)
    for i in range(9):
        x = RX0 + 0.13 + i * (RX1 - RX0 - 0.26) / 8
        for sg in (-1, 1):
            box("rack_clip", (x + sg * 0.022 - 0.004, y + 0.006, CREW_FRONT + 0.068), (x + sg * 0.022 + 0.004, y + 0.038, CREW_FRONT + 0.125), dark, bevel=0.002)
solid((1.05, 0.0, CREW_FRONT), (HALF - 0.05, 0.92, CREW_FRONT + 0.75))
solid((1.3, 1.3, CREW_FRONT), (HALF - 0.4, 2.2, CREW_FRONT + 0.3))
# The suit locker on the starboard wall between the bench and the loadout locker
socket("suit_locker", (HALF, 0.0, -2.6), 90.0)
s.socket("lamp_ceiling_6", (2.1, TOP - 0.04, -1.6))
# A bench to pull boots on at, aft of the door, across from the gear locker
with fit.at(0.9, 1.75, 90.0):
    fit.boot_bench(dict(seat=seat_leather, frame=dark, rail=bare, furniture=furniture, bare=bare), 1.5)

# Its aft end
U0 = 1.95
for x in (1.4, 1.85, 2.3, 2.75):
    hullkit.tank((x, 0.98, 2.98), 0.2, 1.72, "y", pipe_blue, dark, "air_tank", 28, 0)
    cyl("air_tank_foot", (x, 0.06, 2.98), 0.165, 0.12, "y", dark, segments=24, bevel=0.008)
    cyl("air_tank_neck", (x, 1.86, 2.98), 0.04, 0.09, "y", bare, segments=16)
    cyl("air_tank_valve", (x, 1.92, 2.98), 0.028, 0.08, "y", bare, segments=12, bevel=0.004)
    cyl("air_tank_stem", (x, 1.92, 2.93), 0.01, 0.08, "z", bare, segments=8)
    s.ring("air_tank_wheel", (x, 1.92, 2.89), 0.036, 0.007, "z", pipe_red, segments=16, sides=6)
    box("air_tank_spoke", (x - 0.034, 1.916, 2.887), (x + 0.034, 1.924, 2.893), pipe_red)
    box("air_tank_spoke", (x - 0.004, 1.886, 2.887), (x + 0.004, 1.954, 2.893), pipe_red)
    pipe_run([(x, 1.95, 2.98), (x, 2.35, 2.98)], 0.018, pipe)
    for y in (0.55, 1.42):  # Its band, back to the rails
        cyl("tank_band", (x, y, 2.98), 0.206, 0.045, "y", dark, segments=28)
pipe_run([(1.3, 2.35, 2.98), (3.1, 2.35, 2.98)], 0.04, pipe)
pipe_run([(3.1, 2.35, 2.98), (3.1, 2.35, U0 + 0.15), (3.1, TOP - 0.05, U0 + 0.15)], 0.04, pipe)
clamps("x", (0.0, 2.35, 2.98), (1.62, 2.52), 0.04)
for x in (1.62, 2.52):
    box("pipe_hanger", (x - 0.02, 2.35, 3.0), (x + 0.02, 2.39, CREW_BACK), dark)
for y in (0.55, 1.42):
    box("tank_rail", (1.15, y - 0.03, 3.17), (3.0, y + 0.03, 3.205), dark, bevel=0.004)
    for x in (1.2, 2.07, 2.93):
        box("tank_rail_lug", (x, y - 0.045, 3.2), (x + 0.05, y + 0.045, CREW_BACK), dark, bevel=0.003)
# The scrubber: its cartridges behind a door, a duct up out of it
SZ_0, SZ_1 = U0 + 0.1, U0 + 0.55
box("scrubber", (2.87, 0.08, SZ_0), (HALF, 1.08, SZ_1), casing, bevel=0.012)
box("scrubber_plinth", (2.9, 0.0, SZ_0 + 0.02), (HALF, 0.08, SZ_1 - 0.02), dark)
door(-1, 2.87, (SZ_0 + 0.02, SZ_1 - 0.02), (0.1, 0.62), furniture, "scrubber_door", pull="latch", hinge=1)
for k in range(8):
    on_wall(-1, 2.87, (SZ_0 + 0.05, SZ_1 - 0.05), (0.68 + k * 0.04, 0.7 + k * 0.04), -0.002, 0.012, "scrubber_louvre", dark, 0.003)
on_wall(-1, 2.87, (SZ_0 + 0.03, SZ_1 - 0.03), (1.01, 1.05), 0.0, 0.008, "scrubber_plate", hazard)
cyl("scrubber_collar", (3.15, 1.1, (SZ_0 + SZ_1) / 2), 0.13, 0.05, "y", dark, segments=24, bevel=0.006)
cyl("scrubber_duct", (3.15, (1.1 + TOP) / 2, (SZ_0 + SZ_1) / 2), 0.105, TOP - 1.12, "y", casing, segments=24)
for y in (1.6, 2.15, TOP - 0.03):
    cyl("scrubber_duct_joint", (3.15, y, (SZ_0 + SZ_1) / 2), 0.115, 0.035, "y", dark, segments=24)
gauge((HALF - 0.03, 1.5, 2.2), -90.0, 0.07)
gauge((HALF - 0.03, 1.5, 2.45), -90.0, 0.07)
solid((1.18, 0.0, 2.76), (2.97, 1.97, CREW_BACK))
solid((2.85, 0.0, U0 + 0.1), (HALF, 1.1, U0 + 0.55))
s.socket("lamp_ceiling_7", (2.1, TOP - 0.04, 2.25))

# The bay
BAY_FRONT, BAY_BACK, BAY_TOP = 3.5, 19.5, 5.6
socket("panel_bay", (-2.3, 1.6, BAY_FRONT + 0.05), 0.0)
for i, (x, z) in enumerate(((-3.2, 7.5), (-3.2, 15.5), (3.2, 7.5), (3.2, 15.5))):
    s.socket("lamp_flood_%d" % i, (x, BAY_TOP - 0.1, z))
for sgn in (-1.0, 1.0):
    cable_tray(sgn * 5.05 - 0.2, sgn * 5.05 + 0.2, 4.9, BAY_FRONT + 0.3, BAY_BACK - 0.3, BAY_TOP)
    # A hose reel and an extinguisher on each wall
    X = sgn * BAY_HALF
    for dx in (0.06, 0.3):
        cyl("hose_flange", (X - sgn * dx, 1.3, 4.9), 0.36, 0.014, "x", pipe_red, segments=32)
        s.ring("hose_flange_rim", (X - sgn * dx, 1.3, 4.9), 0.358, 0.01, "x", pipe_red, segments=32, sides=6)
    for i, dx in enumerate((0.09, 0.128, 0.166, 0.204, 0.242, 0.274)):
        s.ring("hose", (X - sgn * dx, 1.3, 4.9), 0.285 + 0.006 * (i % 2), 0.02, "x", rubber, segments=32, sides=8)
    cyl("hose_drum", (X - sgn * 0.18, 1.3, 4.9), 0.27, 0.24, "x", dark, segments=24)
    cyl("hose_hub", (X - sgn * 0.175, 1.3, 4.9), 0.06, 0.33, "x", bare, segments=16, bevel=0.006)
    box("hose_bracket", (X - sgn * 0.02, 0.95, 4.82), (X, 1.65, 4.98), dark, bevel=0.005)
    hullkit.pipe([(X - sgn * 0.24, 1.3, 5.185), (X - sgn * 0.24, 1.0, 5.24), (X - sgn * 0.12, 0.82, 5.32), (X - sgn * 0.08, 0.95, 5.4)], 0.02, rubber, "hose_end", 10)
    cyl("hose_nozzle", (X - sgn * 0.08, 1.02, 5.4), 0.026, 0.16, "y", bare, segments=14, radius2=0.014)
    box("hose_clip", (X - sgn * 0.09, 0.99, 5.36), (X, 1.02, 5.44), dark, bevel=0.003)
    with fit.at(X, 6.3, 90.0 if sgn < 0 else -90.0):
        fit.extinguisher(dict(red=pipe_red, dark=dark, bare=bare))
# A ladder up the starboard wall to the girders, for the floods
for x in (BAY_HALF - 0.05,):
    for zz in (12.3, 12.75):
        box("ladder_rail", (x - 0.12, 0.0, zz), (x - 0.08, BAY_TOP - 0.3, zz + 0.04), hazard, bevel=0.006)
        for y in (0.4, 1.9, 3.4, 4.9):
            box("ladder_bracket", (x - 0.09, y, zz + 0.008), (BAY_HALF, y + 0.05, zz + 0.032), dark, bevel=0.003)
    for y in [0.3 + 0.3 * i for i in range(17)]:
        cyl("ladder_rung", (x - 0.1, y, 12.54), 0.015, 0.45, "z", bare, segments=6)
# Floor paint
for (x0, x1, z0, z1) in ((-0.06, 0.06, 4.0, 4.6), (-0.06, 0.06, 18.4, 19.0)):
    box("bay_mark", (x0, 0.0, z0), (x1, 0.004, z1), white_paint)
s.socket("anchor_hangar", (0.0, 0.0, 13.3))

# The engine room
E0, E1 = 19.75, 24.5
# The reactor
RZ = 22.0
cyl("reactor_base", (0.0, 0.08, RZ), 0.95, 0.16, "y", dark, segments=48, bevel=0.012)
cyl("reactor_skirt", (0.0, 0.24, RZ), 0.86, 0.18, "y", casing, segments=48, radius2=0.78)
cyl("reactor", (0.0, 1.25, RZ), 0.74, 1.9, "y", casing, segments=48)
cyl("fx_reactor_band", (0.0, 1.25, RZ), 0.765, 0.2, "y", glow_blue, segments=48)
for y in (1.09, 1.41):
    cyl("reactor_flange", (0.0, y, RZ), 0.81, 0.09, "y", dark, segments=48, bevel=0.01)
for y in (0.42, 0.98, 1.52, 2.1):
    cyl("reactor_hoop", (0.0, y, RZ), 0.775, 0.045, "y", bare, segments=48, bevel=0.005)
for k in range(16):  # Bars over the core's band, the bolts of its flanges
    a = 2 * math.pi * (k + 0.5) / 16
    cx, cz = math.cos(a), math.sin(a)
    cyl("reactor_bar", (cx * 0.79, 1.25, RZ + cz * 0.79), 0.012, 0.26, "y", dark, segments=8)
    for y in (1.145, 1.355):
        cyl("reactor_bolt", (cx * 0.79, y + (0.012 if y > 1.25 else -0.012) * 0.0, RZ + cz * 0.79), 0.02, 0.02, "y", bare, segments=6)
for k in range(12):
    a = math.pi * k / 6
    cyl("reactor_bolt", (math.cos(a) * 0.905, 0.172, RZ + math.sin(a) * 0.905), 0.024, 0.03, "y", bare, segments=6)
for y0, y1 in ((0.46, 0.94), (1.56, 2.06)):
    for k in range(12):
        s.turned_box("reactor_rib", (math.cos(math.pi * k / 6) * 0.75, (y0 + y1) / 2, RZ + math.sin(math.pi * k / 6) * 0.75), (0.05, y1 - y0, 0.025), 30.0 * k, casing, bevel=0.004)
cyl("reactor_cap", (0.0, 2.24, RZ), 0.76, 0.1, "y", dark, segments=48, bevel=0.01)
cyl("reactor_head", (0.0, 2.36, RZ), 0.62, 0.16, "y", casing, segments=48, radius2=0.26)
for k in range(12):
    a = math.pi * (k + 0.5) / 6
    cyl("reactor_bolt", (math.cos(a) * 0.69, 2.3, RZ + math.sin(a) * 0.69), 0.022, 0.035, "y", bare, segments=6)
cyl("reactor_stack", (0.0, 2.57, RZ), 0.18, 0.26, "y", pipe, segments=24)
cyl("reactor_stack_flange", (0.0, TOP - 0.03, RZ), 0.25, 0.04, "y", dark, segments=24)
for sgn in (-1.0, 1.0):
    line = pipe_red if sgn < 0 else pipe_blue
    hullkit.pipe([(sgn * 0.7, 1.75, 22.0), (sgn * 1.5, 1.75, 22.0), (sgn * 1.57, 1.78, 22.0), (sgn * 1.6, 1.85, 22.0), (sgn * 1.6, TOP, 22.0)], 0.07, line, "coolant", 20)
    for x in (0.8, 1.3):
        cyl("coolant_flange", (sgn * x, 1.75, 22.0), 0.105, 0.03, "x", bare, segments=20)
    for y in (2.1, TOP - 0.02):
        cyl("coolant_flange", (sgn * 1.6, y, 22.0), 0.105, 0.03, "y", bare, segments=20)
    cyl("coolant_valve", (sgn * 1.05, 1.75, 22.0), 0.1, 0.16, "x", dark, segments=20, bevel=0.012)
    cyl("coolant_stem", (sgn * 1.05, 1.9, 22.0), 0.013, 0.18, "y", bare, segments=10)
    s.ring("coolant_wheel", (sgn * 1.05, 1.99, 22.0), 0.095, 0.011, "y", hazard, segments=24, sides=8)
    for d in ((0.095, 0.008), (0.008, 0.095)):
        box("coolant_spoke", (sgn * 1.05 - d[0], 1.984, 22.0 - d[1]), (sgn * 1.05 + d[0], 1.996, 22.0 + d[1]), hazard)
solid((-0.95, 0.0, 21.05), (0.95, 2.4, 22.95))
for sgn in (-1.0, 1.0):
    x0, x1 = (-HALF, -HALF + 0.7) if sgn < 0 else (HALF - 0.7, HALF)
    side = -sgn
    wall, face = sgn * HALF, sgn * (HALF - 0.67)
    lo, hi = sorted((wall, face))
    box("machinery", (lo, 0.1, 20.3), (hi, 1.58, 23.9), casing, bevel=0.012)
    box("machinery_plinth", (min(wall, face + sgn * 0.04), 0.0, 20.33), (max(wall, face + sgn * 0.04), 0.1, 23.87), dark)
    # Its top edge, and a run of ducts and pipes up out of it
    on_wall(side, face, (20.29, 23.91), (1.55, 1.6), -0.03, 0.022, "machinery_nosing", dark, 0.006)
    for z in (20.75, 23.45):
        cyl("machinery_pipe", (sgn * (HALF - 0.25), (1.57 + TOP) / 2, z), 0.06, TOP - 1.57, "y", pipe, segments=20)
        for y in (1.6, 2.2, TOP - 0.02):
            cyl("machinery_flange", (sgn * (HALF - 0.25), y, z), 0.09, 0.035, "y", bare, segments=20)
    # Four bays of it: a louvred one at each end, a door, and the gauges
    for k in range(4):
        z0 = 20.32 + k * 0.895
        z1 = z0 + 0.885
        if k in (0, 3):
            on_wall(side, face, (z0, z1), (0.12, 1.53), -0.004, 0.012, "machinery_panel", furniture, 0.005)
            for j in range(11):
                turned("machinery_louvre", (face + side * 0.018, 0.32 + j * 0.095, (z0 + z1) / 2), (0.008, 0.075, 0.68), 0.0, dark, roll=side * 28.0)
            bolts(side, face + side * 0.012, [(y, z) for y in (0.17, 1.48) for z in (z0 + 0.05, z1 - 0.05)], 0.012)
        elif k == 1:
            door(side, face, (z0, z1), (0.12, 1.53), furniture, "machinery_door", pull="latch", hinge=1, vents=4)
            on_wall(side, face, (z0 + 0.3, z1 - 0.3), (1.12, 1.24), 0.018, 0.026, "machinery_warning", hazard, 0.003)
        else:
            on_wall(side, face, (z0, z1), (0.12, 0.92), -0.004, 0.02, "machinery_panel", furniture, 0.005)
            on_wall(side, face, (z0, z1), (0.93, 1.53), -0.004, 0.012, "machinery_board", dark, 0.005)
            for i, z in enumerate((z0 + 0.17, z0 + 0.44, z0 + 0.71)):
                gauge((face + side * 0.027, 1.34, z), 90.0 if sgn < 0 else -90.0, 0.075)
            for i in range(7):
                z = z0 + 0.14 + i * 0.1
                cyl("machinery_switch", (face + side * 0.02, 1.13, z), 0.013, 0.03, "x", bare, segments=10)
                on_wall(side, face, (z - 0.012, z + 0.012), (1.03, 1.05), 0.01, 0.018, "fx_machinery_light" if i % 3 == 0 else "machinery_lamp", glow_green if i % 3 == 0 else rubber)
            for i in range(3):
                bolts(side, face + side * 0.02, [(0.2, z0 + 0.1 + i * 0.34), (0.85, z0 + 0.1 + i * 0.34)], 0.012)
    solid((x0, 0.0, 20.3), (x1, 1.6, 23.9))
    cable_tray(sgn * 3.0 - 0.15, sgn * 3.0 + 0.15, TOP, E0 + 0.1, E1 - 0.1)
s.socket("lamp_ceiling_8", (0.0, TOP - 0.04, 20.6))
s.socket("lamp_wall_3", (0.0, TOP - 0.14, 23.9))

glb, blend = s.args()[0], s.args()[1]
tris = s.finish(glb, blend, bay=True)
print("INTERIOR TRIANGLES", tris)
