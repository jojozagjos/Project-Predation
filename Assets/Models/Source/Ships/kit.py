"""What the later ships' scripts share (Corwin's Lantern, the Galloway Star, the Long Watch, the Atlas Benedict).

Their rooms are the game's to build (Game/World/ShipLayout.cpp): a script marks each room, doorway, window, stairwell, flight
and ladder with a hidden box, and the game puts the walls round the rooms (a quarter of a metre thick, outside each room's
faces), the floors and ceilings in them, and leaves gaps where the doorways and windows are. Decks are three metres apart
(0, 3, 6); a room's ceiling is its own height, the floor over it at the next deck. Everything on a 5 cm grid.

The bay is the same in every ship -- the shuttle is: +-5.4 across, z 3.5 to 19.5, 5.6 tall, its pressure doors 1.4 wide at
x 0 in its bulkheads (3.25-3.5 and 19.5-19.75), its floor doors +-4.5 by 4.5 to 18.5. The boarding hatch is 1.4 long, 2.2
tall, in a port wall a room's face; the hull's skin there half a metre outside the room (the wall and a gap).

The game reads from every ship's fittings (besides the markers):
  helm, panel_nav, panel_comms, panel_bay, terminal_screen, loadout_screen, console, briefing_screen_0/1,
  hatch_control_0/1, spawn_0..7, suit_locker, locker, ammo_0/1, anchor_cockpit, anchor_briefing, anchor_hangar,
  anchor_engines, leg_0..7, sit (every seat: kit.sit), lamp_ceiling_*, lamp_wall_*, lamp_flood_*

Every ship's outside is painted the same way (hull_materials: the starter's paints, by the names the game recolours with the crew's
colours). Inside, furnished where people live and work (you, 2026-12-13): fittings.py.
"""

import math

import shiplib as s

DOOR_TOP = 2.2
TOP = 2.7
DECK = 3.0
WALL = 0.25
BAY = dict(x0=-5.4, x1=5.4, z0=3.5, z1=19.5, top=5.6)


def _mark(prefix, name, lo, hi, yaw=0.0):
    centre = tuple((a + c) / 2 for a, c in zip(lo, hi))
    size = tuple(abs(c - a) for a, c in zip(lo, hi))
    return s.boxpart(prefix + name, centre, size, yaw=yaw, hidden=True)


def room(name, x0, x1, z0, z1, floor=0.0, height=TOP):
    """A room, inside its walls: the game builds them round it."""
    _mark("room_", name, (x0, floor, z0), (x1, floor + height, z1))
    return dict(x0=x0, x1=x1, z0=z0, z1=z1, y0=floor, y1=floor + height)


def door(name, x0, x1, z0, z1, floor=0.0, top=DOOR_TOP):
    """A doorway through a wall, face to face across it."""
    _mark("door_", name, (x0, floor, z0), (x1, floor + top, z1))


def window(name, x0, x1, z0, z1, y0, y1):
    _mark("window_", name, (x0, y0, z0), (x1, y1, z1))


def well(name, x0, x1, z0, z1, deck):
    """A hole through the floor of a deck and the ceiling under it."""
    y = deck * DECK
    _mark("well_", name, (x0, y - 0.4, z0), (x1, y + 0.1, z1))


def stairs(name, foot, yaw, width, rise=DECK, run=3.75):
    """A flight from the front of its bottom step (foot, on the floor), climbing yaw (0 towards +z, 90 towards -x: the box's own +z,
    as shiplib turns it -- the game reads the way from the box)."""
    d = s.game_matrix((0, 0, 0), yaw).to_3x3() @ s.Vector((0.0, 0.0, 1.0))
    centre = (foot[0] + d.x * run / 2, foot[1] + rise / 2, foot[2] + d.z * run / 2)
    s.boxpart("stairs_" + name, centre, (width, rise, run), yaw=yaw, hidden=True)
    return d


def ladder(name, foot, yaw, height=DECK, width=0.5):
    """A ladder: its foot on the floor at the wall, its own +z (yaw as stairs) out to whoever climbs it."""
    d = s.game_matrix((0, 0, 0), yaw).to_3x3() @ s.Vector((0.0, 0.0, 1.0))
    depth = 0.12
    centre = (foot[0] + d.x * depth / 2, foot[1] + height / 2, foot[2] + d.z * depth / 2)
    s.boxpart("ladder_" + name, centre, (width, height, depth), yaw=yaw, hidden=True)
    return d


def solid(lo, hi):
    """Walked into, never drawn."""
    return s.box("solid_", lo, hi, None)


def legs(points):
    """Where the landing legs hang: the first half fold forward, the rest aft (an even number, up to eight)."""
    assert len(points) % 2 == 0 and len(points) <= 8
    for i, (x, z) in enumerate(points):
        s.socket("leg_%d" % i, (x, 0.0, z))


def ramp(name, x0, x1, z0, z1, down, thick=0.9, style="ramp"):
    """A way in through the first deck's floor: the hole it lies in shut, from the floor's top down through the belly; `down` the way
    it runs down to the ground ('-z', '+z', '-x', '+x'), hinged along its other end (ShipLayout reads its box's own +z). Its
    style is the machinery the game puts in it (WayIn): "foldstair", "levelstair", "gangway" or "ramp", every ship its own."""
    yaw = {"+z": 0.0, "-x": 90.0, "-z": 180.0, "+x": -90.0}[down]
    across, along = (x1 - x0, z1 - z0) if down in ("+z", "-z") else (z1 - z0, x1 - x0)
    s.boxpart(style + "_" + name, ((x0 + x1) / 2, -thick / 2, (z0 + z1) / 2), (across, thick, along), yaw=yaw, hidden=True)


SHAFT = 1.4  # half the inside of a lift's shaft (ShipLayout::kShaftHalf)


def shaft(name, cx, cz, low, high, out):
    """A lift's shaft from deck `low` to deck `high`, its doors on its `out` face ('-z', '+z', '-x', '+x') on every deck: the room
    in front of them must reach the shaft's wall there (the game makes the doorways and the car, Lifts)."""
    yaw = {"+z": 0.0, "-x": 90.0, "-z": 180.0, "+x": -90.0}[out]
    y0 = low * DECK
    y1 = high * DECK + TOP
    s.boxpart("shaft_" + name, (cx, (y0 + y1) / 2, cz), (2 * SHAFT, y1 - y0, 2 * SHAFT), yaw=yaw, hidden=True)
    return dict(x0=cx - SHAFT, x1=cx + SHAFT, z0=cz - SHAFT, z1=cz + SHAFT)


_lamps = [0]


def lamp(x, y, z):
    """A ceiling lamp (numbered in turn)."""
    s.socket("lamp_ceiling_%d" % _lamps[0], (x, y, z))
    _lamps[0] += 1


def lamps(r, every=4.5, inset=1.2, holes=()):
    """Ceiling lamps over a room (as room() returns it), in rows about `every` apart; none over a hole in its ceiling (x0, x1, z0, z1:
    a stairwell's)."""
    def spots(a, c):
        n = max(1, int(round((c - a - 2 * inset) / every)) + 1)
        if n == 1:
            return [(a + c) / 2]
        return [a + inset + (c - a - 2 * inset) * k / (n - 1) for k in range(n)]
    for x in spots(r["x0"], r["x1"]):
        for z in spots(r["z0"], r["z1"]):
            if all(not (h[0] - 0.4 < x < h[1] + 0.4 and h[2] - 0.4 < z < h[3] + 0.4) for h in holes):
                lamp(x, r["y1"] - 0.04, z)


def hatch_controls(inside, inside_yaw, outside, outside_yaw):
    """The way in's two controls: inside by it, outside where somebody on the ground reaches (each a socket facing out of its face).
    A socket's yaw is the way somebody looking at it looks (as the game's
    TurnFromDegrees): 0 looks -z, so its face is to +z; 90 looks +x (face to -x); 180 looks +z (face to -z); -90 looks -x (face to +x)."""
    s.socket("hatch_control_0", inside, inside_yaw)
    s.socket("hatch_control_1", outside, outside_yaw)


def bay_markers(front_room_door=True):
    """The bay, its pressure doors, its lamps and its panel: the same in every ship."""
    room("bay", BAY["x0"], BAY["x1"], BAY["z0"], BAY["z1"], 0.0, BAY["top"])
    door("pressure_0", -0.7, 0.7, 3.25, 3.5)
    door("pressure_1", -0.7, 0.7, 19.5, 19.75)
    for i, (x, z) in enumerate(((-3.2, 7.5), (-3.2, 15.5), (3.2, 7.5), (3.2, 15.5))):
        s.socket("lamp_flood_%d" % i, (x, BAY["top"] - 0.1, z))
    s.socket("panel_bay", (-2.3, 1.6, BAY["z0"] + 0.05), 0.0)
    s.socket("anchor_hangar", (0.0, 0.0, 11.5))


# --- Fittings drawn in a ship's own materials (a palette: dict of materials) ------------------------------------------------

def interior_materials():
    """The starter's fittings' materials (promise_interior.py's), for every ship's: the same company kit, worn the same."""
    return dict(
        dark=s.mat("frame_dark", (0.13, 0.13, 0.14), 0.55, 0.8, surface="helmet_composite", surface_scale=0.8, surface_keep=0.0),
        frame=s.mat("furniture_frame", (0.2, 0.21, 0.22), 0.55, 0.6, surface="helmet_composite", surface_scale=0.8, surface_keep=0.0),
        casing=s.mat("console_casing", (0.24, 0.25, 0.27), 0.55, 0.5, surface="helmet_composite", surface_scale=0.8, surface_keep=0.0),
        furniture=s.mat("furniture", (0.27, 0.29, 0.3), 0.6, 0.5, surface="helmet_composite", surface_scale=0.8, surface_keep=0.0),
        top=s.mat("tabletop", (0.46, 0.45, 0.42), 0.6, 0.0, surface="tabletop", surface_scale=1.0, surface_keep=0.0),
        seat=s.mat("seat", (0.13, 0.12, 0.11), 0.8, 0.0, surface="fabric_cushion", surface_scale=0.5, surface_keep=0.25),
        cushion=s.mat("cushion", (0.22, 0.25, 0.30), 0.95, 0.0, surface="fabric_cushion", surface_scale=0.8, surface_keep=0.3),
        trim=s.mat("trim_accent", (0.72, 0.55, 0.10), 0.7, 0.1, surface="helmet_composite", surface_scale=0.8, surface_keep=0.0),
        bare=s.mat("bare_steel", (0.45, 0.45, 0.46), 0.45, 0.85, surface="pipe_steel", surface_scale=1.0, surface_keep=0.1),
        rail=s.mat("rail_steel", (0.42, 0.42, 0.43), 0.45, 0.85, surface="pipe_steel", surface_scale=1.0, surface_keep=0.1),
        accent=s.mat("hazard", (0.72, 0.55, 0.10), 0.7, 0.1, surface="helmet_composite", surface_scale=0.8, surface_keep=0.0),
        gauge=s.mat("gauge_face", (0.82, 0.8, 0.72), 0.5, 0.0),
        glow_a=s.mat("glow_amber", (1.0, 0.6, 0.15), 0.4, 0.0, glow=(1.0, 0.6, 0.15), glow_strength=2.0),
        glow_b=s.mat("glow_green", (0.2, 0.9, 0.4), 0.4, 0.0, glow=(0.2, 0.9, 0.4), glow_strength=2.0),
    )


def nav_table(x, z, yaw, pal):
    """The briefing table (the game's console: its screen lies in the top, 1.05 up), on a pedestal; yaw: the way its front faces,
    to where the crew stand (0 to -z, 90 to +x, 180 to +z, -90 to -x: the game's TurnFromDegrees)."""
    wide = abs(math.sin(math.radians(yaw))) > 0.5  # turned a quarter: long along z
    hx, hz = (0.32, 0.62) if wide else (0.62, 0.32)
    s.box("table_base", (x - hx + 0.1, 0.0, z - hz + 0.1), (x + hx - 0.1, 0.08, z + hz - 0.1), pal["dark"], bevel=0.02)
    s.box("table_pedestal", (x - hx + 0.25, 0.08, z - hz + 0.25), (x + hx - 0.25, 0.9, z + hz - 0.25), pal["casing"], bevel=0.03)
    s.box("table_top", (x - hx, 0.9, z - hz), (x + hx, 1.05, z + hz), pal["casing"], bevel=0.02)
    solid((x - hx, 0.0, z - hz), (x + hx, 1.05, z + hz))
    s.socket("console", (x, 0.0, z), yaw)


def contract_terminal(x0, x1, z0, z1, screen_yaw, pal):
    """The contract terminal over its desk (the desk's corners; the screen's yaw as hatch_controls): in the meeting room."""
    desk(x0, x1, z0, z1, pal)
    face = {0.0: (0.0, 1.0), 180.0: (0.0, -1.0), 90.0: (-1.0, 0.0), -90.0: (1.0, 0.0)}[screen_yaw]
    # The screen on the wall behind the desk, facing out over it.
    mx, mz = (x0 + x1) / 2, (z0 + z1) / 2
    wall = (x0 if face[0] > 0 else x1 if face[0] < 0 else mx, z0 if face[1] > 0 else z1 if face[1] < 0 else mz)
    s.socket("terminal_screen", (wall[0] + face[0] * 0.05, 1.62, wall[1] + face[1] * 0.05), screen_yaw)


def loadout_room(box, face, suit, locker, ammo, pal):
    """What every ship's loadout room has (you, 2026-12-13: a room of its own): the loadout locker, the suit locker, the gear locker and the
    ammunition (the game's, at sockets: (x, z, yaw))."""
    loadout(*box, pal, face)
    s.socket("suit_locker", (suit[0], 0.0, suit[1]), suit[2])
    s.socket("locker", (locker[0], 0.0, locker[1]), locker[2])
    for i, (ax, az, ayaw) in enumerate(ammo):
        s.socket("ammo_%d" % i, (ax, 0.0, az), ayaw)


def control_stand(x, z, yaw, pal):
    """A steel stand bolted to the floor, the way in's control on its face (door_control.py): where there is no wall by it. Its place is
    the face's; yaw as hatch_controls. Returns where the control goes."""
    parts = [
        s.box("stand_foot", (-0.17, 0.0, -0.24), (0.17, 0.03, 0.08), pal["dark"], bevel=0.008),
        s.box("stand_post", (-0.07, 0.03, -0.14), (0.07, 1.06, -0.02), pal["frame"], bevel=0.012),
        s.box("stand_board", (-0.135, 1.02, -0.06), (0.135, 1.62, 0.0), pal["frame"], bevel=0.014),
        s.box("stand_rib", (-0.05, 1.0, -0.13), (0.05, 1.5, -0.05), pal["dark"], bevel=0.01),
    ]
    for sx in (-0.13, 0.13):
        for sz in (-0.2, 0.04):
            parts.append(s.cyl("stand_bolt", (sx, 0.035, sz), 0.014, 0.02, "y", pal["bare"], segments=6))
    turn_all(parts, (x, 0.0, z), yaw)
    solid((x - 0.16, 0.0, z - 0.16), (x + 0.16, 1.62, z + 0.16))
    return (x, 1.3, z)


def meeting_table(x, z, pal, along="z", places=4, floor=0.0):
    """The crew's table, its middle at (x, z), long along x or z: a heavy top on two pedestals, a dark inlay down it with a lit line, a chair
    to every place, `places` a side, all facing it."""
    pitch = 0.68
    long, half = places * pitch / 2 + 0.06, 0.52
    turn = 0.0 if along == "x" else 90.0
    parts = [
        s.box("meet_top", (-long, 0.7, -half), (long, 0.76, half), pal["top"], bevel=0.014),
        s.box("meet_rim", (-long + 0.04, 0.64, -half + 0.04), (long - 0.04, 0.705, half - 0.04), pal["frame"]),
        s.box("meet_inlay", (-long + 0.3, 0.755, -0.13), (long - 0.3, 0.766, 0.13), pal["dark"], bevel=0.003),
        s.box("meet_line", (-long + 0.36, 0.764, -0.012), (long - 0.36, 0.769, 0.012), pal["glow_a"]),
        s.box("meet_beam", (-long + 0.5, 0.12, -0.04), (long - 0.5, 0.24, 0.04), pal["frame"], bevel=0.008),
    ]
    for sx in (-1.0, 1.0):
        cx = sx * (long - 0.5)
        parts.append(s.box("meet_pedestal", (cx - 0.07, 0.05, -0.2), (cx + 0.07, 0.65, 0.2), pal["casing"], bevel=0.015))
        parts.append(s.box("meet_foot", (cx - 0.12, 0.0, -0.36), (cx + 0.12, 0.05, 0.36), pal["dark"], bevel=0.012))
    # What has been left on it: a slate or two, a mug.
    for sx, sz, t in ((-0.62 * long, 0.31, 8.0), (0.3 * long, -0.32, -11.0)):
        parts.append(s.turned_box("slate", (sx, 0.767, sz), (0.2, 0.012, 0.27), t, pal["dark"], bevel=0.004))
        parts.append(s.turned_box("slate_glass", (sx, 0.774, sz), (0.172, 0.003, 0.235), t, pal["casing"]))
    parts.append(s.cyl("mug", (0.72 * long, 0.806, 0.34), 0.037, 0.09, "y", pal["bare"], segments=12))
    turn_all(parts, (x, floor, z), turn)
    hx, hz = (long, half) if along == "x" else (half, long)
    solid((x - hx, floor, z - hz), (x + hx, floor + 0.76, z + hz))
    for k in range(places):
        t = (k - (places - 1) / 2) * pitch
        for side in (-1.0, 1.0):
            d = side * (half + 0.27)
            if along == "x":
                chair((x + t, z + d), 0.0 if side > 0 else 180.0, pal, floor=floor)
            else:
                chair((x + d, z + t), -90.0 if side > 0 else 90.0, pal, floor=floor)


def chair(at, yaw, pal, floor=0.0):
    """A chair at the crew's table, built facing -z and turned: a padded seat on a post and a round foot, and a full back to it, as wide as
    the seat and up to the shoulders, padded in three and leaning back (the frame it used to have "really small": you, 2026-12-14)."""
    parts = [
        s.cyl("chair_foot", (0, 0.02, 0), 0.25, 0.04, "y", pal["dark"], segments=20),
        s.cyl("chair_collar", (0, 0.06, 0), 0.075, 0.05, "y", pal["frame"], segments=14),
        s.cyl("chair_post", (0, 0.22, 0), 0.04, 0.38, "y", pal["bare"], segments=12),
        s.box("chair_pan", (-0.24, 0.4, -0.24), (0.24, 0.45, 0.24), pal["frame"], bevel=0.015),
        s.box("chair_cushion", (-0.25, 0.45, -0.26), (0.25, 0.55, 0.2), pal["seat"], bevel=0.035),
    ]
    for k in range(3):
        y, z = 0.57 + k * 0.17, 0.2 + k * 0.026
        parts.append(s.box("chair_back", (-0.24, y, z), (0.24, y + 0.165, z + 0.07), pal["seat"], bevel=0.028))
        parts.append(s.box("chair_shell", (-0.22, y - 0.01, z + 0.055), (0.22, y + 0.17, z + 0.085), pal["frame"], bevel=0.008))
    for sx in (-1.0, 1.0):
        a, c = sorted((sx * 0.1, sx * 0.15))
        parts.append(s.box("chair_stay", (a, 0.41, 0.2), (c, 0.46, 0.3), pal["frame"], bevel=0.008))
        parts.append(s.box("chair_stay", (a, 0.41, 0.265), (c, 0.68, 0.305), pal["frame"], bevel=0.008))
        a, c = sorted((sx * 0.25, sx * 0.3))
        parts.append(s.box("chair_arm", (a, 0.68, -0.14), (c, 0.71, 0.22), pal["seat"], bevel=0.012))
        a, c = sorted((sx * 0.262, sx * 0.288))
        parts.append(s.box("chair_arm_post", (a, 0.42, -0.04), (c, 0.685, 0.0), pal["frame"], bevel=0.005))
        a, c = sorted((sx * 0.2, sx * 0.288))
        parts.append(s.box("chair_arm_foot", (a, 0.415, -0.04), (c, 0.44, 0.0), pal["frame"], bevel=0.005))
    turn_all(parts, (at[0], floor, at[1]), yaw)
    sit(at[0], at[1], floor + 0.55, yaw)
    solid((at[0] - 0.26, floor, at[1] - 0.26), (at[0] + 0.26, floor + 0.55, at[1] + 0.26))


def briefing_spots(x0, z0, dx=1.0, dz=0.8, across=4, along_z=False, floor=0.0):
    """Where the crew stand at a briefing (spawn_0..7): two rows of four, across x (or, along_z, down z: rows dx apart). They face
    the screens (ShipMap::SpawnYaw)."""
    for p in range(8):
        if along_z:
            s.socket("spawn_%d" % p, (x0 + (p // across) * dx, floor + 0.1, z0 + (p % across) * dz))
        else:
            s.socket("spawn_%d" % p, (x0 + (p % across) * dx, floor + 0.1, z0 + (p // across) * dz))


def switches(x0, x1, y, z, pal, rows=2):
    """A strip of toggles and lit buttons across a face at z, facing +z."""
    n = max(2, int((x1 - x0) / 0.07))
    for r in range(rows):
        for i in range(n):
            t = x0 + (x1 - x0) * (i + 0.5) / n
            m = pal["glow_a"] if (i + r) % 5 == 0 else pal["glow_b"] if (i * 7 + r) % 11 == 0 else pal["dark"]
            yy = y + r * 0.06
            s.box("switch", (t - 0.012, yy - 0.012, z), (t + 0.012, yy + 0.012, z + 0.02), m)


def turn_all(objs, at, yaw):
    """Objects built about the origin facing -z, put at a place and turned."""
    for o in objs:
        s.place(o, at, yaw)


def sit(x, z, top, yaw=0.0):
    """A place to sit: on the middle of a cushion, its top at `top`, facing yaw (the game lets the crew sit in every one)."""
    s.socket("sit", (x, top, z), yaw)


def seat(at, yaw, pal, tall=False, solid_it=True, floor=0.0):
    """A crew seat on a pedestal, built facing -z and turned. Its back an open frame, as a fire engine's is: a pad low down, the rest
    left clear for the pack on a suit's back, a headrest over that when tall."""
    parts = [
        s.cyl("seat_post", (0, 0.2, 0), 0.07, 0.4, "y", pal["dark"], segments=10),
        s.box("seat_foot", (-0.25, 0.0, -0.25), (0.25, 0.04, 0.25), pal["dark"], bevel=0.01),
        s.box("seat_pan", (-0.25, 0.4, -0.25), (0.25, 0.47, 0.25), pal["frame"], bevel=0.01),
        s.box("seat_cushion", (-0.23, 0.47, -0.24), (0.23, 0.55, 0.22), pal["seat"], bevel=0.03),
    ]
    h = 1.5 if tall else 1.05
    for sx in (-0.3, 0.26):
        parts.append(s.box("seat_upright", (sx, 0.42, 0.21), (sx + 0.04, h - 0.02, 0.27), pal["frame"], bevel=0.008))
    parts.append(s.box("seat_back_bar", (-0.28, 0.42, 0.215), (0.28, 0.5, 0.265), pal["frame"]))
    parts.append(s.box("seat_back_pad", (-0.22, 0.49, 0.17), (0.22, 0.66, 0.23), pal["seat"], bevel=0.025))
    if tall:
        parts.append(s.box("seat_head_bar", (-0.28, 1.34, 0.22), (0.28, 1.4, 0.26), pal["frame"]))
        parts.append(s.box("seat_head_pad", (-0.17, 1.26, 0.17), (0.17, 1.48, 0.235), pal["seat"], bevel=0.03))
    for sx in (-0.27, 0.23):
        parts.append(s.box("seat_arm", (sx, 0.62, -0.18), (sx + 0.04, 0.66, 0.2), pal["seat"], bevel=0.01))
        parts.append(s.box("seat_arm_post", (sx + 0.01, 0.47, 0.12), (sx + 0.03, 0.62, 0.16), pal["dark"]))
    turn_all(parts, (at[0], floor, at[1]), yaw)
    sit(at[0], at[1], floor + 0.55, yaw)
    if solid_it:
        solid((at[0] - 0.26, floor, at[1] - 0.26), (at[0] + 0.26, floor + 0.55, at[1] + 0.26))


def helm(x_half, z_front, z_back, pal, top=0.8):
    """The helm: a console across the front of a flight deck under its windows, a ledge of switches along its front; the course
    screen's place (helm) in the middle of its top, a screen tipped up either side (panel_nav, panel_comms)."""
    s.box("helm_body", (-x_half, 0.12, z_front), (x_half, top, z_back), pal["casing"], bevel=0.02)
    s.box("helm_kick", (-x_half + 0.05, 0.0, z_front + 0.05), (x_half - 0.05, 0.12, z_back - 0.1), pal["dark"])
    s.box("helm_ledge", (-x_half, top, z_front), (x_half, top + 0.15, z_front + 0.2), pal["casing"], bevel=0.015)
    s.box("helm_edge", (-x_half - 0.02, top - 0.03, z_back - 0.08), (x_half + 0.02, top + 0.01, z_back + 0.01), pal["trim"], bevel=0.01)
    for a, c in ((-x_half + 0.15, -x_half + 0.75), (-0.5, 0.5), (x_half - 0.75, x_half - 0.15)):
        switches(a, c, top + 0.05, z_front + 0.2, pal)
    solid((-x_half, 0.0, z_front), (x_half, top + 0.15, z_back + 0.01))
    mid = (z_front + z_back) / 2 + 0.1
    s.socket("helm", (0.0, top + 0.015, mid))
    lift = 0.23 * math.sin(math.radians(25.0))
    s.socket("panel_nav", (-1.16, top + 0.002 + lift, mid), 0.0, -65.0)
    s.socket("panel_comms", (1.16, top + 0.002 + lift, mid), 0.0, -65.0)


def desk(x0, x1, z0, z1, pal, top=0.88, drawers=True):
    s.box("desk", (x0, 0.0, z0), (x1, top, z1), pal["furniture"], bevel=0.015)
    s.box("desk_top", (x0 - 0.03, top, z0 - 0.03), (x1 + 0.03, top + 0.04, z1 + 0.03), pal["top"], bevel=0.01)
    solid((x0 - 0.03, 0.0, z0 - 0.03), (x1 + 0.03, top + 0.04, z1 + 0.03))


def loadout(x0, x1, z0, z1, pal, face):
    """The loadout locker (its screen the game's: loadout_screen) against a wall, its face to the room."""
    s.box("loadout", (x0, 0.0, z0), (x1, 2.4, z1), pal["furniture"], bevel=0.02)
    mid_z = (z0 + z1) / 2
    mid_x = (x0 + x1) / 2
    if face == "x0":
        s.box("loadout_door", (x0 - 0.02, 0.08, z0 + 0.03), (x0, 2.3, z1 - 0.03), pal["frame"])
        s.box("loadout_band", (x0 - 0.025, 2.12, z0 + 0.2), (x0 - 0.02, 2.28, z1 - 0.2), pal["accent"])
        s.socket("loadout_screen", (x0 - 0.05, 1.5, mid_z), 90.0)
    elif face == "x1":
        s.box("loadout_door", (x1, 0.08, z0 + 0.03), (x1 + 0.02, 2.3, z1 - 0.03), pal["frame"])
        s.box("loadout_band", (x1 + 0.02, 2.12, z0 + 0.2), (x1 + 0.025, 2.28, z1 - 0.2), pal["accent"])
        s.socket("loadout_screen", (x1 + 0.05, 1.5, mid_z), -90.0)
    elif face == "z1":
        s.box("loadout_door", (x0 + 0.03, 0.08, z1), (x1 - 0.03, 2.3, z1 + 0.02), pal["frame"])
        s.box("loadout_band", (x0 + 0.2, 2.12, z1 + 0.02), (x1 - 0.2, 2.28, z1 + 0.025), pal["accent"])
        s.socket("loadout_screen", (mid_x, 1.5, z1 + 0.05), 0.0)
    else:
        s.box("loadout_door", (x0 + 0.03, 0.08, z0 - 0.02), (x1 - 0.03, 2.3, z0), pal["frame"])
        s.box("loadout_band", (x0 + 0.2, 2.12, z0 - 0.025), (x1 - 0.2, 2.28, z0 - 0.02), pal["accent"])
        s.socket("loadout_screen", (mid_x, 1.5, z0 - 0.05), 180.0)
    solid((x0, 0.0, z0), (x1, 2.4, z1))


def railing(points, pal, height=1.05, y=0.0, posts=1.1):
    """A rail along straight runs between points (x, z) at a floor's height: posts, a top rail, a mid rail; solid as a low wall."""
    for (ax, az), (cx, cz) in zip(points, points[1:]):
        length = math.hypot(cx - ax, cz - az)
        axis = "x" if abs(cx - ax) > abs(cz - az) else "z"
        mid = ((ax + cx) / 2, (az + cz) / 2)
        for yy, r in ((y + height, 0.025), (y + height * 0.5, 0.018)):
            s.cyl("rail", (mid[0], yy, mid[1]), r, length, axis, pal["rail"], segments=10)
        n = max(1, int(math.ceil(length / posts)))
        for i in range(n + 1):
            t = i / n
            px, pz = ax + (cx - ax) * t, az + (cz - az) * t
            s.cyl("rail_post", (px, y + height / 2, pz), 0.022, height, "y", pal["rail"], segments=8)
        lo = (min(ax, cx) - 0.04, y, min(az, cz) - 0.04)
        hi = (max(ax, cx) + 0.04, y + height, max(az, cz) + 0.04)
        solid(lo, hi)
        s.box("toe_board", (lo[0] + 0.02, y, lo[2] + 0.02), (hi[0] - 0.02, y + 0.1, hi[2] - 0.02), pal["rail"])


def ladder_rails(x, z, yaw, y0, y1, pal, width=0.5):
    """A ladder's stiles and rungs from y0 to y1, its rungs at the game's spacing (Ladder: every 0.3, 0.15 off the wall), out
    from the wall along its own +z turned by yaw as ladder() turns its marker; the stiles running on above the top to hold."""
    objs = []
    for sx in (-width / 2, width / 2):
        objs.append(s.box("ladder_stile", (sx - 0.025, y0, 0.1), (sx + 0.025, y1 + 0.9, 0.2), pal["rail"]))
    k = 1
    while 0.3 * k < (y1 - y0) - 0.05:
        objs.append(s.cyl("ladder_rung", (0.0, y0 + 0.3 * k, 0.15), 0.016, width, "x", pal["bare"], segments=8))
        k += 1
    for o in objs:
        s.place(o, (x, 0.0, z), yaw)


def window_lining(x_wall, x_skin, z0, z1, y0, y1, pal):
    """A window's opening lined from the room's wall out to the hull's skin (a side window: the wall at x_wall)."""
    a, c = sorted((x_wall, x_skin))
    t = 0.03
    s.box("window_lining", (a, y0 - t, z0 - t), (c, y0, z1 + t), pal["dark"])
    s.box("window_lining", (a, y1, z0 - t), (c, y1 + t, z1 + t), pal["dark"])
    s.box("window_lining", (a, y0, z0 - t), (c, y1, z0), pal["dark"])
    s.box("window_lining", (a, y0, z1), (c, y1, z1 + t), pal["dark"])


def window_lining_z(z_wall, z_skin, x0, x1, y0, y1, pal):
    """The same for a window in a wall across the ship (the wall at z_wall)."""
    a, c = sorted((z_wall, z_skin))
    t = 0.03
    s.box("window_lining", (x0 - t, y0 - t, a), (x1 + t, y0, c), pal["dark"])
    s.box("window_lining", (x0 - t, y1, a), (x1 + t, y1 + t, c), pal["dark"])
    s.box("window_lining", (x0 - t, y0, a), (x0, y1, c), pal["dark"])
    s.box("window_lining", (x1, y0, a), (x1 + t, y1, c), pal["dark"])


# --- The hull -------------------------------------------------------------------------------------------------------------

def hull_materials():
    """The starter's paints and metals (promise_hull.py's): every ship painted alike -- the crew's colours on paint_primary,
    paint_secondary and paint_accent -- and worn alike, patched in primer, bare where the paint went, scorched aft."""
    paint = dict(surface="painted_metal", surface_scale=2.2, surface_on_thing=1, surface_wear=0.55)
    return dict(
        primary=s.mat("paint_primary", (0.26, 0.27, 0.285), 0.6, 0.45, **paint),
        secondary=s.mat("paint_secondary", (0.09, 0.095, 0.1), 0.62, 0.6, surface="painted_metal", surface_scale=1.6, surface_on_thing=1, surface_wear=0.4),
        accent=s.mat("paint_accent", (0.92, 0.52, 0.14), 0.5, 0.5, surface="painted_metal", surface_scale=1.2, surface_on_thing=1, surface_wear=0.35),
        patch=s.mat("patch_primer", (0.30, 0.33, 0.28), 0.7, 0.35, surface="painted_metal", surface_scale=1.4, surface_on_thing=1, surface_wear=0.75),
        bare=s.mat("bare_metal", (0.42, 0.42, 0.43), 0.5, 0.85, surface="hull_plating", surface_scale=2.0, surface_on_thing=1, surface_keep=0.5),
        dark=s.mat("frame_dark", (0.12, 0.12, 0.13), 0.55, 0.8, surface="hull_dark", surface_scale=2.0, surface_on_thing=1, surface_keep=0.4),
        scorch=s.mat("scorched", (0.07, 0.065, 0.06), 0.8, 0.5, surface="hull_scorched", surface_scale=2.5, surface_on_thing=1, surface_keep=0.5),
        hazard_y=s.mat("hazard_yellow", (0.78, 0.58, 0.1), 0.65, 0.2, surface="painted_metal", surface_scale=1.0, surface_on_thing=1, surface_wear=0.6),
        hazard_k=s.mat("hazard_black", (0.04, 0.04, 0.04), 0.7, 0.2),
        lettering=s.mat("lettering", (0.86, 0.84, 0.78), 0.6, 0.1, surface="painted_metal", surface_scale=0.8, surface_on_thing=1, surface_wear=0.45),
        nozzle=s.mat("nozzle_metal", (0.2, 0.19, 0.18), 0.45, 1.0, surface="hull_scorched", surface_scale=1.5, surface_on_thing=1, surface_keep=0.6),
        red=s.mat("lamp_red", (1.0, 0.12, 0.08), 0.4, 0.0, glow=(1.0, 0.12, 0.08), glow_strength=4.0),
        green=s.mat("lamp_green", (0.1, 1.0, 0.2), 0.4, 0.0, glow=(0.1, 1.0, 0.2), glow_strength=4.0),
        glass_lit=s.mat("glass_lit", (0.55, 0.45, 0.3), 0.2, 0.0, glow=(0.55, 0.45, 0.3), glow_strength=0.6),
        white=s.mat("lamp_white", (1.0, 1.0, 0.95), 0.4, 0.0, glow=(1.0, 1.0, 0.95), glow_strength=4.0),
        amber=s.mat("lamp_amber", (1.0, 0.55, 0.15), 0.4, 0.0, glow=(1.0, 0.55, 0.15), glow_strength=2.0),
        med_green=s.mat("med_green", (0.05, 0.36, 0.16), 0.6, 0.1),
        engine_glow=s.mat("engine_glow", (0.55, 0.75, 1.0), 0.4, 0.0),
    )


def side_plate(x_out, y0, y1, z0, z1, material, proud=0.018, name="plate"):
    """A panel a little proud of a flat side at x_out (its sign the side)."""
    sgn = 1.0 if x_out > 0 else -1.0
    return s.box(name, (x_out, y0, z0), (x_out + sgn * proud, y1, z1), material, bevel=0.008)


def top_plate(y_top, x0, x1, z0, z1, material, proud=0.018, name="roof_plate"):
    return s.box(name, (x0, y_top, z0), (x1, y_top + proud, z1), material, bevel=0.008)


def end_plate(z_out, x0, x1, y0, y1, material, proud=0.018, name="plate"):
    """A panel on a flat end facing along z (z_out's sign: which way it faces, + aft)."""
    sgn = 1.0 if z_out > 0 else -1.0
    return s.box(name, (x0, y0, z_out), (x1, y1, z_out + sgn * proud), material, bevel=0.008)


def slab(name, loop_a, loop_b, material, bevel=0.0):
    """A solid between two loops of points (game frame, the same count, in order round): its two faces and its sides -- a wing, a
    fin, a fairing."""
    import bpy
    import bmesh
    me = bpy.data.meshes.new(name)
    bm = bmesh.new()
    a = [bm.verts.new(s.b(p)) for p in loop_a]
    c = [bm.verts.new(s.b(p)) for p in loop_b]
    bm.faces.new(a)
    bm.faces.new(list(reversed(c)))
    for i in range(len(a)):
        j = (i + 1) % len(a)
        bm.faces.new((a[i], a[j], c[j], c[i]))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(me)
    bm.free()
    obj = s._object(name, me, material)
    s._bevel(obj, bevel)
    return obj


def moved(obj, x=0.0, y=0.0, z=0.0):
    """A mesh built about the origin moved to its place (game frame)."""
    obj.data.transform(s.G2B @ s.Matrix.Translation((x, y, z)) @ s.G2B.inverted())
    return obj


def frame_ring(section, z, width, proud, material):
    """A raised ring of dark steel round a lofted section."""
    grown = [(x + math.copysign(proud, x) if abs(x) > 1e-3 else x, y + (proud if y > 1.0 else -proud)) for x, y in section]
    return s.loft("frame_ring", [(z - width / 2, grown), (z + width / 2, grown)], material, closed=True)


def belly_control(x, z, face, hm, belly=-0.9, low=-1.55):
    """A post down from the belly with the outside hatch control on its face ('-z', '+z', '-x', '+x'), at the hand of somebody
    standing on the pad; a lamp over it. Returns the control's place and yaw (hatch_controls)."""
    s.box("control_post", (x - 0.18, low, z - 0.18), (x + 0.18, belly + 0.05, z + 0.18), hm["secondary"], bevel=0.03)
    s.box("control_post_band", (x - 0.19, low + 0.05, z - 0.19), (x + 0.19, low + 0.13, z + 0.19), hm["accent"])
    yaw = {"-z": 180.0, "+x": -90.0, "+z": 0.0, "-x": 90.0}[face]  # (a socket's yaw for a face that way: hatch_controls)
    off = {"-z": (0.0, -0.2), "+z": (0.0, 0.2), "-x": (-0.2, 0.0), "+x": (0.2, 0.0)}[face]
    return (x + off[0], low + 0.4, z + off[1]), yaw

def outline(half, low, high, top_cut, bottom_cut):
    """Eight points round a section across the ship (promise_hull's)."""
    return [(-half + bottom_cut, low), (-half, low + bottom_cut), (-half, high - top_cut), (-half + top_cut, high),
            (half - top_cut, high), (half, high - top_cut), (half, low + bottom_cut), (half - bottom_cut, low)]


def rounded(half, low, high, r_top, r_bottom, n=4):
    """A section with rounded corners: n points round each, 4n in all (the same count for every section of a loft)."""
    pts = []
    # Round as outline() goes: the bottom left corner from the bottom up to the side, the top left, the top right, the bottom right.
    for cx, cy, r, a0 in ((-half + r_bottom, low + r_bottom, r_bottom, 270.0), (-half + r_top, high - r_top, r_top, 180.0),
                          (half - r_top, high - r_top, r_top, 90.0), (half - r_bottom, low + r_bottom, r_bottom, 0.0)):
        for k in range(n):
            a = math.radians(a0 - 90.0 * k / (n - 1))
            pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return pts


def cut(target, boxes):
    """Openings cut through a shell: each (lo, hi) a box taken out of it."""
    import bpy
    for i, (lo, hi) in enumerate(boxes):
        c = s.box("cutter_%d" % i, lo, hi, None)
        mod = target.modifiers.new("cut_%d" % i, "BOOLEAN")
        mod.operation = "DIFFERENCE"
        mod.solver = "EXACT"
        mod.object = c
        c.hide_render = True
    bpy.context.view_layer.objects.active = target
    for m in list(target.modifiers):
        bpy.ops.object.modifier_apply(modifier=m.name)
    for o in [o for o in bpy.context.scene.objects if o.name.startswith("cutter_")]:
        bpy.data.objects.remove(o, do_unlink=True)


def shell(name, sections, material, thickness=0.06):
    """A hull's skin lofted through sections (z, outline), capped, with a thickness inwards."""
    sh = s.loft(name, sections, material, closed=True, cap_start=True, cap_end=True)
    solid_mod = sh.modifiers.new("thick", "SOLIDIFY")
    solid_mod.thickness = thickness
    solid_mod.offset = -1.0
    solid_mod.use_even_offset = True
    return sh


def smooth(obj, angle=35.0):
    """Shaded smooth, but sharp where faces meet at more than `angle` degrees."""
    for poly in obj.data.polygons:
        poly.use_smooth = True
    obj.data.set_sharp_from_angle(angle=math.radians(angle))


def bay_shaft_cutter():
    return ((-4.55, -2.5, 4.5), (4.55, -0.45, 18.5))


def hazard_border(pal, y=-1.0):
    """Hazard paint round the bay's floor doors, underneath."""
    def strip(x0, x1, z0, z1, along_x):
        n = int(round(((x1 - x0) if along_x else (z1 - z0)) / 0.6))
        for i in range(max(n, 1)):
            a = i / n
            c = (i + 1) / n
            lo = (x0 + (x1 - x0) * a, y, z0) if along_x else (x0, y, z0 + (z1 - z0) * a)
            hi = (x0 + (x1 - x0) * c, y + 0.1, z1) if along_x else (x1, y + 0.1, z0 + (z1 - z0) * c)
            s.box("hazard", lo, hi, pal["hazard_y"] if i % 2 == 0 else pal["hazard_k"])
    strip(-4.95, 4.95, 4.1, 4.45, True)
    strip(-4.95, 4.95, 18.55, 18.9, True)
    strip(-4.95, -4.6, 4.45, 18.55, False)
    strip(4.6, 4.95, 4.45, 18.55, False)


def lift_jets(points, pal, y=-1.0):
    """Lift jets under the belly (fx_lift_glow_N lit by how hard they push)."""
    for i, (jx, jz) in enumerate(points):
        s.box("lift_housing", (jx - 0.58, y - 0.16, jz - 0.58), (jx + 0.58, y + 0.15, jz + 0.58), pal["secondary"], bevel=0.05)
        s.cyl("lift_nozzle", (jx, y - 0.26, jz), 0.36, 0.22, "y", pal["nozzle"], segments=16, cap=False, radius2=0.42, wall=0.03)
        s.cyl("lift_vane", (jx, y - 0.2, jz), 0.372, 0.03, "y", pal["dark"], segments=16)
        s.cyl("fx_lift_glow_%d" % i, (jx, y - 0.235, jz), 0.3, 0.02, "y", pal["engine_glow"], segments=16)


class raised:
    """Everything made inside `with kit.raised(floor):` put up onto a deck's floor (the furniture above is built on deck 0's), and
    over by x and z too if given (a helm built about the middle line, for a bridge off to one side)."""

    def __init__(self, floor, x=0.0, z=0.0):
        self.floor = floor
        self.x = x
        self.z = z

    def __enter__(self):
        import bpy
        self.before = set(bpy.context.scene.objects)
        return self

    def __exit__(self, *exc):
        import bpy
        from mathutils import Matrix
        up = Matrix.Translation(s.b((self.x, self.floor, self.z)))
        for o in set(bpy.context.scene.objects) - self.before:
            if o.type == "MESH":
                o.data.transform(up)
                o.data.update()
            else:
                o.matrix_world = up @ o.matrix_world
        return False

