"""ESV Long Watch ("the Watch") -- a Meridian-class twin hull: the markers the game lays her rooms out from (kit.py) and the fittings
it uses in them. Lived in where people live and work (you, 2026-12-13: fittings.py), and each slot with what its module puts there.

Three hulls side by side, all on one deck (you, 2026-12-08: convenient, no useless space): the middle one round the bay, a short hull
either side of it with three module slots each, and links across fore and aft so the decks go round in a loop.
  middle     bridge      -13.0 .. -6.25  its nose
             hall        -6.0 .. 3.25    her meeting room: the screens on its forward wall, the table; the bay's door aft, a link to either side
             bay         3.5 .. 19.5     (the same in every ship)
             engine room 19.75 .. 25.0   the aft links to either side
  port       entry       -6.0 .. 0.75    a gangway out of her bow; the loadout room aft of it (1.0 .. 4.0); then a corridor aft past slots 1-3
  starboard  quarters    -6.0 .. 4.0     bunks; then a corridor aft past slots 4-6

    blender --background --factory-startup --python longwatch_interior.py -- <out.glb> <out.blend>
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
C = 5.4                 # the middle's half-width (the bay's)
IN, LANE, OUT = 9.25, 10.75, 14.5   # each side hull: its inner face, its corridor's outer side, its outer face
lit = []

# =========================================================================================================================
# The middle
# =========================================================================================================================
lit.append(room("bridge", -3.5, 3.5, -13.0, -6.25))
lit.append(room("hall", -C, C, -6.0, 3.25))
door("bridge", -0.7, 0.7, -6.25, -6.0)
kit.bay_markers()
lit.append(room("engines", -C, C, 19.75, 25.0))

# =========================================================================================================================
# The side hulls: a room at the bow, a corridor aft down the inner side, the slots outboard of it; links across to the middle
# =========================================================================================================================
slots = []
for sg in (-1.0, 1.0):
    def xs(a, c):
        return tuple(sorted((sg * a, sg * c)))
    side = "p" if sg < 0 else "s"
    x0, x1 = xs(IN, OUT)
    if sg < 0:
        # The entry, the loadout room aft of it, and the lane past that to the link and the corridor.
        lit.append(room("entry", x0, x1, -6.0, 0.75))
        lit.append(room("lane", -LANE, -IN, 1.0, 4.0))
        door("lane", -LANE, -IN, 0.75, 1.0)
        lit.append(room("ready", -OUT, -LANE - 0.25, 1.0, 4.0))
        door("ready", -LANE - 0.25, -LANE, 1.9, 3.1)
    else:
        lit.append(room("quarters", x0, x1, -6.0, 4.0))
    lx0, lx1 = xs(IN, LANE)
    lit.append(room("corridor_" + side, lx0, lx1, 4.25, 22.75))
    door("corridor_" + side, lx0, lx1, 4.0, 4.25)
    for k, (z0, z1) in enumerate(((4.25, 10.25), (10.5, 16.5), (16.75, 22.75))):
        n = k + 1 if sg < 0 else k + 4
        sx0, sx1 = xs(LANE + 0.25, OUT)
        slots.append(room("slot_%d" % n, sx0, sx1, z0, z1))
        dx0, dx1 = xs(LANE, LANE + 0.25)
        door("slot_%d" % n, dx0, dx1, (z0 + z1) / 2 - 0.6, (z0 + z1) / 2 + 0.6)
    # The links across: forward from the bow room to the hall, aft from the corridor to the engine room.
    for name, (z0, z1), (d0, d1) in (("link_f" + side, (1.25, 3.25), (1.65, 2.85)), ("link_a" + side, (20.5, 22.5), (20.9, 22.1))):
        k0, k1 = xs(C + 0.25, IN - 0.25)
        lit.append(room(name, k0, k1, z0, z1))
        door(name + "_in", *xs(C, C + 0.25), d0, d1)
        door(name + "_out", *xs(IN - 0.25, IN), d0, d1)

# The way in: a gangway out of the port hull's bow, hinged aft, its foot out under her bow.
RAMP = (-13.0, -10.5, -6.0, -0.5)
kit.ramp("bow", RAMP[0], RAMP[1], RAMP[2], RAMP[3], "-z", style="gangway")

# =========================================================================================================================
# Windows (lined to her skin: longwatch_hull.py)
# =========================================================================================================================
window("bridge_f", -2.8, 2.8, -13.25, -13.0, 0.9, 2.2)
kit.window_lining_z(-13.25, -13.48, -2.8, 2.8, 0.9, 2.2, pal)
for i, z0 in enumerate((-4.5, -0.5)):
    window("quarters_%d" % i, OUT, OUT + 0.25, z0, z0 + 2.0, 1.2, 1.8)
    kit.window_lining(OUT + 0.25, OUT + 0.73, z0, z0 + 2.0, 1.2, 1.8, pal)

kit.legs([(-11.9, 6.0), (11.9, 6.0), (-11.9, 20.0), (11.9, 20.0)])

# =========================================================================================================================
# The bridge: the helm across its front under the windows, two seats, the chart table behind them
# =========================================================================================================================
kit.helm(2.3, -12.95, -12.2, pal)
for x in (-0.9, 0.9):
    kit.seat((x, -11.3), 0.0, pal, tall=True)
kit.nav_table(0.0, -8.9, 180.0, pal)
s.socket("anchor_cockpit", (0.0, 0.0, -7.6))

# =========================================================================================================================
# The hall, her meeting room: the screens on its forward wall either side of the bridge's door, the table down its middle, the contract
# terminal to port
# =========================================================================================================================
for i, x in enumerate((-2.8, 2.8)):  # (each 2.4 wide: ShipMap kScreenWidth)
    s.socket("briefing_screen_%d" % i, (x, 1.6, -5.95), 0.0)
kit.meeting_table(0.0, -2.4, pal)
kit.contract_terminal(-C, -C + 0.6, -3.2, -1.6, -90.0, pal)
s.socket("anchor_briefing", (0.0, 0.0, 2.6))
kit.briefing_spots(-1.75, -3.5, dx=3.5, dz=0.75, along_z=True)  # (behind the chairs, either side)

# =========================================================================================================================
# The entry, kept clear: rails down the ramp's hole, its control at the hinge
# =========================================================================================================================
for x in (RAMP[0] - 0.05, RAMP[1] + 0.05):
    kit.railing([(x, RAMP[3] - 0.05), (x, RAMP[2] + 0.05)], pal)
OUTSIDE = ((-14.0, -1.15, -5.2), 180.0)  # longwatch_hull.py's post under the port hull's bow, facing forward
kit.hatch_controls((-12.4, 1.3, 0.75), 180.0, OUTSIDE[0], OUTSIDE[1], (-13.95, 1.65, -5.97), 0.0)

# =========================================================================================================================
# The loadout room, aft of the entry
# =========================================================================================================================
kit.loadout_room((-OUT, -OUT + 0.55, 1.75, 3.45), "x1", suit=(-13.2, 1.0, 0.0), locker=(-11.9, 1.46, 180.0),
                 ammo=[(-13.3, 3.7, 0.0), (-12.55, 3.7, 0.0)], pal=pal)

s.socket("anchor_engines", (0.0, 1.3, 34.0))

# =========================================================================================================================
# Lived in: the quarters (bunks forward, the galley and its table aft), the bridge's racks, the engine room, the slots
# =========================================================================================================================
for x, flip in ((10.35, False), (13.4, True)):
    with fit.at(x, -6.0, 180.0):
        fit.bunks(pal, flip=flip)
with fit.at(IN, -3.4, 90.0):
    fit.lockers(pal, 4, 0.42)
with fit.at(OUT, -3.5, -90.0):
    fit.desk(pal, 1.2)
with fit.at(13.1, 4.0, 0.0):
    fit.galley(pal, 2.6)
with fit.at(13.2, 0.7, 90.0):
    fit.mess_table(pal, 1.6)
for x in (-2.4, 2.4):
    with fit.at(x, -6.25, 0.0):
        fit.flight_rack(pal)
with fit.at(-IN, -2.6, -90.0):
    fit.boot_bench(pal, 2.4)
with fit.at(C, -1.8, -90.0):
    fit.boot_bench(pal, 2.4)
for sg in (-1.0, 1.0):
    with fit.at(sg * IN, 9.0, 90.0 if sg > 0 else -90.0):
        fit.grab_rail(pal, 6.0)
    with fit.at(sg * IN, 15.4, 90.0 if sg > 0 else -90.0):
        fit.extinguisher(pal)
    fit.ceiling_run(pal, dict(x0=0.0, x1=0.0, z0=4.25, z1=22.75, y1=kit.TOP), "z", sg * IN, sg, pipes=1)
fit.engine_room([r for r in lit if r["z0"] == 19.75 and r["x1"] == C][0], pal, doors=((20.9, 22.1),))
for n, r in enumerate(slots):
    fit.slot(n + 1, r, -1 if n < 3 else 1, pal)

# --- Lamps ----------------------------------------------------------------------------------------------------------------------
for r in lit + slots:
    kit.lamps(r)

glb, blend = s.args()[0], s.args()[1]
tris = s.finish(glb, blend)
print("INTERIOR TRIANGLES", tris)
