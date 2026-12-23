"""CHV Atlas Benedict ("Big Ben")"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fittings as fit  # noqa: E402
import kit  # noqa: E402
import shiplib as s  # noqa: E402

s.reset()
pal = fit.materials(kit.interior_materials())
room, door, window = kit.room, kit.door, kit.window
D = kit.DECK
FW = 8.0                          # the forward rooms' half-width
LANE0, LANE1, OUT = 5.65, 7.15, 11.5
lit = []

# Deck 0
lit.append(room("bunks", -FW, -2.75, -12.0, -4.25))
lit.append(room("briefing", -2.5, 4.25, -12.0, -4.25))
lit.append(room("ready", 4.5, FW, -12.0, -4.25))
hall = room("hall", -FW, FW, -4.0, 3.25)
door("bunks", -6.0, -4.8, -4.25, -4.0)
door("briefing", 0.25, 1.45, -4.25, -4.0)
door("ready", 4.75, 5.95, -4.25, -4.0)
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

# The way in
RAMP = (-FW, -2.5, -2.75, 0.25)
kit.ramp("port", RAMP[0], RAMP[1], RAMP[2], RAMP[3], "-x")

# The stair up, along the fore hall's starboard wall, climbing forward
STAIR = (6.25, FW, 2.0, -1.75)    # x0, x1, its foot, its top
kit.stairs("up", ((STAIR[0] + STAIR[1]) / 2, 0.0, STAIR[2]), 180.0, STAIR[1] - STAIR[0])
kit.well("stair", STAIR[0], STAIR[1], STAIR[3], STAIR[2], 1)

# Deck 1
lit_upper = room("upper_hall", -1.0, FW, -6.0, 3.25, floor=D)
lit.append(room("bridge", -3.5, 3.5, -12.0, -6.25, floor=D))
door("bridge", -0.7, 0.7, -6.25, -6.0, floor=D)
kit.railing([(STAIR[0] - 0.05, STAIR[3] + 0.05), (STAIR[0] - 0.05, STAIR[2] + 0.05), (FW - 0.05, STAIR[2] + 0.05)], pal, y=D)

# Windows
window("bridge_f", -3.0, 3.0, -12.25, -12.0, D + 0.9, D + 2.2)
kit.window_lining_z(-12.25, -12.34, -3.0, 3.0, D + 0.9, D + 2.2, pal)
window("bunks", -FW - 0.25, -FW, -10.0, -7.0, 1.2, 1.8)
kit.window_lining(-FW - 0.25, -9.05, -10.0, -7.0, 1.2, 1.8, pal)

kit.legs([(-6.5, -9.0), (6.5, -9.0), (-9.0, 26.0), (9.0, 26.0)])

# The bridge
with kit.raised(D):
    kit.helm(2.3, -11.95, -11.2, pal)
    for x in (-0.9, 0.9):
        kit.seat((x, -10.3), 0.0, pal, tall=True)
    kit.nav_table(0.0, -8.4, 180.0, pal)
s.socket("anchor_cockpit", (0.0, D, -7.3))

# The meeting room
MID = (-2.5 + 4.25) / 2
for i, x in enumerate((MID - 1.3, MID + 1.3)):  # Each 2.4 wide
    s.socket("briefing_screen_%d" % i, (x, 1.6, -11.95), 0.0)
kit.meeting_table(MID, -8.6, pal)
kit.contract_terminal(-2.5, -1.9, -9.4, -7.8, -90.0, pal)
s.socket("anchor_briefing", (MID, 0.0, -5.0))
kit.briefing_spots(MID - 1.5, -6.4, dx=1.0, dz=0.8)

# The fore hall, kept clear
OUTSIDE = ((-7.7, -1.15, 1.2), 90.0)
kit.hatch_controls(kit.control_stand(-2.15, 0.75, 0.0, pal), 0.0, OUTSIDE[0], OUTSIDE[1])

# The loadout room, off the hall to starboard
kit.loadout_room((FW - 0.55, FW, -7.6, -5.9), "x0", suit=(FW, -9.2, 90.0), locker=(4.96, -9.6, 90.0),
                 ammo=[(5.5, -11.7, 180.0), (6.25, -11.7, 180.0)], pal=pal)
with fit.at(4.5, -7.2, 90.0):
    fit.boot_bench(pal, 2.4)

s.socket("anchor_engines", (0.0, 1.3, 40.0))

# Lived in: the bunk room, the mess in the upper hall, the bridge's racks
for x, flip in ((-6.9, False), (-3.85, True)):
    with fit.at(x, -12.0, 180.0):
        fit.bunks(pal, flip=flip)
with fit.at(-2.75, -9.2, -90.0):
    fit.bunks(pal)
with fit.at(-FW, -8.5, 90.0):
    fit.desk(pal, 1.4)
with fit.at(-2.75, -6.9, -90.0):
    fit.lockers(pal, 4, 0.42)
with fit.at(-3.75, -4.25, 0.0):
    fit.lockers(pal, 3, 0.42)
with kit.raised(D):
    with fit.at(2.2, 3.25, 0.0):
        fit.galley(pal, 4.0)
    for x in (2.6, 4.9):
        with fit.at(x, -3.0, 90.0):
            fit.mess_table(pal, 1.8)
    for x in (-2.4, 2.4):
        with fit.at(x, -6.25, 0.0):
            fit.flight_rack(pal)
    with fit.at(-1.0, -0.6, 90.0):
        fit.grab_rail(pal, 4.0)
    with fit.at(-1.0, 2.2, 90.0):
        fit.extinguisher(pal)
for sg in (-1.0, 1.0):
    with fit.at(sg * LANE0, 11.5, 90.0 if sg > 0 else -90.0):
        fit.grab_rail(pal, 12.0)
    with fit.at(sg * LANE0, 18.3, 90.0 if sg > 0 else -90.0):
        fit.extinguisher(pal)
    fit.ceiling_run(pal, dict(x0=0.0, x1=0.0, z0=3.5, z1=19.5, y1=kit.TOP), "z", sg * LANE0, sg, pipes=1)
    with fit.at(sg * 9.0, 23.5, 0.0):
        fit.cabinet_row(pal, 4, 0.7)
    with fit.at(sg * 9.4, 19.75, 180.0):
        fit.tool_wall(pal, 2.4)
fit.engine_room([r for r in lit if r["z1"] == 30.0][0], pal, 4.4)
for n, r in enumerate(slots):
    fit.slot(n + 1, r, -1 if n < 4 else 1, pal)

for r in lit + slots:
    kit.lamps(r)
for r in (hall, lit_upper):
    kit.lamps(r, holes=[(STAIR[0], STAIR[1], STAIR[3], STAIR[2])])

glb, blend = s.args()[0], s.args()[1]
tris = s.finish(glb, blend, bay=True)
print("INTERIOR TRIANGLES", tris)
