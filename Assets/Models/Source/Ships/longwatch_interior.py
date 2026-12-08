"""ESV Long Watch ("the Watch") -- a Meridian-class twin hull: the markers the game lays her rooms out from (kit.py) and the fittings
it uses in them. Left plain inside (you, 2026-12-08): the rooms and what the game works; nothing put about for show.

Two long hulls side by side, fifteen metres either way of her middle, and between them the bay with a briefing hall forward of it,
corridors across to the hulls fore and aft, and her command pod up over the hall.
  the middle  briefing hall -12.0 .. 3.25  the screens on its forward wall, the table; a flight up its port side
              bay           3.5 .. 19.5    (the same in every ship)
              engineering   19.75 .. 28.0
              upper hall    (deck 1) over the briefing hall; a ladder up its starboard wall to the bridge
              bridge        (deck 2) -12 .. -2, +-6
  the links   across to the hulls at -8 .. -5 (forward) and 22 .. 25 (aft)
  port hull   the working rooms off a corridor down its inner side; at its stern the entry, a ramp down out of her stern
  starboard   the crew's: the mess, a dozen cabins, the lounge, the washroom

    blender --background --factory-startup --python longwatch_interior.py -- <out.glb> <out.blend>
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
C = 5.4              # the middle's half-width (the bay's)
IN, OUT = 10.5, 19.5 # the hulls' inner and outer faces
WAY = 12.5           # the hulls' corridors, along their inner sides
BOW, STERN = -40.0, 42.0
lit = []

# =========================================================================================================================
# The middle
# =========================================================================================================================
lit.append(room("briefing", -C, C, -12.0, 3.25))
kit.bay_markers()
lit.append(room("engineering", -C, C, 19.75, 28.0))
lit.append(room("upper", -C, C, -12.0, 3.25, floor=D))
lit.append(room("bridge", -6.0, 6.0, -12.0, -2.0, floor=2 * D))
# The flight up the briefing hall's port side, climbing forward; the well over it in the upper hall's floor.
kit.stairs("upper", (-4.8, 0.0, 2.5), 180.0, 1.2)
kit.well("upper", -C, -4.2, -1.25, 2.5, 1)
kit.railing([(-4.15, -1.2), (-4.15, 2.55), (-C + 0.05, 2.55)], pal, y=D)
# The ladder up the upper hall's starboard wall into the bridge, through a hatch in its floor.
LADDER_Z = -2.8
kit.ladder("bridge", (C, D, LADDER_Z), 90.0)
kit.ladder_rails(C, LADDER_Z, 90.0, D, 2 * D, pal)
kit.well("ladder", 4.5, C, LADDER_Z - 0.45, LADDER_Z + 0.45, 2)
for z in (LADDER_Z - 0.5, LADDER_Z + 0.5):
    kit.railing([(4.45, z), (C - 0.05, z)], pal, y=2 * D)

# --- The links across to the hulls --------------------------------------------------------------------------------------------
for sg in (-1.0, 1.0):
    for name, z0, z1 in (("fore", -8.0, -5.0), ("aft", 22.0, 25.0)):
        a, c = sorted((sg * (C + 0.25), sg * (IN - 0.25)))
        lit.append(room("link_%s_%s" % (name, "p" if sg < 0 else "s"), a, c, z0, z1))
        for x in (C, IN - 0.25):
            p, q = sorted((sg * x, sg * (x + 0.25)))
            door("link_%s_%s_%d" % (name, "p" if sg < 0 else "s", int(x)), p, q, z0 + 0.8, z1 - 0.8)

# =========================================================================================================================
# The port hull: its corridor, the working rooms outboard of it, the entry at its stern
# =========================================================================================================================
lit.append(room("port_way", -WAY, -IN, BOW, 30.0))
PORT_ROOMS = [("port_stores", BOW, -28.25), ("medbay", -28.0, -16.25), ("armoury", -16.0, -4.25), ("port_workshop", -4.0, 7.75),
              ("port_hold", 8.0, 19.75), ("port_lockers", 20.0, 30.0)]
for name, z0, z1 in PORT_ROOMS:
    lit.append(room(name, -OUT, -WAY - 0.25, z0, z1))
    door(name, -WAY - 0.25, -WAY, z0 + 1.0, z0 + 2.4)
ENTRY = (30.25, STERN)
lit.append(room("entry", -OUT, -IN, ENTRY[0], ENTRY[1]))
door("entry", -WAY + 0.2, -IN - 0.2, 30.0, 30.25)
RAMP = (-16.5, -13.5, 36.0, STERN)
kit.ramp("stern", RAMP[0], RAMP[1], RAMP[2], RAMP[3], "+z")

# =========================================================================================================================
# The starboard hull: the crew's
# =========================================================================================================================
lit.append(room("stbd_way", IN, WAY, BOW, STERN))
STBD_ROOMS = [("mess", BOW, -28.25)] + [("cabin_%d" % i, -28.0 + 4.0 * i, -24.25 + 4.0 * i) for i in range(6)] + \
    [("lounge", -4.0, 7.75)] + [("cabin_%d" % (6 + i), 8.0 + 4.0 * i, 11.75 + 4.0 * i) for i in range(6)] + [("washroom", 32.0, STERN)]
for name, z0, z1 in STBD_ROOMS:
    lit.append(room(name, WAY + 0.25, OUT, z0, z1))
    door(name, WAY, WAY + 0.25, z0 + 0.6, z0 + 1.8)

# =========================================================================================================================
# Windows (lined to her skins, half a metre outside the rooms: longwatch_hull.py)
# =========================================================================================================================
WINDOWS_X = [(-OUT, -26.5, -23.0, 1.1, 1.9), (-OUT, -10.0, -6.0, 1.1, 1.9), (-OUT, 0.0, 4.0, 1.1, 1.9),          # medbay, armoury, workshop
             (OUT, -37.0, -31.0, 1.1, 1.9), (OUT, -1.5, 5.5, 1.1, 1.9)]                                       # mess, lounge
for i in range(12):
    z0 = (-28.0 if i < 6 else 8.0) + 4.0 * (i % 6)
    WINDOWS_X.append((OUT, z0 + 1.8, z0 + 3.0, 1.25, 1.85))
for xf in (-C, C):
    WINDOWS_X.append((xf, -11.0, -4.0, D + 1.1, D + 1.9))                                                      # the upper hall
for xf in (-6.0, 6.0):
    WINDOWS_X.append((xf, -11.0, -3.0, 2 * D + 0.9, 2 * D + 2.2))                                              # the bridge
for i, (xf, z0, z1, y0, y1) in enumerate(WINDOWS_X):
    sg = -1.0 if xf < 0 else 1.0
    a, c = sorted((xf, xf + sg * 0.25))
    window("x_%d" % i, a, c, z0, z1, y0, y1)
    kit.window_lining(xf + sg * 0.25, xf + sg * 0.52, z0, z1, y0, y1, pal)
for x0, x1 in ((-5.4, -1.9), (-1.5, 1.5), (1.9, 5.4)):
    window("bridge_f_%d" % int(x0), x0, x1, -12.25, -12.0, 2 * D + 0.9, 2 * D + 2.2)
    kit.window_lining_z(-12.25, -12.52, x0, x1, 2 * D + 0.9, 2 * D + 2.2, pal)

kit.legs([(-15.0, -32.0), (15.0, -32.0), (-15.0, -10.0), (15.0, -10.0), (-15.0, 12.0), (15.0, 12.0), (-15.0, 26.0), (15.0, 26.0)])

# =========================================================================================================================
# The bridge: the helm across its front, two seats
# =========================================================================================================================
with kit.raised(2 * D):
    kit.helm(2.3, -11.95, -11.2, pal)
    for x in (-0.9, 0.9):
        kit.seat((x, -10.3), 0.0, pal, tall=True)
s.socket("anchor_cockpit", (0.0, 2 * D, -6.5))

# =========================================================================================================================
# The briefing hall: the screens on its forward wall, the table, its front aft
# =========================================================================================================================
for i, x in enumerate((-3.0, 3.0)):
    s.socket("briefing_screen_%d" % i, (x, 1.6, -11.95), 180.0)
kit.nav_table(0.0, -7.0, 180.0, pal)
s.socket("anchor_briefing", (0.0, 0.0, 0.5))
kit.briefing_spots(-1.5, -4.6, dx=1.0, dz=0.9)

# =========================================================================================================================
# The entry: rails along the ramp's hole, its control on a post at the hinge, the terminal, the lockers
# =========================================================================================================================
for x in (RAMP[0] - 0.05, RAMP[1] + 0.05):
    kit.railing([(x, RAMP[2] + 0.05), (x, RAMP[3] - 0.05)], pal)
s.box("control_post", (-13.3, 0.0, 35.45), (-13.0, 1.15, 35.75), pal["casing"], bevel=0.02)
kit.solid((-13.3, 0.0, 35.45), (-13.0, 1.15, 35.75))
OUTSIDE = ((-12.0, -1.15, 41.6), 180.0)  # longwatch_hull.py's post under her port stern, facing aft to whoever comes to the ramp
kit.hatch_controls((-13.15, 1.3, 35.43), 0.0, OUTSIDE[0], OUTSIDE[1], (-IN - 0.03, 1.65, 37.0), 90.0)
kit.entry_kit(terminal=(-OUT, -OUT + 0.6, 31.0, 32.6, -90.0), loadout_box=(-OUT, -OUT + 0.55, 33.2, 34.9), loadout_face="x1",
              suit=(-OUT, 35.6, -90.0), locker=(-OUT + 0.46, 36.6, 90.0), ammo=[(-11.0, 39.6, 90.0), (-11.0, 40.35, 90.0)], pal=pal)

s.socket("anchor_engines", (0.0, 1.3, 58.0))

for r in lit:
    if r["x0"] == -C and r["y0"] == 0.0 and r["z0"] == -12.0:
        # (the briefing hall's lamps clear of the flight's well)
        for x in (-2.4, 2.4):
            for z in (-9.0, -4.0, 1.0):
                kit.lamp(x, r["y1"] - 0.04, z)
    elif r["x0"] == -C and r["y0"] == D:
        for x in (-2.0, 2.5):
            for z in (-9.0, -4.0, 1.0):
                kit.lamp(x, r["y1"] - 0.04, z)
    else:
        kit.lamps(r)

glb, blend = s.args()[0], s.args()[1]
tris = s.finish(glb, blend)
print("INTERIOR TRIANGLES", tris)
