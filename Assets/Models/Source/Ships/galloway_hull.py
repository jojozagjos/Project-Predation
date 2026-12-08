"""MV Galloway Star -- her outside (a Tarrant T-60 heavy contractor: square, heavy, yellow, worked hard).

Built round the rooms galloway_interior.py marks (the walls a quarter of a metre outside each room, the skin a quarter outside
that): a long flat-sided body +-4.1 with a blunt hold nose; her bridge block up on top over the ops room and the crew deck, a
visor over its window; the bay a box +-6.2 with a crane on its roof; a squat engine block with four square drives. Chamfered,
not rounded; her own livery (safety yellow over charcoal, black and yellow on the nose) -- only the crew's accent (paint_accent)
is the campaign's.

    blender --background --factory-startup --python galloway_hull.py -- <out.glb> <out.blend>
"""

import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import kit  # noqa: E402
import shiplib as s  # noqa: E402

s.reset()
box, cyl = s.box, s.cyl

PAINT = dict(surface="painted_metal", surface_on_thing=1)
yellow = s.mat("livery_yellow", (0.82, 0.6, 0.1), 0.55, 0.3, surface_scale=2.4, surface_wear=0.35, **PAINT)
charcoal = s.mat("livery_charcoal", (0.16, 0.17, 0.18), 0.55, 0.4, surface_scale=2.0, surface_wear=0.3, **PAINT)
black = s.mat("livery_black", (0.05, 0.05, 0.05), 0.6, 0.3, surface_scale=1.5, surface_wear=0.3, **PAINT)
accent = s.mat("paint_accent", (0.92, 0.52, 0.14), 0.5, 0.4, surface_scale=1.2, surface_wear=0.25, **PAINT)
frame = s.mat("frame_dark", (0.12, 0.12, 0.13), 0.5, 0.7, surface="hull_dark", surface_scale=2.0, surface_on_thing=1, surface_keep=0.4)
steel = s.mat("bare_steel", (0.5, 0.51, 0.52), 0.4, 0.85, surface="cut_metal", surface_scale=1.2, surface_on_thing=1, surface_keep=0.4)
nozzle = s.mat("nozzle_metal", (0.24, 0.24, 0.25), 0.4, 1.0, surface="hull_scorched", surface_scale=1.5, surface_on_thing=1, surface_keep=0.5)
lettering = s.mat("lettering", (0.06, 0.06, 0.06), 0.6, 0.1)
glass_lit = s.mat("glass_lit", (0.66, 0.6, 0.48), 0.2, 0.0, glow=(0.66, 0.6, 0.48), glow_strength=0.55)
glass = s.mat("window_glass", (0.16, 0.2, 0.22), 0.08, 0.0, glass=0.35)
red = s.mat("lamp_red", (1.0, 0.12, 0.08), 0.4, 0.0, glow=(1.0, 0.12, 0.08), glow_strength=4.0)
green = s.mat("lamp_green", (0.1, 1.0, 0.2), 0.4, 0.0, glow=(0.1, 1.0, 0.2), glow_strength=4.0)
strobe = s.mat("lamp_white", (1.0, 1.0, 0.95), 0.4, 0.0, glow=(1.0, 1.0, 0.95), glow_strength=4.0)
amber = s.mat("lamp_amber", (1.0, 0.55, 0.15), 0.4, 0.0, glow=(1.0, 0.55, 0.15), glow_strength=2.0)
flood = s.mat("lamp_flood", (1.0, 0.9, 0.7), 0.3, 0.0, glow=(1.0, 0.9, 0.7), glow_strength=5.0)
engine_glow = s.mat("engine_glow", (1.0, 0.62, 0.3), 0.4, 0.0)
hazard_y = s.mat("hazard_yellow", (0.78, 0.58, 0.1), 0.65, 0.2)
hazard_k = s.mat("hazard_black", (0.04, 0.04, 0.04), 0.7, 0.2)
pal = dict(secondary=charcoal, nozzle=nozzle, dark=frame, engine_glow=engine_glow, hazard_y=hazard_y, hazard_k=hazard_k)

O = kit.outline
F = kit.DECK
STERN = 26.5

# --- The body: a blunt nose over the hold, flat sides, the belly chamfered ------------------------------------------------------
NOSE = O(2.8, -0.45, 2.1, 0.35, 0.35)
HOLD = O(3.9, -1.0, 3.35, 0.55, 0.5)
BODY = O(4.1, -1.0, 3.4, 0.55, 0.5)
body = kit.shell("body", [(-29.0, NOSE), (-28.0, HOLD), (-19.5, HOLD), (-19.0, BODY), (3.4, BODY)], yellow)
HATCH_FROM, HATCH_TO = -9.6, -8.2
cutters = [kit.bay_shaft_cutter()] + kit.hatch_cutters(-4.1, HATCH_FROM, HATCH_TO)
for sg in (-1.0, 1.0):
    cutters.append(((sg * 4.1 - 0.4, 1.3, -16.6), (sg * 4.1 + 0.4, 1.8, -15.0)))
cutters.append(((3.7, 1.15, -2.4), (4.5, 1.75, 1.6)))
# (And its roof under the bridge block, where deck 1 stands.)
cutters += [((-3.25, 2.97, -22.45), (3.25, 3.45, -13.25)), ((-4.05, 2.97, -12.85), (4.05, 3.45, -3.8))]
# (And the pressure doors' way through the caps where the body, the bay and the engine block meet, inside the bulkheads.)
FORE_DOOR = ((-0.75, -0.05, 3.15), (0.75, 2.3, 3.6))
AFT_DOOR = ((-0.75, -0.05, 19.4), (0.75, 2.3, 19.85))
cutters.append(FORE_DOOR)
kit.cut(body, cutters)
kit.smooth(body, 25.0)
# The charcoal under her waterline, all along; the nose's chevrons, black and yellow, on its face.
for sg in (-1.0, 1.0):
    for (half, z0, z1) in ((3.9, -28.0, -19.5), (4.1, -19.0, 3.3)):
        x = sg * half
        a, c = sorted((x, x + sg * 0.025))
        if sg < 0 and z0 < HATCH_FROM < z1:
            box("waterline", (a, -0.5, z0), (c, 0.55, HATCH_FROM - 0.6), charcoal)
            box("waterline", (a, -0.5, HATCH_TO + 0.6), (c, 0.55, z1), charcoal)
        else:
            box("waterline", (a, -0.5, z0), (c, 0.55, z1), charcoal)
        box("rub_strake", (a - sg * 0.04 if sg < 0 else a, 0.55, z0), (c if sg < 0 else c + 0.04, 0.68, z1), frame)
for i in range(7):
    x0 = -2.45 + i * 0.7
    s.plate("chevron", [(x0, 0.9, -29.02), (x0 + 0.35, 0.9, -29.02), (x0 + 0.7, 1.6, -29.02), (x0 + 0.35, 1.6, -29.02)], 0.01,
            black if i % 2 == 0 else hazard_y)
box("nose_bumper", (-2.9, -0.2, -29.25), (2.9, 0.4, -28.85), frame, bevel=0.06)

# --- The bridge block: on her back over ops and the crew deck, a wide window ahead under a visor, narrower ahead -------------------------
BRIDGE = O(3.3, 2.9, 6.4, 0.45, 0.04)
CREW = O(4.1, 2.9, 6.4, 0.45, 0.04)
block = kit.shell("bridge_block", [(-22.5, BRIDGE), (-13.2, BRIDGE), (-12.9, CREW), (-3.75, CREW)], yellow)
kit.cut(block, [((-2.3, F + 0.9, -22.8), (2.3, F + 2.2, -21.9)),
                ((-3.7, F + 0.9, -21.6), (-2.9, F + 2.2, -16.6)), ((2.9, F + 0.9, -21.6), (3.7, F + 2.2, -16.6)),
                ((-4.5, F + 1.3, -8.6), (-3.7, F + 1.8, -7.4)), ((3.7, F + 1.1, -12.4), (4.5, F + 1.8, -10.6))])
kit.smooth(block, 25.0)
# A charcoal band round its window line, the crew's colour along its sides, floodlights on its roof, a mast and the dish.
for sg in (-1.0, 1.0):
    for (half, z0, z1) in ((3.3, -22.3, -13.2), (4.1, -12.9, -3.75)):
        a, c = sorted((sg * half, sg * (half + 0.025)))
        box("bridge_band", (a, F + 2.35, z0), (c, F + 2.55, z1), charcoal)
        box("crew_band", (a, F + 0.45, z0 + 0.3), (c, F + 0.6, z1 - 0.3), accent)
    box("flood_mount", (sg * 2.6 - 0.12, 6.4, -21.9), (sg * 2.6 + 0.12, 6.6, -21.6), frame)
    s.turned_box("flood_head", (sg * 2.6, 6.72, -21.8), (0.5, 0.26, 0.2), 0.0, frame, bevel=0.02, pitch=-20.0)
    s.turned_box("fx_flood_lens", (sg * 2.6, 6.69, -21.91), (0.42, 0.18, 0.02), 0.0, flood, pitch=-20.0)
# The front window's glass, and a visor out over it.
box("stage_fx_glass", (-2.3, F + 0.92, -22.49), (2.3, F + 2.18, -22.47), glass_lit)
box("fx_window_glass", (-2.3, F + 0.92, -22.51), (2.3, F + 2.18, -22.5), glass)
s.plate("visor", [(-2.75, F + 2.45, -22.5), (2.75, F + 2.45, -22.5), (2.75, F + 2.3, -23.25), (-2.75, F + 2.3, -23.25)], 0.06, charcoal)
for sg in (-1.0, 1.0):
    box("stage_fx_glass", (sg * 3.27 - 0.01, F + 0.92, -21.55), (sg * 3.27 + 0.01, F + 2.18, -16.65), glass_lit)
    box("fx_window_glass", (sg * 3.29 - 0.006, F + 0.92, -21.55), (sg * 3.29 + 0.006, F + 2.18, -16.65), glass)
    box("stage_fx_glass", (sg * 4.07 - 0.01, 1.32, -16.55), (sg * 4.07 + 0.01, 1.78, -15.05), glass_lit)
box("stage_fx_glass", (4.06, 1.17, -2.35), (4.08, 1.73, 1.55), glass_lit)
box("stage_fx_glass", (-4.08, F + 1.32, -8.55), (-4.06, F + 1.78, -7.45), glass_lit)
box("stage_fx_glass", (4.06, F + 1.12, -12.35), (4.08, F + 1.78, -10.65), glass_lit)
for x in (-0.8, 0.8):
    box("window_mullion", (x - 0.05, F + 0.9, -22.56), (x + 0.05, F + 2.2, -22.45), frame)
cyl("mast", (0.0, 7.4, -9.0), 0.08, 2.0, "y", frame, segments=10)
box("mast_yard", (-0.9, 8.1, -9.05), (0.9, 8.16, -8.95), frame)
s.box("sensors1_dish_mount", (-0.2, 6.4, -6.0), (0.2, 6.9, -5.6), frame)
s.cyl("sensors1_dish", (0.0, 7.2, -5.8), 1.0, 0.14, "y", charcoal, segments=24, radius2=0.8)
s.cyl("sensors1_dish_horn", (0.0, 7.5, -5.8), 0.05, 0.6, "y", frame, segments=8)
s.box("sensors3_array", (-1.4, 6.4, -12.0), (1.4, 6.95, -11.2), charcoal, bevel=0.05)
for k in range(5):
    s.box("sensors3_array_fin", (-1.3 + k * 0.6, 6.95, -11.9), (-1.26 + k * 0.6, 7.5, -11.3), frame)

# --- The bay: a box, its roof a working deck with the crane on it --------------------------------------------------------------
BAY = O(6.2, -0.95, 6.3, 0.8, 0.5)
bay = kit.shell("bay", [(3.3, BAY), (19.7, BAY)], yellow)
kit.cut(bay, [kit.bay_shaft_cutter(), FORE_DOOR, AFT_DOOR])
kit.smooth(bay, 25.0)
for sg in (-1.0, 1.0):
    a, c = sorted((sg * 6.2, sg * 6.225))
    box("waterline", (a, -0.5, 3.0), (c, 0.55, 20.0), charcoal)
    box("bay_band", (a, 3.6, 3.4), (c, 3.75, 19.6), accent)
    for z in (3.4, 9.0, 14.5, 19.6):
        box("bay_rib", (a - 0.05 if sg < 0 else a, -0.3, z - 0.15), (c if sg < 0 else c + 0.05, 5.6, z + 0.15), charcoal)
# The crane: a turret on the bay's roof aft, its boom laid forward along the roof in its rest, the hook stowed.
cyl("crane_turret", (2.6, 6.6, 16.6), 1.0, 0.6, "y", charcoal, segments=20)
box("crane_cab", (2.0, 6.9, 15.9), (3.3, 7.9, 17.2), yellow, bevel=0.06)
box("crane_cab_glass", (1.98, 7.3, 16.0), (2.0, 7.8, 17.0), glass)
s.turned_box("crane_boom", (2.6, 7.55, 11.6), (0.5, 0.55, 9.6), 0.0, yellow, bevel=0.04, pitch=-3.0)
for z in (8.0, 10.0, 12.0, 14.0):
    s.turned_box("crane_boom_band", (2.6, 7.55 + (11.6 - z) * math.tan(math.radians(3.0)), z), (0.54, 0.6, 0.12), 0.0, black, pitch=-3.0)
box("crane_rest", (2.35, 6.3, 6.6), (2.85, 7.2, 7.0), charcoal)
cyl("crane_hook_cable", (2.6, 6.95, 7.1), 0.03, 0.5, "y", steel, segments=8)
box("crane_hook", (2.48, 6.55, 7.0), (2.72, 6.7, 7.2), frame)
# Roof edge kerbs, and a walkway down the middle.
for sg in (-1.0, 1.0):
    a, c = sorted((sg * 5.4, sg * 5.5))
    box("roof_kerb", (a, 6.3, 3.4), (c, 6.45, 19.6), black)
box("roof_walk", (-1.0, 6.3, 4.0), (0.6, 6.33, 19.0), charcoal)

# --- The engine block: squat, four square drives in its stern, exhaust stacks either side ------------------------------------------
ENG = O(4.1, -1.0, 3.4, 0.55, 0.5)
ENG_AFT = O(3.9, -0.85, 3.2, 0.5, 0.45)
eng = kit.shell("engine_block", [(19.6, ENG), (25.6, ENG), (STERN, ENG_AFT)], yellow)
kit.cut(eng, [AFT_DOOR])
kit.smooth(eng, 25.0)
for sg in (-1.0, 1.0):
    a, c = sorted((sg * 4.1, sg * 4.125))
    box("waterline", (a, -0.5, 19.8), (c, 0.55, 25.6), charcoal)
    box("intake", (a - (0.0 if sg > 0 else 0.06), 1.0, 21.0), (c + (0.06 if sg > 0 else 0.0), 2.4, 24.0), frame, bevel=0.03)
    for k in range(6):
        z = 21.15 + k * 0.48
        box("intake_slat", (a - (0.0 if sg > 0 else 0.08), 1.1, z), (c + (0.08 if sg > 0 else 0.0), 2.3, z + 0.12), charcoal)
    # Exhaust stacks.
    box("stack_foot", (sg * 3.0 - 0.45, 3.3, 22.6), (sg * 3.0 + 0.45, 3.6, 23.6), charcoal, bevel=0.03)
    box("stack", (sg * 3.0 - 0.3, 3.4, 22.75), (sg * 3.0 + 0.3, 5.2, 23.45), charcoal, bevel=0.03)
    box("stack_cap", (sg * 3.0 - 0.34, 5.2, 22.7), (sg * 3.0 + 0.34, 5.3, 23.5), black)
box("thrust_plate", (-3.6, -0.6, STERN - 0.02), (3.6, 3.0, STERN + 0.12), frame, bevel=0.05)
for i, (x, y) in enumerate(((-1.7, 0.4), (1.7, 0.4), (-1.7, 2.1), (1.7, 2.1))):
    box("drive_housing", (x - 0.85, y - 0.75, STERN + 0.1), (x + 0.85, y + 0.75, STERN + 0.55), charcoal, bevel=0.05)
    s.bell("bell", (x, y, STERN + 0.55), 0.9, 0.62, 0.78, nozzle, frame, "fx_engine_glow_%d" % i, engine_glow, segments=8)
    s.cyl("drive4_burner_ring", (x, y, STERN + 1.5), 0.86, 0.14, "z", frame, segments=8)
# Boosters strapped either side (2 up): long boxes with a bell each.
for i, sg in enumerate((-1.0, 1.0)):
    x = sg * 4.75
    s.box("drive2_booster", (x - 0.55, 0.2, 18.4), (x + 0.55, 1.4, 25.9), charcoal, bevel=0.08)
    s.box("drive2_booster_band", (x - 0.57, 0.18, 19.2), (x + 0.57, 1.42, 19.5), hazard_y)
    s.box("drive2_booster_strut", (sg * 4.1 - (0.0 if sg > 0 else 0.1), 0.6, 20.5), (sg * 4.2 + (0.1 if sg > 0 else 0.0), 1.0, 24.0), frame)
    s.cyl("drive2_booster_bell", (x, 0.8, 26.3), 0.45, 0.8, "z", nozzle, segments=16, cap=False, radius2=0.55, wall=0.04)

# --- Underneath: hazard round the bay's floor doors, the lift jets -------------------------------------------------------------
kit.hazard_border(pal, y=-0.985)
kit.lift_jets([(-2.0, -24.5), (2.0, -24.5), (-2.4, 23.2), (2.4, 23.2)], pal)

# --- Lights: red to port, green to starboard, white at the tail; amber over the hatch; the crew's colour round it -------------------
s.box("fx_nav_port", (-6.42, 5.4, 3.6), (-6.22, 5.6, 3.8), red)
s.box("fx_nav_starboard", (6.22, 5.4, 3.6), (6.42, 5.6, 3.8), green)
s.box("fx_nav_tail", (-0.1, 6.45, 19.6), (0.1, 6.65, 19.8), strobe)
s.box("door_lamp_hood", (-4.32, 2.45, HATCH_FROM - 0.1), (-4.1, 2.6, HATCH_TO + 0.1), frame)
s.box("fx_door_lamp", (-4.3, 2.42, HATCH_FROM + 0.1), (-4.12, 2.45, HATCH_TO - 0.1), amber)
box("crew_band", (-4.13, 2.35, HATCH_FROM - 0.6), (-4.1, 2.42, HATCH_TO + 0.6), accent)
for z in (HATCH_FROM - 0.45, HATCH_TO + 0.3):
    for i in range(4):
        y0 = 0.05 + i * 0.55
        box("hatch_hazard", (-4.13, y0, z), (-4.1, y0 + 0.28, z + 0.15), hazard_y)
        box("hatch_hazard", (-4.13, y0 + 0.28, z), (-4.1, y0 + 0.55, z + 0.15), hazard_k)

# --- Her name, painted big along the bay's sides; her registry on the bridge block ----------------------------------------------------
for sg in (-1.0, 1.0):
    yaw = -90.0 if sg < 0 else 90.0
    s.text("name", "GALLOWAY STAR", (sg * 6.23, 4.1, 11.5), yaw, 0.85, lettering, depth=0.004)
    s.text("registry", "MV  TT-6041", (sg * 4.13, F + 1.3, -6.5 if sg > 0 else -11.0), yaw, 0.3, lettering, depth=0.004)

glb, blend = s.args()[0], s.args()[1]
tris = s.finish(glb, blend)
print("HULL TRIANGLES", tris)
