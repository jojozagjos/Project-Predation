"""CSV Corwin's Lantern ("the Lamp") -- a Sable-class high-wing freighter: the markers the game lays her rooms out from (kit.py)
and the fittings it uses in them. Left plain inside (you, 2026-12-08): the rooms, the helm, the briefing table, what is by the way
in; nothing put about for show.

Two decks and the bay. In up a ramp under her nose; the flight deck over it, out ahead of everything; the bay aft.
  deck 0  entry hall  -30.0 .. -21.25  the bow ramp in its floor, the terminal, the lockers
          spine       -21.0 .. 3.25    down the middle to the bay's forward door; off it:
            briefing room (port, -21 .. -12.25), mess (starboard), stores (port, -12 .. 3.25),
            stair hall (starboard, -12 .. -4.25: a flight up, climbing aft), workshop (starboard, -4 .. 3.25)
          bay         3.5 .. 19.5      (the same in every ship)
          engine room 19.75 .. 27.0
  deck 1  flight deck -33.0 .. -25.25  over the ramp, three metres out ahead of the hall under it
          hall        -25.0 .. -3.25   eight cabins off it, the stair's landing (starboard, -12 .. -4.25)
          wardroom    -3.0 .. 2.75     across her, under the wing

    blender --background --factory-startup --python lantern_interior.py -- <out.glb> <out.blend>
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import kit  # noqa: E402
import shiplib as s  # noqa: E402

s.reset()
pal = kit.interior_materials()
H = 4.2
F = kit.DECK
room, door, window = kit.room, kit.door, kit.window

# =========================================================================================================================
# Deck 0
# =========================================================================================================================
entry = room("entry", -H, H, -30.0, -21.25)
kit.ramp("bow", -1.6, 1.6, -30.0, -24.0, "-z")  # (to the hall's front wall: its foot comes down clear of her chin)
spine = room("spine", -1.0, 1.0, -21.0, 3.25)
door("entry", -0.7, 0.7, -21.25, -21.0)
briefing = room("briefing", -H, -1.25, -21.0, -12.25)
door("briefing", -1.25, -1.0, -15.4, -14.2)
mess = room("mess", 1.25, H, -21.0, -12.25)
door("mess", 1.0, 1.25, -15.4, -14.2)
stores = room("stores", -H, -1.25, -12.0, 3.25)
door("stores", -1.25, -1.0, -5.6, -4.4)
stairs = room("stairhall", 1.25, H, -12.0, -4.25)
door("stairhall", 1.0, 1.25, -11.9, -10.7)
workshop = room("workshop", 1.25, H, -4.0, 3.25)
door("workshop", 1.0, 1.25, -1.0, 0.2)
kit.bay_markers()
engines = room("engines", -H, H, 19.75, 27.0)

# The flight up to deck 1, along the stair hall's outer wall, climbing aft; the well over it.
STAIR_X0, STAIR_X1 = 2.65, H
kit.stairs("up", ((STAIR_X0 + STAIR_X1) / 2, 0.0, -11.0), 0.0, STAIR_X1 - STAIR_X0)
kit.well("stair", STAIR_X0, STAIR_X1, -11.0, -7.25, 1)

# =========================================================================================================================
# Deck 1
# =========================================================================================================================
flight = room("flight", -H, H, -33.0, -25.25, floor=F)
hall = room("hall", -1.0, 1.0, -25.0, -3.25, floor=F)
door("flight", -0.7, 0.7, -25.25, -25.0, floor=F)
CABINS = [(-H, -1.25, -25.0, -20.75), (-H, -1.25, -20.5, -16.25), (-H, -1.25, -16.0, -11.75), (-H, -1.25, -11.5, -7.25),
          (-H, -1.25, -7.0, -3.25), (1.25, H, -25.0, -20.75), (1.25, H, -20.5, -16.25), (1.25, H, -16.0, -12.25)]
cabins = []
for i, (x0, x1, z0, z1) in enumerate(CABINS):
    cabins.append(room("cabin_%d" % i, x0, x1, z0, z1, floor=F))
    side = (-1.25, -1.0) if x0 < 0 else (1.0, 1.25)
    door("cabin_%d" % i, side[0], side[1], z0 + 0.5, z0 + 1.5, floor=F)
landing = room("landing", 1.25, H, -12.0, -4.25, floor=F)
door("landing", 1.0, 1.25, -6.2, -5.0, floor=F)
wardroom = room("wardroom", -H, H, -3.0, 2.75, floor=F)
door("wardroom", -0.7, 0.7, -3.25, -3.0, floor=F)
# Round the stair's well: a rail along its inner side and across its forward end.
kit.railing([(STAIR_X0 - 0.05, -7.3), (STAIR_X0 - 0.05, -11.05), (H - 0.05, -11.05)], pal, y=F)

# =========================================================================================================================
# Windows (lined to her skin, half a metre outside each room: lantern_hull.py)
# =========================================================================================================================
SKIN = 0.52
WINDOWS = [
    ("flight_p", (-H - 0.25, -H, -32.0, -27.6, F + 0.9, F + 2.1), "x"),
    ("flight_s", (H, H + 0.25, -32.0, -27.6, F + 0.9, F + 2.1), "x"),
    ("mess", (H, H + 0.25, -19.0, -15.2, 1.1, 1.8), "x"),
    ("ward_p", (-H - 0.25, -H, -1.6, 1.4, F + 1.1, F + 1.9), "x"),
    ("ward_s", (H, H + 0.25, -1.6, 1.4, F + 1.1, F + 1.9), "x"),
]
for i, (x0, x1, z0, z1) in enumerate(CABINS):
    WINDOWS.append(("cabin_%d" % i, ((x0 - 0.25, x0) if x0 < 0 else (x1, x1 + 0.25)) + (z0 + 2.0, z0 + 3.2, F + 1.25, F + 1.85), "x"))
for name, (x0, x1, z0, z1, y0, y1), axis in WINDOWS:
    window(name, x0, x1, z0, z1, y0, y1)
    outer = x0 if x0 < 0 else x1
    kit.window_lining(outer, outer + (-SKIN + 0.25 if x0 < 0 else SKIN - 0.25), z0, z1, y0, y1, pal)
# The flight deck's front window, through the slope of her nose (lined to it).
window("flight_f", -2.2, 2.2, -33.25, -33.0, F + 0.9, F + 2.3)
kit.window_lining_z(-33.25, -34.48, -2.2, 2.2, F + 0.9, F + 2.3, pal)

kit.legs([(-3.0, -19.5), (3.0, -19.5), (-6.4, 15.0), (6.4, 15.0)])  # (the main pair in the fairings by the bay)

# =========================================================================================================================
# The flight deck: the helm under the front window, two seats
# =========================================================================================================================
with kit.raised(F):
    kit.helm(2.3, -32.95, -32.2, pal)
    for x in (-0.9, 0.9):
        kit.seat((x, -31.3), 0.0, pal, tall=True)
s.socket("anchor_cockpit", (0.0, F, -29.0))

# =========================================================================================================================
# The entry hall: rails round the ramp's hole, its control on a post at the hole's aft corner; the terminal, the lockers
# =========================================================================================================================
for x in (-1.7, 1.7):
    kit.railing([(x, -24.6), (x, -29.95)], pal)
s.box("control_post", (1.95, 0.0, -24.35), (2.25, 1.15, -24.05), pal["casing"], bevel=0.02)
kit.solid((1.95, 0.0, -24.35), (2.25, 1.15, -24.05))
OUTSIDE = ((2.6, -1.15, -28.8), 0.0)  # lantern_hull.py's post under her chin, facing forward to whoever comes to the ramp
kit.hatch_controls((2.1, 1.3, -24.02), 180.0, OUTSIDE[0], OUTSIDE[1], (2.9, 1.65, -29.97), 180.0)
kit.entry_kit(terminal=(-H, -H + 0.6, -27.4, -25.8, -90.0), loadout_box=(H - 0.55, H, -28.6, -26.9), loadout_face="x0",
              suit=(H, -25.9, 90.0), locker=(H - 0.46, -24.9, -90.0), ammo=[(-3.2, -29.7, 180.0), (-2.45, -29.7, 180.0)], pal=pal)

# =========================================================================================================================
# The briefing room: the screens on her port side, the table in front of them, its front to the door
# =========================================================================================================================
for i, z in enumerate((-18.65, -16.15)):  # (each 2.4 wide: ShipMap kScreenWidth)
    s.socket("briefing_screen_%d" % i, (-H + 0.05, 1.6, z), -90.0)
kit.nav_table(-2.9, -17.4, -90.0, pal)
s.socket("anchor_briefing", (-1.8, 0.0, -14.0))
kit.briefing_spots(-2.1, -19.2, dx=0.55, dz=0.75, along_z=True)  # (in front of the table, between it and the spine)

# --- The bay's and the engine room's places to film from ------------------------------------------------------------------------
s.socket("anchor_engines", (0.0, 1.3, 36.0))

# --- Lamps ----------------------------------------------------------------------------------------------------------------------
for r in [entry, spine, briefing, mess, stores, workshop, engines, flight, hall, landing, wardroom] + cabins:
    kit.lamps(r)
# (The stair hall's clear of the well over the flight.)
for z in (-10.0, -6.0):
    kit.lamp(1.9, kit.TOP - 0.04, z)

glb, blend = s.args()[0], s.args()[1]
tris = s.finish(glb, blend)
print("INTERIOR TRIANGLES", tris)
