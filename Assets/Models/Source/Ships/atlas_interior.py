"""CHV Atlas Benedict ("Big Ben") -- an Atlas-class carrier: the markers the game lays her rooms out from (kit.py) and the fittings
it uses in them. Left plain inside (you, 2026-12-08): the rooms and what the game works; nothing put about for show.

The biggest of them: a broad flat hull three decks deep, engine sponsons out either side aft, and an island over her starboard side
with the bridge on top. The bay in the middle of her, halls either side of it and galleries over those looking down into it -- the
briefing room is the starboard gallery. In by two ramps, one either side amidships, swinging down and out; a lift up the island
from the bottom deck to the bridge, another in the middle aft; stairs up beside the bay and from the lobby. The bands along her and
her windows are in atlas_plan.py, which her hull reads too.

    blender --background --factory-startup --python atlas_interior.py -- <out.glb> <out.blend>
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import atlas_plan as p  # noqa: E402
import kit  # noqa: E402
import shiplib as s  # noqa: E402

s.reset()
pal = kit.interior_materials()
room, door, window = kit.room, kit.door, kit.window
D = kit.DECK
HW = p.HW
C = 5.4              # the bay's half-width
K = 1.5              # the corridors' half-width
lit = []             # (room, holes over it its lamps keep clear of)


def lit_room(r, holes=()):
    lit.append((r, holes))
    return r


def side_rooms(deck, names):
    """Either side of the corridor down her middle in bands B, C, D (and E to port), each with its door off the corridor."""
    floor = deck * D
    for (band, port, stbd) in names:
        lit_room(room(port, -HW, -K - 0.25, band[0], band[1], floor=floor))
        door(port, -K - 0.25, -K, band[0] + 1.0, band[0] + 2.4, floor=floor)
        if stbd is not None:
            lit_room(room(stbd, K + 0.25, HW, band[0], band[1], floor=floor))
            door(stbd, K, K + 0.25, band[0] + 1.0, band[0] + 2.4, floor=floor)


def lift_lobby(deck, name=None):
    """The island lift's lobby on a deck: in front of its doors, out to her side; its doors to the rooms fore and aft of it."""
    r = lit_room(room(name or "island_lobby_%d" % deck, C + 0.25, HW, p.E[0], p.E[1], floor=deck * D))
    if deck <= 2:
        door("island_lobby_%d_aft" % deck, 9.0, 10.5, p.E[1], p.E[1] + 0.25, floor=deck * D)
        door("island_lobby_%d_fwd" % deck, 9.0, 10.5, p.E[0] - 0.25, p.E[0], floor=deck * D)
    return r


# =========================================================================================================================
# Deck 0
# =========================================================================================================================
lit_room(room("forepeak", -10.0, 10.0, p.A[0], p.A[1]))
door("forepeak", -1.0, 1.0, p.A[1], p.A[1] + 0.25)
lit_room(room("keel", -K, K, p.B[0], p.E[1]))
side_rooms(0, [(p.B, "store_p", "store_s"), (p.C, "workshop", "armoury"), (p.Dn, "medbay", "lab"), (p.E, "lockers", None)])
lift_lobby(0)
lit_room(room("fore_hall", -C, C, p.F[0], p.F[1]))
door("fore_hall", -1.0, 1.0, p.E[1], p.F[0])
for sg, name in ((-1.0, "fore_p"), (1.0, "fore_s")):
    a, c = sorted((sg * (C + 0.25), sg * HW))
    lit_room(room(name, a, c, p.F[0], p.F[1]))
    d0, d1 = sorted((sg * C, sg * (C + 0.25)))
    door(name, d0, d1, -3.0, -1.5)
kit.bay_markers()
# The halls beside the bay, each with a stair up its outboard wall into the gallery over it.
STAIR_P = (-12.6, 8.0, 0.0)      # (x, foot z, yaw): climbing aft
STAIR_S = (12.6, 15.75, 180.0)   # climbing forward
WELL_P = (-HW, -11.75, 8.0, 11.75)
WELL_S = (11.75, HW, 12.0, 15.75)
for sg, name, (sx, sz, syaw), well in ((-1.0, "bayside_p", STAIR_P, WELL_P), (1.0, "bayside_s", STAIR_S, WELL_S)):
    a, c = sorted((sg * (C + 0.25), sg * HW))
    lit_room(room(name, a, c, p.G[0], p.G[1]), [well])
    d0, d1 = sorted((sg * 8.5, sg * 10.5))
    door(name + "_fwd", d0, d1, p.F[1], p.G[0])
    door(name + "_aft", d0, d1, p.G[1], p.H[0])
    kit.stairs(name, (sx, 0.0, sz), syaw, 1.6)
    kit.well(name, well[0], well[1], well[2], well[3], 1)
# Aft of the bay: the aft hall (the bay's aft door; the middle lift's doors), the ramp halls either side, the engine hall.
lit_room(room("aft_hall", -C, C, p.H[0], 26.25))
kit.shaft("middle", p.MIDDLE_LIFT[0], p.MIDDLE_LIFT[1], 0, 2, "-z")
for sg, name in ((-1.0, "ramp_hall_p"), (1.0, "ramp_hall_s")):
    a, c = sorted((sg * (C + 0.25), sg * HW))
    lit_room(room(name, a, c, p.H[0], p.H[1]))
    d0, d1 = sorted((sg * C, sg * (C + 0.25)))
    door(name, d0, d1, 20.5, 22.0)
    e0, e1 = sorted((sg * 6.0, sg * 7.5))
    door(name + "_aft", e0, e1, p.H[1], p.I[0])
for i, (x0, x1, z0, z1) in enumerate(p.RAMPS):
    kit.ramp("side_%d" % i, x0, x1, z0, z1, "-x" if x0 < 0 else "+x")
    inner = x1 - 0.05 if x0 < 0 else x0 + 0.05
    outer = x0 + 0.05 if x0 < 0 else x1 - 0.05
    for z in (z0 - 0.05, z1 + 0.05):
        kit.railing([(outer, z), (inner, z)], pal)
engines = room("engines", -HW, HW, p.I[0], p.I[1], height=5.6)
kit.lamps(engines, every=6.5)

# =========================================================================================================================
# Deck 1
# =========================================================================================================================
lit_room(room("bow_deck", -10.0, 10.0, p.A[0], p.A[1], floor=D))
door("bow_deck", -1.0, 1.0, p.A[1], p.A[1] + 0.25, floor=D)
lit_room(room("corridor_1", -K, K, p.B[0], p.E[1], floor=D))
side_rooms(1, [(p.B, "mess", "galley"), (p.C, "wardroom", "rec_room"), (p.Dn, "quarters_p", "quarters_s"), (p.E, "washroom", None)])
lift_lobby(1)
LOBBY_WELL = (-4.8, -3.2, -1.25, 2.5)
lit_room(room("lobby", -HW, HW, p.F[0], p.F[1], floor=D), [LOBBY_WELL])
door("lobby", -1.0, 1.0, p.E[1], p.F[0], floor=D)
for sg, name in ((-1.0, "gallery"), (1.0, "briefing")):
    a, c = sorted((sg * (C + 0.25), sg * HW))
    lit_room(room(name, a, c, p.G[0], p.G[1], floor=D))
    d0, d1 = sorted((sg * 8.5, sg * 10.5))
    door(name + "_fwd", d0, d1, p.F[1], p.G[0], floor=D)
    door(name + "_aft", d0, d1, p.G[1], p.H[0], floor=D)
    # Windows down into the bay.
    for z0, z1 in ((4.5, 10.5), (12.5, 18.5)):
        w0, w1 = sorted((sg * C, sg * (C + 0.25)))
        window("bay_%s_%d" % (name, int(z0)), w0, w1, z0, z1, D + 0.9, D + 2.2)
# Rails round the stairs' wells where they come up.
kit.railing([(-11.7, 11.7), (-11.7, 7.95), (-HW + 0.05, 7.95)], pal, y=D)
kit.railing([(11.7, 12.05), (11.7, 15.8), (HW - 0.05, 15.8)], pal, y=D)
# The flight from the lobby up into the operations hall, climbing forward.
kit.stairs("lobby", (-4.0, D, 2.5), 180.0, 1.6)
kit.well("lobby", LOBBY_WELL[0], LOBBY_WELL[1], LOBBY_WELL[2], LOBBY_WELL[3], 2)
kit.railing([(-3.15, -1.2), (-3.15, 2.55), (-4.85, 2.55), (-4.85, -1.2)], pal, y=2 * D)
lit_room(room("aft_1", -C, C, p.H[0], 26.25, floor=D))
for sg, name in ((-1.0, "aft_p_1"), (1.0, "aft_s_1")):
    a, c = sorted((sg * (C + 0.25), sg * HW))
    lit_room(room(name, a, c, p.H[0], p.H[1], floor=D))
    d0, d1 = sorted((sg * C, sg * (C + 0.25)))
    door(name, d0, d1, 21.0, 22.5, floor=D)

# =========================================================================================================================
# Deck 2
# =========================================================================================================================
lit_room(room("observation", -10.0, 10.0, p.A[0], p.A[1], floor=2 * D))
door("observation", -1.0, 1.0, p.A[1], p.A[1] + 0.25, floor=2 * D)
lit_room(room("corridor_2", -K, K, p.B[0], p.E[1], floor=2 * D))
side_rooms(2, [(p.B, "chart_room", "comms"), (p.C, "officers_p", "officers_s"), (p.Dn, "cabins_p", "cabins_s"), (p.E, "stores_2", None)])
lift_lobby(2)
lit_room(room("operations", -HW, HW, p.F[0], p.G[1], floor=2 * D))
door("operations", -1.0, 1.0, p.E[1], p.F[0], floor=2 * D)
lit_room(room("aft_2", -C, C, p.H[0], 26.25, floor=2 * D))
door("aft_2", -1.0, 1.0, p.G[1], p.H[0], floor=2 * D)
for sg, name in ((-1.0, "aft_p_2"), (1.0, "aft_s_2")):
    a, c = sorted((sg * (C + 0.25), sg * HW))
    lit_room(room(name, a, c, p.H[0], p.H[1], floor=2 * D))
    d0, d1 = sorted((sg * 8.5, sg * 10.5))
    door(name + "_fwd", d0, d1, p.G[1], p.H[0], floor=2 * D)
    door(name + "_aft", d0, d1, p.H[1], p.I[0], floor=2 * D)
lit_room(room("machinery", -HW, HW, p.I[0], p.I[1], floor=2 * D))

# =========================================================================================================================
# The island: its lift from the bottom deck to the bridge; on deck 3 its hall, on deck 4 the bridge
# =========================================================================================================================
kit.shaft("island", p.LIFT[0], p.LIFT[1], 0, 4, "+x")
lift_lobby(3)
lit_room(room("island_hall", p.ISLAND_IN, HW, p.F[0], p.F[1], floor=3 * D))
door("island_hall", 9.0, 10.5, p.E[1], p.F[0], floor=3 * D)
lit_room(room("bridge", C + 0.25, HW, p.E[0], p.E[1], floor=4 * D))
BX = (C + 0.25 + HW) / 2
with kit.raised(4 * D, x=BX):
    kit.helm(2.3, p.E[0] + 0.05, p.E[0] + 0.8, pal)
    for x in (-0.9, 0.9):
        kit.seat((x, p.E[0] + 1.7), 0.0, pal, tall=True)
s.socket("anchor_cockpit", (BX, 4 * D, -9.0))

# =========================================================================================================================
# Windows (lined to her skin: atlas_plan.py, atlas_hull.py)
# =========================================================================================================================
for i, (xf, z0, z1, y0, y1) in enumerate(p.SIDE + p.ISLAND_SIDE):
    sg = -1.0 if xf < 0 or (xf == p.ISLAND_IN) else 1.0
    a, c = sorted((xf, xf + sg * 0.25))
    window("x_%d" % i, a, c, z0, z1, y0, y1)
    kit.window_lining(xf + sg * 0.25, xf + sg * p.SKIN, z0, z1, y0, y1, pal)
for i, (zf, x0, x1, y0, y1) in enumerate(p.FORWARD):
    window("z_%d" % i, x0, x1, zf - 0.25, zf, y0, y1)
    kit.window_lining_z(zf - 0.25, zf - p.SKIN, x0, x1, y0, y1, pal)
for i, (zf, x0, x1, y0, y1) in enumerate(p.AFTWARD):
    window("a_%d" % i, x0, x1, zf, zf + 0.25, y0, y1)
    kit.window_lining_z(zf + 0.25, zf + p.SKIN, x0, x1, y0, y1, pal)

kit.legs([(-10.5, -56.0), (10.5, -56.0), (-10.5, -28.0), (10.5, -28.0), (-10.5, 12.0), (10.5, 12.0), (-10.5, 38.0), (10.5, 38.0)])

# =========================================================================================================================
# The briefing room: the starboard gallery -- the screens on its outboard wall, the table before them, the bay behind the crew
# =========================================================================================================================
with kit.raised(D):
    for i, z in enumerate((6.6, 9.4)):  # (each 2.4 wide: ShipMap kScreenWidth)
        s.socket("briefing_screen_%d" % i, (HW - 0.05, 1.6, z), 90.0)
    kit.nav_table(11.0, 8.0, -90.0, pal)
    kit.briefing_spots(8.6, 6.8, dx=0.6, dz=0.8, along_z=True)
s.socket("anchor_briefing", (7.0, D, 16.5))

# =========================================================================================================================
# The port ramp hall: rails along the holes (above), the control on a post at the port ramp's hinge, the terminal, the lockers.
# Both ramps go down and up together.
# =========================================================================================================================
s.box("control_post", (-7.85, 0.0, 26.25), (-7.55, 1.15, 26.55), pal["casing"], bevel=0.02)
kit.solid((-7.85, 0.0, 26.25), (-7.55, 1.15, 26.55))
OUTSIDE = ((-13.6, -1.15, 21.9), 90.0)  # atlas_hull.py's post under her port side, by the ramp's forward corner, facing out
kit.hatch_controls((-7.53, 1.3, 26.4), -90.0, OUTSIDE[0], OUTSIDE[1], (-9.0, 1.65, p.H[1] - 0.03), 180.0)
kit.entry_kit(terminal=(-13.0, -11.4, p.H[1] - 0.55, p.H[1], 180.0), loadout_box=(-HW, -HW + 0.55, 26.7, 28.4), loadout_face="x1",
              suit=(-HW, 20.6, -90.0), locker=(-HW + 0.46, 21.6, 90.0), ammo=[(-10.6, p.H[1] - 0.3, 0.0), (-9.85, p.H[1] - 0.3, 0.0)], pal=pal)

s.socket("anchor_engines", (0.0, 1.3, 58.0))

# --- Lamps, clear of the holes over the rooms -----------------------------------------------------------------------------------
for r, holes in lit:
    kit.lamps(r, every=6.5, holes=holes)   # (her rooms big: lamps further apart than the smaller ships')

glb, blend = s.args()[0], s.args()[1]
tris = s.finish(glb, blend)
print("INTERIOR TRIANGLES", tris)
