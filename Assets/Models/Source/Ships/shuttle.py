"""The ship's shuttle"""

import math
import os
import sys

import bmesh
import bpy
from mathutils import Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import door_control  # noqa: E402
import shiplib as s  # noqa: E402

s.reset()
box, cyl, socket, turned, boxpart = s.box, s.cyl, s.socket, s.turned_box, s.boxpart

# Materials
paint = s.mat("shuttle_paint", (0.26, 0.27, 0.285), 0.75, 0.2, surface="helmet_composite", surface_scale=1.4, surface_on_thing=1, surface_keep=0.0)
trim = s.mat("shuttle_trim", (0.07, 0.075, 0.08), 0.7, 0.25, surface="helmet_composite", surface_scale=0.8, surface_on_thing=1, surface_keep=0.0)
lining = s.mat("shuttle_lining", (0.42, 0.43, 0.43), 0.62, 0.15, surface="helmet_composite", surface_scale=1.2, surface_on_thing=1, surface_keep=0.0)
panel = s.mat("shuttle_panel", (0.56, 0.57, 0.55), 0.55, 0.1, surface="helmet_composite", surface_scale=1.2, surface_on_thing=1, surface_keep=0.0)
deck = s.mat("shuttle_deck", (0.44, 0.45, 0.43), 0.6, 0.4, surface="deck_plate", surface_scale=1.6, surface_on_thing=1, surface_keep=0.6)
casing = s.mat("shuttle_casing", (0.2, 0.21, 0.22), 0.55, 0.5, surface="helmet_composite", surface_scale=0.8, surface_on_thing=1, surface_keep=0.0)
cap = s.mat("shuttle_cap", (0.07, 0.075, 0.08), 0.5, 0.0)
bare = s.mat("shuttle_bare", (0.5, 0.51, 0.52), 0.4, 0.9)
nozzle = s.mat("shuttle_nozzle", (0.2, 0.19, 0.18), 0.45, 1.0, surface="hull_scorched", surface_scale=1.5, surface_on_thing=1, surface_keep=0.6)
hazard_y = s.mat("shuttle_hazard", (0.80, 0.62, 0.12), 0.65, 0.2, surface="helmet_composite", surface_scale=1.0, surface_on_thing=1, surface_keep=0.0)
hazard_k = s.mat("shuttle_hazard_black", (0.04, 0.04, 0.04), 0.7, 0.2)
lettering = s.mat("shuttle_lettering", (0.86, 0.84, 0.78), 0.6, 0.1, surface="helmet_composite", surface_scale=0.8, surface_on_thing=1, surface_keep=0.0)
mark_bar = s.mat("shuttle_mark_bar", (0.9, 0.42, 0.1), 0.6, 0.1, surface="helmet_composite", surface_scale=0.8, surface_on_thing=1, surface_keep=0.0)
seat_fabric = s.mat("shuttle_seat", (0.24, 0.23, 0.21), 0.85, 0.0, surface="fabric_cushion", surface_scale=0.16, surface_on_thing=1, surface_keep=0.15)
seat_side = s.mat("shuttle_seat_side", (0.13, 0.13, 0.135), 0.7, 0.0, surface="fabric_cushion", surface_scale=0.1, surface_on_thing=1, surface_keep=0.1)
strap = s.mat("shuttle_strap", (0.33, 0.29, 0.2), 0.9, 0.0, surface="fabric_cushion", surface_scale=0.07, surface_on_thing=1, surface_keep=0.3)
rubber = s.mat("shuttle_rubber", (0.05, 0.05, 0.05), 0.95, 0.0)
glass = s.mat("shuttle_glass", (0.08, 0.1, 0.12), 0.04, 0.4, glass=0.14)
screen_glow = s.mat("shuttle_screen", (0.1, 0.2, 0.32), 0.4, 0.0, glow=(0.1, 0.2, 0.32), glow_strength=0.25)
lamp_white = s.mat("shuttle_lamp", (1.0, 0.95, 0.85), 0.5, 0.0, glow=(1.0, 0.95, 0.85), glow_strength=1.5)
head_white = s.mat("shuttle_headlight", (1.0, 1.0, 0.95), 0.4, 0.0, glow=(1.0, 1.0, 0.95), glow_strength=3.0)
red = s.mat("shuttle_lamp_red", (1.0, 0.15, 0.1), 0.3, 0.0, glow=(1.0, 0.15, 0.1), glow_strength=3.0)
green = s.mat("shuttle_lamp_green", (0.1, 0.9, 0.2), 0.4, 0.0, glow=(0.1, 0.9, 0.2), glow_strength=3.0)
amber = s.mat("shuttle_lamp_amber", (1.0, 0.6, 0.15), 0.4, 0.0, glow=(1.0, 0.6, 0.15), glow_strength=2.0)
flare = s.mat("shuttle_flare", (0.5, 0.07, 0.04), 0.6, 0.0)
glow_green = s.mat("shuttle_glow_green", (0.2, 0.9, 0.4), 0.4, 0.0, glow=(0.2, 0.9, 0.4), glow_strength=2.0)
glow_amber = s.mat("shuttle_glow_amber", (1.0, 0.6, 0.15), 0.4, 0.0, glow=(1.0, 0.6, 0.15), glow_strength=2.0)
engine_glow = s.mat("shuttle_engine_glow", (1.0, 0.55, 0.25), 0.4, 0.0, glow=(1.0, 0.55, 0.25), glow_strength=0.25)
tool_place = s.mat("shuttle_tool_place", (0.78, 0.62, 0.1), 0.6, 0.0)

# The numbers
DECK = 0.7         # the floor's top
STERN = 3.3
SKIN = 0.06        # the hull's thickness
OPEN_HALF = 1.6    # the opening at the back
OPEN_TOP = 3.0
HINGE = (0.0, 0.68, STERN + 0.06)   # the ramp's hinge
RAMP_HALF = 1.75
RAMP_TOP = 3.3
RAMP_THICK = 0.07
RAMP_LONG = RAMP_TOP - HINGE[1]
RAMP_OPEN = 90.0 + math.degrees(math.asin((HINGE[1] - 0.03) / RAMP_LONG))   # how far it swings down
NOSE = -4.45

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

def side_half(z):
    """How far out the hull's straight side is at z (its outline's third point, to port)."""
    return -at_z(z)[2][0]

# The support drones' docks, let into her flanks fore and aft: (side, z), and the dock's floor
DOCKS = ((-1, -3.05), (1, -3.05), (-1, 2.145), (1, 2.145))
DOCK_FLOOR = 0.9
DOCK_TOP = DOCK_FLOOR + 0.47
HATCH = 0.045     # how thick a dock's hatch is
HATCH_HALF = 0.34

# The shell: one skin from the prow to the stern, lined inside
shell = s.loft("shell", SECTIONS, paint, closed=True, cap_start=True, cap_end=True)
shell.data.materials.append(lining)
thick = shell.modifiers.new("thick", "SOLIDIFY")
thick.thickness = SKIN
thick.offset = -1.0
thick.use_even_offset = True
thick.material_offset = 1
thick.material_offset_rim = 1
# The windscreen down the whole slope from the prow to the roof
WINDSCREEN = [((-1.32, 1.47, -6.6), (-0.42, 2.9, -5.32)), ((-0.36, 1.47, -6.6), (0.36, 2.9, -5.32)), ((0.42, 1.47, -6.6), (1.32, 2.9, -5.32))]
SIDE_WINDOWS = [((sx * 1.9, 1.75, -5.05), (sx * 2.6, 2.45, -4.62)) for sx in (-1, 1)] + [((sx * 1.9, 1.75, -4.38), (sx * 2.6, 2.45, -3.95)) for sx in (-1, 1)] + \
               [((sx * 1.9, 2.35, -2.05), (sx * 2.6, 2.72, -1.45)) for sx in (-1, 1)]
cutters = WINDSCREEN + [(tuple(min(a, b) for a, b in zip(lo, hi)), tuple(max(a, b) for a, b in zip(lo, hi))) for lo, hi in SIDE_WINDOWS] + [
    ((-OPEN_HALF, DECK - 0.008, STERN - 0.4), (OPEN_HALF, OPEN_TOP, STERN + 0.3)),
] + [((min(sx * 2.15, sx * 2.5), DOCK_FLOOR - HATCH - 0.005, z - HATCH_HALF - 0.005), (max(sx * 2.15, sx * 2.5), DOCK_TOP + 0.015, z + HATCH_HALF + 0.005)) for sx, z in DOCKS]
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
# The nose faceted
for poly in shell.data.polygons:
    if -poly.center.y < NOSE:
        poly.use_smooth = False

# The glass: the shell's own surface a little in, kept only in the windows
glass_skin = s.loft("fx_windscreen", [(z, inset(o, SKIN * 0.5)) for z, o in SECTIONS[:6]], glass, closed=True)
keep_boxes = []
for i, (lo, hi) in enumerate(WINDSCREEN + SIDE_WINDOWS):
    lo2 = tuple(min(a, b) for a, b in zip(lo, hi))
    hi2 = tuple(max(a, b) for a, b in zip(lo, hi))
    keep_boxes.append(s.box("keep_%d" % i, (lo2[0] - 0.022, lo2[1] - 0.022, lo2[2] - 0.022), (hi2[0] + 0.022, hi2[1] + 0.022, hi2[2] + 0.022), None))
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
# Only its outward faces
bm = bmesh.new()
bm.from_mesh(glass_skin.data)
inward = []
for f in bm.faces:
    c = f.calc_center_median()
    radial = s.b((0.0, 1.9, 0.0))
    radial = (c - type(c)((radial.x, c.y, radial.z)))
    # The windscreen's panes face forward and up, wherever across it they are
    if -c.y < -5.3:
        radial = s.b((0.0, 0.5, -0.87))
    if radial.length < 1e-6 or f.normal.dot(radial.normalized()) < (0.6 if -c.y < -5.3 else 0.3):
        inward.append(f)
bmesh.ops.delete(bm, geom=inward, context="FACES")
bm.to_mesh(glass_skin.data)
bm.free()

# Outside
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

for z in (-4.5, -2.1, 1.0, 2.62):
    ring("frame_ring", z, 0.16, 0.055 if z < -4.0 else 0.035, trim)

def side_strip(name, z0, z1, y0, y1, proud, material):
    """A strip painted along a side, following the skin from z0 to z1 (through every section between), `proud` of it."""
    zs = [z0] + [z for z, _ in SECTIONS if z0 < z < z1] + [z1]
    for sx in (-1, 1):
        rows = []
        for z in zs:
            h = side_half(z)
            rows.append((z, [(sx * (h - 0.01), y0), (sx * (h + proud), y0), (sx * (h + proud), y1), (sx * (h - 0.01), y1)]))
        s.loft(name, rows, material, closed=True, cap_start=True, cap_end=True)

# The yellow belt along each side, under the windows, on the skin all the way
side_strip("belt", -4.4, 2.5, 1.62, 1.72, 0.012, hazard_y)
# The company's mark on each side, aft of the windows
MARK_Z = -3.0
MARK_H = 0.3
lean = math.degrees(math.atan2(side_half(MARK_Z + 0.5) - side_half(MARK_Z - 0.5), 1.0))
for sx in (-1, 1):
    s.cirra_mark("lettering", (sx * (side_half(MARK_Z) + 0.007), 2.02, MARK_Z), MARK_H, sx * (90.0 - lean), lettering, mark_bar)

# The stern round the opening
for sx in (-1, 1):
    box("stern_jamb", (sx * (OPEN_HALF - 0.008), DECK, STERN - 0.08), (sx * (OPEN_HALF + 0.12), OPEN_TOP + 0.02, STERN + 0.015), trim, bevel=0.01)
box("stern_head", (-OPEN_HALF - 0.125, OPEN_TOP - 0.008, STERN - 0.085), (OPEN_HALF + 0.125, OPEN_TOP + 0.12, STERN + 0.018), trim, bevel=0.01)
box("stern_sill", (-OPEN_HALF - 0.12, 0.5, STERN - 0.08), (OPEN_HALF + 0.12, DECK - 0.002, STERN + 0.02), trim, bevel=0.01)
for x in (-1.2, 0.0, 1.2):
    cyl("ramp_hinge_barrel", (x, DECK - 0.075, HINGE[2] + 0.005), 0.055, 0.5, "x", trim, segments=12)

# The prow: one headlight in its middle, a sensor blister under it, a bumper strip along its foot
cyl("headlight_rim", (0.0, 1.1, -6.81), 0.14, 0.06, "z", trim, segments=16)
cyl("fx_headlight", (0.0, 1.1, -6.835), 0.105, 0.02, "z", head_white, segments=16)
cyl("blister", (0.0, 0.5, -6.0), 0.22, 0.2, "y", trim, segments=16, radius2=0.16)
box("bumper", (-0.75, 0.86, -6.85), (0.75, 0.95, -6.75), rubber, bevel=0.01)

# On top: a fairing along the roof, the fin at the back, the mast and its light, an aerial
def fairing_ring(z, half, top):
    # Its foot halfway into the skin, clear of the ceiling
    bottom = max(y for _, y in at_z(z)) - SKIN * 0.5
    return [(-half, bottom), (half, bottom), (half * 0.65, top), (-half * 0.65, top)]

s.loft("spine", [(z, fairing_ring(z, half, top)) for z, half, top in ((-4.3, 0.2, 3.5), (-3.4, 0.5, 3.68), (0.0, 0.5, 3.68), (1.6, 0.5, 3.68), (2.5, 0.35, 3.57), (2.9, 0.3, 3.52))], paint, closed=True, cap_start=True, cap_end=True)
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

# The engines
ENGINE_HALF = 0.48
for sx, side in ((-1, "left"), (1, "right")):
    x = sx * 3.05
    y = 1.95
    # Its root inside the hull's skin, not through it
    s.loft("pylon", [(-1.2, [(sx * 2.3, y - 0.14), (sx * 2.6, y - 0.12), (sx * 2.6, y + 0.12), (sx * 2.3, y + 0.16)]),
                     (0.9, [(sx * 2.3, y - 0.14), (sx * 2.6, y - 0.12), (sx * 2.6, y + 0.12), (sx * 2.3, y + 0.16)])], trim,
           closed=True, cap_start=True, cap_end=True)
    s.thruster("engine_" + side, (x, y, 1.55), ENGINE_HALF, 3.2, paint, trim, nozzle, trim, "fx_engine_glow_" + side, engine_glow, segments=20)
    box("fx_nav_" + side, (x + sx * ENGINE_HALF, y - 0.06, -0.5), (x + sx * (ENGINE_HALF + 0.03), y + 0.06, -0.3), red if sx < 0 else green)

# Underneath
for (x, z) in ((-0.9, -4.6), (0.9, -4.6), (-1.2, 1.9), (1.2, 1.9)):
    cyl("lift_housing", (x, 0.42, z), 0.3, 0.1, "y", trim, segments=16)
    cyl("lift_nozzle", (x, 0.34, z), 0.22, 0.08, "y", nozzle, segments=16, radius2=0.26)
for sx in (-1, 1):
    for z in (-4.1, 1.95):
        x = sx * 1.75
        box("leg_pod", (x - 0.24, 0.32, z - 0.32), (x + 0.24, 0.46, z + 0.32), trim, bevel=0.02)
        cyl("leg_sleeve", (x, 0.27, z), 0.11, 0.14, "y", trim, segments=12)
        # What slides out of the sleeve as the weight comes off (VehicleProp::SetDrop), long enough to stay in it
        cyl("gear_strut", (x, 0.24, z), 0.065, 0.4, "y", bare, segments=12)
        cyl("gear_piston", (x + sx * 0.18, 0.255, z + 0.12), 0.03, 0.37, "y", bare, segments=8)
        cyl("gear_foot", (x, 0.035, z), 0.26, 0.07, "y", trim, segments=16, radius2=0.22)

# Inside: the floor, the ribs, the ceiling's lamp and trays
fl = lambda z, w: [(-w, DECK - 0.04), (w, DECK - 0.04), (w, DECK), (-w, DECK)]  # noqa: E731
s.loft("deck", [(-6.15, fl(-6.15, 1.4)), (-5.4, fl(-5.4, 1.88)), (-4.5, fl(-4.5, 2.12)), (2.6, fl(2.6, 2.12)), (STERN - 0.08, fl(STERN, 1.98))], deck,
       closed=True, cap_start=True, cap_end=True)
# Ribs inside the hull, from the floor up and over (behind the cockpit)
RIBS = (-2.6, 0.2, 1.7)
for z in RIBS:
    pts = inset(at_z(z), SKIN)
    upper = [p for p in pts if p[1] > DECK]
    rib_in = [(x - 0.07 * (1 if x > 0 else -1), y - (0.07 if y > 2.0 else 0.0)) for x, y in upper]
    prof = upper + list(reversed(rib_in))
    rib = s.loft("rib", [(z - 0.05, prof), (z + 0.05, prof)], casing, closed=True, cap_start=True, cap_end=True)
# The ceiling
for z0, z1 in ((-1.5, -0.4), (1.8, 2.4)):
    box("fx_cabin_light", (-0.35, 3.33, z0), (0.35, 3.37, z1), lamp_white)
    box("light_housing", (-0.42, 3.36, z0 - 0.07), (0.42, 3.39, z1 + 0.07), trim)

def wall_strip(name, z0, z1, y0, y1, proud, material, sides=(-1, 1)):
    """A panel laid on the inside of a wall, following it."""
    zs = [z0] + [z for z, _ in SECTIONS if z0 < z < z1] + [z1]
    for sx in sides:
        rows = [(z, [(sx * (side_half(z) - SKIN + 0.01), y0), (sx * (side_half(z) - SKIN - proud), y0), (sx * (side_half(z) - SKIN - proud), y1), (sx * (side_half(z) - SKIN + 0.01), y1)]) for z in zs]
        s.loft(name, rows, material, closed=True, cap_start=True, cap_end=True, bevel=0.004)

# The walls between the ribs: a kick panel, and panels over it with a seam between them
for a, b in ((-2.54, 0.14), (0.26, 1.64), (2.53, STERN - 0.12)):
    wall_strip("wall_kick", a, b, 0.86, 1.2, 0.03, casing)
    if a > 1.7:
        continue
    count = round((b - a) / 0.9)
    for k in range(count):
        long = (b - a) / count
        wall_strip("wall_panel", a + k * long + 0.01, a + (k + 1) * long - 0.01, 1.23, 2.28, 0.018, panel)
# The roof between the ribs in long panels, a seam down each side of the lamp
for a, b in ((-2.54, 0.14), (0.26, 1.64)):
    for x0, x1 in ((-0.8, -0.36), (0.36, 0.8)):
        box("roof_panel", (x0, 3.375, a + 0.02), (x1, 3.43, b - 0.02), panel, bevel=0.006)
# Rails to hold on to: along both walls aft, and overhead the length of the hold
for sx in (-1, 1):
    x = side_half(1.0) - SKIN - 0.085
    cyl("wall_rail", (sx * x, 1.62, 0.97), 0.017, 1.3, "z", bare, segments=12)
    for z in (0.38, 0.97, 1.56):
        box("wall_rail_foot", (min(sx * (x - 0.012), sx * (x + 0.08)), 1.6, z - 0.02), (max(sx * (x - 0.012), sx * (x + 0.08)), 1.64, z + 0.02), casing, bevel=0.004)
    cyl("roof_rail", (sx * 0.86, 3.22, 0.2), 0.018, 5.3, "z", bare, segments=12)
    for z in (-2.35, -1.05, 0.55, 1.5, 2.75):
        box("roof_rail_foot", (sx * 0.86 - 0.022, 3.2, z - 0.022), (sx * 0.86 + 0.022, 3.41, z + 0.022), casing, bevel=0.004)
    # Cables run in a tray along the roof's edge, a strip of light down it
    box("cable_tray", (min(sx * 1.16, sx * 1.44), 3.33, -2.54), (max(sx * 1.16, sx * 1.44), 3.42, STERN - 0.12), casing, bevel=0.006)
    box("fx_cabin_light", (min(sx * 1.2, sx * 1.24), 3.322, -2.4), (max(sx * 1.2, sx * 1.24), 3.332, 2.9), lamp_white)

# The cockpit
DASH_TILT = 38.0
DASH_LONG = 0.7
DASH_WIDE = 2.0  # between the side consoles
dash_mid = (0.0, 1.42 - DASH_LONG * 0.5 * math.sin(math.radians(DASH_TILT)), -6.08 + DASH_LONG * 0.5 * math.cos(math.radians(DASH_TILT)))
# The console under it
box("console_body", (-DASH_WIDE / 2, DECK, -6.12), (DASH_WIDE / 2, 0.96, -5.5), casing, bevel=0.02)
box("console_back", (-DASH_WIDE / 2, 0.96, -6.14), (DASH_WIDE / 2, 1.4, -6.06), casing)
turned("dash", dash_mid, (DASH_WIDE, 0.06, DASH_LONG), 0.0, casing, bevel=0.01, pitch=DASH_TILT)
boxpart("dash_top", dash_mid, (DASH_WIDE, 0.06, DASH_LONG), pitch=DASH_TILT, hidden=True)

def on_dash(over, along, across=0.0):
    """A point on the dash: `across` it, `along` it from its middle towards the seats, `over` its top."""
    t = math.radians(DASH_TILT)
    # The dash's own axes
    return (dash_mid[0] + across, dash_mid[1] + over * math.cos(t) - along * math.sin(t), dash_mid[2] + over * math.sin(t) + along * math.cos(t))

# The site's screen sits in a bezel in the middle
turned("dash_bezel", on_dash(0.036, -0.08), (1.02, 0.012, 0.46), 0.0, hazard_k, pitch=DASH_TILT)
turned("fx_console_screen", on_dash(0.036, -0.33), (DASH_WIDE - 0.2, 0.008, 0.02), 0.0, screen_glow, pitch=DASH_TILT)
for sx in (-1, 1):
    for r in range(3):
        for i in range(4):
            m = glow_green if (i + r) % 4 == 0 else glow_amber if (i * 3 + r) % 7 == 0 else cap
            turned("dash_switch", on_dash(0.04, -0.12 + r * 0.11, sx * (0.62 + i * 0.08)), (0.05, 0.02, 0.05), 0.0, m, pitch=DASH_TILT)
# Leaving the site: a guarded button on a pod at the near edge of the dash, its name on the pod's face
launch_red = s.mat("shuttle_launch", (0.75, 0.08, 0.05), 0.35, 0.0, glow=(1.0, 0.12, 0.06), glow_strength=0.6)
turned("launch_pod", on_dash(0.045, 0.263), (0.4, 0.04, 0.15), 0.0, casing, bevel=0.012, pitch=DASH_TILT)
turned("launch_collar", on_dash(0.068, 0.263, -0.1), (0.13, 0.008, 0.13), 0.0, hazard_y, bevel=0.004, pitch=DASH_TILT)
for k in range(4):
    turned("launch_collar_band", on_dash(0.073, 0.263 - 0.045 + k * 0.03, -0.1), (0.13, 0.003, 0.009), 0.0, hazard_k, pitch=DASH_TILT)
turned("launch_button", on_dash(0.086, 0.263, -0.1), (0.085, 0.032, 0.085), 0.0, launch_red, bevel=0.014, pitch=DASH_TILT)
s.place(s.text("launch_words", "LAUNCH", (0.0, 0.0, 0.0), 180.0, 0.036, lettering, depth=0.004), on_dash(0.066, 0.277, 0.08), 0.0, pitch=DASH_TILT - 90.0)
boxpart("console", on_dash(0.07, 0.263), (0.42, 0.1, 0.17), pitch=DASH_TILT, hidden=True)
# The overhead panel behind the windscreen's top, flat on the ceiling
CEILING_PITCH = -math.degrees(math.atan2(SECTIONS[3][1][6][1] - SECTIONS[2][1][6][1], SECTIONS[3][0] - SECTIONS[2][0]))
OVER_Z = -5.04
over_y = SECTIONS[2][1][6][1] - SKIN + (SECTIONS[3][1][6][1] - SECTIONS[2][1][6][1]) * (OVER_Z - SECTIONS[2][0]) / (SECTIONS[3][0] - SECTIONS[2][0])
turned("overhead", (0.0, over_y - 0.045, OVER_Z), (2.2, 0.08, 0.36), 0.0, casing, pitch=CEILING_PITCH)
for i in range(10):
    turned("overhead_switch", (-0.9 + i * 0.2, over_y - 0.1, OVER_Z), (0.05, 0.03, 0.05), 0.0, glow_green if i % 4 == 1 else cap, pitch=CEILING_PITCH)
# Side consoles beside the front seats, a stick and a throttle on them
for sx in (-1, 1):
    box("side_console", (sx * 1.0, DECK, -5.75), (sx * 1.55, 1.25, -4.15), casing, bevel=0.015)
    for r in range(2):
        for i in range(5):
            box("side_switch", (sx * (1.05 + i * 0.09), 1.25, -5.4 + r * 0.25), (sx * (1.1 + i * 0.09), 1.27, -5.35 + r * 0.25),
                glow_amber if (i + r) % 5 == 2 else cap)
    cyl("stick", (sx * 1.15, 1.4, -4.55), 0.022, 0.3, "y", trim, segments=8)
    cyl("stick_grip", (sx * 1.15, 1.58, -4.55), 0.035, 0.12, "y", rubber, segments=8)
# The four seats
SEATS = (("seat_left", -0.6, 0.925, -4.6), ("seat_right", 0.6, 0.925, -4.6), ("seat_rear_left", -0.6, 1.275, -3.15),
         ("seat_rear_right", 0.6, 1.275, -3.15))
box("riser", (-1.45, DECK, -3.7), (1.45, 1.05, -2.9), deck, bevel=0.01)
box("riser_edge", (-1.446, 1.03, -3.72), (1.446, 1.06, -3.68), hazard_y)
boxpart("seat_riser", (0.0, 0.875, -3.3), (2.4, 0.35, 0.8), hidden=True)
for name, x, y, z in SEATS:
    boxpart(name, (x, y, z), (0.5, 0.45, 0.5), hidden=True)
    floor = y - 0.225
    lean = math.radians(8.0)

    def on_back(across, up, out):
        """A point on the seat's back: `across` it, `up` it from the cushion, `out` in front of its frame."""
        return (x + across, y + 0.2 + up * math.cos(lean), z + 0.31 + up * math.sin(lean) - out)

    def pad(name, at, size, material, bevel):
        turned(name, at, size, 0.0, material, bevel=bevel, segments=3, pitch=8.0)
    # The post, on its foot plate
    box("seat_foot", (x - 0.17, floor, z - 0.17), (x + 0.17, floor + 0.02, z + 0.17), casing, bevel=0.005)
    for sx in (-1, 1):
        for sz in (-1, 1):
            cyl("seat_bolt", (x + sx * 0.135, floor + 0.025, z + sz * 0.135), 0.012, 0.012, "y", bare, segments=6)
    cyl("seat_post", (x, (floor + y) / 2 + 0.01, z), 0.06, y - floor, "y", bare, segments=20)
    box("seat_pan", (x - 0.26, y + 0.01, z - 0.25), (x + 0.26, y + 0.07, z + 0.27), casing, bevel=0.015, segments=2)
    # The cushion: two pads across it, a bolster either side
    box("seat_cushion", (x - 0.19, y + 0.06, z - 0.26), (x + 0.19, y + 0.195, z - 0.04), seat_fabric, bevel=0.03, segments=3)
    box("seat_cushion", (x - 0.19, y + 0.06, z - 0.045), (x + 0.19, y + 0.185, z + 0.25), seat_fabric, bevel=0.03, segments=3)
    # The back: its shell, three pads up it, a bolster either side, the head's pad on two posts
    pad("seat_frame", on_back(0.0, 0.42, -0.045), (0.52, 0.88, 0.035), casing, 0.012)
    for up, tall in ((0.14, 0.26), (0.41, 0.26), (0.68, 0.26)):
        pad("seat_back", on_back(0.0, up, 0.025), (0.36, tall, 0.1), seat_fabric, 0.03)
    for sx in (-1, 1):
        box("seat_bolster", (x + sx * 0.225 - 0.04, y + 0.06, z - 0.25), (x + sx * 0.225 + 0.04, y + 0.225, z + 0.24), seat_side, bevel=0.03, segments=3)
        pad("seat_wing", on_back(sx * 0.215, 0.42, 0.045), (0.08, 0.8, 0.13), seat_side, 0.03)
        cyl("seat_head_post", on_back(sx * 0.07, 0.88, -0.01), 0.009, 0.14, "y", bare, segments=10)
    pad("seat_head", on_back(0.0, 0.97, 0.02), (0.28, 0.17, 0.1), seat_side, 0.035)
    # The arms, padded on top
    for sx in (-1, 1):
        box("seat_arm", (x + sx * 0.285 - 0.015, y + 0.03, z + 0.12), (x + sx * 0.285 + 0.015, y + 0.3, z + 0.18), casing, bevel=0.005)
        box("seat_arm", (x + sx * 0.285 - 0.015, y + 0.27, z - 0.16), (x + sx * 0.285 + 0.015, y + 0.3, z + 0.24), casing, bevel=0.005)
        box("seat_rest", (x + sx * 0.285 - 0.028, y + 0.298, z - 0.17), (x + sx * 0.285 + 0.028, y + 0.325, z + 0.2), seat_side, bevel=0.01, segments=2)
        # The harness, hung over the back's top: a strap each side, its adjuster, its tongue at the end
        pad("seat_strap", on_back(sx * 0.1, 0.45, 0.079), (0.045, 0.74, 0.004), strap, 0.0)
        # Over the shell's top and down behind it, into its reel
        turned("seat_strap", on_back(sx * 0.1, 0.842, 0.025), (0.045, 0.122, 0.004), 0.0, strap, bevel=0.0, segments=3, pitch=8.0 + 63.0)
        pad("seat_strap", on_back(sx * 0.1, 0.868, -0.047), (0.045, 0.004, 0.046), strap, 0.0)
        pad("seat_strap", on_back(sx * 0.1, 0.8, -0.0685), (0.045, 0.14, 0.004), strap, 0.0)
        pad("seat_reel", on_back(sx * 0.1, 0.71, -0.09), (0.09, 0.1, 0.055), casing, 0.01)
        pad("seat_guide", on_back(sx * 0.1, 0.862, -0.047), (0.066, 0.012, 0.03), bare, 0.003)
        pad("seat_adjuster", on_back(sx * 0.1, 0.33, 0.083), (0.06, 0.035, 0.01), bare, 0.003)
        pad("seat_tongue", on_back(sx * 0.1, 0.06, 0.083), (0.04, 0.05, 0.006), bare, 0.002)
        # The lap belt, laid across the cushion
        box("seat_strap", (x + min(sx * 0.03, sx * 0.19), y + 0.196, z + 0.06), (x + max(sx * 0.03, sx * 0.19), y + 0.2, z + 0.105), strap)
    box("seat_buckle", (x - 0.035, y + 0.195, z + 0.05), (x + 0.035, y + 0.215, z + 0.115), bare, bevel=0.005, segments=2)
    box("seat_button", (x - 0.015, y + 0.214, z + 0.068), (x + 0.015, y + 0.219, z + 0.098), flare, bevel=0.002)
# What is walked into in the cockpit
boxpart("solid_console", (0.0, 0.97, -5.93), (2.7, 0.55, 0.4))
boxpart("solid_dash", dash_mid, (DASH_WIDE, 0.08, DASH_LONG), pitch=DASH_TILT)
for sx in (-1, 1):
    boxpart("solid_side_console", (sx * 1.275, 0.975, -4.95), (0.55, 0.55, 1.6))
for name, x, y, z in SEATS:
    boxpart("solid_" + name, (x, y, z + 0.05), (0.5, 0.45, 0.55))
    boxpart("solid_" + name + "_back", (x, y + 0.6, z + 0.32), (0.5, 0.85, 0.16))
boxpart("solid_riser", (0.0, 0.875, -3.3), (2.9, 0.35, 0.8))

# The cabin and hold
SHELF_X = -half_at(-0.8, 1.6) + 0.17
box("tool_board", (SHELF_X - 0.16, 1.6, -1.25), (SHELF_X - 0.13, 1.9, -0.35), casing, bevel=0.004)
box("tool_shelf", (SHELF_X - 0.14, 1.63, -1.22), (SHELF_X + 0.15, 1.67, -0.38), casing)
box("tool_lip", (SHELF_X + 0.12, 1.65, -1.21), (SHELF_X + 0.17, 1.72, -0.39), bare)
box("tool_place", (SHELF_X - 0.05, 1.665, -1.16), (SHELF_X + 0.03, 1.676, -0.94), tool_place)
box("tool_place", (SHELF_X - 0.07, 1.665, -0.82), (SHELF_X + 0.05, 1.676, -0.62), tool_place)
boxpart("tool_shelf", (SHELF_X + 0.005, 1.65, -0.8), (0.29, 0.04, 0.84), hidden=True)
boxpart("solid_tool_shelf", (SHELF_X + 0.01, 1.65, -0.8), (0.3, 0.05, 0.86))
# To starboard, the refit's locker (ArmouryRules' "shuttle")
LX = half_at(-0.8, 1.2) - 0.02
LZ0, LZ1 = -1.35, -0.25
box("supply_back", (LX - 0.04, 1.0, LZ0), (LX, 2.2, LZ1), casing)
for z in (LZ0, LZ1 - 0.035):
    box("supply_side", (LX - 0.36, 1.0, z), (LX - 0.02, 2.2, z + 0.035), casing, bevel=0.006)
for y in (1.0, 1.37, 1.74, 2.165):
    box("supply_shelf", (LX - 0.35, y + 0.004, LZ0 + 0.02), (LX - 0.02, y + 0.03, LZ1 - 0.02), trim)
    if y < 2.0:
        box("supply_lip", (LX - 0.36, y + 0.01, LZ0 + 0.03), (LX - 0.345, y + 0.075, LZ1 - 0.03), bare)
cyl("supply_roller", (LX - 0.29, 2.11, (LZ0 + LZ1) / 2), 0.055, LZ1 - LZ0 - 0.08, "z", casing, segments=16)
box("supply_band", (LX - 0.365, 2.15, LZ0 + 0.05), (LX - 0.355, 2.2, LZ1 - 0.05), hazard_y)
box("supply_lamp_case", (LX - 0.3, 2.14, LZ0 + 0.1), (LX - 0.22, 2.17, LZ1 - 0.1), trim)
box("fx_supply_lamp", (LX - 0.18, 2.15, LZ0 + 0.1), (LX - 0.12, 2.166, LZ1 - 0.1), lamp_white)
for k in range(3):  # medkits, flares in a tray, cells
    box("supply_medkit", (LX - 0.3, 1.03, LZ0 + 0.08 + k * 0.33), (LX - 0.08, 1.23, LZ0 + 0.36 + k * 0.33), lettering, bevel=0.015)
    box("supply_cross", (LX - 0.304, 1.115, LZ0 + 0.16 + k * 0.33), (LX - 0.298, 1.145, LZ0 + 0.28 + k * 0.33), glow_green)
    box("supply_cross", (LX - 0.304, 1.07, LZ0 + 0.205 + k * 0.33), (LX - 0.298, 1.19, LZ0 + 0.235 + k * 0.33), glow_green)
for k in range(9):
    cyl("supply_flare", (LX - 0.2 + (k % 2) * 0.07, 1.5, LZ0 + 0.1 + k * 0.052), 0.02, 0.2, "y", flare, segments=10)
for k in range(5):
    box("supply_cell", (LX - 0.27, 1.4, LZ0 + 0.6 + k * 0.09), (LX - 0.12, 1.55, LZ0 + 0.66 + k * 0.09), seat_fabric, bevel=0.008)
for k in range(3):
    box("supply_case", (LX - 0.31, 1.77, LZ0 + 0.07 + k * 0.33), (LX - 0.06, 1.95, LZ0 + 0.36 + k * 0.33), casing if k % 2 else paint, bevel=0.015)
boxpart("supply_locker", (LX - 0.2, 1.6, (LZ0 + LZ1) / 2), (0.36, 1.2, LZ1 - LZ0), hidden=True)
boxpart("solid_supply", (LX - 0.18, 1.6, (LZ0 + LZ1) / 2), (0.36, 1.2, LZ1 - LZ0))
for x in (-0.9, 0.9):
    box("tie_rail", (x - 0.04, DECK, -2.7), (x + 0.04, DECK + 0.015, STERN - 0.1), bare)

# The door controls
control_metal = door_control.materials()

def control(i, at, yaw):
    door_control.build(at, yaw, "_%d" % i, control_metal)
    out = math.radians(yaw)
    boxpart("door_control_%d" % i, (at[0] - math.sin(out) * 0.035, at[1], at[2] + math.cos(out) * 0.035), (0.21, 0.36, 0.07), yaw=yaw, hidden=True)

control(0, (-half_at(2.0, DECK + 1.38), DECK + 1.38, 2.0), -90.0)
control(1, (-1.97, 1.8, STERN), 0.0)

# The ramp: hinged at its foot behind the stern, modelled shut
hz = HINGE[2]
# The floor carried out to the shut ramp, no slot between
box("ramp_sill", (-OPEN_HALF, DECK - 0.06, STERN - 0.1), (OPEN_HALF, DECK, hz + 0.012), deck)
box("ramp_skin", (-RAMP_HALF, HINGE[1], hz + 0.012), (RAMP_HALF, RAMP_TOP, hz + RAMP_THICK), paint, bevel=0.015)
box("ramp_tread", (-RAMP_HALF + 0.08, HINGE[1] + 0.06, hz), (RAMP_HALF - 0.08, RAMP_TOP - 0.06, hz + 0.013), deck)
for k in range(8):
    y = HINGE[1] + 0.3 + k * 0.3
    box("ramp_cleat", (-RAMP_HALF + 0.15, y, hz - 0.018), (RAMP_HALF - 0.15, y + 0.05, hz + 0.001), rubber)
for sx in (-1, 1):
    box("ramp_edge", (sx * (RAMP_HALF - 0.08), HINGE[1] + 0.02, hz - 0.01), (sx * (RAMP_HALF - 0.01), RAMP_TOP - 0.02, hz + 0.013), hazard_y)
    # Its outside
    box("ramp_rib", (sx * 0.9 - 0.06, HINGE[1] + 0.15, hz + RAMP_THICK - 0.005), (sx * 0.9 + 0.06, RAMP_TOP - 0.15, hz + RAMP_THICK + 0.03), trim)
boxpart("fx_ramp_hinge", HINGE, (0.01, 0.01, 0.01))
# Walked on when it is down, and walked into when it is up
t = math.radians(RAMP_OPEN)
local = (0.0, RAMP_LONG / 2, RAMP_THICK / 2)
open_mid = (0.0, HINGE[1] + local[1] * math.cos(t) - local[2] * math.sin(t), HINGE[2] + local[1] * math.sin(t) + local[2] * math.cos(t))
boxpart("solid_ramp", open_mid, (2 * RAMP_HALF - 0.1, RAMP_LONG, RAMP_THICK), pitch=RAMP_OPEN)
boxpart("solid_ramp_shut", (0.0, (HINGE[1] + RAMP_TOP) / 2, hz + RAMP_THICK / 2 + 0.01), (2 * RAMP_HALF, RAMP_LONG, RAMP_THICK + 0.02))

# What is walked into round the hull
SLAB = 0.1
# Where the hull changes shape fast its faces twist
rings = []
for (z0, _), (z1, _) in zip(SECTIONS[:-1], SECTIONS[1:]):
    pieces = 1 if z1 - z0 > 2.0 else max(1, math.ceil((z1 - z0) / (0.3 if z1 <= -4.5 else 0.45)))
    rings += [z0 + (z1 - z0) * k / pieces for k in range(pieces)]
rings.append(SECTIONS[-1][0])
for z0, z1 in zip(rings[:-1], rings[1:]):
    o0, o1 = at_z(z0 + 1e-6), at_z(z1 - 1e-6)
    mid = (min(y for _, y in o0 + o1) + max(y for _, y in o0 + o1)) / 2.0
    count = len(o0)
    for i in range(count):
        j = (i + 1) % count
        a0, b0 = Vector((o0[i][0], o0[i][1], z0)), Vector((o0[j][0], o0[j][1], z0))
        a1, b1 = Vector((o1[i][0], o1[i][1], z1)), Vector((o1[j][0], o1[j][1], z1))
        across = ((b0 - a0) + (b1 - a1)) / 2.0
        along = ((a1 - a0) + (b1 - b0)) / 2.0
        centre = (a0 + b0 + a1 + b1) / 4.0
        normal = across.cross(along).normalized()
        if normal.dot(Vector((centre.x, centre.y - mid, 0.0))) < 0.0:
            normal = -normal
        length = abs(along.dot(across.normalized().cross(normal)))
        # Its outer face a centimetre proud of the skin
        s.boxpart_axes("solid_skin", centre - normal * (SLAB / 2 - 0.01), (across.length + 0.06, SLAB, length + 0.06), across, normal)
prow = SECTIONS[0][1]
boxpart("solid_prow", (0.0, (min(y for _, y in prow) + max(y for _, y in prow)) / 2, SECTIONS[0][0] + 0.04),
        (2 * max(x for x, _ in prow), max(y for _, y in prow) - min(y for _, y in prow), 0.08))
boxpart("solid_deck", (0.0, DECK - 0.075, (-6.15 + STERN) / 2), (4.4, 0.15, STERN + 6.15))
for sx in (-1, 1):
    boxpart("solid_stern", (sx * (OPEN_HALF + 2.15) / 2, 1.9, STERN - 0.04), (2.15 - OPEN_HALF, 2.8, 0.1))
boxpart("solid_stern_head", (0.0, (OPEN_TOP + 3.3) / 2, STERN - 0.04), (2 * OPEN_HALF, 3.3 - OPEN_TOP, 0.1))
# On the roof
boxpart("solid_spine", (0.0, 3.54, -0.9), (1.0, 0.3, 5.0))
boxpart("solid_fin", (0.0, 4.0, 2.2), (0.16, 1.1, 1.2))
# Outside: the engines and their wings, the legs
for sx in (-1, 1):
    boxpart("solid_engine", (sx * 3.05, 1.95, 0.0), (2 * ENGINE_HALF, 2 * ENGINE_HALF, 3.7))
    boxpart("solid_pylon", (sx * 2.45, 1.95, -0.15), (0.4, 0.3, 2.1))
    for z in (-4.1, 1.95):
        boxpart("solid_leg", (sx * 1.75, 0.2, z), (0.3, 0.4, 0.3))

# The support drones' docks: a hatch flush with her side, hinged at its foot, that folds down level with the dock's floor, and the tray that slides out over it
for i, (sx, z) in enumerate(DOCKS):
    hx = side_half(z)
    X = lambda by: sx * (hx + by)  # noqa: E731
    f, c = DOCK_FLOOR, DOCK_TOP
    half = HATCH_HALF - 0.015
    # Lined, with a lamp along the top
    n = "drone_dock_shell"
    box(n, (X(-0.41), f - 0.03, z - half), (X(-0.05), f, z + half), casing)
    box(n, (X(-0.41), c, z - half), (X(-0.05), c + 0.03, z + half), casing)
    for za, zb in ((z - half - 0.015, z - half), (z + half, z + half + 0.015)):
        box(n, (X(-0.41), f - 0.03, za), (X(-0.05), c + 0.03, zb), casing)
    box("drone_dock_back", (X(-0.41), f, z - half), (X(-0.4), c, z + half), casing)
    for k in range(4):
        zz = z - 0.24 + k * 0.16
        box("drone_dock_rib", (X(-0.4), f, zz - 0.012), (X(-0.386), c, zz + 0.012), trim)
    box("fx_dock_lamp", (X(-0.155), c - 0.012, z - 0.22), (X(-0.125), c - 0.0005, z + 0.22), amber)
    # A frame round the hatch on the skin
    a0, a1, w = f - HATCH - 0.003, c + 0.013, HATCH_HALF + 0.003
    box("drone_dock_frame", (X(-0.03), a0 - 0.035, z - w - 0.035), (X(0.03), a0, z + w + 0.035), trim, bevel=0.004)
    box("drone_dock_frame", (X(-0.03), a1, z - w - 0.035), (X(0.03), a1 + 0.035, z + w + 0.035), trim, bevel=0.004)
    for za, zb in ((z - w - 0.035, z - w), (z + w, z + w + 0.035)):
        box("drone_dock_frame", (X(-0.03), a0, za), (X(0.03), a1, zb), trim)
    # In the cabin, a low locker along the wall
    n = "dock_locker"
    box(n, (X(-0.435), DECK, z - 0.36), (X(-0.41), c + 0.03, z + 0.36), casing)
    for za, zb in ((z - 0.36, z - half - 0.015), (z + half + 0.015, z + 0.36)):
        box(n, (X(-0.41), 0.86, za), (X(-0.055), c + 0.03, zb), casing)
        box(n, (X(-0.41), DECK, za), (X(-0.15), 0.86, zb), casing)
    box(n, (X(-0.45), c + 0.03, z - 0.37), (X(-0.05), c + 0.06, z + 0.37), trim, bevel=0.006)
    box(n, (X(-0.443), DECK + 0.1, z - 0.32), (X(-0.435), c - 0.01, z + 0.32), panel, bevel=0.003)
    for zz in (z - 0.25, z + 0.25):
        box(n, (X(-0.455), c - 0.07, zz - 0.03), (X(-0.443), c - 0.035, zz + 0.03), trim, bevel=0.003)
    # The hatch, shut: its number in bars, and a pull
    h = "dock_hatch_%d" % i
    foot, head = f - HATCH, c + 0.01
    box(h, (X(-0.029), foot, z - HATCH_HALF), (X(0.004), head, z + HATCH_HALF), paint, bevel=0.004)
    box(h, (X(-0.041), foot + 0.004, z - HATCH_HALF + 0.012), (X(-0.029), head - 0.01, z + HATCH_HALF - 0.012), casing)
    for zz in (z - 0.17, z + 0.17):
        box(h, (X(-0.049), foot + 0.05, zz - 0.012), (X(-0.041), head - 0.05, zz + 0.012), bare)
    box(h, (X(0.004), foot + 0.02, z - HATCH_HALF + 0.02), (X(0.006), foot + 0.05, z + HATCH_HALF - 0.02), hazard_y)
    box(h, (X(0.004), head - 0.075, z - 0.08), (X(0.012), head - 0.05, z + 0.08), trim, bevel=0.003)
    for k in range(i + 1):
        zz = z - 0.28 + k * 0.032
        box(h, (X(0.004), head - 0.12, zz), (X(0.006), head - 0.05, zz + 0.016), lettering)
    for zz in (z - 0.22, z + 0.22):
        cyl("drone_dock_hinge", (X(0.006), foot - 0.004, zz), 0.011, 0.14, "z", bare, segments=10)
    # The tray, in
    t = "dock_cradle_%d" % i
    box(t, (X(-0.385), f + 0.012, z - 0.24), (X(-0.065), f + 0.03, z + 0.24), casing, bevel=0.004)
    for zz in (z - 0.2, z + 0.2):
        box(t, (X(-0.39), f + 0.001, zz - 0.014), (X(-0.06), f + 0.014, zz + 0.014), bare)
        box(t, (X(-0.305), f + 0.03, zz - 0.02), (X(-0.155), f + 0.044, zz + 0.02), rubber, bevel=0.003)
    boxpart("solid_dock", (X(-0.215), (DECK + c + 0.06) / 2, z), (0.43, c + 0.06 - DECK, 0.72))
    socket("drone_dock_%d" % i, (X(-0.23), f + 0.044 + 0.076, z))

# Where things go
socket("arrival", (0.0, DECK, -0.4), yaw=180.0)
socket("console", (0.0, DECK, -5.0), yaw=180.0)
socket("lamp", (0.0, 3.3, -1.0))                         # the cabin's lamp (the site lights it)
socket("cabin_min", (-2.3, 0.2, -6.6))                   # aboard: from here
socket("cabin_max", (2.3, 3.45, STERN))                  # ...to here

out = s.args()
print("TRIANGLES", s.finish(out[0], out[1]))
