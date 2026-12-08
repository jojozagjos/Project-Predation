"""What the later ships' scripts share (Corwin's Lantern, the Galloway Star, the Long Watch, the Atlas Benedict).

Their rooms are the game's to build (Game/World/ShipLayout.cpp): a script marks each room, doorway, window, stairwell, flight
and ladder with a hidden box, and the game puts the walls round the rooms (a quarter of a metre thick, outside each room's
faces), the floors and ceilings in them, and leaves gaps where the doorways and windows are. Decks are three metres apart
(0, 3, 6); a room's ceiling is its own height, the floor over it at the next deck. Everything on a 5 cm grid.

The bay is the same in every ship -- the shuttle is: +-5.4 across, z 3.5 to 19.5, 5.6 tall, its pressure doors 1.4 wide at
x 0 in its bulkheads (3.25-3.5 and 19.5-19.75), its floor doors +-4.5 by 4.5 to 18.5. The boarding hatch is 1.4 long, 2.2
tall, in a port wall a room's face; the hull's skin there half a metre outside the room (the wall and a gap).

The game reads from every ship's fittings (besides the markers):
  helm, panel_nav, panel_comms, panel_hatch, panel_bay, terminal_screen, loadout_screen, console, briefing_screen_0/1,
  hatch_control_0/1, spawn_0..7, suit_locker, locker, ammo_0/1, anchor_cockpit, anchor_briefing, anchor_hangar,
  anchor_engines, leg_0..3, lamp_ceiling_*, lamp_wall_*, lamp_flood_*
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
    for i, (x, z) in enumerate(points):
        s.socket("leg_%d" % i, (x, 0.0, z))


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


def seat(at, yaw, pal, tall=False, solid_it=True, floor=0.0):
    """A crew seat on a pedestal, built facing -z and turned."""
    parts = [
        s.cyl("seat_post", (0, 0.2, 0), 0.07, 0.4, "y", pal["dark"], segments=10),
        s.box("seat_foot", (-0.25, 0.0, -0.25), (0.25, 0.04, 0.25), pal["dark"], bevel=0.01),
        s.box("seat_pan", (-0.25, 0.4, -0.25), (0.25, 0.47, 0.25), pal["frame"], bevel=0.01),
        s.box("seat_cushion", (-0.23, 0.47, -0.24), (0.23, 0.55, 0.22), pal["seat"], bevel=0.03),
    ]
    h = 1.3 if tall else 0.98
    parts.append(s.box("seat_back", (-0.24, 0.5, 0.2), (0.24, h, 0.28), pal["frame"], bevel=0.02))
    parts.append(s.box("seat_back_pad", (-0.21, 0.58, 0.16), (0.21, h - 0.06, 0.21), pal["seat"], bevel=0.025))
    for sx in (-0.27, 0.23):
        parts.append(s.box("seat_arm", (sx, 0.62, -0.18), (sx + 0.04, 0.66, 0.2), pal["seat"], bevel=0.01))
        parts.append(s.box("seat_arm_post", (sx + 0.01, 0.47, 0.12), (sx + 0.03, 0.62, 0.16), pal["dark"]))
    turn_all(parts, (at[0], floor, at[1]), yaw)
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


def table(x0, x1, z0, z1, pal, top=0.74):
    s.box("table_top", (x0, top - 0.04, z0), (x1, top, z1), pal["top"], bevel=0.012)
    s.box("table_leg", ((x0 + x1) / 2 - 0.06, 0.0, (z0 + z1) / 2 - 0.06), ((x0 + x1) / 2 + 0.06, top - 0.04, (z0 + z1) / 2 + 0.06), pal["dark"])
    s.box("table_foot", ((x0 + x1) / 2 - 0.3, 0.0, (z0 + z1) / 2 - 0.3), ((x0 + x1) / 2 + 0.3, 0.03, (z0 + z1) / 2 + 0.3), pal["dark"], bevel=0.01)
    solid((x0, 0.0, z0), (x1, top, z1))


def bench(x0, x1, z0, z1, pal, back=None):
    """A padded bench; back: the side its back is on ('x0', 'x1', 'z0', 'z1') or None."""
    s.box("bench", (x0, 0.0, z0), (x1, 0.42, z1), pal["furniture"], bevel=0.015)
    s.box("bench_pad", (x0 + 0.02, 0.42, z0 + 0.02), (x1 - 0.02, 0.5, z1 - 0.02), pal["cushion"], bevel=0.02)
    if back == "x0":
        s.box("bench_back", (x0, 0.5, z0 + 0.02), (x0 + 0.08, 1.0, z1 - 0.02), pal["cushion"], bevel=0.02)
    elif back == "x1":
        s.box("bench_back", (x1 - 0.08, 0.5, z0 + 0.02), (x1, 1.0, z1 - 0.02), pal["cushion"], bevel=0.02)
    elif back == "z0":
        s.box("bench_back", (x0 + 0.02, 0.5, z0), (x1 - 0.02, 1.0, z0 + 0.08), pal["cushion"], bevel=0.02)
    elif back == "z1":
        s.box("bench_back", (x0 + 0.02, 0.5, z1 - 0.08), (x1 - 0.02, 1.0, z1), pal["cushion"], bevel=0.02)
    solid((x0, 0.0, z0), (x1, 0.5, z1))


def bunk(x0, x1, z0, z1, pal, blanket, levels=(0.35,), head_z1=True):
    """A bunk (or a stack) along a wall: frame, mattress, blanket, pillow at the z1 end (or z0)."""
    for level in levels:
        s.box("bunk_frame", (x0, level, z0), (x1, level + 0.12, z1), pal["frame"], bevel=0.01)
        s.box("mattress", (x0 + 0.06, level + 0.12, z0 + 0.05), (x1 - 0.06, level + 0.27, z1 - 0.05), pal["mattress"], bevel=0.04)
        if head_z1:
            s.box("blanket", (x0 + 0.04, level + 0.27, z0 + 0.1), (x1 - 0.04, level + 0.33, z1 - 0.55), blanket, bevel=0.025)
            s.box("pillow", (x0 + 0.15, level + 0.27, z1 - 0.48), (x1 - 0.15, level + 0.4, z1 - 0.12), pal["mattress"], bevel=0.05)
        else:
            s.box("blanket", (x0 + 0.04, level + 0.27, z0 + 0.55), (x1 - 0.04, level + 0.33, z1 - 0.1), blanket, bevel=0.025)
            s.box("pillow", (x0 + 0.15, level + 0.27, z0 + 0.12), (x1 - 0.15, level + 0.4, z0 + 0.48), pal["mattress"], bevel=0.05)
        solid((x0, level, z0), (x1, level + 0.12, z1))
    solid((x0, 0.0, z0), (x1, levels[0] + 0.12, z1))
    if len(levels) > 1:
        for zp in (z0 + 0.04, z1 - 0.04):
            for xp in (x0 + 0.04, x1 - 0.04):
                s.box("bunk_post", (xp - 0.03, 0.0, zp - 0.03), (xp + 0.03, levels[-1] + 0.9, zp + 0.03), pal["frame"])


def wall_locker(x0, x1, z0, z1, pal, top=2.1, face="x0"):
    """A tall locker against a wall, its doors on `face`."""
    s.box("locker_body", (x0, 0.0, z0), (x1, top, z1), pal["furniture"], bevel=0.015)
    if face in ("x0", "x1"):
        fx = x0 - 0.01 if face == "x0" else x1
        n = max(1, int(round((z1 - z0) / 0.5)))
        for i in range(n):
            a = z0 + (z1 - z0) * i / n + 0.02
            c = z0 + (z1 - z0) * (i + 1) / n - 0.02
            s.box("locker_door", (fx, 0.08, a), (fx + 0.01, top - 0.06, c), pal["frame"])
            hx = fx - 0.015 if face == "x0" else fx + 0.01
            s.box("locker_handle", (hx, 1.0, c - 0.08), (hx + 0.015, 1.2, c - 0.05), pal["bare"])
    else:
        fz = z0 - 0.01 if face == "z0" else z1
        n = max(1, int(round((x1 - x0) / 0.5)))
        for i in range(n):
            a = x0 + (x1 - x0) * i / n + 0.02
            c = x0 + (x1 - x0) * (i + 1) / n - 0.02
            s.box("locker_door", (a, 0.08, fz), (c, top - 0.06, fz + 0.01), pal["frame"])
            hz = fz - 0.015 if face == "z0" else fz + 0.01
            s.box("locker_handle", (c - 0.08, 1.0, hz), (c - 0.05, 1.2, hz + 0.015), pal["bare"])
    solid((x0, 0.0, z0), (x1, top, z1))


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


def gauge(at, facing_yaw, pal, radius=0.06):
    """A round dial, its face towards facing_yaw (0 -z, 90 +x, 180 +z)."""
    rim = s.cyl("gauge_rim", (0, 0, 0), radius + 0.012, 0.03, "z", pal["dark"], segments=16)
    face = s.cyl("gauge_face", (0, 0, -0.016), radius, 0.005, "z", pal["gauge"], segments=16)
    needle = s.box("gauge_needle", (-0.004, -0.004, -0.024), (0.004, radius * 0.8, -0.02), pal["dark"])
    turn_all((rim, face, needle), at, facing_yaw)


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


def hatch_sockets(x_inside, z_from, z_to):
    """The hatch's controls (inside on the wall aft of it, outside on the hull) and its panel."""
    s.socket("hatch_control_0", (x_inside + 0.03, 1.25, z_to + 0.35), -90.0)
    s.socket("hatch_control_1", (x_inside - 0.55, 1.25, z_to + 0.25), 90.0)
    s.socket("panel_hatch", (x_inside + 0.03, 1.75, z_to + 1.1), -90.0)


# --- The hull -------------------------------------------------------------------------------------------------------------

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


def hatch_cutters(x_skin, z_from, z_to):
    """The boarding door's opening and the stair's slot under it, through a port side at x_skin."""
    return [((x_skin - 0.6, -0.02, z_from - 0.02), (x_skin + 0.4, 2.3, z_to + 0.02)),
            ((x_skin - 0.6, -0.5, z_from - 0.37), (x_skin + 0.4, -0.09, z_to + 0.37))]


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
            hi = (x0 + (x1 - x0) * c, y + 0.035, z1) if along_x else (x1, y + 0.035, z0 + (z1 - z0) * c)
            s.box("hazard", lo, hi, pal["hazard_y"] if i % 2 == 0 else pal["hazard_k"])
    strip(-4.95, 4.95, 4.1, 4.45, True)
    strip(-4.95, 4.95, 18.55, 18.9, True)
    strip(-4.95, -4.6, 4.45, 18.55, False)
    strip(4.6, 4.95, 4.45, 18.55, False)


def lift_jets(points, pal, y=-1.0):
    """Lift jets under the belly (fx_lift_glow_N lit by how hard they push)."""
    for i, (jx, jz) in enumerate(points):
        s.box("lift_housing", (jx - 0.58, y - 0.16, jz - 0.58), (jx + 0.58, y + 0.03, jz + 0.58), pal["secondary"], bevel=0.05)
        s.cyl("lift_nozzle", (jx, y - 0.29, jz), 0.36, 0.22, "y", pal["nozzle"], segments=16, cap=False, radius2=0.42, wall=0.03)
        s.cyl("lift_vane", (jx, y - 0.2, jz), 0.33, 0.03, "y", pal["dark"], segments=16)
        s.cyl("fx_lift_glow_%d" % i, (jx, y - 0.235, jz), 0.3, 0.02, "y", pal["engine_glow"], segments=16)


class raised:
    """Everything made inside `with kit.raised(floor):` put up onto a deck's floor (the furniture above is built on deck 0's)."""

    def __init__(self, floor):
        self.floor = floor

    def __enter__(self):
        import bpy
        self.before = set(bpy.context.scene.objects)
        return self

    def __exit__(self, *exc):
        import bpy
        from mathutils import Matrix
        up = Matrix.Translation(s.b((0.0, self.floor, 0.0)))
        for o in set(bpy.context.scene.objects) - self.before:
            if o.type == "MESH":
                o.data.transform(up)
                o.data.update()
            else:
                o.matrix_world = up @ o.matrix_world
        return False


def pipe_run(points, y, radius, material, brackets=1.5, bracket_material=None):
    """A pipe along straight runs between points (x, z) at a height, held up by a bracket every so often."""
    for (ax, az), (cx, cz) in zip(points, points[1:]):
        length = math.hypot(cx - ax, cz - az)
        axis = "x" if abs(cx - ax) > abs(cz - az) else "z"
        s.cyl("pipe", ((ax + cx) / 2, y, (az + cz) / 2), radius, length + radius * 2, axis, material, segments=12)
        if bracket_material is not None:
            n = max(1, int(length / brackets))
            for i in range(n + 1):
                t = i / n
                px, pz = ax + (cx - ax) * t, az + (cz - az) * t
                s.box("pipe_bracket", (px - 0.03, y - radius - 0.02, pz - 0.03), (px + 0.03, y + radius + 0.02, pz + 0.03), bracket_material)
