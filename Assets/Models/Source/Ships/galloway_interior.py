"""MV Galloway Star ("Gally") -- a Tarrant T-60 heavy contractor: what is in her rooms, and the markers the game lays them out
from (kit.py). A working ship after the Lantern: charcoal paint and safety yellow, grating underfoot, pipes along the ceilings,
sodium-warm light; a cargo hold in her nose, and her bridge up a stair on a deck of its own, over the ops room.

Two decks, wide (+-3.6 inside), bow to stern:
  deck 0  hold        -27.5 .. -19.25  racks and crates, a hoist rail overhead
          ops         -19.0 .. -11.25  the planning table (the console), the screens on its forward wall
          entry       -11.0 .. -4.25   the boarding hatch to port, the terminal, the loadout locker, the gear locker;
                                       the stair up to deck 1 along its starboard wall
          mess        -4.0 .. 3.25     the galley to port, a long table to starboard
          bay         3.5 .. 19.5      (the same in every ship)
          engines     19.75 .. 26.0    two drive units, a bench between
  deck 1  bridge      -22.0 .. -13.25  the helm under a wide raked window, seats, stations either side
          landing     -13.0 .. -4.25   the stair's top (starboard)
          bunkroom    -13.0 .. -4.25   four bunks in two stacks, lockers (port)

    blender --background --factory-startup --python galloway_interior.py -- <out.glb> <out.blend>
"""

import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import kit  # noqa: E402
import shiplib as s  # noqa: E402

s.reset()
box, cyl, socket = s.box, s.cyl, s.socket

# --- Her materials: charcoal, safety yellow, bare steel, worn vinyl --------------------------------------------------------
pal = dict(
    dark=s.mat("trim_black", (0.07, 0.075, 0.08), 0.55, 0.6, surface="hull_dark", surface_scale=1.5, surface_keep=0.35),
    frame=s.mat("frame_charcoal", (0.2, 0.21, 0.22), 0.5, 0.5, surface="painted_metal", surface_scale=1.2, surface_wear=0.3),
    casing=s.mat("casing_charcoal", (0.24, 0.25, 0.26), 0.5, 0.4, surface="console_casing", surface_scale=1.2, surface_keep=0.3),
    furniture=s.mat("furniture_olive", (0.3, 0.31, 0.28), 0.55, 0.3, surface="locker_metal", surface_scale=1.5, surface_wear=0.3),
    top=s.mat("top_steel", (0.5, 0.51, 0.52), 0.4, 0.8, surface="cut_metal", surface_scale=1.0, surface_keep=0.35),
    seat=s.mat("seat_vinyl", (0.12, 0.11, 0.1), 0.6, 0.0, surface="fabric_cushion", surface_scale=0.6, surface_keep=0.3),
    cushion=s.mat("cushion_brown", (0.28, 0.2, 0.14), 0.75, 0.0, surface="fabric_cushion", surface_scale=0.8, surface_keep=0.3),
    mattress=s.mat("mattress_grey", (0.5, 0.5, 0.48), 0.95, 0.0, surface="fabric_cushion", surface_scale=0.8, surface_keep=0.3),
    trim=s.mat("trim_yellow", (0.85, 0.62, 0.08), 0.55, 0.2, surface="painted_metal", surface_scale=1.0, surface_wear=0.35),
    bare=s.mat("bare_steel", (0.6, 0.61, 0.62), 0.35, 0.85, surface="cut_metal", surface_scale=1.0, surface_keep=0.4),
    rail=s.mat("rail_yellow", (0.85, 0.62, 0.08), 0.5, 0.3, surface="painted_metal", surface_scale=1.0, surface_wear=0.4),
    accent=s.mat("band_yellow", (0.9, 0.66, 0.1), 0.5, 0.2),
    gauge=s.mat("gauge_face", (0.86, 0.84, 0.76), 0.5, 0.0),
    glow_a=s.mat("glow_amber", (1.0, 0.62, 0.15), 0.4, 0.0, glow=(1.0, 0.62, 0.15), glow_strength=2.0),
    glow_b=s.mat("glow_green", (0.35, 1.0, 0.4), 0.4, 0.0, glow=(0.35, 1.0, 0.4), glow_strength=1.6),
)
pipe_m = s.mat("pipe_copper", (0.5, 0.3, 0.18), 0.45, 0.85, surface="cut_metal", surface_scale=0.8, surface_keep=0.5)
pipe_g = s.mat("pipe_grey", (0.32, 0.33, 0.34), 0.5, 0.6, surface="painted_metal", surface_scale=0.8, surface_wear=0.3)
crate_m = s.mat("crate_green", (0.2, 0.26, 0.18), 0.7, 0.2, surface="painted_metal", surface_scale=1.0, surface_wear=0.45)
crate_o = s.mat("crate_orange", (0.6, 0.28, 0.08), 0.65, 0.2, surface="painted_metal", surface_scale=1.0, surface_wear=0.45)
hazard_y = s.mat("hazard_yellow", (0.78, 0.58, 0.1), 0.65, 0.2)
hazard_k = s.mat("hazard_black", (0.04, 0.04, 0.04), 0.7, 0.2)
glow_drive = s.mat("drive_vent", (1.0, 0.5, 0.18), 0.4, 0.0, glow=(1.0, 0.5, 0.18), glow_strength=2.4)
blankets = [s.mat("blanket_%d" % i, c, 0.95, 0.0, surface="fabric_cushion", surface_scale=0.6, surface_keep=0.35)
            for i, c in enumerate(((0.3, 0.12, 0.08), (0.2, 0.24, 0.16), (0.16, 0.18, 0.22), (0.34, 0.28, 0.16)))]
TOP = kit.TOP
F = kit.DECK
H = 3.6

# =========================================================================================================================
# The rooms (the game builds their walls, floors and ceilings)
# =========================================================================================================================
kit.room("hold", -3.4, 3.4, -27.5, -19.25)
kit.room("ops", -H, H, -19.0, -11.25)
kit.room("entry", -H, H, -11.0, -4.25)
kit.room("mess", -H, H, -4.0, 3.25)
kit.bay_markers()
kit.room("engines", -H, H, 19.75, 26.0)
kit.room("bridge", -2.8, 2.8, -22.0, -13.25, floor=F)
kit.room("landing", 1.3, H, -13.0, -4.25, floor=F)
kit.room("bunkroom", -H, 1.05, -13.0, -4.25, floor=F)

kit.door("hold", -1.0, 1.0, -19.25, -19.0)
kit.door("ops", -0.7, 0.7, -11.25, -11.0)
kit.door("entry", -0.7, 0.7, -4.25, -4.0)
kit.door("bridge", 1.35, 2.75, -13.25, -13.0, floor=F)
kit.door("bunkroom", 1.05, 1.3, -12.6, -11.4, floor=F)
HATCH_FROM, HATCH_TO = -9.6, -8.2
kit.door("hatch", -H - 0.25, -H, HATCH_FROM, HATCH_TO)

# The stair up from the entry to the landing, along the starboard wall, climbing forward; the well over it.
STAIR_X, STAIR_FOOT, STAIR_TOP = 3.0, -5.0, -8.75
kit.stairs("up", (STAIR_X, 0.0, STAIR_FOOT), 180.0, 1.1)
kit.well("stair", 2.4, H, STAIR_TOP, -4.25, 1)

WINDOWS = dict(
    bridge_f=((-2.3, 2.3, -22.25, -22.0, F + 0.9, F + 2.2), "z"),
    bridge_p=((-3.05, -2.8, -21.6, -16.6, F + 0.9, F + 2.2), "x"),
    bridge_s=((2.8, 3.05, -21.6, -16.6, F + 0.9, F + 2.2), "x"),
    ops_p=((-H - 0.25, -H, -16.6, -15.0, 1.3, 1.8), "x"),
    ops_s=((H, H + 0.25, -16.6, -15.0, 1.3, 1.8), "x"),
    mess_s=((H, H + 0.25, -2.4, 1.6, 1.15, 1.75), "x"),
    bunk_p=((-H - 0.25, -H, -8.6, -7.4, F + 1.3, F + 1.8), "x"),
    landing_s=((H, H + 0.25, -12.4, -10.6, F + 1.1, F + 1.8), "x"),
)
for name, ((x0, x1, z0, z1, y0, y1), axis) in WINDOWS.items():
    kit.window(name, x0, x1, z0, z1, y0, y1)
    if axis == "x":
        outer = x0 if x0 < 0 else x1
        kit.window_lining(outer, outer + (-0.27 if x0 < 0 else 0.27), z0, z1, y0, y1, pal)
    else:
        kit.window_lining_z(z0, z0 - 0.27, x0, x1, y0, y1, pal)

kit.legs([(-3.0, -22.0), (3.0, -22.0), (-5.0, 15.4), (5.0, 15.4)])

# Pipes along the ceilings of deck 0, starboard side, and their brackets: her plumbing out where it can be got at.
for (z0, z1) in ((-27.3, -19.4), (-18.8, -11.4), (-10.8, -9.2), (-3.8, 3.0), (20.0, 25.8)):
    kit.pipe_run([(2.95, z0), (2.95, z1)], TOP - 0.12, 0.06, pipe_m, 1.6, pal["dark"])
    kit.pipe_run([(3.25, z0), (3.25, z1)], TOP - 0.14, 0.045, pipe_g)

# =========================================================================================================================
# The hold: racks along both sides, crates lashed down between, a hoist rail overhead
# =========================================================================================================================
for sg in (-1.0, 1.0):
    x0, x1 = sorted((sg * 3.4, sg * 2.6))
    for za, zb in ((-27.3, -24.1), (-23.6, -20.4)):
        for x in (x0 + 0.03, x1 - 0.06):
            for z in (za, zb - 0.06):
                box("rack_post", (x, 0.0, z), (x + 0.06, 2.3, z + 0.06), pal["rail"])
        for y in (0.15, 1.05, 1.95):
            box("rack_shelf", (x0, y, za), (x1, y + 0.05, zb), pal["frame"])
        for k, y in enumerate((0.2, 1.1)):
            for j in range(3):
                zc = za + 0.15 + j * 1.0
                box("rack_crate", (x0 + 0.08, y, zc), (x1 - 0.08, y + 0.6, zc + 0.85), crate_m if (j + k) % 2 else crate_o, bevel=0.02)
        kit.solid((x0, 0.0, za), (x1, 2.3, zb))
# Crates on the floor in the middle, lashed (a strap over each), clear of the doorway.
for (x0, x1, z0, z1, h, m) in ((-1.6, -0.2, -26.6, -25.2, 1.1, crate_m), (0.2, 1.6, -26.6, -25.2, 0.8, crate_o), (-1.6, -0.6, -24.6, -23.6, 0.7, crate_o)):
    box("floor_crate", (x0, 0.0, z0), (x1, h, z1), m, bevel=0.03)
    box("crate_strap", (x0 - 0.01, 0.0, (z0 + z1) / 2 - 0.04), (x1 + 0.01, h + 0.01, (z0 + z1) / 2 + 0.04), pal["dark"])
    kit.solid((x0, 0.0, z0), (x1, h, z1))
# Tie-down rails in the floor, the hoist's rail overhead with its trolley.
for x in (-1.9, 1.9):
    box("tiedown", (x - 0.04, 0.0, -27.2), (x + 0.04, 0.02, -19.6), pal["bare"])
box("hoist_rail", (-0.08, TOP - 0.16, -27.3), (0.08, TOP - 0.02, -19.6), pal["rail"])
box("hoist_trolley", (-0.18, TOP - 0.34, -24.4), (0.18, TOP - 0.16, -23.9), pal["dark"], bevel=0.02)
cyl("hoist_hook", (0.0, TOP - 0.6, -24.15), 0.02, 0.5, "y", pal["bare"], segments=8)
socket("lamp_ceiling_0", (-1.3, TOP - 0.04, -25.6))
socket("lamp_ceiling_1", (1.3, TOP - 0.04, -21.6))

# =========================================================================================================================
# Ops: the planning table, its screens on the forward wall; a counter with the coffee to port
# =========================================================================================================================
for i, x in enumerate((-1.45, 1.45)):
    socket("briefing_screen_%d" % i, (x, 1.6, -18.95))
NAV_Z = -15.6
box("plan_base", (-0.75, 0.0, NAV_Z - 0.45), (0.75, 0.12, NAV_Z + 0.45), pal["dark"], bevel=0.02)
box("plan_body", (-0.6, 0.12, NAV_Z - 0.35), (0.6, 0.88, NAV_Z + 0.35), pal["casing"], bevel=0.02)
box("plan_top", (-0.85, 0.88, NAV_Z - 0.5), (0.85, 1.0, NAV_Z + 0.5), pal["frame"], bevel=0.02)
box("plan_edge", (-0.87, 0.94, NAV_Z - 0.52), (0.87, 0.97, NAV_Z + 0.52), pal["trim"])
kit.solid((-0.85, 0.0, NAV_Z - 0.5), (0.85, 1.0, NAV_Z + 0.5))
socket("console", (0.0, 0.0, NAV_Z), 180.0)
socket("anchor_briefing", (0.0, 0.0, -13.0))
for p in range(8):
    socket("spawn_%d" % p, (-1.5 + (p % 4) * 1.0, 0.1, -12.9 + (p // 4) * 0.8))
# The counter, the coffee machine on it, cupboards over.
kit.desk(-H, -H + 0.6, -18.6, -16.9, pal, top=0.9)
box("coffee_body", (-H + 0.05, 0.94, -18.4), (-H + 0.45, 1.45, -18.0), pal["dark"], bevel=0.02)
box("fx_coffee_lamp", (-H + 0.455, 1.32, -18.3), (-H + 0.46, 1.36, -18.24), pal["glow_b"])
cyl("coffee_jug", (-H + 0.3, 1.04, -17.6), 0.07, 0.18, "y", pal["bare"], segments=12)
box("cupboard", (-H, 1.6, -18.6), (-H + 0.38, 2.4, -16.9), pal["furniture"], bevel=0.015)
# Starboard: a wall of switch gear, gauges.
box("switchgear", (H - 0.35, 0.0, -18.6), (H, 2.1, -17.0), pal["frame"], bevel=0.02)
for k in range(3):
    kit.gauge((H - 0.37, 1.55, -18.25 + k * 0.5), -90.0, pal)
for k in range(4):
    box("fx_switch_lamp", (H - 0.36, 1.2, -18.4 + k * 0.4), (H - 0.35, 1.24, -18.34 + k * 0.4), pal["glow_a"] if k % 2 else pal["glow_b"])
kit.solid((H - 0.35, 0.0, -18.6), (H, 2.1, -17.0))
for i, (x, z) in enumerate(((0.0, -17.2), (-1.6, -13.2), (1.6, -13.2))):
    socket("lamp_ceiling_%d" % (2 + i), (x, TOP - 0.04, z))

# =========================================================================================================================
# The entry: the hatch, the terminal, the loadout locker, the gear locker and ammunition; the stair up
# =========================================================================================================================
kit.hatch_sockets(-H, HATCH_FROM, HATCH_TO)
kit.desk(-H, -2.0, -11.0, -10.45, pal)
socket("terminal_screen", (-2.8, 1.62, -10.95), 0.0)
kit.loadout(H - 0.55, H, -10.8, -9.1, pal, "x0")
socket("suit_locker", (-H, 0.0, -6.8), 90.0)
socket("locker", (-H + 0.46, 0.0, -5.6), 90.0)
socket("ammo_0", (1.3, 0.0, -10.75), 180.0)
socket("ammo_1", (2.05, 0.0, -10.75), 180.0)
for z in (-10.85, -9.05):
    box("loadout_line", (H - 1.55, 0.0, z - 0.03), (H - 0.55, 0.004, z + 0.03), pal["accent"])
# The stair: hazard paint on the floor at its foot, a handrail up its open side.
for i in range(5):
    x0 = 2.45 + i * 0.22
    box("stair_hazard", (x0, 0.0, STAIR_FOOT + 0.05), (x0 + 0.22, 0.004, STAIR_FOOT + 0.35), hazard_y if i % 2 == 0 else hazard_k)
for k in range(5):
    t = k / 4.0
    z = STAIR_FOOT - t * 3.75
    cyl("stair_post", (2.45, t * F + 0.5, z), 0.022, 1.0, "y", pal["rail"], segments=8)
rail_len = (3.75 ** 2 + F ** 2) ** 0.5
s.turned_box("stair_rail", (2.45, F / 2 + 1.0, STAIR_FOOT - 3.75 / 2), (0.05, 0.05, rail_len), 0.0, pal["rail"], pitch=math.degrees(math.atan2(F, 3.75)))
socket("lamp_ceiling_5", (-1.2, TOP - 0.04, -9.0))
socket("lamp_ceiling_6", (-1.2, TOP - 0.04, -5.6))

# =========================================================================================================================
# The mess: the galley along the port side, a long table and benches to starboard
# =========================================================================================================================
box("counter", (-H, 0.0, -3.8), (-H + 0.62, 0.9, 1.4), pal["furniture"], bevel=0.015)
box("counter_top", (-H, 0.9, -3.82), (-H + 0.66, 0.94, 1.42), pal["top"], bevel=0.01)
box("sink", (-H + 0.12, 0.82, -3.2), (-H + 0.52, 0.945, -2.6), pal["bare"], bevel=0.01)
box("range", (-H + 0.06, 0.94, -1.6), (-H + 0.6, 0.97, -0.6), pal["dark"])
for z in (-1.35, -0.85):
    cyl("range_ring", (-H + 0.33, 0.975, z), 0.12, 0.005, "y", pal["bare"], segments=16)
for za, zb in ((-3.8, -2.0), (-1.8, 0.0), (0.2, 1.4)):
    box("cupboard", (-H, 1.55, za), (-H + 0.38, 2.3, zb), pal["furniture"], bevel=0.015)
kit.solid((-H, 0.0, -3.82), (-H + 0.66, 0.94, 1.42))
box("fridge", (-H, 0.0, 1.6), (-H + 0.7, 2.0, 2.9), pal["bare"], bevel=0.02)
kit.solid((-H, 0.0, 1.6), (-H + 0.7, 2.0, 2.9))
kit.table(1.5, 2.5, -2.8, 2.0, pal)
kit.bench(1.0, 1.4, -2.8, 2.0, pal)
kit.bench(H - 0.5, H, -2.8, 2.0, pal, back="x1")
socket("lamp_ceiling_7", (-1.3, TOP - 0.04, -1.8))
socket("lamp_ceiling_8", (1.6, TOP - 0.04, 1.0))

# =========================================================================================================================
# The bay: tool walls, a parts cage
# =========================================================================================================================
for (x0, x1) in ((-5.4, -5.1), (5.1, 5.4)):
    box("tool_board", (x0, 0.9, 5.0), (x1, 2.2, 8.0), pal["frame"], bevel=0.01)
    for k in range(5):
        box("tool", (x0 + 0.02 if x0 > 0 else x1 - 0.06, 1.2 + (k % 2) * 0.4, 5.3 + k * 0.5), (x0 + 0.06 if x0 > 0 else x1 - 0.02, 1.6 + (k % 2) * 0.4, 5.38 + k * 0.5), pal["bare"])
    box("parts_cage", (x0 if x0 < 0 else x0 - 0.5, 0.0, 16.6), (x1 + 0.5 if x0 < 0 else x1, 2.0, 19.3), pal["dark"], bevel=0.01)
    kit.solid((x0 if x0 < 0 else x0 - 0.5, 0.0, 16.6), (x1 + 0.5 if x0 < 0 else x1, 2.0, 19.3))

# =========================================================================================================================
# The engine room: two drive units either side, vents lit through their grilles; a bench between, at the back
# =========================================================================================================================
for sg in (-1.0, 1.0):
    x0, x1 = sorted((sg * 1.1, sg * 3.3))
    box("drive_unit", (x0, 0.0, 20.6), (x1, 2.1, 24.6), pal["frame"], bevel=0.04)
    box("drive_cap", (x0 + 0.1, 2.1, 20.8), (x1 - 0.1, 2.3, 24.4), pal["dark"], bevel=0.02)
    face = x0 if sg > 0 else x1
    for k in range(4):
        z = 21.0 + k * 0.9
        box("fx_drive_vent", (face - 0.01, 0.5, z), (face + 0.01, 1.5, z + 0.55), glow_drive)
        for y in (0.65, 0.95, 1.25):
            box("vent_bar", (face - 0.02, y, z - 0.02), (face + 0.02, y + 0.06, z + 0.57), pal["dark"])
    kit.gauge((face + (0.03 if sg < 0 else -0.03), 1.8, 22.6), 90.0 if sg < 0 else -90.0, pal)
    kit.solid((x0, 0.0, 20.6), (x1, 2.3, 24.6))
    for i in range(6):
        x = x0 + (x1 - x0) * (i + 0.5) / 6
        box("floor_hazard", (x - 0.18, 0.0, 20.3), (x + 0.18, 0.004, 20.5), hazard_y if i % 2 == 0 else hazard_k)
kit.desk(-1.0, 1.0, 25.4, 26.0, pal, top=0.9)
kit.switches(-0.8, 0.8, 1.05, 25.38, pal)
socket("anchor_engines", (0.0, 1.3, 32.0))
socket("lamp_ceiling_9", (0.0, TOP - 0.04, 21.6))
socket("lamp_ceiling_10", (0.0, TOP - 0.04, 24.6))

# =========================================================================================================================
# Deck 1 -- the bridge: the helm under the raked window, two seats, stations along both sides
# =========================================================================================================================
with kit.raised(F):
    kit.helm(2.2, -21.95, -21.2, pal)
    for sg in (-1.0, 1.0):
        x0, x1 = sorted((sg * 2.8, sg * 2.3))
        box("station", (x0, 0.0, -20.6), (x1, 0.85, -17.4), pal["casing"], bevel=0.02)
        edge = x0 if sg > 0 else x1
        box("station_edge", (edge - 0.01, 0.8, -20.6), (edge + 0.01, 0.87, -17.4), pal["trim"])
        for k in range(8):
            z = -20.4 + k * 0.38
            box("station_key", (x0 + 0.08, 0.85, z), (x1 - 0.08, 0.865, z + 0.24), pal["glow_a"] if k % 3 == 0 else pal["dark"])
        kit.solid((x0, 0.0, -20.6), (x1, 0.87, -17.4))
    # A chart locker against the aft wall, to port of the door.
    box("chart_locker", (-2.6, 0.0, -13.8), (0.6, 1.0, -13.25), pal["furniture"], bevel=0.02)
    box("chart_locker_top", (-2.62, 1.0, -13.82), (0.62, 1.04, -13.23), pal["top"], bevel=0.01)
    kit.solid((-2.62, 0.0, -13.82), (0.62, 1.04, -13.23))
    for k in range(4):
        kit.gauge((-2.2 + k * 0.6, 1.7, -13.27), 180.0, pal)
for x in (-0.9, 0.9):
    kit.seat((x, -20.3), 0.0, pal, tall=True, floor=F)
socket("anchor_cockpit", (0.0, F, -18.0))
socket("lamp_ceiling_11", (0.0, F + TOP - 0.04, -19.4))
socket("lamp_ceiling_12", (0.0, F + TOP - 0.04, -15.2))

# =========================================================================================================================
# Deck 1 -- the landing: the rail round the stair's well
# =========================================================================================================================
kit.railing([(2.4, STAIR_TOP + 0.05), (2.4, -4.3)], pal, y=F)
socket("lamp_ceiling_13", (1.9, F + TOP - 0.04, -10.6))
socket("lamp_ceiling_14", (1.9, F + TOP - 0.04, -6.2))

# =========================================================================================================================
# Deck 1 -- the bunkroom: two stacks along the port side, lockers, a table under the window
# =========================================================================================================================
with kit.raised(F):
    for i, (z0, z1) in enumerate(((-12.85, -10.8), (-6.45, -4.4))):
        kit.bunk(-H, -H + 0.95, z0, z1, pal, blankets[(i * 2) % 4], levels=(0.3, 1.35), head_z1=(i == 1))
    kit.wall_locker(-H, -H + 0.6, -10.6, -9.0, pal, top=2.1, face="x1")
    kit.table(-2.9, -2.1, -8.7, -7.3, pal)
    kit.wall_locker(0.45, 1.05, -12.85, -12.25, pal, top=2.1, face="x0")
    kit.wall_locker(0.45, 1.05, -5.0, -4.4, pal, top=2.1, face="x0")
socket("lamp_ceiling_15", (-1.4, F + TOP - 0.04, -11.0))
socket("lamp_ceiling_16", (-1.4, F + TOP - 0.04, -6.4))

glb, blend = s.args()[0], s.args()[1]
tris = s.finish(glb, blend)
print("INTERIOR TRIANGLES", tris)
