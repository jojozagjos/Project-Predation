"""CSV Corwin's Lantern ("the Lamp") -- a Sable-class freighter: the markers the game lays her rooms out from (kit.py) and the fittings
it uses in them: the rooms, the helm, the briefing table, what is by the way in; furnished where people sleep, eat and work (you,
2026-12-13: fittings.py), and each slot with what its module puts there.

Small and handy (you, 2026-12-08: no useless space): everything a step from the way in. Two decks forward, the bay, the engine room.
In up a folding stair under her nose; the flight deck over it.
  deck 0  entry hall  -16.0 .. -7.25   the stair's hole in its floor, the flight up
          spine       -7.0 .. 3.25     to the bay's forward door; off it the loadout room (port) and the module slots
                                       (slot_1, slot_2 starboard; slot_3 port aft) -- a module's room in each (ShipKind slots)
          bay         3.5 .. 19.5      (the same in every ship)
          engine room 19.75 .. 25.0
  deck 1  flight deck -17.9 .. -11.75  over the entry hall, her head
          landing     -11.5 .. -4.75   the flight's top; the bunk room off it (port)
          meeting     -4.5 .. 1.5      the whole width of her over the spine: the table, the screens, the contract terminal, the galley

    blender --background --factory-startup --python lantern_interior.py -- <out.glb> <out.blend>
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fittings as fit  # noqa: E402
import kit  # noqa: E402
import shiplib as s  # noqa: E402

s.reset()
pal = fit.materials(kit.interior_materials())
H = 4.2
F = kit.DECK
room, door, window = kit.room, kit.door, kit.window

# =========================================================================================================================
# Deck 0
# =========================================================================================================================
entry = room("entry", -H, H, -16.0, -7.25)
kit.ramp("bow", -0.6, 0.6, -16.0, -12.0, "-z", style="foldstair")  # (its foot comes down under the porch, clear of her)
spine = room("spine", -1.0, 1.0, -7.0, 3.25)
door("entry", -0.7, 0.7, -7.25, -7.0)
ready = room("ready", -H, -1.25, -7.0, -1.25)
door("ready", -1.25, -1.0, -4.6, -3.4)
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
flight = room("flight", -2.6, 2.6, -17.9, -11.75, floor=F)
landing = room("landing", -1.0, H, -11.5, -4.75, floor=F)
door("flight", -0.7, 0.7, -11.75, -11.5, floor=F)
bunks = room("bunks", -H, -1.25, -11.5, -4.75, floor=F)
door("bunks", -1.25, -1.0, -7.4, -6.2, floor=F)
briefing = room("briefing", -H, H, -4.5, 1.5, floor=F)
door("briefing", -0.7, 0.7, -4.75, -4.5, floor=F)
# Round the stair's well: a rail along its inner side (the flight deck's wall across its forward end).
kit.railing([(STAIR_X0 - 0.05, -7.8), (STAIR_X0 - 0.05, -11.45)], pal, y=F)

# =========================================================================================================================
# Windows (lined to her skin: lantern_hull.py)
# =========================================================================================================================
window("flight_f", -1.9, 1.9, -18.15, -17.9, F + 0.9, F + 2.2)
kit.window_lining_z(-18.15, -18.32, -1.9, 1.9, F + 0.9, F + 2.2, pal)
window("bunks", -H - 0.25, -H, -9.5, -7.0, F + 1.25, F + 1.85)
kit.window_lining(-H - 0.25, -5.1, -9.5, -7.0, F + 1.25, F + 1.85, pal)

kit.legs([(-3.0, -12.5), (3.0, -12.5), (-5.2, 20.6), (5.2, 20.6)])

# =========================================================================================================================
# The flight deck: the helm under the front window, two seats, the chart table behind them
# =========================================================================================================================
with kit.raised(F):
    kit.helm(2.3, -17.85, -17.1, pal)
    for x in (-0.9, 0.9):
        kit.seat((x, -16.2), 0.0, pal, tall=True)
    kit.nav_table(0.0, -14.1, 180.0, pal)
s.socket("anchor_cockpit", (0.0, F, -13.0))

# =========================================================================================================================
# The entry hall, kept clear: the stair's hole (the floor's own leaves stand up as its rails: WayIn), its control at the hole's aft corner
# =========================================================================================================================
OUTSIDE = ((1.5, -1.15, -16.1), 180.0)  # lantern_hull.py's post under the hall's front, facing forward to whoever comes to the stair
kit.hatch_controls(kit.control_stand(1.1, -12.0, 0.0, pal), 0.0, OUTSIDE[0], OUTSIDE[1], (2.4, 1.65, -15.97), 0.0)

# =========================================================================================================================
# The loadout room, off the spine
# =========================================================================================================================
kit.loadout_room((-H, -H + 0.55, -4.85, -3.15), "x1", suit=(-3.3, -7.0, 0.0), locker=(-2.0, -6.54, 180.0),
                 ammo=[(-3.75, -1.55, 0.0), (-3.0, -1.55, 0.0)], pal=pal)

# =========================================================================================================================
# The meeting room: the screens on its aft wall, the table down its middle, the contract terminal to port, the galley to starboard
# =========================================================================================================================
for i, x in enumerate((-1.3, 1.3)):  # (each 2.4 wide: ShipMap kScreenWidth)
    s.socket("briefing_screen_%d" % i, (x, F + 1.6, 1.45), 180.0)
kit.meeting_table(0.0, -1.5, pal, floor=F)
with kit.raised(F):
    kit.contract_terminal(-H, -H + 0.6, -2.3, -0.7, -90.0, pal)
    with fit.at(H, -1.4, -90.0):
        fit.galley(pal, 3.2)
s.socket("anchor_briefing", (0.0, F, -3.9))
kit.briefing_spots(-1.75, -2.6, dx=3.5, dz=0.75, along_z=True, floor=F)  # (behind the chairs, either side)

# --- The engine room's place to film from (behind her) ---------------------------------------------------------------------------
s.socket("anchor_engines", (0.0, 1.3, 33.0))

# =========================================================================================================================
# Lived in: the bunk room, the engine room, the slots
# =========================================================================================================================
with kit.raised(F):
    with fit.at(-H, -10.4, 90.0):
        fit.bunks(pal)
    with fit.at(-H, -5.85, 90.0):
        fit.bunks(pal, flip=True)
    with fit.at(-H, -8.15, 90.0):
        fit.desk(pal, 1.2)
    with fit.at(-2.15, -11.5, 180.0):
        fit.lockers(pal, 4, 0.42)
    with fit.at(2.6, -4.75, 0.0):
        fit.lockers(pal, 4, 0.42)
    for x in (-1.75, 1.75):
        with fit.at(x, -11.75, 0.0):
            fit.flight_rack(pal)
    with fit.at(-1.0, -9.5, 90.0):
        fit.extinguisher(pal)
with fit.at(-H, -11.2, 90.0):
    fit.boot_bench(pal, 2.4)
with fit.at(-1.25, -5.8, -90.0):
    fit.boot_bench(pal, 1.4)
with fit.at(1.0, 2.4, -90.0):
    fit.extinguisher(pal)
fit.ceiling_run(pal, spine, "z", -1.0, 1, pipes=1)
fit.engine_room(engines, pal)
for n, r in enumerate(slots):
    fit.slot(n + 1, r, 1 if n < 2 else -1, pal)

# --- Lamps ----------------------------------------------------------------------------------------------------------------------
for r in [spine, ready, briefing, engines, flight, bunks] + slots:
    kit.lamps(r)
kit.lamps(entry, holes=[(STAIR_X0, STAIR_X1, -11.5, -7.75)])
kit.lamps(landing, holes=[(STAIR_X0, STAIR_X1, -11.5, -7.75)])

glb, blend = s.args()[0], s.args()[1]
tris = s.finish(glb, blend)
print("INTERIOR TRIANGLES", tris)
