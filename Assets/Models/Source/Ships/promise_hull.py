"""MV Halloran's Promise -- the starter ship's outside (a Brennan-Holt BH-9 utility hauler: second-hand, worn, patched).

Built round the rooms the game lays out (Game/World/ShipMap.cpp, which these numbers are the same as): the crew sections
+-3.65 wide outside their walls, floors' undersides at -0.5, roofs at 3.0; the bay +-5.65 and 5.95 tall; the cockpit's nose
wall at z -17.25, the stern at 24.75. Its openings are where the rooms' are: the windscreen and side windows, the boarding
door and the stair's slot under it to port, the bay's floor doors. The legs' pods, the stair, the door's linings and the
hatch are the game's own (they move), added to this by ShipMap.

    blender --background --factory-startup --python promise_hull.py -- <out.glb> <out.blend>
"""

import math
import os
import sys

import bpy

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import shiplib as s  # noqa: E402

s.reset()

# --- Materials -----------------------------------------------------------------------------------------------------------
PAINT = dict(surface="painted_metal", surface_scale=2.2, surface_on_thing=1, surface_wear=0.55)
primary = s.mat("paint_primary", (0.26, 0.27, 0.285), 0.6, 0.45, **PAINT)
secondary = s.mat("paint_secondary", (0.09, 0.095, 0.1), 0.62, 0.6, surface="painted_metal", surface_scale=1.6, surface_on_thing=1, surface_wear=0.4)
accent = s.mat("paint_accent", (0.92, 0.52, 0.14), 0.5, 0.5, surface="painted_metal", surface_scale=1.2, surface_on_thing=1, surface_wear=0.35)
# Plates put on second-hand: primer grey-green, and bare metal where the paint never went back on.
patch = s.mat("patch_primer", (0.30, 0.33, 0.28), 0.7, 0.35, surface="painted_metal", surface_scale=1.4, surface_on_thing=1, surface_wear=0.75)
bare = s.mat("bare_metal", (0.42, 0.42, 0.43), 0.5, 0.85, surface="hull_plating", surface_scale=2.0, surface_on_thing=1, surface_keep=0.5)
frame = s.mat("frame_dark", (0.12, 0.12, 0.13), 0.55, 0.8, surface="hull_dark", surface_scale=2.0, surface_on_thing=1, surface_keep=0.4)
scorch = s.mat("scorched", (0.07, 0.065, 0.06), 0.8, 0.5, surface="hull_scorched", surface_scale=2.5, surface_on_thing=1, surface_keep=0.5)
hazard_y = s.mat("hazard_yellow", (0.78, 0.58, 0.1), 0.65, 0.2, surface="painted_metal", surface_scale=1.0, surface_on_thing=1, surface_wear=0.6)
hazard_k = s.mat("hazard_black", (0.04, 0.04, 0.04), 0.7, 0.2)
lettering = s.mat("lettering", (0.86, 0.84, 0.78), 0.6, 0.1, surface="painted_metal", surface_scale=0.8, surface_on_thing=1, surface_wear=0.45)
nozzle = s.mat("nozzle_metal", (0.2, 0.19, 0.18), 0.45, 1.0, surface="hull_scorched", surface_scale=1.5, surface_on_thing=1, surface_keep=0.6)
rubber = s.mat("rubber", (0.05, 0.05, 0.05), 0.95, 0.0)
red = s.mat("lamp_red", (1.0, 0.12, 0.08), 0.4, 0.0, glow=(1.0, 0.12, 0.08), glow_strength=4.0)
green = s.mat("lamp_green", (0.1, 1.0, 0.2), 0.4, 0.0, glow=(0.1, 1.0, 0.2), glow_strength=4.0)
glass_lit = s.mat("glass_lit", (0.55, 0.45, 0.3), 0.2, 0.0, glow=(0.55, 0.45, 0.3), glow_strength=0.6)
white = s.mat("lamp_white", (1.0, 1.0, 0.95), 0.4, 0.0, glow=(1.0, 1.0, 0.95), glow_strength=4.0)
amber = s.mat("lamp_amber", (1.0, 0.55, 0.15), 0.4, 0.0, glow=(1.0, 0.55, 0.15), glow_strength=2.0)
engine_glow = s.mat("engine_glow", (0.55, 0.75, 1.0), 0.4, 0.0)

# --- The shell -----------------------------------------------------------------------------------------------------------
# Outlines across the ship, (x, y), the same eight points round: the crew sections' and the bay's.
def outline(half, low, high, top_cut, bottom_cut):
    return [(-half + bottom_cut, low), (-half, low + bottom_cut), (-half, high - top_cut), (-half + top_cut, high),
            (half - top_cut, high), (half, high - top_cut), (half, low + bottom_cut), (half - bottom_cut, low)]


BODY = outline(3.9, -1.0, 3.35, 0.5, 0.45)
BAY = outline(5.95, -0.95, 6.2, 0.5, 0.45)
NOSE_FACE = -17.31   # where the body's full section ends, just ahead of the cockpit's nose wall
STERN_FACE = 24.85
# The nose, ahead of that: no flat face, but the body raked forward and in -- the roof sloping down into the windscreen, the
# sides and the belly drawing in to a blunt prow (ShipMap's barriers round it follow these).
NOSE = [(-20.7, outline(1.45, 0.05, 0.75, 0.3, 0.3)), (-20.0, outline(2.3, -0.3, 1.2, 0.55, 0.5)), (-19.4, outline(3.2, -0.6, 2.2, 1.1, 0.8)),
        (-18.4, outline(3.75, -0.9, 3.0, 0.9, 0.7))]
NOSE_TIP = NOSE[0][0]
# And the bay's front no flat wall either: the roof rising from over the galley into a fairing, the sides swelling out to the
# bay's last (the galley's porthole, at z 1.55 to 2.05, still in the body's side).
SHOULDER = outline(3.9, -1.0, 4.7, 1.1, 0.45)
shell = s.loft("shell", NOSE + [(NOSE_FACE, BODY), (0.6, BODY), (2.2, SHOULDER), (3.2, BAY), (19.8, BAY), (21.8, BODY), (STERN_FACE, BODY)], primary,
               closed=True, cap_start=True, cap_end=True)
solid = shell.modifiers.new("thick", "SOLIDIFY")
solid.thickness = 0.06
solid.offset = -1.0
solid.use_even_offset = True

DOOR_FROM, DOOR_TO = -7.6, -6.2          # KestrelStation::kAirlockFrom/To
SLOT_FROM, SLOT_TO = DOOR_FROM - 0.37, DOOR_TO + 0.37
cutters = [
    # The bay's floor doors' shaft.
    ((-4.55, -2.5, 4.5), (4.55, -0.45, 18.5)),
    # The windscreen, three panes in the nose's slope, and the side windows.
    ((-2.25, 1.35, -19.9), (-0.85, 2.85, -18.2)),
    ((-0.75, 1.35, -19.9), (0.75, 2.85, -18.2)),
    ((0.85, 1.35, -19.9), (2.25, 2.85, -18.2)),
    ((-4.5, 1.0, -16.3), (-3.5, 2.1, -13.0)),
    ((3.5, 1.0, -16.3), (4.5, 2.1, -13.0)),
    # The boarding door, and the stair's slot under it.
    ((-4.5, -0.02, DOOR_FROM - 0.02), (-3.5, 2.3, DOOR_TO + 0.02)),
    ((-4.5, -0.5, SLOT_FROM), (-3.5, -0.09, SLOT_TO)),
    # The galley's and the bunks' portholes (ShipMap: kPortholes).
    ((-4.5, 1.35, 1.55), (-3.5, 1.85, 2.05)),
    ((-4.5, 1.35, -2.75), (-3.5, 1.85, -2.25)),
]
for i, (lo, hi) in enumerate(cutters):
    c = s.box("cutter_%d" % i, lo, hi, None)
    mod = shell.modifiers.new("cut_%d" % i, "BOOLEAN")
    mod.operation = "DIFFERENCE"
    mod.solver = "EXACT"
    mod.object = c
    c.hide_render = True
bpy.context.view_layer.objects.active = shell
for m in list(shell.modifiers):
    bpy.ops.object.modifier_apply(modifier=m.name)
for o in [o for o in bpy.context.scene.objects if o.name.startswith("cutter_")]:
    bpy.data.objects.remove(o, do_unlink=True)

# --- Frames round the body: raised rings of dark steel, where nothing opens --------------------------------------------------
def ring(name, base, z, width, proud, material):
    grown = [((x * (abs(x) + proud) / abs(x)) if abs(x) > 1e-3 else x, (y + proud if y > 1.0 else y - proud)) for x, y in base]
    return s.loft(name, [(z - width / 2, grown), (z + width / 2, grown)], material, closed=True)


for z in (-15.0 + 3.6, -9.3, -3.6, -0.4):  # the cockpit's back, ahead of the door, aft of it, before the shoulders
    if DOOR_FROM - 0.4 < z < DOOR_TO + 0.4:
        continue
    ring("frame_ring", BODY, z, 0.18, 0.045, frame)
for z in (5.2, 7.6, 15.4, 17.8):
    ring("frame_ring", BAY, z, 0.22, 0.05, frame)
ring("frame_ring", BODY, 23.0, 0.18, 0.045, frame)

# --- Plating: panels a little proud of the skin, painted; a few put on second-hand, and some bare --------------------------
def side_plate(name, x_out, y0, y1, z0, z1, material, proud=0.018):
    """A plate on a side (x_out: the skin's x there, its sign the side)."""
    sgn = 1.0 if x_out > 0 else -1.0
    return s.box(name, (x_out, y0, z0), (x_out + sgn * proud, y1, z1), material, bevel=0.008)


def roof_plate(name, y_top, x0, x1, z0, z1, material, proud=0.018):
    return s.box(name, (x0, y_top, z0), (x1, y_top + proud, z1), material, bevel=0.008)


PANELS = [(-11.2, -9.5), (-9.1, -7.9), (-5.9, -3.8), (-3.4, -2.95), (-2.05, -0.6), (-0.2, 1.4)]
for sgn in (-1.0, 1.0):
    for i, (z0, z1) in enumerate(PANELS):
        if sgn < 0 and z1 > DOOR_FROM - 0.5 and z0 < DOOR_TO + 0.5:
            continue
        # Two rows: under the belt and over it.
        mat_low = patch if (i + (sgn > 0)) % 3 == 1 else primary
        side_plate("plate", sgn * 3.9, -0.45, 0.05, z0, z1, mat_low)
        if not (sgn < 0 and i == 5):  # (the galley's porthole)
            side_plate("plate", sgn * 3.9, 0.65, 2.7, z0 + 0.05, z1 - 0.05, bare if (i == 2 and sgn > 0) else primary, 0.012)
    # The belt: the accent along the body, round the door to port.
    if sgn < 0:
        side_plate("belt", -3.9, 0.15, 0.55, -11.3, DOOR_FROM - 0.25, accent, 0.03)
        side_plate("belt", -3.9, 0.15, 0.55, DOOR_TO + 0.25, 2.0, accent, 0.03)
    else:
        side_plate("belt", 3.9, 0.15, 0.55, -11.3, 2.0, accent, 0.03)
    # The cockpit's side: under its window, and its brow over it.
    side_plate("plate", sgn * 3.9, -0.4, 0.85, -16.9, -12.2, primary)
    side_plate("plate", sgn * 3.9, 2.25, 2.75, -16.9, -12.2, secondary)
    # The bay's sides: a panel between each pair of frames, the name's band along the top, a stripe of the accent.
    for z0, z1 in ((3.6, 5.0), (5.4, 7.4), (7.8, 15.2), (15.6, 17.6), (18.0, 19.5)):
        side_plate("bay_plate", sgn * 5.95, 0.4, 3.6, z0, z1, patch if (sgn > 0 and z0 == 15.6) else primary)
        side_plate("bay_plate", sgn * 5.95, 3.8, 4.8, z0, z1, secondary, 0.014)
    side_plate("bay_stripe", sgn * 5.95, 5.0, 5.35, 3.5, 19.6, accent, 0.03)
    # Under the bay's sides, a darker strake along the bottom.
    side_plate("strake", sgn * 5.95, -0.45, 0.25, 3.5, 19.6, secondary, 0.03)

for z0, z1 in ((-16.8, -12.4), (-11.0, -7.6), (-7.2, -3.6), (-3.2, 0.2)):
    roof_plate("roof_plate", 3.35, -3.3, -0.95, z0, z1, primary)
    roof_plate("roof_plate", 3.35, 0.95, 3.3, z0 + 0.3, z1 + 0.3, patch if z0 == -7.2 else primary)
for z0, z1 in ((3.6, 8.8), (9.6, 12.8), (13.6, 19.4)):
    roof_plate("roof_plate", 6.2, -5.3, -0.4, z0, z1, primary)
    roof_plate("roof_plate", 6.2, 0.4, 5.3, z0, z1, bare if z0 == 9.6 else primary)
roof_plate("roof_plate", 3.35, -3.3, 3.3, 22.0, 24.5, secondary)

# --- The nose: the windscreen's glass (lit, on the stage only: aboard, the cockpit is behind it), its frame, the prow ----------
# The glass: the nose's own skin just inside the shell, kept only where the panes are.
def inset(outline_points, by):
    return [(x - by * (1 if x > 0 else -1), y - by * (1 if y > 0.5 else -1)) for x, y in outline_points]


glass = s.loft("stage_fx_glass", [(z, inset(o, 0.07)) for z, o in NOSE], glass_lit, closed=True)
thin = glass.modifiers.new("thin", "SOLIDIFY")
thin.thickness = 0.015
keep = s.box("glass_keep", (-2.3, 1.3, -19.95), (2.3, 2.9, -18.15), None)
cut = glass.modifiers.new("keep", "BOOLEAN")
cut.operation = "INTERSECT"
cut.solver = "EXACT"
cut.object = keep
bpy.context.view_layer.objects.active = glass
for m in list(glass.modifiers):
    bpy.ops.object.modifier_apply(modifier=m.name)
bpy.data.objects.remove(keep, do_unlink=True)
# A dark band round the glass: the windscreen's surround, along the slope's top and bottom edges.
s.plate("windscreen_frame", [(-2.35, 2.95, -18.58), (2.35, 2.95, -18.58), (2.35, 2.75, -18.73), (-2.35, 2.75, -18.73)], 0.03, frame)
s.plate("windscreen_frame", [(-2.35, 1.42, -19.83), (2.35, 1.42, -19.83), (2.35, 1.22, -19.93), (-2.35, 1.22, -19.93)], 0.03, frame)
# The prow: headlights either side of its face, a sensor blister under it, a bumper strip along its foot.
for x in (-0.72, 0.72):
    s.cyl("headlight_rim", (x, 0.42, NOSE_TIP - 0.03), 0.17, 0.1, "z", frame, segments=14)
    s.cyl("fx_headlight", (x, 0.42, NOSE_TIP - 0.08), 0.13, 0.04, "z", white, segments=14)
s.cyl("blister", (0.0, -0.45, -19.5), 0.3, 0.25, "y", frame, segments=16, radius2=0.22)
s.box("bumper", (-1.2, 0.02, NOSE_TIP - 0.08), (1.2, 0.16, NOSE_TIP + 0.04), frame, bevel=0.02)
# The side windows' frames.
for sgn in (-1.0, 1.0):
    for (y0, y1, z0, z1) in ((0.86, 1.0, -16.45, -12.85), (2.1, 2.24, -16.45, -12.85), (1.0, 2.1, -16.45, -16.3), (1.0, 2.1, -13.0, -12.85),
                             (1.0, 2.1, -14.7, -14.6)):
        s.box("window_frame", (sgn * 3.88, y0, z0), (sgn * 4.0, y1, z1), frame, bevel=0.01)
    # The portholes' rims (the galley's and the bunks', to port only).
for zc in (1.8, -2.5):
    s.box("porthole_rim", (-4.0, 1.25, zc - 0.35), (-3.88, 1.35, zc + 0.35), frame, bevel=0.01)
    s.box("porthole_rim", (-4.0, 1.85, zc - 0.35), (-3.88, 1.95, zc + 0.35), frame, bevel=0.01)
    s.box("porthole_rim", (-4.0, 1.35, zc - 0.35), (-3.88, 1.85, zc - 0.25), frame, bevel=0.01)
    s.box("porthole_rim", (-4.0, 1.35, zc + 0.25), (-3.88, 1.85, zc + 0.35), frame, bevel=0.01)

# --- Round the bay's floor doors, underneath: a hazard border --------------------------------------------------------------
def hazard_strip(x0, x1, z0, z1, along_x):
    n = int(round(((x1 - x0) if along_x else (z1 - z0)) / 0.6))
    for i in range(max(n, 1)):
        a = i / n
        c = (i + 1) / n
        lo = (x0 + (x1 - x0) * a, -1.0, z0) if along_x else (x0, -1.0, z0 + (z1 - z0) * a)
        hi = (x0 + (x1 - x0) * c, -0.965, z1) if along_x else (x1, -0.965, z0 + (z1 - z0) * c)
        s.box("hazard", lo, hi, hazard_y if i % 2 == 0 else hazard_k)


hazard_strip(-4.95, 4.95, 4.1, 4.45, True)
hazard_strip(-4.95, 4.95, 18.55, 18.9, True)
hazard_strip(-4.95, -4.6, 4.45, 18.55, False)
hazard_strip(4.6, 4.95, 4.45, 18.55, False)

# --- On the roof: the utility trunk along the spine, radiators on the bay's shoulders, the mast ------------------------------
s.box("spine", (-0.7, 3.36, -11.0), (0.7, 3.7, 2.8), secondary, bevel=0.06)
for x in (-0.45, 0.0, 0.45):
    s.cyl("spine_pipe", (x, 3.82, -4.0), 0.09, 13.6, "z", bare, segments=10)
for z in (-10.0, -7.0, -4.0, -1.0, 2.0):
    s.box("pipe_clamp", (-0.65, 3.7, z - 0.06), (0.65, 3.95, z + 0.06), frame)
for sgn in (-1.0, 1.0):
    for z0 in (5.6, 10.0, 14.4):
        # A radiator: a dark panel of fins angled out from the bay's top edge.
        for k in range(5):
            zf = z0 + 0.15 + k * 0.7
            s.turned_box("radiator_fin", (sgn * 4.6, 6.45, zf), (1.5, 0.06, 0.5), 0.0, frame, roll=sgn * 18.0)
        s.box("radiator_rail", (sgn * 3.8 - 0.06, 6.21, z0), (sgn * 3.8 + 0.06, 6.4, z0 + 3.4), secondary)
s.box("mast", (-0.08, 3.7, -8.08), (0.08, 5.55, -7.92), frame)
s.box("fx_mast_light", (-0.1, 5.55, -8.1), (0.1, 5.7, -7.9), red)
for x, z, h in ((-2.4, -2.0, 1.4), (2.6, 0.5, 1.0), (-3.0, 21.0, 1.2)):
    y = 3.35 if z < 3 or z > 20 else 6.2
    s.cyl("whip", (x, y + h / 2, z), 0.018, h, "y", frame, segments=6)
    s.cyl("whip_base", (x, y + 0.05, z), 0.07, 0.1, "y", frame, segments=10)

# --- RCS: a quad of little nozzles at the bay's four upper corners and either side of the nose -------------------------------
def rcs(at, outward):
    x, y, z = at
    s.box("rcs_block", (x - 0.22, y - 0.22, z - 0.22), (x + 0.22, y + 0.22, z + 0.22), secondary, bevel=0.04)
    for d in ((outward, 0, 0), (0, 1, 0), (0, 0, 1), (0, 0, -1)):
        c = (x + d[0] * 0.27, y + d[1] * 0.27, z + d[2] * 0.27)
        axis = "x" if d[0] else ("y" if d[1] else "z")
        s.cyl("rcs_nozzle", c, 0.06, 0.12, axis, nozzle, segments=8, radius2=0.09)


for sgn in (-1.0, 1.0):
    rcs((sgn * 5.75, 5.95, 3.7), sgn)
    rcs((sgn * 5.75, 5.95, 19.3), sgn)
    rcs((sgn * 3.7, 2.95, -16.6), sgn)

# --- Aft: the engine section, its tanks, the main drive ----------------------------------------------------------------------
# The thrust frame: a dark ring and the drive's housing tapering aft of the stern.
s.loft("engine_housing", [(STERN_FACE, outline(2.6, -0.4, 3.0, 0.6, 0.6)), (STERN_FACE + 2.2, outline(2.0, 0.05, 2.55, 0.5, 0.5))],
       secondary, closed=True)
s.box("thrust_plate", (-2.7, -0.5, STERN_FACE - 0.05), (2.7, 3.1, STERN_FACE + 0.12), frame, bevel=0.05)
s.cyl("bell", (0.0, 1.3, STERN_FACE + 3.3), 1.05, 2.2, "z", nozzle, segments=28, cap=False, radius2=1.55)
s.cyl("bell_throat", (0.0, 1.3, STERN_FACE + 2.25), 1.1, 0.3, "z", frame, segments=28)
s.cyl("fx_engine_glow_0", (0.0, 1.3, STERN_FACE + 2.45), 1.0, 0.1, "z", engine_glow, segments=28)
# Tanks strapped on the engine section's shoulders.
for sgn in (-1.0, 1.0):
    s.cyl("tank", (sgn * 3.15, 3.75, 22.4), 0.5, 4.4, "z", bare, segments=18)
    for zc in (21.0, 23.8):
        s.cyl("tank_strap", (sgn * 3.15, 3.75, zc), 0.53, 0.12, "z", frame, segments=18)
    s.cyl("tank_end", (sgn * 3.15, 3.75, 20.15), 0.5, 0.18, "z", bare, segments=18, radius2=0.3)
    s.cyl("tank_end", (sgn * 3.15, 3.75, 24.65), 0.3, 0.18, "z", bare, segments=18, radius2=0.5)
# Scorching round the stern, from years of burns.
s.box("scorch", (-3.92, 0.0, 23.8), (-3.9, 2.6, STERN_FACE), scorch)
s.box("scorch", (3.9, 0.0, 23.8), (3.92, 2.6, STERN_FACE), scorch)

# The drive as it is upgraded: two small thrusters low either side (tiers 0 and 1); nacelles on pylons off the bay's sides (2 up);
# and those bigger again with an afterburner ring (4 up).
for sgn in (-1.0, 1.0):
    s.box("drivelt2_thruster", (sgn * 2.55 - 0.55, 0.35, STERN_FACE), (sgn * 2.55 + 0.55, 1.45, STERN_FACE + 1.6), secondary, bevel=0.06)
    s.cyl("drivelt2_thruster_bell", (sgn * 2.55, 0.9, STERN_FACE + 2.0), 0.38, 0.8, "z", nozzle, segments=16, cap=False, radius2=0.5)
    s.cyl("drivelt2_fx_engine_glow_%d" % (1 if sgn < 0 else 2), (sgn * 2.55, 0.9, STERN_FACE + 1.68), 0.36, 0.05, "z", engine_glow, segments=16)
    nx = sgn * (5.95 + 0.6 + 1.2)
    s.box("drive2_pylon", (min(sgn * 5.9, nx - sgn * 1.1), 2.3, 17.0), (max(sgn * 5.9, nx - sgn * 1.1), 2.7, 19.4), frame, bevel=0.04)
    s.loft("drive2_nacelle", [(15.8, outline(1.2, 1.3, 3.7, 0.45, 0.45)), (22.5, outline(1.2, 1.3, 3.7, 0.45, 0.45)),
                              (23.4, outline(0.95, 1.55, 3.45, 0.35, 0.35))], secondary, closed=True, cap_start=True)
    for o in bpy.context.scene.objects:
        if o.name.startswith("drive2_nacelle") and not o.get("placed"):
            o.data.transform(s.G2B @ s.Matrix.Translation((nx, 0, 0)) @ s.G2B.inverted())
            o["placed"] = 1
    s.box("drive2_nacelle_band", (nx - 1.25, 1.25, 17.2), (nx + 1.25, 3.75, 17.6), accent)
    s.cyl("drive2_nacelle_bell", (nx, 2.5, 24.2), 0.75, 1.6, "z", nozzle, segments=20, cap=False, radius2=1.0)
    s.cyl("drive2_fx_engine_glow_%d" % (3 if sgn < 0 else 4), (nx, 2.5, 23.45), 0.72, 0.06, "z", engine_glow, segments=20)
    s.cyl("drive4_burner_ring", (nx, 2.5, 25.15), 1.08, 0.22, "z", frame, segments=20)
    s.cyl("drive4_burner_bell", (nx, 2.5, 25.7), 1.0, 0.9, "z", nozzle, segments=20, cap=False, radius2=1.25)

# --- Lift jets: four under the belly, a pair under the cockpit and a pair under the engine section, that hold her up off a pad
# (fx_lift_glow: lit by how hard they push, ShipMap::SetLift). Scorched round, as everything under her is.
LIFT_JETS = [(-1.6, -13.6), (1.6, -13.6), (-2.0, 21.0), (2.0, 21.0)]
for i, (jx, jz) in enumerate(LIFT_JETS):
    s.box("lift_housing", (jx - 0.58, -1.16, jz - 0.58), (jx + 0.58, -0.97, jz + 0.58), secondary, bevel=0.05)
    s.cyl("lift_nozzle", (jx, -1.29, jz), 0.36, 0.22, "y", nozzle, segments=16, cap=False, radius2=0.42)
    s.cyl("lift_vane", (jx, -1.2, jz), 0.33, 0.03, "y", frame, segments=16)
    s.cyl("fx_lift_glow_%d" % i, (jx, -1.235, jz), 0.3, 0.02, "y", engine_glow, segments=16)
    s.box("scorch", (jx - 0.9, -1.008, jz - 0.9), (jx + 0.9, -0.99, jz + 0.9), scorch)

# --- Sensors: a dish on the bay's roof (1 up), arrays out on booms either side of it (3 up) ---------------------------------
s.box("sensors1_dish_mount", (-0.25, 6.22, 9.6), (0.25, 7.1, 10.1), frame)
s.cyl("sensors1_dish", (0.0, 7.6, 9.85), 1.4, 0.18, "y", secondary, segments=24, radius2=1.1)
s.cyl("sensors1_dish_horn", (0.0, 8.0, 9.85), 0.06, 0.8, "y", frame, segments=8)
for sgn in (-1.0, 1.0):
    s.box("sensors3_array_boom", (min(sgn * 5.97, sgn * 8.6), 3.6, 14.0), (max(sgn * 5.97, sgn * 8.6), 3.75, 14.2), frame)
    s.box("sensors3_array", (sgn * 8.55 - 0.15, 2.4, 13.4), (sgn * 8.55 + 0.15, 5.0, 14.8), secondary, bevel=0.03)

# --- Lights: red to port, green to starboard, white at the tail; amber floods over the boarding door ------------------------
s.box("fx_nav_port", (-6.17, 5.4, 3.55), (-5.97, 5.6, 3.75), red)
s.box("fx_nav_starboard", (5.97, 5.4, 3.55), (6.17, 5.6, 3.75), green)
s.box("fx_nav_tail", (-0.1, 6.22, 19.35), (0.1, 6.42, 19.55), white)
s.box("door_lamp_hood", (-4.12, 2.45, DOOR_FROM - 0.1), (-3.9, 2.6, DOOR_TO + 0.1), frame)
s.box("fx_door_lamp", (-4.1, 2.42, DOOR_FROM + 0.1), (-3.92, 2.45, DOOR_TO - 0.1), amber)

# --- Her name and the rest of what is painted on her ----------------------------------------------------------------------
for sgn in (-1.0, 1.0):
    yaw = -90.0 if sgn < 0 else 90.0
    x = sgn * (5.95 + 0.016)
    # On the band along the bay's top, reading bow to stern on either side.
    zmid = 11.5
    s.text("name", "HALLORAN'S PROMISE", (x + sgn * 0.004, 4.08, zmid), yaw, 0.55, lettering)
    # Her registry and her maker's mark at the bow; the contractor's name she works under over the belt.
    s.text("registry", "MV  BH9-0417", (sgn * 3.92, 0.3, -14.6), yaw, 0.22, lettering)
    s.text("contractor", "CIRRA CONTRACT HAULAGE", (sgn * 3.93, 0.75, -2.0), yaw, 0.2, lettering)
    s.text("stencil", "NO STEP", (sgn * 3.93, 2.4, 21.5), yaw, 0.12, lettering)

glb, blend = s.args()[0], s.args()[1]
tris = s.finish(glb, blend)
print("HULL TRIANGLES", tris)
