"""CHV Atlas Benedict ("Big Ben") -- an Atlas-class carrier: the markers the game lays her rooms out from (kit.py) and the fittings
it uses in them. Left plain inside (you, 2026-12-08): the rooms and what the game works; nothing put about for show.

The biggest of them, and still short to walk (you, 2026-12-08: big is fine if it is convenient and makes sense): the bay in a ring of
corridors, four module slots down either side of it; everything else round the fore hall the ramp comes up into.
  deck 0  briefing room -12.0 .. -4.25  forward (starboard), the bunk room beside it (port)
          fore hall     -4.0 .. 3.25    a ramp out of her port side; the terminal and the lockers; the stair up; the bay's door aft
          the ring      3.5 .. 19.5     the bay, a corridor down either side of it, slots 1-4 (port) and 5-8 (starboard) outboard
          aft hall      19.75 .. 23.5   the bay's aft door; the engine room behind it (23.75 .. 30.0)
  deck 1  upper hall    -6.0 .. 3.25    the stair's top
          bridge        -12.0 .. -6.25  her nose, the windows under the overhang of her top deck

    blender --background --factory-startup --python atlas_interior.py -- <out.glb> <out.blend>
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import kit  # noqa: E402
import shiplib as s  # noqa: E402

s.reset()
pal = kit.interior_materials()
room, door, window = kit.room, kit.door, kit.window
D = kit.DECK
FW = 8.0                          # the forward rooms' half-width
LANE0, LANE1, OUT = 5.65, 7.15, 11.5   # the corridors beside the bay, the slots out to her sides
lit = []

# =========================================================================================================================
# Deck 0
# =========================================================================================================================
lit.append(room("bunks", -FW, -2.75, -12.0, -4.25))
lit.append(room("briefing", -2.5, FW, -12.0, -4.25))
hall = room("hall", -FW, FW, -4.0, 3.25)
door("bunks", -6.0, -4.8, -4.25, -4.0)
door("briefing", 2.15, 3.35, -4.25, -4.0)
kit.bay_markers()
lit.append(room("aft_hall", -OUT, OUT, 19.75, 23.5))
lit.append(room("engines", -6.0, 6.0, 23.75, 30.0))
door("engines", -1.2, 1.2, 23.5, 23.75)
slots = []
for sg in (-1.0, 1.0):
    def xs(a, c):
        return tuple(sorted((sg * a, sg * c)))
    side = "p" if sg < 0 else "s"
    lit.append(room("corridor_" + side, *xs(LANE0, LANE1), 3.5, 19.5))
    door("corridor_%s_f" % side, *xs(LANE0, LANE1), 3.25, 3.5)
    door("corridor_%s_a" % side, *xs(LANE0, LANE1), 19.5, 19.75)
    for k, (z0, z1) in enumerate(((3.5, 7.25), (7.5, 11.25), (11.5, 15.25), (15.5, 19.5))):
        n = k + 1 if sg < 0 else k + 5
        slots.append(room("slot_%d" % n, *xs(LANE1 + 0.25, OUT), z0, z1))
        door("slot_%d" % n, *xs(LANE1, LANE1 + 0.25), (z0 + z1) / 2 - 0.6, (z0 + z1) / 2 + 0.6)

# The way in: a wide ramp in the fore hall's floor against her port side, hinged inboard, swinging down and out.
RAMP = (-FW, -2.5, -2.75, 0.25)
kit.ramp("port", RAMP[0], RAMP[1], RAMP[2], RAMP[3], "-x")

# The stair up, along the fore hall's starboard wall, climbing forward; the well over it.
STAIR = (6.25, FW, 2.0, -1.75)    # x0, x1, its foot, its top
kit.stairs("up", ((STAIR[0] + STAIR[1]) / 2, 0.0, STAIR[2]), 180.0, STAIR[1] - STAIR[0])
kit.well("stair", STAIR[0], STAIR[1], STAIR[3], STAIR[2], 1)

# =========================================================================================================================
# Deck 1
# =========================================================================================================================
lit_upper = room("upper_hall", -1.0, FW, -6.0, 3.25, floor=D)
lit.append(room("bridge", -3.5, 3.5, -12.0, -6.25, floor=D))
door("bridge", -0.7, 0.7, -6.25, -6.0, floor=D)
kit.railing([(STAIR[0] - 0.05, STAIR[3] + 0.05), (STAIR[0] - 0.05, STAIR[2] + 0.05), (FW - 0.05, STAIR[2] + 0.05)], pal, y=D)

# =========================================================================================================================
# Windows (lined to her skin: atlas_hull.py)
# =========================================================================================================================
window("bridge_f", -3.0, 3.0, -12.25, -12.0, D + 0.9, D + 2.2)
kit.window_lining_z(-12.25, -12.48, -3.0, 3.0, D + 0.9, D + 2.2, pal)
window("bunks", -FW - 0.25, -FW, -10.0, -7.0, 1.2, 1.8)
kit.window_lining(-FW - 0.25, -8.46, -10.0, -7.0, 1.2, 1.8, pal)

kit.legs([(-6.5, -9.0), (6.5, -9.0), (-9.0, 26.0), (9.0, 26.0)])

# =========================================================================================================================
# The bridge: the helm across its front under the windows, two seats
# =========================================================================================================================
with kit.raised(D):
    kit.helm(2.3, -11.95, -11.2, pal)
    for x in (-0.9, 0.9):
        kit.seat((x, -10.3), 0.0, pal, tall=True)
s.socket("anchor_cockpit", (0.0, D, -7.5))

# =========================================================================================================================
# The briefing room: the screens on its forward wall, the table, its front aft to where the crew stand
# =========================================================================================================================
MID = (-2.5 + FW) / 2
for i, x in enumerate((MID - 2.6, MID + 2.6)):  # (each 2.4 wide: ShipMap kScreenWidth)
    s.socket("briefing_screen_%d" % i, (x, 1.6, -11.95), 0.0)
kit.nav_table(MID, -9.0, 180.0, pal)
s.socket("anchor_briefing", (MID, 0.0, -5.0))
kit.briefing_spots(MID - 1.5, -7.6, dx=1.0, dz=0.9)

# =========================================================================================================================
# The fore hall: rails along the ramp's hole, its control on a post at the hinge; the terminal, the lockers
# =========================================================================================================================
for z in (RAMP[2] - 0.05, RAMP[3] + 0.05):
    kit.railing([(RAMP[0] + 0.05, z), (RAMP[1] - 0.05, z)], pal)
s.box("control_post", (-2.35, 0.0, 0.4), (-2.05, 1.15, 0.7), pal["casing"], bevel=0.02)
kit.solid((-2.35, 0.0, 0.4), (-2.05, 1.15, 0.7))
OUTSIDE = ((-7.9, -1.15, 1.2), 90.0)  # atlas_hull.py's post under her port side by the ramp, facing out
kit.hatch_controls((-2.2, 1.3, 0.73), 0.0, OUTSIDE[0], OUTSIDE[1], (-7.0, 1.65, -3.97), 0.0)
kit.entry_kit(terminal=(-1.5, 0.1, -4.0, -3.45, 0.0), loadout_box=(2.0, 3.7, 2.7, 3.25), loadout_face="z0",
              suit=(-1.8, 3.25, 180.0), locker=(-3.0, 2.79, 0.0), ammo=[(4.4, 2.95, 0.0), (5.15, 2.95, 0.0)], pal=pal)

s.socket("anchor_engines", (0.0, 1.3, 40.0))

# --- Lamps ----------------------------------------------------------------------------------------------------------------------
for r in lit + slots:
    kit.lamps(r)
for r in (hall, lit_upper):
    kit.lamps(r, holes=[(STAIR[0], STAIR[1], STAIR[3], STAIR[2])])

glb, blend = s.args()[0], s.args()[1]
tris = s.finish(glb, blend)
print("INTERIOR TRIANGLES", tris)
