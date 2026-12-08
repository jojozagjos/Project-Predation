"""CSV Corwin's Lantern -- her outside (a Sable-class survey tender: slender, white, rounded, kept up).

Built round the rooms lantern_interior.py marks (the game builds their walls: a quarter of a metre outside each room, the skin a
quarter outside that): the body +-3.4, its roof at 3.4 and its belly at -1.0; the flight deck drawn in to +-3.1 under a raked
brow; the bay +-5.9 and 6.5 tall; the sensor loft's glass dome over the lab with the lamp she is named for on top; two engine
pods on pylons aft. Her own livery (white, grey, a teal line) -- only the crew's accent (paint_accent) is the campaign's.

    blender --background --factory-startup --python lantern_hull.py -- <out.glb> <out.blend>
"""

import os
import sys

import bpy

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import kit  # noqa: E402
import shiplib as s  # noqa: E402

s.reset()
box, cyl = s.box, s.cyl

WHITE = dict(surface="painted_metal", surface_scale=2.4, surface_on_thing=1, surface_wear=0.18)
white = s.mat("livery_white", (0.84, 0.85, 0.86), 0.45, 0.3, **WHITE)
grey = s.mat("livery_grey", (0.42, 0.45, 0.48), 0.5, 0.4, surface="painted_metal", surface_scale=1.8, surface_on_thing=1, surface_wear=0.2)
teal = s.mat("livery_teal", (0.06, 0.4, 0.44), 0.45, 0.3, surface="painted_metal", surface_scale=1.2, surface_on_thing=1, surface_wear=0.15)
accent = s.mat("paint_accent", (0.92, 0.52, 0.14), 0.5, 0.4, surface="painted_metal", surface_scale=1.2, surface_on_thing=1, surface_wear=0.2)
frame = s.mat("frame_dark", (0.14, 0.15, 0.17), 0.5, 0.7, surface="hull_dark", surface_scale=2.0, surface_on_thing=1, surface_keep=0.4)
nozzle = s.mat("nozzle_metal", (0.24, 0.24, 0.25), 0.4, 1.0, surface="hull_scorched", surface_scale=1.5, surface_on_thing=1, surface_keep=0.5)
lettering = s.mat("lettering", (0.12, 0.2, 0.24), 0.6, 0.1)
glass_lit = s.mat("glass_lit", (0.6, 0.66, 0.7), 0.2, 0.0, glow=(0.6, 0.66, 0.7), glow_strength=0.55)
dome_glass = s.mat("dome_glass", (0.3, 0.42, 0.48), 0.08, 0.0, glass=0.35)
lamp = s.mat("lamp_great", (1.0, 0.96, 0.86), 0.3, 0.0, glow=(1.0, 0.96, 0.86), glow_strength=7.0)
red = s.mat("lamp_red", (1.0, 0.12, 0.08), 0.4, 0.0, glow=(1.0, 0.12, 0.08), glow_strength=4.0)
green = s.mat("lamp_green", (0.1, 1.0, 0.2), 0.4, 0.0, glow=(0.1, 1.0, 0.2), glow_strength=4.0)
strobe = s.mat("lamp_white", (1.0, 1.0, 0.95), 0.4, 0.0, glow=(1.0, 1.0, 0.95), glow_strength=4.0)
amber = s.mat("lamp_amber", (1.0, 0.55, 0.15), 0.4, 0.0, glow=(1.0, 0.55, 0.15), glow_strength=2.0)
engine_glow = s.mat("engine_glow", (0.55, 0.8, 1.0), 0.4, 0.0)
hazard_y = s.mat("hazard_yellow", (0.78, 0.58, 0.1), 0.65, 0.2)
hazard_k = s.mat("hazard_black", (0.04, 0.04, 0.04), 0.7, 0.2)
pal = dict(secondary=grey, nozzle=nozzle, dark=frame, engine_glow=engine_glow, hazard_y=hazard_y, hazard_k=hazard_k)

R = kit.rounded
BODY = R(3.4, -1.0, 3.7, 1.4, 0.5)
FLIGHT = R(2.9, -1.0, 3.5, 1.3, 0.5)
BROW = R(2.75, -0.65, 2.75, 1.0, 0.35)
SHOULDER = R(4.9, -1.0, 5.4, 1.7, 0.5)
BAY = R(6.2, -0.95, 6.9, 2.0, 0.5)
AFT = R(4.4, -1.0, 4.8, 1.6, 0.5)
FRONT = -28.05
STERN = 25.5
sh = kit.shell("shell", [(FRONT, BROW), (-26.4, FLIGHT), (-21.6, BODY), (0.0, BODY), (1.8, SHOULDER), (3.3, BAY), (19.9, BAY),
                         (21.6, AFT), (STERN, BODY)], white)

HATCH_FROM, HATCH_TO = -11.6, -10.2
cutters = [kit.bay_shaft_cutter()] + kit.hatch_cutters(-3.4, HATCH_FROM, HATCH_TO)
# The windows (lantern_interior.py's), through the skin.
WINDOWS_X = [(-21.2, -17.8, 1.15, 1.85), (0.6, 2.6, 1.15, 1.85)]
CABIN_PORTS = [(-7.25, -6.65), (-3.25, -2.65)]
for sg in (-1.0, 1.0):
    cutters.append(((sg * 2.8 - 0.6, 1.05, -26.9), (sg * 2.8 + 0.6, 2.25, -23.3)))
    cutters.append(((sg * 3.4 - 0.4, 1.15, -21.2), (sg * 3.4 + 0.4, 1.85, -17.8)))
    for z0, z1 in CABIN_PORTS:
        cutters.append(((sg * 3.4 - 0.4, 1.25, z0), (sg * 3.4 + 0.4, 1.85, z1)))
cutters.append(((3.0, 1.15, 0.6), (3.8, 1.85, 2.6)))
cutters.append(((-1.9, 0.95, -28.4), (1.9, 2.35, -27.6)))
# (And its roof under the dome, where the loft stands on the deck over the lab.)
cutters.append(((-2.05, 2.97, -21.2), (2.05, 3.95, -14.2)))
kit.cut(sh, cutters)
kit.smooth(sh)
# The prow under the front window: drawn forward to a point, the sensor lance out of its tip.
prow = kit.shell("prow", [(-27.9, R(2.6, -0.62, 0.85, 0.4, 0.35)), (-29.4, R(1.5, -0.45, 0.62, 0.3, 0.25)), (-30.6, R(0.35, -0.12, 0.2, 0.1, 0.1))],
                 white, thickness=0.04)
kit.smooth(prow)
box("prow_band", (-2.62, 0.62, -28.0), (2.62, 0.74, -27.85), teal)

# --- The sensor loft's dome over the lab, glass where its windows are, and the lamp on top ---------------------------------
DOME = R(2.2, 2.6, 6.8, 1.5, 0.2)
DOME_END = R(1.0, 2.6, 5.0, 0.8, 0.15)
dome = kit.shell("dome", [(-21.4, DOME_END), (-20.15, DOME), (-15.3, DOME), (-14.0, DOME_END)], white)
kit.cut(dome, [((-1.3, 3.45, -21.0), (1.3, 5.1, -19.6)), ((-2.6, 3.45, -19.3), (-1.6, 5.1, -16.9)), ((1.6, 3.45, -19.3), (2.6, 5.1, -16.9)),
               # (and its floor, where it stands on the roof)
               ((-2.1, 2.5, -21.3), (2.1, 3.3, -14.1))])
kit.smooth(dome)
for lo, hi in (((-1.3, 3.45, -20.12), (1.3, 5.1, -20.1)), ((-2.16, 3.45, -19.3), (-2.14, 5.1, -16.9)), ((2.14, 3.45, -19.3), (2.16, 5.1, -16.9))):
    box("stage_fx_glass", lo, hi, glass_lit)
    box("fx_dome_glass", (lo[0] - 0.004, lo[1], lo[2] - 0.004), (hi[0] + 0.004, hi[1], hi[2] + 0.004), dome_glass)
cyl("lamp_mast", (0.0, 7.05, -17.7), 0.12, 0.6, "y", frame, segments=12)
cyl("lamp_housing", (0.0, 7.5, -17.7), 0.75, 0.3, "y", grey, segments=28, radius2=0.6)
cyl("fx_lamp_lens", (0.0, 7.67, -17.7), 0.62, 0.06, "y", lamp, segments=28)
cyl("lamp_ring", (0.0, 7.7, -17.7), 0.7, 0.06, "y", teal, segments=28, cap=False, wall=0.05)

# --- Her lines: a teal line along her length, the grey belly, the crew's colour round the hatch --------------------------------
for sg in (-1.0, 1.0):
    x = sg * 3.4
    a, c = sorted((x, x + sg * 0.025))
    if sg < 0:
        box("teal_line", (a, 0.45, -26.0), (c, 0.6, HATCH_FROM - 0.4), teal)
        box("teal_line", (a, 0.45, HATCH_TO + 0.4), (c, 0.6, 1.4), teal)
    else:
        box("teal_line", (a, 0.45, -26.0), (c, 0.6, 1.4), teal)
    xb = sg * 6.2
    a, c = sorted((xb, xb + sg * 0.025))
    box("teal_line", (a, 0.45, 3.4), (c, 0.6, 19.8), teal)
    box("belly_grey", (a, -0.55, 3.4), (c, 0.2, 19.8), grey)
    a, c = sorted((x, x + sg * 0.02))
    box("belly_grey", (a, -0.6, -24.5), (c, 0.2, 1.4), grey)
    box("belly_grey", (a, -0.6, 21.2), (c, 0.2, STERN - 0.1), grey)
box("crew_band", (-3.43, 2.35, HATCH_FROM - 0.25), (-3.4, 2.5, HATCH_TO + 0.25), accent)
box("crew_band", (-6.23, 4.5, 4.0), (-6.2, 4.65, 19.0), accent)
box("crew_band", (6.2, 4.5, 4.0), (6.23, 4.65, 19.0), accent)

# --- The bow: a raked brow over the front window, its frame; a sensor lance out ahead of the chin --------------------------------
for x in (-0.65, 0.65):
    box("window_mullion", (x - 0.05, 0.95, -28.1), (x + 0.05, 2.35, -27.95), frame)
box("stage_fx_glass", (-1.9, 0.95, -27.86), (1.9, 2.35, -27.84), glass_lit)
cyl("lance", (0.0, 0.05, -32.4), 0.06, 3.8, "z", frame, segments=10)
cyl("lance_ring", (0.0, 0.05, -32.0), 0.11, 0.12, "z", teal, segments=12)
cyl("fx_lance_tip", (0.0, 0.05, -34.35), 0.05, 0.1, "z", strobe, segments=10)
for sg in (-1.0, 1.0):
    box("stage_fx_glass", (sg * 2.82 - 0.01, 1.08, -26.85), (sg * 2.82 + 0.01, 2.22, -23.35), glass_lit)
    box("stage_fx_glass", (sg * 3.37 - 0.01, 1.18, -21.15), (sg * 3.37 + 0.01, 1.82, -17.85), glass_lit)
    for z0, z1 in CABIN_PORTS:
        box("stage_fx_glass", (sg * 3.37 - 0.01, 1.28, z0 + 0.03), (sg * 3.37 + 0.01, 1.82, z1 - 0.03), glass_lit)
box("stage_fx_glass", (3.36, 1.18, 0.63), (3.38, 1.82, 2.57), glass_lit)

# --- Underneath: hazard round the bay's floor doors, the lift jets ---------------------------------------------------------------
kit.hazard_border(pal, y=-0.985)
kit.lift_jets([(-1.6, -24.0), (1.6, -24.0), (-2.0, 22.8), (2.0, 22.8)], pal)

# --- Aft: two engine pods on swept pylons, a small main drive in the stern ---------------------------------------------------------
POD_X, POD_Y = 5.4, 1.6
POD = R(0.85, -0.85, 0.85, 0.5, 0.5)
POD_TAIL = R(0.7, -0.7, 0.7, 0.4, 0.4)
for i, sg in enumerate((-1.0, 1.0)):
    px = sg * POD_X
    pod = kit.shell("engine_pod", [(21.0, R(0.4, -0.4, 0.4, 0.25, 0.25)), (22.2, POD), (27.0, POD), (27.8, POD_TAIL)], white, thickness=0.04)
    pod.data.transform(s.G2B @ s.Matrix.Translation((px, POD_Y, 0.0)) @ s.G2B.inverted())
    kit.smooth(pod)
    a, c = sorted((sg * 3.6, sg * (POD_X - 0.6)))
    s.plate("pylon", [(a, POD_Y - 0.1, 22.6), (c, POD_Y - 0.1, 23.2), (c, POD_Y - 0.1, 25.8), (a, POD_Y - 0.1, 25.4)], 0.2, grey)
    box("pod_band", (px - 0.87, POD_Y - 0.87, 22.4), (px + 0.87, POD_Y + 0.87, 22.65), teal)
    s.bell("pod_bell", (px, POD_Y, 27.8), 1.1, 0.55, 0.72, nozzle, frame, "fx_engine_glow_%d" % (i + 1), engine_glow, segments=24)
    s.cyl("drive2_pod_ring", (px, POD_Y, 25.4), 0.9, 0.3, "z", frame, segments=24)
    s.cyl("drive4_burner_ring", (px, POD_Y, 28.95), 0.78, 0.2, "z", frame, segments=24)
    s.cyl("drive4_burner_bell", (px, POD_Y, 29.4), 0.74, 0.7, "z", nozzle, segments=24, cap=False, radius2=0.95, wall=0.04)
s.box("thrust_plate", (-2.2, 0.1, STERN - 0.04), (2.2, 2.6, STERN + 0.1), frame, bevel=0.05)
s.bell("bell", (0.0, 1.35, STERN + 0.1), 1.3, 0.6, 0.95, nozzle, frame, "fx_engine_glow_0", engine_glow, segments=24)

# --- Sensors: a dish on the bay's roof (1 up), fins along her back (3 up) ---------------------------------------------------------
s.box("sensors1_dish_mount", (-0.2, 6.85, 12.6), (0.2, 7.5, 13.0), frame)
s.cyl("sensors1_dish", (0.0, 7.9, 12.8), 1.2, 0.16, "y", white, segments=24, radius2=0.95)
s.cyl("sensors1_dish_horn", (0.0, 8.25, 12.8), 0.05, 0.7, "y", frame, segments=8)
for sg in (-1.0, 1.0):
    s.plate("sensors3_fin", [(sg * 3.6, 6.4, 15.0), (sg * 3.6, 7.9, 16.4), (sg * 3.6, 7.9, 17.6), (sg * 3.6, 6.4, 18.6)], 0.08, teal)

# --- Lights: red to port, green to starboard, white at the tail; amber over the hatch ---------------------------------------------
s.box("fx_nav_port", (-6.4, 3.0, 3.6), (-6.2, 3.2, 3.8), red)
s.box("fx_nav_starboard", (6.2, 3.0, 3.6), (6.4, 3.2, 3.8), green)
s.box("fx_nav_tail", (-0.1, 6.9, 19.4), (0.1, 7.1, 19.6), strobe)
s.box("door_lamp_hood", (-3.62, 2.45, HATCH_FROM - 0.1), (-3.4, 2.6, HATCH_TO + 0.1), frame)
s.box("fx_door_lamp", (-3.6, 2.42, HATCH_FROM + 0.1), (-3.42, 2.45, HATCH_TO - 0.1), amber)

# --- Her name, painted along the bay's sides; her registry at the bow ----------------------------------------------------------------
for sg in (-1.0, 1.0):
    yaw = -90.0 if sg < 0 else 90.0
    s.text("name", "CORWIN'S LANTERN", (sg * 6.22, 3.3, 11.5), yaw, 0.6, lettering, depth=0.004)
    s.text("registry", "CSV  SB-2207", (sg * 3.42, 1.5, -15.0), yaw, 0.22, lettering, depth=0.004)

glb, blend = s.args()[0], s.args()[1]
tris = s.finish(glb, blend)
print("HULL TRIANGLES", tris)
