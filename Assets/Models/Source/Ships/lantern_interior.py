"""CSV Corwin's Lantern ("the Lamp") -- a Sable-class freighter: the markers the game lays her rooms out from (kit.py) and the fittings
it uses in them. Left plain inside (you, 2026-12-08): the rooms, the helm, the briefing table, what is by the way in; nothing put
about for show.

Small and handy (you, 2026-12-08: no useless space): everything a step from the way in. Two decks forward, the bay, the engine room.
In up a folding stair under her nose; the flight deck over it, out ahead of everything.
  deck 0  entry hall  -16.0 .. -7.25   the stair's hole in its floor, the terminal, the lockers, the flight up
          spine       -7.0 .. 3.25     to the bay's forward door; off it the briefing room (port) and the module slots
                                       (slot_1, slot_2 starboard; slot_3 port aft) -- a module's room in each (ShipKind slots)
          bay         3.5 .. 19.5      (the same in every ship)
          engine room 19.75 .. 25.0
  deck 1  flight deck -20.9 .. -13.75  over the porch the stair comes down into
          landing     -13.5 .. -6.75   the flight's top; the bunk room off it (port)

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
entry = room("entry", -H, H, -16.0, -7.25)
kit.ramp("bow", -0.6, 0.6, -16.0, -12.0, "-z", stair=True)  # (its foot comes down under the porch, clear of her)
spine = room("spine", -1.0, 1.0, -7.0, 3.25)
door("entry", -0.7, 0.7, -7.25, -7.0)
briefing = room("briefing", -H, -1.25, -7.0, -1.25)
door("briefing", -1.25, -1.0, -4.6, -3.4)
slots = [room("slot_1", 1.25, H, -7.0, -2.0), room("slot_2", 1.25, H, -1.75, 3.25), room("slot_3", -H, -1.25, -1.0, 3.25)]
door("slot_1", 1.0, 1.25, -5.1, -3.9)
door("slot_2", 1.0, 1.25, 0.2, 1.4)
door("slot_3", -1.25, -1.0, 0.4, 1.6)
kit.bay_markers()
engines = room("engines", -H, H, 19.75, 25.0)

# The flight up to deck 1, along the hall's starboard wall, climbing aft; the well over it.
STAIR_X0, STAIR_X1 = 2.65, H
kit.stairs("up", ((STAIR_X0 + STAIR_X1) / 2, 0.0, -11.5), 0.0, STAIR_X1 - STAIR_X0)
kit.well("stair", STAIR_X0, STAIR_X1, -11.5, -7.75, 1)

# =========================================================================================================================
# Deck 1
# =========================================================================================================================
flight = room("flight", -2.6, 2.6, -20.9, -13.75, floor=F)
landing = room("landing", -1.0, H, -13.5, -6.75, floor=F)
door("flight", -0.7, 0.7, -13.75, -13.5, floor=F)
bunks = room("bunks", -H, -1.25, -13.5, -6.75, floor=F)
door("bunks", -1.25, -1.0, -10.6, -9.4, floor=F)
# Round the stair's well: a rail along its inner side and across its forward end.
kit.railing([(STAIR_X0 - 0.05, -7.8), (STAIR_X0 - 0.05, -11.55), (H - 0.05, -11.55)], pal, y=F)

# =========================================================================================================================
# Windows (lined to her skin: lantern_hull.py)
# =========================================================================================================================
window("flight_f", -1.9, 1.9, -21.15, -20.9, F + 0.9, F + 2.2)
kit.window_lining_z(-21.15, -21.36, -1.9, 1.9, F + 0.9, F + 2.2, pal)
window("bunks", -H - 0.25, -H, -11.5, -9.0, F + 1.25, F + 1.85)
kit.window_lining(-H - 0.25, -4.66, -11.5, -9.0, F + 1.25, F + 1.85, pal)

kit.legs([(-3.0, -12.5), (3.0, -12.5), (-6.4, 15.0), (6.4, 15.0)])  # (the main pair in the fairings by the bay)

# =========================================================================================================================
# The flight deck: the helm under the front window, two seats
# =========================================================================================================================
with kit.raised(F):
    kit.helm(2.3, -20.85, -20.1, pal)
    for x in (-0.9, 0.9):
        kit.seat((x, -19.2), 0.0, pal, tall=True)
s.socket("anchor_cockpit", (0.0, F, -15.5))

# =========================================================================================================================
# The entry hall: rails down each side of the stair's hole, its control on a post at the hole's aft corner; the terminal and the
# lockers to port, the loadout locker forward to starboard
# =========================================================================================================================
for x in (-0.75, 0.75):
    kit.railing([(x, -12.05), (x, -15.95)], pal)
s.box("control_post", (0.95, 0.0, -12.35), (1.25, 1.15, -12.05), pal["casing"], bevel=0.02)
kit.solid((0.95, 0.0, -12.35), (1.25, 1.15, -12.05))
OUTSIDE = ((1.5, -1.15, -16.1), 180.0)  # lantern_hull.py's post under the hall's front, facing forward to whoever comes to the stair
kit.hatch_controls((1.1, 1.3, -12.02), 0.0, OUTSIDE[0], OUTSIDE[1], (2.4, 1.65, -15.97), 0.0)
kit.entry_kit(terminal=(-H, -H + 0.6, -9.8, -8.2, -90.0), loadout_box=(H - 0.55, H, -15.6, -13.9), loadout_face="x0",
              suit=(-H, -14.4, -90.0), locker=(-H + 0.46, -12.9, 90.0), ammo=[(-3.4, -15.7, 180.0), (-2.65, -15.7, 180.0)], pal=pal)

# =========================================================================================================================
# The briefing room: the screens on her port side, the table in front of them, its front to where the crew stand
# =========================================================================================================================
for i, z in enumerate((-5.55, -3.05)):  # (each 2.4 wide: ShipMap kScreenWidth)
    s.socket("briefing_screen_%d" % i, (-H + 0.05, 1.6, z), -90.0)
kit.nav_table(-3.0, -4.3, 90.0, pal)
s.socket("anchor_briefing", (-1.8, 0.0, -1.6))
kit.briefing_spots(-2.1, -5.4, dx=0.55, dz=0.75, along_z=True)  # (between the table and the spine)

# --- The engine room's place to film from (behind her) ---------------------------------------------------------------------------
s.socket("anchor_engines", (0.0, 1.3, 33.0))

# --- Lamps ----------------------------------------------------------------------------------------------------------------------
for r in [spine, briefing, engines, flight, bunks] + slots:
    kit.lamps(r)
kit.lamps(entry, holes=[(STAIR_X0, STAIR_X1, -11.5, -7.75)])
kit.lamps(landing, holes=[(STAIR_X0, STAIR_X1, -11.5, -7.75)])

glb, blend = s.args()[0], s.args()[1]
tris = s.finish(glb, blend)
print("INTERIOR TRIANGLES", tris)
