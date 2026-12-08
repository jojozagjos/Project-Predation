"""MV Galloway Star ("Gally") -- a Tarrant T-60 tower hauler: the markers the game lays her rooms out from (kit.py) and the fittings
it uses in them. Left plain inside (you, 2026-12-08): the rooms and what the game works; nothing put about for show.

A long low hull: four holds forward, the bay amidships, and a four-deck tower over her stern with the bridge across its top, out over
the bay and looking forward along the hatch covers. All of her stands within the pads' biggest ship (ShipSpec::kLargestShip).
  deck 0  keel        -36.0 .. -6.25  down the middle, four holds off it (two storeys each)
          ready room  -6.0 .. 3.25    forward of the bay: the briefing screens either side of its door, the table
          bay         3.5 .. 19.5     (the same in every ship)
          tower hall  19.75 .. 31.5   the way in: a ramp in its floor to port, swinging down and out; the terminal and lockers
          engine room 31.75 .. 42.0
  the tower (z 19.75 .. 35.5): the stair up its starboard side (a flight a deck, back and forth), the lift aft of it
          deck 1  mess
          deck 2  cabins
          deck 3  the bridge hall, and the bridge forward of it out over the bay, wider than her hull

    blender --background --factory-startup --python galloway_interior.py -- <out.glb> <out.blend>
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
HOLD = 5.6           # two storeys, as the bay
W = 6.0              # the holds' and the tower's half-width
TOWER = (19.75, 35.5)
HALL_END = 31.5      # the hall, the mess and the bridge hall end here; the engine room and the last cabins aft of it
lit = []             # rooms to light

# =========================================================================================================================
# Deck 0
# =========================================================================================================================
lit.append(room("ready", -W, W, -6.0, 3.25))
kit.bay_markers()
lit.append(room("keel", -1.0, 1.0, -36.0, -6.25))
door("ready", -0.7, 0.7, -6.25, -6.0)
for i, (x0, x1, z0, z1) in enumerate(((-W, -1.25, -36.0, -21.5), (-W, -1.25, -21.25, -6.25), (1.25, W, -36.0, -21.5), (1.25, W, -21.25, -6.25))):
    hold = room("hold_%d" % i, x0, x1, z0, z1, height=HOLD)
    a, c = (-1.25, -1.0) if x0 < 0 else (1.0, 1.25)
    door("hold_%d" % i, a, c, (z0 + z1) / 2 - 1.0, (z0 + z1) / 2 + 1.0)
    kit.lamps(hold, every=5.0)
lit.append(room("hall", -W, 1.95, TOWER[0], HALL_END))
lit.append(room("engines", -W, W, HALL_END + 0.25, 42.0))
door("engines", -1.2, 1.2, HALL_END, HALL_END + 0.25)
# The ramp: in the hall's floor against her port side, hinged inboard, swinging down and out to the ground beside her.
RAMP = (-W, -1.4, 21.5, 24.5)
kit.ramp("side", RAMP[0], RAMP[1], RAMP[2], RAMP[3], "-x")

# =========================================================================================================================
# The tower: the stair up its starboard side, the lift aft of it, rooms to port on every deck
# =========================================================================================================================
SX0, SX1 = 2.45, W            # the stair's room
LANE_A = (2.45, 3.7)          # flights 0-1 and 2-3, climbing forward
LANE_B = (4.75, W)            # flight 1-2, climbing aft
FRONT, BACK = 21.25, 25.0     # the flights' ends (landings forward of FRONT and aft of BACK)
SZ0, SZ1 = TOWER[0], 26.5
for deck in range(4):
    lit.append(room("stair_%d" % deck, SX0, SX1, SZ0, SZ1, floor=deck * D))
    # Its door to the rooms beside it: at the landing the next flight goes up from (aft on decks 0 and 2, forward on 1 and 3).
    z = (BACK + 0.15, BACK + 1.35) if deck % 2 == 0 else (SZ0 + 0.15, SZ0 + 1.35)
    door("stair_%d" % deck, 1.95, SX0, z[0], z[1], floor=deck * D)
for deck, lane, climb in ((0, LANE_A, "fwd"), (1, LANE_B, "aft"), (2, LANE_A, "fwd")):
    x = (lane[0] + lane[1]) / 2
    if climb == "fwd":
        kit.stairs("flight_%d" % deck, (x, deck * D, BACK), 180.0, lane[1] - lane[0])
    else:
        kit.stairs("flight_%d" % deck, (x, deck * D, FRONT), 0.0, lane[1] - lane[0])
    kit.well("flight_%d" % deck, lane[0], lane[1], FRONT, BACK, deck + 1)
    # Rails round the well on the deck it comes up to: along its inner side, and across the end nobody comes up at.
    y = (deck + 1) * D
    inner = lane[1] + 0.05 if lane == LANE_A else lane[0] - 0.05
    far = BACK + 0.05 if climb == "fwd" else FRONT - 0.05
    near = FRONT + 0.05 if climb == "fwd" else BACK - 0.05
    edge = lane[0] + 0.05 if lane == LANE_A else lane[1] - 0.05
    kit.railing([(inner, near), (inner, far), (edge, far)], pal, y=y)
kit.shaft("tower", 3.6, 29.1, 0, 3, "-x")

# --- Deck 1: the mess.  Deck 2: cabins off a corridor.  Deck 3: the bridge hall, and the bridge -------------------------------
lit.append(room("mess", -W, 1.95, TOWER[0], HALL_END, floor=D))
lit.append(room("corridor", -2.0, 1.95, TOWER[0], TOWER[1], floor=2 * D))
CABINS = [(-W, -2.25, 19.75, 23.5), (-W, -2.25, 23.75, 27.5), (-W, -2.25, 27.75, 31.5), (-W, -2.25, 31.75, 35.5), (2.45, W, 31.0, 35.5)]
for i, (x0, x1, z0, z1) in enumerate(CABINS):
    lit.append(room("cabin_%d" % i, x0, x1, z0, z1, floor=2 * D))
    if x0 < 0:
        door("cabin_%d" % i, -2.25, -2.0, z0 + 0.5, z0 + 1.5, floor=2 * D)
    else:
        door("cabin_%d" % i, 1.95, 2.45, z0 + 1.6, z0 + 2.6, floor=2 * D)
lit.append(room("bridge_hall", -W, 1.95, TOWER[0], HALL_END, floor=3 * D))
lit.append(room("bridge", -8.0, 8.0, 11.5, 19.5, floor=3 * D))
door("bridge", -0.7, 0.7, 19.5, 19.75, floor=3 * D)

# =========================================================================================================================
# Windows (lined to her skin, half a metre outside the rooms: galloway_hull.py)
# =========================================================================================================================
B = 3 * D
WINDOWS_X = [  # (x of the room's face, z0, z1, y0, y1)
    (-W, 20.5, 24.5, D + 1.1, D + 1.9), (-W, 26.5, 30.5, D + 1.1, D + 1.9),        # the mess
    (-W, 20.7, 22.3, 2 * D + 1.2, 2 * D + 1.8), (-W, 24.7, 26.3, 2 * D + 1.2, 2 * D + 1.8),
    (-W, 28.7, 30.3, 2 * D + 1.2, 2 * D + 1.8), (-W, 32.7, 34.3, 2 * D + 1.2, 2 * D + 1.8),   # the cabins
    (-W, 21.5, 29.5, B + 1.0, B + 2.0),                                              # the bridge hall
    (-8.0, 12.5, 18.5, B + 0.9, B + 2.3), (8.0, 12.5, 18.5, B + 0.9, B + 2.3),      # the bridge's wings
]
for i, (xf, z0, z1, y0, y1) in enumerate(WINDOWS_X):
    sg = -1.0 if xf < 0 else 1.0
    a, c = sorted((xf, xf + sg * 0.25))
    window("x_%d" % i, a, c, z0, z1, y0, y1)
    kit.window_lining(xf + sg * 0.25, xf + sg * 0.52, z0, z1, y0, y1, pal)
for i, (x0, x1) in enumerate(((-7.2, -2.6), (-2.2, 2.2), (2.6, 7.2))):  # the bridge's front, forward along her
    window("z_%d" % i, x0, x1, 11.25, 11.5, B + 0.9, B + 2.3)
    kit.window_lining_z(11.25, 10.98, x0, x1, B + 0.9, B + 2.3, pal)

kit.legs([(-5.5, -33.0), (5.5, -33.0), (-5.5, -12.0), (5.5, -12.0), (-5.0, 28.0), (5.0, 28.0), (-5.0, 39.5), (5.0, 39.5)])

# =========================================================================================================================
# The bridge: the helm across its front under the windows, two seats
# =========================================================================================================================
with kit.raised(B):
    kit.helm(2.3, 11.55, 12.3, pal)
    for x in (-0.9, 0.9):
        kit.seat((x, 13.2), 0.0, pal, tall=True)
s.socket("anchor_cockpit", (0.0, B, 16.5))

# =========================================================================================================================
# The ready room: the screens on its aft wall either side of the bay's door, the table, its front forward
# =========================================================================================================================
for i, x in enumerate((-2.7, 2.7)):
    s.socket("briefing_screen_%d" % i, (x, 1.6, 3.2), 0.0)
kit.nav_table(0.0, 0.2, 0.0, pal)
s.socket("anchor_briefing", (0.0, 0.0, -4.5))
kit.briefing_spots(-1.5, -1.6, dx=1.0, dz=-0.9)

# =========================================================================================================================
# The tower hall: rails along the ramp's hole, its control on a post at the hinge, the terminal, the lockers
# =========================================================================================================================
for z in (RAMP[2] - 0.05, RAMP[3] + 0.05):
    kit.railing([(-W + 0.05, z), (RAMP[1] - 0.05, z)], pal)
s.box("control_post", (-1.25, 0.0, 24.7), (-0.95, 1.15, 25.0), pal["casing"], bevel=0.02)
kit.solid((-1.25, 0.0, 24.7), (-0.95, 1.15, 25.0))
OUTSIDE = ((-6.1, -1.15, 20.7), 90.0)  # galloway_hull.py's post under her port side, by the ramp's forward corner, facing out
kit.hatch_controls((-0.93, 1.3, 24.85), -90.0, OUTSIDE[0], OUTSIDE[1], (-3.7, 1.65, 19.78), 180.0)
kit.entry_kit(terminal=(-5.0, -3.4, 30.95, 31.5, 0.0), loadout_box=(-W, -W + 0.55, 26.4, 28.1), loadout_face="x1",
              suit=(-W, 29.0, -90.0), locker=(-W + 0.46, 30.0, 90.0), ammo=[(-2.6, 31.2, 0.0), (-1.85, 31.2, 0.0)], pal=pal)

s.socket("anchor_engines", (0.0, 1.3, 54.0))

# --- Lamps (the stair's rooms' clear of their wells) --------------------------------------------------------------------------
for r in lit:
    if r["x0"] == SX0 and r["x1"] == SX1 and r["z0"] == SZ0:
        for z in (SZ0 + 0.75, SZ1 - 0.75):
            kit.lamp(4.22, r["y1"] - 0.04, z)
    else:
        kit.lamps(r)

glb, blend = s.args()[0], s.args()[1]
tris = s.finish(glb, blend)
print("INTERIOR TRIANGLES", tris)
