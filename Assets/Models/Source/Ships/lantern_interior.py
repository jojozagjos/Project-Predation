"""CSV Corwin's Lantern ("the Lamp") -- a Sable-class survey tender: what is in her rooms, and the markers the game lays them out
from (kit.py). Light, clean and quiet after the Promise: white panels, pale blue-grey decks, cool white light; a survey lab
where the Promise has its ops room, a cabin each for four, and up a ladder from the lab the sensor loft under her lamp.

One deck, narrow and long (+-2.9 inside), bow to stern:
  flight deck   -27.5 .. -22.25  the helm under a wide front window, two seats, a station either side
  survey lab    -22.0 .. -13.25  the chart table (the console), the screens on its forward wall, benches down both sides;
                                 a ladder up to the sensor loft (deck 1, -19.6 .. -15.8)
  entry         -13.0 .. -8.25   the boarding hatch to port, the contract terminal, the loadout locker, the gear locker
  cabins        -8.0 .. -0.25    two either side of a corridor
  wardroom      0.0 .. 3.25      a galley to port, a table to starboard
  bay           3.5 .. 19.5      (the same in every ship)
  engine room   19.75 .. 25.0    the drive's core along the middle

    blender --background --factory-startup --python lantern_interior.py -- <out.glb> <out.blend>
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import kit  # noqa: E402
import shiplib as s  # noqa: E402

s.reset()
box, cyl, socket = s.box, s.cyl, s.socket

# --- Her materials: white and pale grey, a teal line, light fabric -------------------------------------------------------
pal = dict(
    dark=s.mat("trim_dark", (0.16, 0.18, 0.2), 0.5, 0.6, surface="hull_dark", surface_scale=1.5, surface_keep=0.3),
    frame=s.mat("frame_white", (0.72, 0.74, 0.75), 0.45, 0.3, surface="painted_metal", surface_scale=1.2, surface_wear=0.15),
    casing=s.mat("casing_white", (0.78, 0.8, 0.81), 0.4, 0.3, surface="console_casing", surface_scale=1.2, surface_keep=0.25),
    furniture=s.mat("furniture_white", (0.8, 0.81, 0.82), 0.45, 0.2, surface="locker_metal", surface_scale=1.5, surface_wear=0.12),
    top=s.mat("top_grey", (0.55, 0.58, 0.6), 0.35, 0.0, surface="worktop", surface_scale=1.0, surface_keep=0.25),
    seat=s.mat("seat_blue", (0.2, 0.27, 0.34), 0.8, 0.0, surface="fabric_cushion", surface_scale=0.6, surface_keep=0.3),
    cushion=s.mat("cushion_grey", (0.42, 0.46, 0.5), 0.9, 0.0, surface="fabric_cushion", surface_scale=0.8, surface_keep=0.3),
    mattress=s.mat("mattress_white", (0.78, 0.79, 0.8), 0.95, 0.0, surface="fabric_cushion", surface_scale=0.8, surface_keep=0.3),
    trim=s.mat("trim_teal", (0.08, 0.42, 0.46), 0.5, 0.2),
    bare=s.mat("bare_steel", (0.62, 0.63, 0.64), 0.35, 0.85, surface="cut_metal", surface_scale=1.0, surface_keep=0.4),
    rail=s.mat("rail_steel", (0.55, 0.57, 0.58), 0.35, 0.85, surface="cut_metal", surface_scale=1.0, surface_keep=0.4),
    accent=s.mat("band_teal", (0.1, 0.5, 0.55), 0.5, 0.2),
    gauge=s.mat("gauge_face", (0.86, 0.86, 0.82), 0.5, 0.0),
    glow_a=s.mat("glow_teal", (0.2, 0.9, 0.85), 0.4, 0.0, glow=(0.2, 0.9, 0.85), glow_strength=2.0),
    glow_b=s.mat("glow_white", (0.9, 0.95, 1.0), 0.4, 0.0, glow=(0.9, 0.95, 1.0), glow_strength=1.8),
)
glass_cab = s.mat("cabinet_glass", (0.55, 0.7, 0.75), 0.1, 0.0, glass=0.25)
glow_cab = s.mat("cabinet_light", (0.75, 0.9, 1.0), 0.4, 0.0, glow=(0.75, 0.9, 1.0), glow_strength=1.2)
glow_core = s.mat("drive_core", (0.4, 0.75, 1.0), 0.4, 0.0, glow=(0.4, 0.75, 1.0), glow_strength=2.2)
blankets = [s.mat("blanket_%d" % i, c, 0.95, 0.0, surface="fabric_cushion", surface_scale=0.6, surface_keep=0.35)
            for i, c in enumerate(((0.18, 0.32, 0.36), (0.42, 0.44, 0.47), (0.22, 0.26, 0.38), (0.36, 0.34, 0.3)))]
TOP = kit.TOP
H = 2.9

# =========================================================================================================================
# The rooms (the game builds their walls, floors and ceilings)
# =========================================================================================================================
kit.room("flight", -2.3, 2.3, -27.5, -22.25)
kit.room("lab", -H, H, -22.0, -13.25)
kit.room("loft", -1.6, 1.6, -19.6, -15.8, floor=kit.DECK, height=2.4)
kit.room("entry", -H, H, -13.0, -8.25)
kit.room("corridor", -0.8, 0.8, -8.0, -0.25)
CABINS = [(-H, -1.05, -8.0, -4.25), (-H, -1.05, -4.0, -0.25), (1.05, H, -8.0, -4.25), (1.05, H, -4.0, -0.25)]
for i, (x0, x1, z0, z1) in enumerate(CABINS):
    kit.room("cabin_%d" % i, x0, x1, z0, z1)
kit.room("wardroom", -H, H, 0.0, 3.25)
kit.bay_markers()
kit.room("engines", -H, H, 19.75, 25.0)

kit.door("flight", -0.7, 0.7, -22.25, -22.0)
kit.door("lab", -0.7, 0.7, -13.25, -13.0)
kit.door("entry", -0.7, 0.7, -8.25, -8.0)
for i, (x0, x1, z0, z1) in enumerate(CABINS):
    side = (-1.05, -0.8) if x0 < 0 else (0.8, 1.05)
    kit.door("cabin_%d" % i, side[0], side[1], z0 + 1.1, z0 + 1.9)
kit.door("wardroom", -0.7, 0.7, -0.25, 0.0)
HATCH_FROM, HATCH_TO = -11.6, -10.2
kit.door("hatch", -H - 0.25, -H, HATCH_FROM, HATCH_TO)

WINDOWS = dict(
    front=((-1.9, 1.9, -27.75, -27.5, 0.95, 2.35), "z"),
    flight_p=((-2.55, -2.3, -26.9, -23.3, 1.05, 2.25), "x"),
    flight_s=((2.3, 2.55, -26.9, -23.3, 1.05, 2.25), "x"),
    lab_p=((-H - 0.25, -H, -21.2, -17.8, 1.15, 1.85), "x"),
    lab_s=((H, H + 0.25, -21.2, -17.8, 1.15, 1.85), "x"),
    loft_f=((-1.3, 1.3, -19.85, -19.6, 3.45, 5.1), "z"),
    loft_p=((-1.85, -1.6, -19.3, -16.9, 3.45, 5.1), "x"),
    loft_s=((1.6, 1.85, -19.3, -16.9, 3.45, 5.1), "x"),
    ward_s=((H, H + 0.25, 0.6, 2.6, 1.15, 1.85), "x"),
)
for i, (x0, x1, z0, z1) in enumerate(CABINS):
    WINDOWS["cabin_%d" % i] = (((x0 - 0.25, x0) if x0 < 0 else (x1, x1 + 0.25)) + (z0 + 0.75, z0 + 1.35, 1.25, 1.85), "x")
for name, ((x0, x1, z0, z1, y0, y1), axis) in WINDOWS.items():
    kit.window(name, x0, x1, z0, z1, y0, y1)
    # Lined from the wall out to the hull's skin (lantern_hull.py: a quarter of a metre outside the walls).
    if axis == "x":
        outer = x0 if x0 < 0 else x1
        kit.window_lining(outer, outer + (-0.27 if x0 < 0 else 0.27), z0, z1, y0, y1, pal)
    else:
        outer = z0 if z0 < -10 else z1
        kit.window_lining_z(outer, outer - 0.27, x0, x1, y0, y1, pal)

kit.legs([(-2.3, -18.5), (2.3, -18.5), (-5.0, 15.4), (5.0, 15.4)])

# =========================================================================================================================
# The flight deck
# =========================================================================================================================
kit.helm(1.8, -27.45, -26.75, pal)
for x in (-0.85, 0.85):
    kit.seat((x, -26.0), 0.0, pal, tall=True)
# Low stations along either side under the side windows: sensors to port, the engineer's to starboard; a strip of teal down
# the edge of each.
for sg in (-1.0, 1.0):
    x0, x1 = sorted((sg * 2.3, sg * 1.85))
    box("station", (x0, 0.0, -25.6), (x1, 0.82, -23.4), pal["casing"], bevel=0.02)
    edge = x0 if sg > 0 else x1
    box("station_edge", (edge - 0.01, 0.78, -25.6), (edge + 0.01, 0.84, -23.4), pal["trim"])
    for k in range(6):
        z = -25.4 + k * 0.33
        box("station_key", (x0 + 0.08, 0.82, z), (x1 - 0.08, 0.835, z + 0.2), pal["glow_a"] if k % 3 == 0 else pal["dark"])
    kit.solid((x0, 0.0, -25.6), (x1, 0.84, -23.4))
socket("anchor_cockpit", (0.0, 0.0, -24.6))
socket("lamp_ceiling_0", (0.0, TOP - 0.04, -24.6))

# =========================================================================================================================
# The survey lab
# =========================================================================================================================
for i, x in enumerate((-1.3, 1.3)):
    socket("briefing_screen_%d" % i, (x, 1.6, -21.95))
# The chart table in the middle (the console: its screen on top), a white pedestal and a lit teal rim.
NAV_Z = -18.7
box("chart_base", (-0.55, 0.0, NAV_Z - 0.3), (0.55, 0.1, NAV_Z + 0.3), pal["dark"], bevel=0.02)
box("chart_pedestal", (-0.35, 0.1, NAV_Z - 0.2), (0.35, 0.86, NAV_Z + 0.2), pal["casing"], bevel=0.03)
box("chart_top", (-0.7, 0.86, NAV_Z - 0.42), (0.7, 1.02, NAV_Z + 0.42), pal["casing"], bevel=0.03)
box("chart_rim", (-0.72, 0.96, NAV_Z - 0.44), (0.72, 0.98, NAV_Z + 0.44), pal["glow_a"])
kit.solid((-0.7, 0.0, NAV_Z - 0.42), (0.7, 1.02, NAV_Z + 0.42))
socket("console", (0.0, 0.0, NAV_Z), 180.0)
socket("anchor_briefing", (0.0, 0.0, -16.2))
for p in range(8):
    socket("spawn_%d" % p, (-1.5 + (p % 4) * 1.0, 0.1, -15.15 + (p // 4) * 0.8))
# Benches down both sides aft, sample cabinets over them (glass fronts, lit), a scanner to starboard, a glovebox to port.
for sg in (-1.0, 1.0):
    x0, x1 = sorted((sg * H, sg * (H - 0.62)))
    kit.desk(x0, x1, -17.1, -13.55, pal, top=0.9)
    inner = x0 if sg > 0 else x1
    for k in range(3):
        za = -16.95 + k * 1.15
        box("cabinet", (x0, 1.35, za), (x1 - 0.18 if sg < 0 else x1, 2.15, za + 1.05), pal["furniture"], bevel=0.01)
        fx = inner + (0.0 if sg > 0 else -0.18)
        gx0, gx1 = sorted((fx, fx - sg * 0.012))
        box("cabinet_glass", (gx0 + (0.18 if sg > 0 else 0.0), 1.42, za + 0.06), (gx1 + (0.18 if sg > 0 else 0.0), 2.08, za + 0.99), glass_cab)
        box("fx_cabinet_light", (x0 + 0.05, 2.08, za + 0.1), (x1 - 0.05 - (0.18 if sg < 0 else 0.0), 2.1, za + 0.95), glow_cab)
    for k in range(4):
        z = -16.8 + k * 0.85
        cyl("sample_jar", (sg * (H - 0.3), 0.98, z), 0.05, 0.16, "y", glass_cab, segments=12)
        cyl("sample_cap", (sg * (H - 0.3), 1.07, z), 0.052, 0.03, "y", pal["trim"], segments=12)
# The scanner: a ring on a base, lit inside.
cyl("scanner_base", (H - 0.32, 0.98, -14.3), 0.24, 0.12, "y", pal["casing"], segments=20)
cyl("scanner_ring", (H - 0.32, 1.2, -14.3), 0.22, 0.05, "x", pal["casing"], segments=24, cap=False, wall=0.04)
cyl("fx_scanner_glow", (H - 0.32, 1.2, -14.3), 0.17, 0.01, "x", pal["glow_a"], segments=20)
# The glovebox: a sealed case with two ports.
box("glovebox", (-H + 0.05, 0.92, -15.3), (-H + 0.6, 1.4, -14.1), pal["furniture"], bevel=0.02)
box("glovebox_glass", (-H + 0.6, 0.98, -15.2), (-H + 0.612, 1.36, -14.2), glass_cab)
for z in (-14.95, -14.45):
    cyl("glove_port", (-H + 0.615, 1.12, z), 0.08, 0.02, "x", pal["dark"], segments=14)
for i, (x, z) in enumerate(((0.0, -20.2), (-1.6, -15.0), (1.9, -14.4))):
    socket("lamp_ceiling_%d" % (1 + i), (x, TOP - 0.04, z))

# --- The ladder up to the sensor loft, through a hatch in the lab's ceiling (its well), against the loft's aft wall -----------
LADDER_X, LADDER_Z = 1.0, -15.8
kit.well("loft", 0.65, 1.35, -16.45, -15.8, 1)
kit.ladder("loft", (LADDER_X, 0.0, LADDER_Z), 180.0, height=kit.DECK, width=0.5)
kit.ladder_rails(LADDER_X, LADDER_Z, 180.0, 0.0, kit.DECK, pal)
# Its stiles held up from the lab's floor to the hatch's rim on a post either side.
for x in (LADDER_X - 0.32, LADDER_X + 0.32):
    cyl("ladder_post", (x, kit.DECK / 2, LADDER_Z - 0.06), 0.03, kit.DECK, "y", pal["rail"], segments=8)
# The well's rim lined.
for (x0, x1, z0, z1) in ((0.6, 0.65, -16.5, -15.8), (1.35, 1.4, -16.5, -15.8), (0.6, 1.4, -16.5, -16.45)):
    box("well_lining", (x0, TOP, z0), (x1, kit.DECK, z1), pal["dark"])

# =========================================================================================================================
# The sensor loft (deck 1): under her lamp, windows ahead and either side
# =========================================================================================================================
F = kit.DECK
kit.railing([(0.6, -15.85), (0.6, -16.45)], pal, y=F)
kit.railing([(1.4, -15.85), (1.4, -16.45)], pal, y=F)
for x in (-0.6, 0.6):
    kit.seat((x - (0.25 if x > 0 else 0.0), -18.5), 0.0, pal, floor=F)
# The sensor desk against the aft wall, to port of the ladder, its screens lit.
box("sensor_desk", (-1.55, F, -16.35), (0.25, F + 0.8, -15.82), pal["casing"], bevel=0.02)
box("sensor_back", (-1.55, F + 0.8, -15.98), (0.25, F + 1.5, -15.82), pal["casing"], bevel=0.015)
for k, x in enumerate((-1.35, -0.75, -0.15)):
    box("fx_sensor_screen", (x, F + 0.95, -15.985), (x + 0.5, F + 1.35, -15.975), pal["glow_a"] if k != 1 else pal["glow_b"])
kit.solid((-1.55, F, -16.35), (0.25, F + 1.5, -15.82))
socket("lamp_ceiling_4", (0.0, F + 2.36, -17.7))

# =========================================================================================================================
# The entry: the hatch, the terminal, the loadout locker, the gear locker and ammunition
# =========================================================================================================================
kit.hatch_sockets(-H, HATCH_FROM, HATCH_TO)
kit.desk(-2.75, -1.15, -13.0, -12.45, pal)
socket("terminal_screen", (-1.95, 1.62, -12.95), 0.0)
kit.loadout(H - 0.55, H, -12.6, -10.9, pal, "x0")
socket("suit_locker", (H, 0.0, -10.0), 90.0)
socket("locker", (H - 0.46, 0.0, -9.0), -90.0)
socket("ammo_0", (1.2, 0.0, -12.75), 180.0)
socket("ammo_1", (1.95, 0.0, -12.75), 180.0)
# Where to stand at the locker, marked in teal.
for z in (-12.65, -10.85):
    box("loadout_line", (H - 1.55, 0.0, z - 0.03), (H - 0.55, 0.004, z + 0.03), pal["accent"])
socket("lamp_ceiling_5", (0.0, TOP - 0.04, -10.6))

# =========================================================================================================================
# The corridor and the cabins: a bunk along the hull under its porthole, a desk and stool, a locker
# =========================================================================================================================
socket("lamp_ceiling_6", (0.0, TOP - 0.04, -6.0))
socket("lamp_ceiling_7", (0.0, TOP - 0.04, -2.2))
for i, (x0, x1, z0, z1) in enumerate(CABINS):
    sg = -1.0 if x0 < 0 else 1.0
    hull_side = x0 if sg < 0 else x1
    inner = x1 if sg < 0 else x0
    bx0, bx1 = sorted((hull_side, hull_side - sg * 0.9))
    kit.bunk(bx0, bx1, z0, z0 + 2.05, pal, blankets[i % 4], head_z1=False)
    dx0, dx1 = sorted((hull_side, hull_side - sg * 0.55))
    kit.desk(dx0, dx1, z1 - 0.8, z1 - 0.05, pal, top=0.74)
    stool_x = hull_side - sg * 0.85
    cyl("stool_post", (stool_x, 0.24, z1 - 0.42), 0.035, 0.48, "y", pal["dark"], segments=8)
    cyl("stool_seat", (stool_x, 0.5, z1 - 0.42), 0.17, 0.05, "y", pal["cushion"], segments=14)
    kit.solid((stool_x - 0.17, 0.0, z1 - 0.59), (stool_x + 0.17, 0.53, z1 - 0.25))
    lx0, lx1 = sorted((inner, inner + sg * 0.6))
    kit.wall_locker(lx0, lx1, z1 - 0.6, z1, pal, top=2.05, face="z0")
    socket("lamp_wall_%d" % i, (hull_side - sg * 0.5, TOP - 0.14, z0 + 1.5))

# =========================================================================================================================
# The wardroom: the galley to port, a table and bench to starboard under the window
# =========================================================================================================================
box("counter", (-H, 0.0, 0.15), (-H + 0.6, 0.88, 2.2), pal["furniture"], bevel=0.015)
box("counter_top", (-H, 0.88, 0.13), (-H + 0.64, 0.92, 2.22), pal["top"], bevel=0.01)
box("sink", (-H + 0.12, 0.8, 0.45), (-H + 0.5, 0.925, 0.95), pal["bare"], bevel=0.01)
box("hotplate", (-H + 0.08, 0.92, 1.4), (-H + 0.55, 0.94, 2.0), pal["dark"])
for z in (1.55, 1.85):
    cyl("hotplate_ring", (-H + 0.3, 0.945, z), 0.1, 0.005, "y", pal["bare"], segments=16)
for za, zb in ((0.15, 1.05), (1.3, 2.2)):
    box("cupboard", (-H, 1.55, za), (-H + 0.38, 2.3, zb), pal["furniture"], bevel=0.015)
kit.solid((-H, 0.0, 0.13), (-H + 0.64, 0.92, 2.22))
box("fridge", (-H, 0.0, 2.3), (-H + 0.62, 1.95, 3.2), pal["furniture"], bevel=0.02)
box("fridge_handle", (-H + 0.62, 0.9, 2.36), (-H + 0.64, 1.5, 2.4), pal["bare"])
kit.solid((-H, 0.0, 2.3), (-H + 0.62, 1.95, 3.2))
kit.table(1.0, 2.0, 0.6, 2.6, pal)
kit.bench(H - 0.55, H, 0.4, 2.8, pal, back="x1")
socket("lamp_ceiling_8", (-1.4, TOP - 0.04, 1.6))
socket("lamp_ceiling_9", (1.4, TOP - 0.04, 1.6))

# =========================================================================================================================
# The bay (its markers are kit's): hose reels and a rack of cases on its walls
# =========================================================================================================================
for sg in (-1.0, 1.0):
    cyl("hose_reel", (sg * 5.25, 1.3, 4.9), 0.35, 0.22, "x", pal["trim"], segments=18)
    cyl("hose_hub", (sg * 5.13, 1.3, 4.9), 0.12, 0.06, "x", pal["dark"], segments=12)
for (x0, x1) in ((-5.4, -4.95), (4.95, 5.4)):
    box("bay_rack", (x0, 0.0, 17.6), (x1, 1.8, 19.4), pal["dark"], bevel=0.01)
    for y in (0.6, 1.2, 1.78):
        box("bay_rack_shelf", (x0, y, 17.6), (x1, y + 0.03, 19.4), pal["bare"])
    kit.solid((x0, 0.0, 17.6), (x1, 1.8, 19.4))
for (x0, x1, z0, z1) in ((-0.06, 0.06, 4.0, 4.6), (-0.06, 0.06, 18.4, 19.0)):
    box("bay_mark", (x0, 0.0, z0), (x1, 0.004, z1), pal["frame"])

# =========================================================================================================================
# The engine room: the drive's core lying along the middle on its cradles, lit through its bands; cabinets either side
# =========================================================================================================================
cyl("core", (0.0, 1.2, 22.6), 0.62, 3.6, "z", pal["casing"], segments=28)
for z in (21.2, 22.6, 24.0):
    cyl("fx_core_band", (0.0, 1.2, z), 0.635, 0.16, "z", glow_core, segments=28)
for z in (21.6, 23.6):
    box("core_cradle", (-0.55, 0.0, z - 0.15), (0.55, 0.75, z + 0.15), pal["dark"], bevel=0.02)
cyl("core_end", (0.0, 1.2, 20.7), 0.45, 0.2, "z", pal["dark"], segments=24)
kit.solid((-0.65, 0.0, 20.6), (0.65, 1.85, 24.4))
for sg in (-1.0, 1.0):
    x0, x1 = sorted((sg * H, sg * (H - 0.6)))
    box("cabinet", (x0, 0.0, 20.3), (x1, 1.9, 24.6), pal["furniture"], bevel=0.02)
    face = x1 if sg < 0 else x0
    for k in range(4):
        z = 20.6 + k * 1.0
        box("fx_cabinet_light", (face - 0.005, 1.5, z), (face + 0.005, 1.56, z + 0.3), pal["glow_a"])
    kit.gauge((face + (0.02 if sg < 0 else -0.02), 1.2, 22.5), 90.0 if sg < 0 else -90.0, pal)
    kit.solid((x0, 0.0, 20.3), (x1, 1.9, 24.6))
socket("anchor_engines", (0.0, 1.3, 31.0))
socket("lamp_ceiling_10", (-1.5, TOP - 0.04, 22.4))
socket("lamp_ceiling_11", (1.5, TOP - 0.04, 22.4))

glb, blend = s.args()[0], s.args()[1]
tris = s.finish(glb, blend)
print("INTERIOR TRIANGLES", tris)
