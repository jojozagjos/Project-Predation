"""The ship's shuttle -- a worn CIRRA dropship that sets four people down on a site and takes them off again.

In the game's frame (shiplib), its feet on y 0, its nose towards -z: the cabin floor at 0.7; the cockpit ahead (the windscreen
raked up from the prow, the console under it, two seats at the controls and two raised behind them), the cabin and hold behind
that, and at the back a small airlock: a bulkhead with a sliding inner door, and the ramp, hinged at its foot, as the outer door.
The two doors never stand open together (Game/World/Vehicles.cpp: the shuttle's door clips; PredationGame: the controls).

The game reads, by name (Game/World/Vehicles.h):
  sockets   arrival, console, lamp, cabin_min, cabin_max
  boxes     seat_left, seat_right, seat_rear_left, seat_rear_right, seat_riser, console, dash_top, tool_shelf,
            door_control_0 (in the airlock) / _1 (outside by the ramp) / _2 (in the cabin by the inner door)   -- never drawn
            fx_ramp_hinge, fx_innerdoor_slide   -- what the doors move about (Vehicles.cpp: kRampHinge, kInnerDoor)
            solid_...   what is walked into; solid_ramp (the ramp down), solid_ramp_shut, solid_innerdoor (the doors shut)
  drawn     fx_windscreen (the glass: rain runs on it), fx_console_screen, fx_door_lamp_0/1/2, fx_engine_glow_*, ramp_*,
            innerdoor_*

    blender --background --factory-startup --python shuttle.py -- <out.glb> <out.blend>
"""

import math
import os
import sys

import bmesh
import bpy

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import shiplib as s  # noqa: E402

s.reset()
box, cyl, socket, turned, boxpart = s.box, s.cyl, s.socket, s.turned_box, s.boxpart

# --- Materials -----------------------------------------------------------------------------------------------------------
paint = s.mat("shuttle_paint", (0.26, 0.27, 0.285), 0.6, 0.4, surface="painted_metal", surface_scale=1.4, surface_on_thing=1, surface_wear=0.65)
trim = s.mat("shuttle_trim", (0.07, 0.075, 0.08), 0.55, 0.55, surface="painted_metal", surface_scale=0.9, surface_on_thing=1, surface_wear=0.4)
patch = s.mat("shuttle_patch", (0.30, 0.33, 0.28), 0.7, 0.35, surface="painted_metal", surface_scale=1.2, surface_on_thing=1, surface_wear=0.75)
lining = s.mat("shuttle_lining", (0.47, 0.48, 0.48), 0.6, 0.3, surface="ship_panel", surface_scale=8.0, surface_on_thing=1, surface_keep=0.2)
wall = s.mat("shuttle_wall", (0.42, 0.43, 0.42), 0.6, 0.3, surface="painted_metal", surface_scale=1.5, surface_on_thing=1, surface_wear=0.3)
deck = s.mat("shuttle_deck", (0.44, 0.45, 0.43), 0.6, 0.4, surface="deck_plate", surface_scale=1.6, surface_on_thing=1, surface_keep=0.6)
grate = s.mat("shuttle_grate", (0.26, 0.27, 0.28), 0.5, 0.7, surface="metal_grate", surface_scale=0.6, surface_on_thing=1, surface_keep=0.4)
casing = s.mat("shuttle_casing", (0.2, 0.21, 0.22), 0.55, 0.5, surface="console_casing", surface_scale=1.2, surface_on_thing=1, surface_keep=0.3)
bare = s.mat("shuttle_bare", (0.5, 0.51, 0.52), 0.4, 0.9)
nozzle = s.mat("shuttle_nozzle", (0.2, 0.19, 0.18), 0.45, 1.0, surface="hull_scorched", surface_scale=1.5, surface_on_thing=1, surface_keep=0.6)
scorch = s.mat("shuttle_scorch", (0.07, 0.065, 0.06), 0.8, 0.5, surface="hull_scorched", surface_scale=2.0, surface_on_thing=1, surface_keep=0.5)
hazard_y = s.mat("shuttle_hazard", (0.80, 0.62, 0.12), 0.65, 0.2, surface="painted_metal", surface_scale=1.0, surface_on_thing=1, surface_wear=0.6)
hazard_k = s.mat("shuttle_hazard_black", (0.04, 0.04, 0.04), 0.7, 0.2)
lettering = s.mat("shuttle_lettering", (0.86, 0.84, 0.78), 0.6, 0.1, surface="painted_metal", surface_scale=0.8, surface_on_thing=1, surface_wear=0.45)
seat_fabric = s.mat("shuttle_seat", (0.13, 0.12, 0.11), 0.8, 0.0, surface="fabric_cushion", surface_scale=0.5, surface_on_thing=1, surface_keep=0.25)
strap = s.mat("shuttle_strap", (0.62, 0.45, 0.08), 0.9, 0.0)
rubber = s.mat("shuttle_rubber", (0.05, 0.05, 0.05), 0.95, 0.0)
red_paint = s.mat("shuttle_red", (0.5, 0.07, 0.05), 0.5, 0.2)
crate_green = s.mat("shuttle_crate", (0.22, 0.27, 0.2), 0.7, 0.2, surface="painted_metal", surface_scale=0.8, surface_on_thing=1, surface_wear=0.5)
glass = s.mat("shuttle_glass", (0.08, 0.1, 0.12), 0.04, 0.4, glass=0.14)
screen_glow = s.mat("shuttle_screen", (0.1, 0.2, 0.32), 0.4, 0.0, glow=(0.1, 0.2, 0.32), glow_strength=0.25)
lamp_white = s.mat("shuttle_lamp", (1.0, 0.95, 0.85), 0.5, 0.0, glow=(1.0, 0.95, 0.85), glow_strength=1.5)
head_white = s.mat("shuttle_headlight", (1.0, 1.0, 0.95), 0.4, 0.0, glow=(1.0, 1.0, 0.95), glow_strength=3.0)
red = s.mat("shuttle_lamp_red", (1.0, 0.15, 0.1), 0.3, 0.0, glow=(1.0, 0.15, 0.1), glow_strength=3.0)
green = s.mat("shuttle_lamp_green", (0.1, 0.9, 0.2), 0.4, 0.0, glow=(0.1, 0.9, 0.2), glow_strength=3.0)
amber = s.mat("shuttle_lamp_amber", (1.0, 0.6, 0.15), 0.4, 0.0, glow=(1.0, 0.6, 0.15), glow_strength=2.0)
glow_green = s.mat("shuttle_glow_green", (0.2, 0.9, 0.4), 0.4, 0.0, glow=(0.2, 0.9, 0.4), glow_strength=2.0)
glow_amber = s.mat("shuttle_glow_amber", (1.0, 0.6, 0.15), 0.4, 0.0, glow=(1.0, 0.6, 0.15), glow_strength=2.0)
engine_glow = s.mat("shuttle_engine_glow", (1.0, 0.55, 0.25), 0.4, 0.0, glow=(1.0, 0.55, 0.25), glow_strength=0.25)
tool_place = s.mat("shuttle_tool_place", (0.78, 0.62, 0.1), 0.6, 0.0)

# --- The numbers -----------------------------------------------------------------------------------------------------------
DECK = 0.7         # the floor's top
STERN = 3.3        # the hull's back face, round the ramp's opening
BULKHEAD = 1.0     # the airlock's forward wall (its middle)
SKIN = 0.06        # the hull's thickness
OPEN_HALF = 1.6    # the opening at the back: x +-1.6, from the floor to 3.0
OPEN_TOP = 3.0
HINGE = (0.0, 0.68, STERN + 0.06)   # the ramp's hinge (Vehicles.cpp: kRampHinge)
RAMP_HALF = 1.75
RAMP_TOP = 3.3
RAMP_THICK = 0.07
RAMP_LONG = RAMP_TOP - HINGE[1]
RAMP_OPEN = 90.0 + math.degrees(math.asin((HINGE[1] - 0.03) / RAMP_LONG))   # how far it swings down (Vehicles.cpp: kRampOpen)
DOOR_HALF = 0.55   # the inner door's opening, x +-0.55, from the floor to 2.75
DOOR_TOP = 2.75
DOOR_SLIDE = 1.2   # how far the inner door slides to starboard to open (Vehicles.cpp: kInnerDoorSlide)


def outline(half, low, high, bottom_round, top_round):
    """A section across the hull, (x, y), twelve points round from the belly's port edge: rounded corners, top and bottom."""
    k = 1.0 - math.cos(math.radians(45.0))
    right = [(half - bottom_round, low), (half - bottom_round * k, low + bottom_round * k), (half, low + bottom_round),
             (half, high - top_round), (half - top_round * k, high - top_round * k), (half - top_round, high)]
    left = [(-x, y) for x, y in reversed(right)]
    return list(reversed(left)) + list(reversed(right))


BODY = outline(2.3, 0.45, 3.45, 0.4, 0.7)
SECTIONS = [
    (-6.8, outline(0.8, 0.9, 1.3, 0.15, 0.15)),     # the prow
    (-6.45, outline(1.45, 0.62, 1.6, 0.3, 0.3)),    # the windscreen's foot
    (-5.4, outline(2.05, 0.48, 2.85, 0.35, 0.5)),   # its top
    (-4.5, BODY),                                   # the shoulder
    (0.0, outline(2.34, 0.43, 3.5, 0.4, 0.72)),     # a little fuller amidships
    (2.5, BODY),
    (STERN, outline(2.15, 0.52, 3.3, 0.38, 0.6)),   # drawn in at the back
]


def inset(points, by):
    """An outline drawn in all round by `by` (towards the middle: x to 0, y to the section's middle height)."""
    mid = (min(y for _, y in points) + max(y for _, y in points)) / 2.0
    return [(x - by * (1 if x > 0 else -1), y - by * (1 if y > mid else -1)) for x, y in points]


def at_z(z):
    """The hull's outline at z, between its sections."""
    for (z0, a), (z1, b) in zip(SECTIONS, SECTIONS[1:]):
        if z0 <= z <= z1:
            t = (z - z0) / (z1 - z0)
            return [(pa[0] + (pb[0] - pa[0]) * t, pa[1] + (pb[1] - pa[1]) * t) for pa, pb in zip(a, b)]
    return SECTIONS[-1][1]


def half_at(z, y):
    """How far out the hull's inside is at z, at a height y."""
    pts = inset(at_z(z), SKIN)
    best = 0.0
    for (x0, y0), (x1, y1) in zip(pts, pts[1:] + pts[:1]):
        lo, hi = min(y0, y1), max(y0, y1)
        if lo - 1e-6 <= y <= hi + 1e-6 and hi - lo > 1e-6:
            best = max(best, x0 + (x1 - x0) * (y - y0) / (y1 - y0))
    return best


# --- The shell: one skin from the prow to the stern, lined inside, its windows and the opening at the back cut in it ----------
shell = s.loft("shell", SECTIONS, paint, closed=True, cap_start=True, cap_end=True)
shell.data.materials.append(lining)
thick = shell.modifiers.new("thick", "SOLIDIFY")
thick.thickness = SKIN
thick.offset = -1.0
thick.use_even_offset = True
thick.material_offset = 1
thick.material_offset_rim = 1
WINDSCREEN = [((-1.08, 1.68, -6.4), (-0.4, 2.78, -5.45)), ((-0.34, 1.68, -6.4), (0.34, 2.78, -5.45)), ((0.4, 1.68, -6.4), (1.08, 2.78, -5.45))]
SIDE_WINDOWS = [((sx * 1.9, 1.75, -5.05), (sx * 2.6, 2.45, -4.62)) for sx in (-1, 1)] + [((sx * 1.9, 1.75, -4.38), (sx * 2.6, 2.45, -3.95)) for sx in (-1, 1)] + \
               [((sx * 1.9, 2.35, -2.05), (sx * 2.6, 2.72, -1.45)) for sx in (-1, 1)]
cutters = WINDSCREEN + [(tuple(min(a, b) for a, b in zip(lo, hi)), tuple(max(a, b) for a, b in zip(lo, hi))) for lo, hi in SIDE_WINDOWS] + [
    ((-OPEN_HALF, DECK, STERN - 0.4), (OPEN_HALF, OPEN_TOP, STERN + 0.3)),
]
for i, (lo, hi) in enumerate(cutters):
    c = s.box("cutter_%d" % i, lo, hi, None)
    mod = shell.modifiers.new("cut_%d" % i, "BOOLEAN")
    mod.operation = "DIFFERENCE"
    mod.solver = "EXACT"
    mod.object = c
bpy.context.view_layer.objects.active = shell
for m in list(shell.modifiers):
    bpy.ops.object.modifier_apply(modifier=m.name)
for o in [o for o in bpy.context.scene.objects if o.name.startswith("cutter_")]:
    bpy.data.objects.remove(o, do_unlink=True)
shell.data.shade_smooth()
shell.data.set_sharp_from_angle(angle=math.radians(38))

# The glass: the shell's own surface a little in, kept only in the windows.
glass_skin = s.loft("fx_windscreen", [(z, inset(o, SKIN * 0.5)) for z, o in SECTIONS[:6]], glass, closed=True)
keep_boxes = []
for i, (lo, hi) in enumerate(WINDSCREEN + SIDE_WINDOWS):
    lo2 = tuple(min(a, b) for a, b in zip(lo, hi))
    hi2 = tuple(max(a, b) for a, b in zip(lo, hi))
    keep_boxes.append(s.box("keep_%d" % i, (lo2[0] + 0.03, lo2[1] + 0.03, lo2[2] + 0.03), (hi2[0] - 0.03, hi2[1] - 0.03, hi2[2] - 0.03), None))
for o in bpy.context.scene.objects:
    o.select_set(o in keep_boxes)
bpy.context.view_layer.objects.active = keep_boxes[0]
bpy.ops.object.join()
keep = bpy.context.view_layer.objects.active
thin = glass_skin.modifiers.new("thin", "SOLIDIFY")
thin.thickness = 0.012
cut = glass_skin.modifiers.new("keep", "BOOLEAN")
cut.operation = "INTERSECT"
cut.solver = "EXACT"
cut.object = keep
bpy.context.view_layer.objects.active = glass_skin
for m in list(glass_skin.modifiers):
    bpy.ops.object.modifier_apply(modifier=m.name)
bpy.data.objects.remove(keep, do_unlink=True)
# Only its outward faces: seen from outside, looked out through from in (and what rain runs down).
bm = bmesh.new()
bm.from_mesh(glass_skin.data)
inward = []
for f in bm.faces:
    c = f.calc_center_median()
    radial = s.b((0.0, 1.9, 0.0))
    radial = (c - type(c)((radial.x, c.y, radial.z)))
    if radial.length < 1e-6 or f.normal.dot(radial.normalized()) < 0.3:
        inward.append(f)
bmesh.ops.delete(bm, geom=inward, context="FACES")
bm.to_mesh(glass_skin.data)
bm.free()


# --- Outside ---------------------------------------------------------------------------------------------------------------
def ring(name, z, width, proud, material):
    """A raised band of steel round the hull at z."""
    base = at_z(z)
    mid = (min(y for _, y in base) + max(y for _, y in base)) / 2.0
    grown = [(x + proud * (1 if x > 0 else -1), y + proud * (1 if y > mid else -1)) for x, y in base]
    band = s.loft(name, [(z - width / 2, grown), (z + width / 2, grown)], material, closed=True)
    sol = band.modifiers.new("t", "SOLIDIFY")
    sol.thickness = proud + 0.01
    band.data.shade_smooth()
    band.data.set_sharp_from_angle(angle=math.radians(38))
    return band


for z in (-4.5, -2.1, BULKHEAD, 2.55):
    ring("frame_ring", z, 0.16, 0.035, trim)

# Plating proud of the sides, a few panels put back on in primer.
for sx in (-1, 1):
    for i, (z0, z1) in enumerate(((-4.3, -2.3), (-1.9, -0.2), (0.0, 0.85), (1.15, 2.4))):
        mat = patch if (i == 2 and sx < 0) or (i == 0 and sx > 0) else paint
        box("side_plate", (sx * 2.3, 0.75, z0), (sx * 2.318, 1.6, z1), mat, bevel=0.006)
    # The yellow belt along the side, under the windows, and a row of rivets' worth of dark strip under it.
    box("belt", (sx * 2.3, 1.62, -4.4), (sx * 2.322, 1.72, 2.5), hazard_y)
    box("belt_shadow", (sx * 2.3, 1.58, -4.4), (sx * 2.315, 1.62, 2.5), trim)
    # The company's name on the side, aft of the windows.
    s.text("lettering", "CIRRA", (sx * 2.33, 1.86, -3.3), 90.0 if sx > 0 else -90.0, 0.32, lettering, depth=0.006)
    # Grab handles by the stern.
    for y in (1.0, 1.9):
        cyl("grab", (sx * 2.25, y, STERN + 0.02), 0.018, 0.5, "y", bare, segments=8)

# The stern round the opening: a dark frame, hazard stripes down its sides, the ramp's hinge barrels at its foot.
for sx in (-1, 1):
    box("stern_jamb", (sx * OPEN_HALF, DECK, STERN - 0.08), (sx * (OPEN_HALF + 0.12), OPEN_TOP + 0.02, STERN + 0.015), trim, bevel=0.01)
    for k in range(6):
        y0 = 0.75 + k * 0.38
        if sx > 0 and k in (1, 2):
            continue  # (the outside control is there)
        turned("stern_chevron", (sx * 1.95, y0 + 0.1, STERN + 0.01), (0.22, 0.09, 0.012), 0.0, hazard_y if k % 2 == 0 else hazard_k, roll=sx * 35.0)
box("stern_head", (-OPEN_HALF - 0.12, OPEN_TOP, STERN - 0.08), (OPEN_HALF + 0.12, OPEN_TOP + 0.12, STERN + 0.015), trim, bevel=0.01)
box("stern_sill", (-OPEN_HALF - 0.12, 0.5, STERN - 0.08), (OPEN_HALF + 0.12, DECK - 0.002, STERN + 0.02), trim, bevel=0.01)
for x in (-1.2, 0.0, 1.2):
    cyl("ramp_hinge_barrel", (x, HINGE[1], HINGE[2] + 0.005), 0.055, 0.5, "x", trim, segments=12)

# The prow: headlights either side, a sensor blister under it, a bumper strip along its foot.
for x in (-0.55, 0.55):
    cyl("headlight_rim", (x * 0.85, 1.1, -6.81), 0.12, 0.06, "z", trim, segments=14)
    cyl("fx_headlight", (x * 0.85, 1.1, -6.835), 0.09, 0.02, "z", head_white, segments=14)
cyl("blister", (0.0, 0.5, -6.0), 0.22, 0.2, "y", trim, segments=16, radius2=0.16)
box("bumper", (-0.75, 0.86, -6.85), (0.75, 0.95, -6.75), rubber, bevel=0.01)

# On top: a fairing along the roof, the fin at the back, the mast and its light, an aerial.
def fairing_ring(z, half, top, bottom):
    return [(-half, bottom), (half, bottom), (half * 0.65, top), (-half * 0.65, top)]


s.loft("spine", [(-4.3, fairing_ring(-4.3, 0.2, 3.47, 3.4)), (-3.4, fairing_ring(-3.4, 0.5, 3.68, 3.4)),
                 (1.6, fairing_ring(1.6, 0.5, 3.68, 3.4)), (2.9, fairing_ring(2.9, 0.3, 3.52, 3.38))], paint, closed=True, cap_start=True, cap_end=True)
fin_sides = [[(x, 3.6, 0.7), (x * 0.45, 4.55, 2.0), (x * 0.45, 4.55, 2.6), (x, 3.45, 2.85)] for x in (-0.08, 0.08)]
fin = bpy.data.meshes.new("fin")
bm = bmesh.new()
rings = [[bm.verts.new(s.b(p)) for p in side] for side in fin_sides]
for k in range(4):
    bm.faces.new((rings[0][k], rings[0][(k + 1) % 4], rings[1][(k + 1) % 4], rings[1][k]))
bm.faces.new(list(reversed(rings[0])))
bm.faces.new(rings[1])
bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
bm.to_mesh(fin)
bm.free()
fin_obj = bpy.data.objects.new("fin", fin)
bpy.context.scene.collection.objects.link(fin_obj)
fin_obj.data.materials.append(trim)
box("mast", (-0.035, 3.6, -3.05), (0.035, 4.15, -2.98), trim)
box("fx_mast_light", (-0.06, 4.15, -3.07), (0.06, 4.25, -2.96), red)
cyl("aerial", (0.3, 3.95, 0.4), 0.008, 0.6, "y", bare, segments=6)
cyl("aerial_base", (0.3, 3.68, 0.4), 0.04, 0.06, "y", trim, segments=10)

# The engines: a pod up on either flank on a stub wing, its intake ahead and its nozzle aft, glowing when they burn; a nav lamp
# on each pod's outer side.
for sx, side in ((-1, "left"), (1, "right")):
    x = sx * 3.05
    y = 1.95
    s.loft("pylon", [(-1.2, [(sx * 2.25, y - 0.14), (sx * 2.6, y - 0.12), (sx * 2.6, y + 0.12), (sx * 2.25, y + 0.16)]),
                     (0.9, [(sx * 2.25, y - 0.14), (sx * 2.6, y - 0.12), (sx * 2.6, y + 0.12), (sx * 2.25, y + 0.16)])], trim,
           closed=True, cap_start=True, cap_end=True)
    cyl("engine_" + side, (x, y, -0.2), 0.5, 2.9, "z", paint, segments=20)
    cyl("engine_band", (x, y, -0.9), 0.515, 0.12, "z", trim, segments=20)
    cyl("engine_band", (x, y, 0.5), 0.515, 0.12, "z", trim, segments=20)
    cyl("intake_" + side, (x, y, -1.72), 0.54, 0.16, "z", trim, segments=20, radius2=0.5)
    cyl("intake_dark", (x, y, -1.79), 0.42, 0.02, "z", hazard_k, segments=20)
    cyl("intake_cone", (x, y, -1.68), 0.16, 0.3, "z", bare, segments=12, radius2=0.02)
    cyl("nozzle_" + side, (x, y, 1.55), 0.44, 0.5, "z", nozzle, segments=20, radius2=0.36)
    cyl("fx_engine_glow_" + side, (x, y, 1.79), 0.33, 0.02, "z", engine_glow, segments=20)
    box("fx_nav_" + side, (x + sx * 0.5, y - 0.06, -0.5), (x + sx * 0.54, y + 0.06, -0.3), red if sx < 0 else green)
    # Thruster quads at the corners, for the fine moves.
    for z in (-4.2, 2.3):
        box("rcs_block", (sx * 2.27, 2.95, z - 0.15), (sx * 2.42, 3.15, z + 0.15), trim, bevel=0.01)
        cyl("rcs_nozzle", (sx * 2.45, 3.05, z), 0.04, 0.06, "x", nozzle, segments=8)

# Underneath: the belly lift jets, and the legs -- a sleeve out of the belly, a polished strut, a piston, a broad foot.
for (x, z) in ((-0.9, -4.6), (0.9, -4.6), (-1.2, 1.9), (1.2, 1.9)):
    cyl("lift_housing", (x, 0.42, z), 0.3, 0.1, "y", trim, segments=16)
    cyl("lift_nozzle", (x, 0.34, z), 0.22, 0.08, "y", nozzle, segments=16, radius2=0.26)
    cyl("lift_scorch", (x, 0.445, z), 0.42, 0.01, "y", scorch, segments=16)
for sx in (-1, 1):
    for z in (-4.1, 1.95):
        x = sx * 1.75
        box("leg_pod", (x - 0.24, 0.32, z - 0.32), (x + 0.24, 0.46, z + 0.32), trim, bevel=0.02)
        cyl("leg_sleeve", (x, 0.27, z), 0.11, 0.14, "y", trim, segments=12)
        cyl("leg_strut", (x, 0.16, z), 0.065, 0.24, "y", bare, segments=12)
        cyl("leg_piston", (x + sx * 0.18, 0.2, z + 0.12), 0.03, 0.26, "y", bare, segments=8)
        cyl("leg_foot", (x, 0.035, z), 0.26, 0.07, "y", trim, segments=16, radius2=0.22)

# --- Inside: the floor, the ribs, the ceiling's lamp and trays ---------------------------------------------------------------
fl = lambda z, w: [(-w, DECK - 0.04), (w, DECK - 0.04), (w, DECK), (-w, DECK)]  # noqa: E731
s.loft("deck", [(-6.15, fl(-6.15, 1.4)), (-5.4, fl(-5.4, 1.88)), (-4.5, fl(-4.5, 2.12)), (2.6, fl(2.6, 2.12)), (STERN - 0.08, fl(STERN, 1.98))], deck,
       closed=True, cap_start=True, cap_end=True)
# Ribs inside the hull, from the floor up and over (behind the cockpit), and the lining's seams between them.
for z in (-2.6, 1.75):
    pts = inset(at_z(z), SKIN)
    upper = [p for p in pts if p[1] > DECK]
    rib_in = [(x - 0.07 * (1 if x > 0 else -1), y - (0.07 if y > 2.0 else 0.0)) for x, y in upper]
    prof = upper + list(reversed(rib_in))
    rib = s.loft("rib", [(z - 0.05, prof), (z + 0.05, prof)], trim, closed=True, cap_start=True, cap_end=True)
# The ceiling: a lamp down the middle of the cabin, cable trays along the upper corners.
box("fx_cabin_light", (-0.35, 3.33, -1.5), (0.35, 3.37, -0.4), lamp_white)
box("light_housing", (-0.42, 3.36, -1.57), (0.42, 3.39, -0.33), trim)
for sx in (-1, 1):
    box("cable_tray", (sx * 1.55, 3.12, -4.3), (sx * 1.85, 3.16, STERN - 0.25), grate)
    cyl("pipe", (sx * 2.05, 2.95, -1.6), 0.03, 5.2, "z", s.mat("shuttle_pipe", (0.42, 0.42, 0.43), 0.45, 0.85, surface="pipe_steel", surface_scale=1.0, surface_on_thing=1, surface_keep=0.3), segments=8)

# --- The cockpit: the console under the windscreen, its dash sloping up to the glass, two seats at it and two raised behind ------
DASH_TILT = 38.0
DASH_LONG = 0.7
DASH_WIDE = 2.0  # between the side consoles
dash_mid = (0.0, 1.42 - DASH_LONG * 0.5 * math.sin(math.radians(DASH_TILT)), -6.08 + DASH_LONG * 0.5 * math.cos(math.radians(DASH_TILT)))
# The console under it: its body only up to the dash's low edge (any higher and it comes up through the dash, across the screen),
# a panel closing the back of it under the dash's high edge.
box("console_body", (-DASH_WIDE / 2, DECK, -6.12), (DASH_WIDE / 2, 0.96, -5.5), casing, bevel=0.02)
box("console_back", (-DASH_WIDE / 2, 0.96, -6.14), (DASH_WIDE / 2, 1.4, -6.06), casing)
turned("dash", dash_mid, (DASH_WIDE, 0.06, DASH_LONG), 0.0, casing, bevel=0.01, pitch=DASH_TILT)
boxpart("dash_top", dash_mid, (DASH_WIDE, 0.06, DASH_LONG), pitch=DASH_TILT, hidden=True)


def on_dash(over, along, across=0.0):
    """A point on the dash: `across` it, `along` it from its middle towards the seats, `over` its top."""
    t = math.radians(DASH_TILT)
    # The dash's own axes: x across; y its top's normal (up, tipped towards the seats); z along it, down towards the seats.
    return (dash_mid[0] + across, dash_mid[1] + over * math.cos(t) - along * math.sin(t), dash_mid[2] + over * math.sin(t) + along * math.cos(t))


# The site's screen sits in a bezel in the middle (PredationGameContracts: at dash_top); switches on either side of it, and the
# launch console's lit strip along its top edge.
turned("dash_bezel", on_dash(0.036, 0.02), (1.02, 0.012, 0.52), 0.0, hazard_k, pitch=DASH_TILT)
turned("fx_console_screen", on_dash(0.036, -0.27), (DASH_WIDE - 0.2, 0.008, 0.03), 0.0, screen_glow, pitch=DASH_TILT)
for sx in (-1, 1):
    for r in range(3):
        for i in range(4):
            m = glow_green if (i + r) % 4 == 0 else glow_amber if (i * 3 + r) % 7 == 0 else trim
            turned("dash_switch", on_dash(0.04, -0.12 + r * 0.11, sx * (0.62 + i * 0.08)), (0.05, 0.02, 0.05), 0.0, m, pitch=DASH_TILT)
boxpart("console", (0.0, 1.05, -5.9), (0.9, 0.4, 0.4), hidden=True)
# The overhead panel along the windscreen's top, and a grab bar under it.
turned("overhead", (0.0, 2.8, -5.12), (2.2, 0.08, 0.36), 0.0, casing, pitch=-20.0)
for i in range(10):
    turned("overhead_switch", (-0.9 + i * 0.2, 2.75, -5.1), (0.05, 0.03, 0.05), 0.0, glow_green if i % 4 == 1 else trim, pitch=-20.0)
# Side consoles beside the front seats, a stick and a throttle on them.
for sx in (-1, 1):
    box("side_console", (sx * 1.0, DECK, -5.75), (sx * 1.55, 1.25, -4.15), casing, bevel=0.015)
    for r in range(2):
        for i in range(5):
            box("side_switch", (sx * (1.05 + i * 0.09), 1.25, -5.4 + r * 0.25), (sx * (1.1 + i * 0.09), 1.27, -5.35 + r * 0.25),
                glow_amber if (i + r) % 5 == 2 else trim)
    cyl("stick", (sx * 1.15, 1.4, -4.55), 0.022, 0.3, "y", trim, segments=8)
    cyl("stick_grip", (sx * 1.15, 1.58, -4.55), 0.035, 0.12, "y", rubber, segments=8)
# The four seats: a pedestal, a cushion, a tall back with a headrest, harness straps; the back two on a step.
SEATS = (("seat_left", -0.6, 0.925, -4.6), ("seat_right", 0.6, 0.925, -4.6), ("seat_rear_left", -0.6, 1.275, -3.15),
         ("seat_rear_right", 0.6, 1.275, -3.15))
box("riser", (-1.45, DECK, -3.7), (1.45, 1.05, -2.9), deck, bevel=0.01)
box("riser_edge", (-1.45, 1.03, -3.72), (1.45, 1.06, -3.68), hazard_y)
boxpart("seat_riser", (0.0, 0.875, -3.3), (2.4, 0.35, 0.8), hidden=True)
for name, x, y, z in SEATS:
    boxpart(name, (x, y, z), (0.5, 0.45, 0.5), hidden=True)
    floor = y - 0.225
    box("seat_pedestal", (x - 0.12, floor, z - 0.12), (x + 0.12, y + 0.05, z + 0.12), trim)
    box("seat_cushion", (x - 0.25, y + 0.05, z - 0.25), (x + 0.25, y + 0.2, z + 0.25), seat_fabric, bevel=0.03)
    turned("seat_back", (x, y + 0.6, z + 0.3), (0.5, 0.85, 0.12), 0.0, seat_fabric, bevel=0.03, pitch=8.0)
    turned("seat_head", (x, y + 1.13, z + 0.38), (0.3, 0.22, 0.12), 0.0, seat_fabric, bevel=0.03, pitch=8.0)
    turned("seat_frame", (x, y + 0.6, z + 0.37), (0.54, 0.9, 0.03), 0.0, trim, pitch=8.0)
    for sx in (-1, 1):
        box("seat_arm", (x + sx * 0.25, y + 0.2, z - 0.15), (x + sx * 0.29, y + 0.3, z + 0.28), trim)
        turned("seat_strap", (x + sx * 0.13, y + 0.62, z + 0.235), (0.05, 0.75, 0.012), 0.0, strap, pitch=8.0)
# What is walked into in the cockpit: the console, its sides, the seats, the step.
boxpart("solid_console", (0.0, 0.97, -5.93), (2.7, 0.55, 0.4))
boxpart("solid_dash", dash_mid, (DASH_WIDE, 0.08, DASH_LONG), pitch=DASH_TILT)
for sx in (-1, 1):
    boxpart("solid_side_console", (sx * 1.275, 0.975, -4.95), (0.55, 0.55, 1.6))
for name, x, y, z in SEATS:
    boxpart("solid_" + name, (x, y, z + 0.05), (0.5, 0.45, 0.55))
    boxpart("solid_" + name + "_back", (x, y + 0.6, z + 0.32), (0.5, 0.85, 0.16))
boxpart("solid_riser", (0.0, 0.875, -3.3), (2.9, 0.35, 0.8))

# --- The cabin and hold: the tools' shelf and a locker to port, a cargo rack to starboard, tie-down rails on the floor -----------
SHELF_X = -half_at(-0.8, 1.6) + 0.17
box("tool_board", (SHELF_X - 0.16, 1.6, -1.25), (SHELF_X - 0.13, 2.3, -0.35), trim)
box("tool_shelf", (SHELF_X - 0.14, 1.63, -1.22), (SHELF_X + 0.15, 1.67, -0.38), trim)
box("tool_lip", (SHELF_X + 0.12, 1.65, -1.21), (SHELF_X + 0.17, 1.72, -0.39), trim)
box("tool_place", (SHELF_X - 0.05, 1.671, -1.16), (SHELF_X + 0.03, 1.674, -0.94), tool_place)
box("tool_place", (SHELF_X - 0.07, 1.671, -0.82), (SHELF_X + 0.05, 1.674, -0.62), tool_place)
boxpart("tool_shelf", (SHELF_X + 0.005, 1.65, -0.8), (0.29, 0.04, 0.84), hidden=True)
boxpart("solid_tool_shelf", (SHELF_X + 0.01, 1.65, -0.8), (0.3, 0.05, 0.86))
lx = -half_at(0.2, 1.5)
box("locker", (lx, DECK, -0.1), (lx + 0.5, 2.6, 0.8), wall, bevel=0.01)
box("locker_seam", (lx + 0.5, 0.75, 0.345), (lx + 0.505, 2.55, 0.355), trim)
for zz in (0.25, 0.45):
    box("locker_handle", (lx + 0.5, 1.5, zz - 0.01), (lx + 0.53, 1.7, zz + 0.01), bare)
boxpart("solid_locker", (lx + 0.25, 1.65, 0.35), (0.5, 1.9, 0.9))
# The rack to starboard: two shelves of strapped crates.
rx = half_at(-1.0, 1.5)
for y in (DECK, 1.55):
    box("rack_shelf", (rx - 0.6, y + 0.02, -2.4), (rx, y + 0.06, -0.3), grate)
for zz in (-2.4, -1.35, -0.3):
    box("rack_post", (rx - 0.62, DECK, zz - 0.03), (rx - 0.56, 2.5, zz + 0.03), trim)
for i, (zz, w, h) in enumerate(((-2.2, 0.5, 0.45), (-1.6, 0.55, 0.55), (-0.9, 0.5, 0.4), (-2.15, 0.45, 0.4), (-1.3, 0.5, 0.5))):
    y = DECK + 0.06 if i < 3 else 1.61
    box("crate", (rx - 0.55, y, zz - w / 2), (rx - 0.05, y + h, zz + w / 2), crate_green, bevel=0.015)
    box("crate_strap", (rx - 0.56, y + h * 0.4, zz - w / 2 - 0.01), (rx - 0.04, y + h * 0.4 + 0.04, zz + w / 2 + 0.01), strap)
boxpart("solid_rack", (rx - 0.31, 1.6, -1.35), (0.62, 1.8, 2.2))
cyl("extinguisher", (rx - 0.12, 1.1, 0.6), 0.08, 0.5, "y", red_paint, segments=12)
box("first_aid", (rx - 0.12, 1.7, 0.3), (rx - 0.02, 2.0, 0.7), s.mat("shuttle_white", (0.75, 0.75, 0.72), 0.6, 0.1))
for x in (-0.9, 0.9):
    box("tie_rail", (x - 0.04, DECK, -2.7), (x + 0.04, DECK + 0.015, STERN - 0.1), bare)

# --- The airlock: the bulkhead across the hull, its doorway and sliding door, its lamps and controls ------------------------------
inner = inset(at_z(BULKHEAD), SKIN)
upper = [p for p in inner if p[1] > DECK + 0.05]
plate_pts = [(upper[0][0] + 0.16, DECK)] + upper + [(upper[-1][0] - 0.16, DECK)]
bulk = s.loft("bulkhead", [(BULKHEAD - 0.05, plate_pts), (BULKHEAD + 0.05, plate_pts)], wall, closed=True, cap_start=True, cap_end=True)
door_cut = s.box("door_cutter", (-DOOR_HALF, DECK - 0.1, BULKHEAD - 0.3), (DOOR_HALF, DOOR_TOP, BULKHEAD + 0.3), None)
mod = bulk.modifiers.new("door", "BOOLEAN")
mod.operation = "DIFFERENCE"
mod.solver = "EXACT"
mod.object = door_cut
bpy.context.view_layer.objects.active = bulk
bpy.ops.object.modifier_apply(modifier="door")
bpy.data.objects.remove(door_cut, do_unlink=True)
# The doorway's frame, both sides, hazard-striped.
for face, zz in ((-1, BULKHEAD - 0.065), (1, BULKHEAD + 0.065)):
    for sx in (-1, 1):
        box("door_jamb", (sx * DOOR_HALF, DECK, zz - 0.015), (sx * (DOOR_HALF + 0.08), DOOR_TOP + 0.08, zz + 0.015), trim)
    box("door_head", (-DOOR_HALF - 0.08, DOOR_TOP, zz - 0.015), (DOOR_HALF + 0.08, DOOR_TOP + 0.08, zz + 0.015), hazard_y)
# The inner door: a slab on the bulkhead's aft face (in the airlock), sliding to starboard; a window, a handle, stripes.
INNER_Z = BULKHEAD + 0.05
box("innerdoor_slab", (-DOOR_HALF - 0.06, DECK + 0.01, INNER_Z + 0.03), (DOOR_HALF + 0.06, DOOR_TOP + 0.05, INNER_Z + 0.09), wall, bevel=0.01)
box("innerdoor_window_frame", (-0.2, 1.75, INNER_Z + 0.02), (0.2, 2.25, INNER_Z + 0.1), trim)
box("innerdoor_glass", (-0.16, 1.79, INNER_Z + 0.045), (0.16, 2.21, INNER_Z + 0.075), glass)
box("innerdoor_handle", (-0.48, 1.25, INNER_Z + 0.09), (-0.44, 1.6, INNER_Z + 0.12), bare)
box("innerdoor_stripe", (-DOOR_HALF - 0.06, DECK + 0.05, INNER_Z + 0.09), (DOOR_HALF + 0.06, DECK + 0.15, INNER_Z + 0.096), hazard_y)
boxpart("fx_innerdoor_slide", (0.0, 1.7, INNER_Z + 0.06), (0.01, 0.01, 0.01))
boxpart("solid_innerdoor", (0.0, (DECK + DOOR_TOP) / 2, INNER_Z + 0.06), (2 * DOOR_HALF + 0.12, DOOR_TOP - DECK, 0.12))
# What is walked into at the bulkhead: either side of the doorway, and over it.
half_b = half_at(BULKHEAD, 1.5)
for sx in (-1, 1):
    boxpart("solid_bulkhead", (sx * (DOOR_HALF + half_b) / 2, 2.05, BULKHEAD), (half_b - DOOR_HALF, 2.7, 0.12))
boxpart("solid_bulkhead_head", (0.0, (DOOR_TOP + 3.4) / 2, BULKHEAD), (2 * DOOR_HALF, 3.4 - DOOR_TOP, 0.12))
# In the airlock: a grated floor, a lamp, amber beacons each side, grab bars.
box("fx_airlock_light", (-0.3, 3.35, 1.8), (0.3, 3.38, 2.4), lamp_white)
box("airlock_grate", (-1.6, DECK + 0.001, BULKHEAD + 0.2), (1.6, DECK + 0.012, STERN - 0.15), grate)
for sx in (-1, 1):
    hx = half_at(2.2, 2.9)
    box("beacon_base", (sx * (hx - 0.08), 2.85, 1.95), (sx * hx, 2.97, 2.15), trim)
    cyl("fx_airlock_beacon", (sx * (hx - 0.1), 2.91, 2.05), 0.06, 0.1, "x", amber, segments=10)
    hx = half_at(2.2, 1.4)
    cyl("airlock_grab", (sx * (hx - 0.07), 1.45, 2.2), 0.018, 0.9, "z", bare, segments=8)


# The door controls: a small housing with a lit lamp the game colours (fx_door_lamp_N) and a big button, at three places: in the
# airlock on its port wall (0), outside on the hull to starboard of the opening (1), in the cabin by the inner door (2).
def control(i, centre, yaw):
    turned("door_panel", centre, (0.24, 0.34, 0.05), yaw, casing, bevel=0.01)
    t = math.radians(yaw)
    out = (math.sin(t), 0.0, -math.cos(t))  # its face: the way yaw faces (0: -z, 90: +x)
    at = lambda d, up=0.0: (centre[0] + out[0] * d, centre[1] + up, centre[2] + out[2] * d)  # noqa: E731
    turned("fx_door_lamp_%d" % i, at(0.03, 0.1), (0.14, 0.05, 0.012), yaw, amber)
    turned("door_button", at(0.035, -0.04), (0.1, 0.1, 0.02), yaw, hazard_y)
    boxpart("door_control_%d" % i, at(0.02), (0.24, 0.34, 0.06), yaw=yaw, hidden=True)


control(0, (-half_at(2.0, 1.45) + 0.03, 1.45, 2.0), 90.0)
control(1, (OPEN_HALF + 0.42, 1.4, STERN + 0.03), 180.0)
control(2, (-DOOR_HALF - 0.4, 1.45, BULKHEAD - 0.08), 0.0)

# --- The ramp: hinged at its foot behind the stern, modelled shut (Vehicles.cpp swings it down open) ----------------------------
hz = HINGE[2]
box("ramp_skin", (-RAMP_HALF, HINGE[1], hz + 0.012), (RAMP_HALF, RAMP_TOP, hz + RAMP_THICK), paint, bevel=0.015)
box("ramp_tread", (-RAMP_HALF + 0.08, HINGE[1] + 0.06, hz), (RAMP_HALF - 0.08, RAMP_TOP - 0.06, hz + 0.013), deck)
for k in range(8):
    y = HINGE[1] + 0.3 + k * 0.3
    box("ramp_cleat", (-RAMP_HALF + 0.15, y, hz - 0.018), (RAMP_HALF - 0.15, y + 0.05, hz + 0.001), rubber)
for sx in (-1, 1):
    box("ramp_edge", (sx * (RAMP_HALF - 0.08), HINGE[1] + 0.02, hz - 0.01), (sx * (RAMP_HALF - 0.01), RAMP_TOP - 0.02, hz + 0.013), hazard_y)
    # Its outside: ribs, and chevrons down its sides.
    box("ramp_rib", (sx * 0.9 - 0.06, HINGE[1] + 0.15, hz + RAMP_THICK - 0.005), (sx * 0.9 + 0.06, RAMP_TOP - 0.15, hz + RAMP_THICK + 0.03), trim)
for k in range(4):
    y = HINGE[1] + 0.2 + k * 0.12
    box("ramp_band", (-RAMP_HALF + 0.05, y, hz + RAMP_THICK - 0.002), (RAMP_HALF - 0.05, y + 0.06, hz + RAMP_THICK + 0.006),
        hazard_y if k % 2 == 0 else hazard_k)
s.text("ramp_lettering", "KEEP CLEAR", (0.0, 2.6, hz + RAMP_THICK + 0.008), 180.0, 0.16, lettering, depth=0.004)
boxpart("fx_ramp_hinge", HINGE, (0.01, 0.01, 0.01))
# Walked on when it is down (a slab under its tread, at its slope), and walked into when it is up.
t = math.radians(RAMP_OPEN)
local = (0.0, RAMP_LONG / 2, RAMP_THICK / 2)
open_mid = (0.0, HINGE[1] + local[1] * math.cos(t) - local[2] * math.sin(t), HINGE[2] + local[1] * math.sin(t) + local[2] * math.cos(t))
boxpart("solid_ramp", open_mid, (2 * RAMP_HALF - 0.1, RAMP_LONG, RAMP_THICK), pitch=RAMP_OPEN)
boxpart("solid_ramp_shut", (0.0, (HINGE[1] + RAMP_TOP) / 2, hz + RAMP_THICK / 2 + 0.01), (2 * RAMP_HALF, RAMP_LONG, RAMP_THICK + 0.02))

# --- What is walked into round the hull: its sides just inside the skin, the nose's slopes, the roof to stand on, the stern -------
for (z0, o0), (z1, o1) in zip(SECTIONS[:-1], SECTIONS[1:]):
    h0 = max(x for x, _ in o0) - SKIN * 0.5
    h1 = max(x for x, _ in o1) - SKIN * 0.5
    for sx in (-1, 1):
        # Each side between two sections: a slab along the skin, the height of its straight part.
        low = max(o0[2][1], o1[2][1])
        high = min(o0[3][1], o1[3][1])
        along = math.hypot(h1 - h0, z1 - z0)
        yaw = math.degrees(math.atan2(-sx * (h1 - h0), z1 - z0))
        boxpart("solid_hull_side", (sx * (h0 + h1) / 2, (low + high) / 2, (z0 + z1) / 2), (0.08, max(high - low, 0.15), along), yaw=yaw)
    # And its top: from the shoulder back the roof (stood on), ahead of it the slopes of the windscreen and over the prow.
    t0 = max(y for _, y in o0) - SKIN * 0.5
    t1 = max(y for _, y in o1) - SKIN * 0.5
    wide = 2 * min(o0[6][0], o1[6][0])  # (the top's flat: from its starboard corner)
    along = math.hypot(t1 - t0, z1 - z0)
    pitch = -math.degrees(math.atan2(t1 - t0, z1 - z0))
    boxpart("solid_hull_top", (0.0, (t0 + t1) / 2 - 0.04, (z0 + z1) / 2), (max(wide, 0.6), 0.08, along), pitch=pitch)
boxpart("solid_deck", (0.0, DECK - 0.075, (-6.15 + STERN) / 2), (4.4, 0.15, STERN + 6.15))
for sx in (-1, 1):
    boxpart("solid_stern", (sx * (OPEN_HALF + 2.15) / 2, 1.9, STERN - 0.04), (2.15 - OPEN_HALF, 2.8, 0.1))
boxpart("solid_stern_head", (0.0, (OPEN_TOP + 3.3) / 2, STERN - 0.04), (2 * OPEN_HALF, 3.3 - OPEN_TOP, 0.1))
# Outside: the engines and their wings, the legs.
for sx in (-1, 1):
    boxpart("solid_engine", (sx * 3.05, 1.95, -0.1), (1.0, 1.0, 3.6))
    boxpart("solid_pylon", (sx * 2.45, 1.95, -0.15), (0.4, 0.3, 2.1))
    for z in (-4.1, 1.95):
        boxpart("solid_leg", (sx * 1.75, 0.2, z), (0.3, 0.4, 0.3))

# --- Where things go --------------------------------------------------------------------------------------------------------
socket("arrival", (0.0, DECK, -0.4), yaw=180.0)          # in the cabin, side by side across it, facing the airlock
socket("console", (0.0, DECK, -5.0), yaw=180.0)          # stood at the launch console, facing back down the shuttle
socket("lamp", (0.0, 3.3, -1.0))                         # the cabin's lamp (the site lights it)
socket("cabin_min", (-2.3, 0.2, -6.6))                   # aboard: from here...
socket("cabin_max", (2.3, 3.45, STERN))                  # ...to here (the airlock too)

out = s.args()
print("TRIANGLES", s.finish(out[0], out[1]))
