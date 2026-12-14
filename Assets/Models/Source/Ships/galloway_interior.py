"""MV Galloway Star ("Gally") -- a Tarrant T-60 hauler: the markers the game lays her rooms out from (kit.py) and the fittings it uses
in them. Lived in where people live and work (you, 2026-12-13: fittings.py), and each slot with what its module puts there.

All on one deck (you, 2026-12-08: convenient, no useless space): a low wide wedge forward with the bridge in its nose, and the bay and
the engine room in the tall block aft. In up a ladder let down out of her port side, its treads level at any slope, into the hall across her.
  bridge      -17.0 .. -11.75  her nose, the helm under the front windows
  spine       -11.5 .. -1.25   the bridge to the hall; off it the briefing room and the bunk room (port), slots 1 and 2 (starboard)
  hall        -1.0 .. 3.25     across her: the stair's hole to port, the terminal and the lockers; the bay's door aft
  bay         3.5 .. 19.5      (the same in every ship)
  engine room 19.75 .. 25.0    between slots 3 and 4, a drive's module room either side of it

    blender --background --factory-startup --python galloway_interior.py -- <out.glb> <out.blend>
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fittings as fit  # noqa: E402
import kit  # noqa: E402
import shiplib as s  # noqa: E402

s.reset()
pal = fit.materials(kit.interior_materials())
room, door, window = kit.room, kit.door, kit.window
W = 6.0              # the rooms' half-width

# =========================================================================================================================
# The rooms
# =========================================================================================================================
bridge = room("bridge", -3.2, 3.2, -17.0, -11.75)
spine = room("spine", -1.0, 1.0, -11.5, -1.25)
door("bridge", -0.7, 0.7, -11.75, -11.5)
briefing = room("briefing", -W, -1.25, -11.25, -6.25)
door("briefing", -1.25, -1.0, -9.3, -8.1)
bunks = room("bunks", -W, -1.25, -6.0, -1.25)
door("bunks", -1.25, -1.0, -4.2, -3.0)
slots = [room("slot_1", 1.25, W, -11.25, -6.25), room("slot_2", 1.25, W, -6.0, -1.25)]
door("slot_1", 1.0, 1.25, -9.3, -8.1)
door("slot_2", 1.0, 1.25, -4.2, -3.0)
hall = room("hall", -W, W, -1.0, 3.25)
door("hall", -0.7, 0.7, -1.25, -1.0)
kit.bay_markers()
engines = room("engines", -2.5, 2.5, 19.75, 25.0)
slots += [room("slot_3", -W, -2.75, 19.75, 25.0), room("slot_4", 2.75, W, 19.75, 25.0)]
door("slot_3", -2.75, -2.5, 21.8, 23.0)
door("slot_4", 2.5, 2.75, 21.8, 23.0)

# The way in: a self-levelling ladder let down out of the hall's floor against her port side, its foot out under her side.
HOLE = (-W, -2.0, 0.4, 1.6)
kit.ramp("port", HOLE[0], HOLE[1], HOLE[2], HOLE[3], "-x", style="levelstair")

# =========================================================================================================================
# Windows (lined to her skin: galloway_hull.py)
# =========================================================================================================================
window("bridge_f", -2.8, 2.8, -17.25, -17.0, 0.9, 2.2)
kit.window_lining_z(-17.25, -17.38, -2.8, 2.8, 0.9, 2.2, pal)
window("bunks", -W - 0.25, -W, -4.6, -2.6, 1.2, 1.8)
kit.window_lining(-W - 0.25, -6.86, -4.6, -2.6, 1.2, 1.8, pal)

kit.legs([(-5.0, -9.0), (5.0, -9.0), (-5.0, 23.0), (5.0, 23.0)])

# =========================================================================================================================
# The bridge: the helm across its front under the windows, two seats
# =========================================================================================================================
kit.helm(2.3, -16.95, -16.2, pal)
for x in (-0.9, 0.9):
    kit.seat((x, -15.3), 0.0, pal, tall=True)
s.socket("anchor_cockpit", (0.0, 0.0, -13.0))

# =========================================================================================================================
# The briefing room: the screens on her port side, the table in front of them, its front to where the crew stand
# =========================================================================================================================
for i, z in enumerate((-9.95, -7.55)):  # (each 2.4 wide: ShipMap kScreenWidth)
    s.socket("briefing_screen_%d" % i, (-W + 0.05, 1.6, z), -90.0)
kit.nav_table(-4.6, -8.75, 90.0, pal)
s.socket("anchor_briefing", (-1.8, 0.0, -6.8))
kit.briefing_spots(-3.4, -9.9, dx=0.7, dz=0.75, along_z=True)  # (between the table and the spine)

# =========================================================================================================================
# The hall: rails along the stair's hole, its control on a post at the hinge; the terminal, the lockers
# =========================================================================================================================
for z in (HOLE[2] - 0.05, HOLE[3] + 0.05):
    kit.railing([(-W + 0.05, z), (HOLE[1] - 0.05, z)], pal)
s.box("control_post", (-1.85, 0.0, 1.75), (-1.55, 1.15, 2.05), pal["casing"], bevel=0.02)
kit.solid((-1.85, 0.0, 1.75), (-1.55, 1.15, 2.05))
OUTSIDE = ((-5.9, -1.15, 2.4), 90.0)  # galloway_hull.py's post under her port side by the stair, facing out
kit.hatch_controls((-1.52, 1.3, 1.9), -90.0, OUTSIDE[0], OUTSIDE[1], (-4.0, 1.65, -0.97), 0.0)
kit.entry_kit(terminal=(2.0, 3.6, -1.0, -0.45, 0.0), loadout_box=(W - 0.55, W, -0.2, 1.5), loadout_face="x0",
              suit=(W, 2.5, 90.0), locker=(W - 0.46, -0.6, -90.0), ammo=[(3.0, 2.95, 0.0), (3.75, 2.95, 0.0)], pal=pal)

s.socket("anchor_engines", (0.0, 1.3, 34.0))

# =========================================================================================================================
# Lived in: the bunk room, the galley and its table in the hall, the bridge's racks, the engine room, the slots
# =========================================================================================================================
with fit.at(-4.9, -6.0, 180.0):
    fit.bunks(pal)
with fit.at(-2.7, -6.0, 180.0):
    fit.bunks(pal, flip=True)
with fit.at(-W, -3.6, 90.0):
    fit.desk(pal, 1.2)
with fit.at(-5.3, -1.25, 0.0):
    fit.washroom(pal, w=1.3, d=1.1)
with fit.at(-3.5, -1.25, 0.0):
    fit.lockers(pal, 4, 0.42)
for x in (-2.2, 2.2):
    with fit.at(x, -11.75, 0.0):
        fit.flight_rack(pal)
with fit.at(1.0, -10.2, -90.0):
    fit.extinguisher(pal)
with fit.at(-1.0, -6.1, 90.0):
    fit.grab_rail(pal, 3.2)
fit.ceiling_run(pal, spine, "z", -1.0, 1, pipes=1)
fit.engine_room(engines, pal, 2.6)
for n, r in enumerate(slots):
    fit.slot(n + 1, r, -1 if n == 2 else 1, pal)

# --- Lamps ----------------------------------------------------------------------------------------------------------------------
for r in [bridge, spine, briefing, bunks, hall, engines] + slots:
    kit.lamps(r)

glb, blend = s.args()[0], s.args()[1]
tris = s.finish(glb, blend)
print("INTERIOR TRIANGLES", tris)
