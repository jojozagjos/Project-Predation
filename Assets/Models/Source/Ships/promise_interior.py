"""MV Halloran's Promise -- what is in her rooms (the rooms themselves, floors, walls and doors, are the game's: ShipMap).

In the ship's frame, the same numbers as Game/World/ShipMap.cpp: walls' inside faces at x +-3.4 (the bay +-5.4), the deck at 0,
ceilings at 2.7 (the bay 5.6); the cockpit from the nose (its floor on under the windscreen to z -19.05) to its bulkhead at
-11.625, the ops room to -4.125, the
crew section to 3.25 (a corridor +-0.8 down it: the bunks and the galley to port, the loadout room to starboard), the bay
3.5 to 19.5, the engine room 19.75 to 24.5.

Worn and second-hand, but kept clear (you, 2026-12-07): chipped paint, cable run where it was easiest; no notices, boards or
papers on the walls, nothing hung across a doorway.

The game reads, by name:
  sockets   helm, panel_nav, panel_comms, panel_hatch, panel_bay, terminal_screen, loadout_screen, console,
            briefing_screen_0/1, hatch_control_0/1, spawn_0..7, suit_locker, anchor_cockpit, anchor_briefing,
            lamp_ceiling_*, lamp_wall_*, lamp_flood_* (the bay's)
  solid_*   what is walked into (boxes)

    blender --background --factory-startup --python promise_interior.py -- <out.glb> <out.blend>
"""

import math
import os
import sys

import bpy

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fittings as fit  # noqa: E402
import kit  # noqa: E402
import shiplib as s  # noqa: E402

s.reset()
box, cyl, socket, turned = s.box, s.cyl, s.socket, s.turned_box

# --- Materials -----------------------------------------------------------------------------------------------------------
furniture = s.mat("furniture", (0.27, 0.29, 0.3), 0.6, 0.5, surface="painted_metal", surface_scale=1.2, surface_wear=0.45)
casing = s.mat("console_casing", (0.24, 0.25, 0.27), 0.55, 0.5, surface="console_casing", surface_scale=1.2, surface_keep=0.3)
bare = s.mat("bare_steel", (0.45, 0.45, 0.46), 0.45, 0.85, surface="cut_metal", surface_scale=1.0, surface_keep=0.4)
dark = s.mat("frame_dark", (0.13, 0.13, 0.14), 0.55, 0.8, surface="hull_dark", surface_scale=1.5, surface_keep=0.3)
pipe = s.mat("pipe", (0.42, 0.42, 0.43), 0.45, 0.85, surface="pipe_steel", surface_scale=1.0, surface_keep=0.3)
pipe_red = s.mat("pipe_red", (0.45, 0.1, 0.08), 0.55, 0.4, surface="painted_metal", surface_scale=0.8, surface_wear=0.5)
pipe_blue = s.mat("pipe_blue", (0.1, 0.2, 0.42), 0.55, 0.4, surface="painted_metal", surface_scale=0.8, surface_wear=0.5)
tray = s.mat("cable_tray", (0.22, 0.23, 0.24), 0.5, 0.7, surface="metal_grate", surface_scale=0.6, surface_keep=0.4)
cable = s.mat("cable", (0.05, 0.05, 0.055), 0.8, 0.0)
cable_y = s.mat("cable_yellow", (0.55, 0.42, 0.06), 0.7, 0.0)
top = s.mat("tabletop", (0.46, 0.45, 0.42), 0.6, 0.0, surface="worktop", surface_scale=1.0, surface_keep=0.3)
cushion = s.mat("cushion", (0.22, 0.25, 0.30), 0.95, 0.0, surface="fabric_cushion", surface_scale=0.8, surface_keep=0.3)
seat_leather = s.mat("seat", (0.13, 0.12, 0.11), 0.8, 0.0, surface="fabric_cushion", surface_scale=0.5, surface_keep=0.25)
mattress = s.mat("mattress", (0.52, 0.52, 0.49), 0.95, 0.0, surface="fabric_cushion", surface_scale=0.8, surface_keep=0.3)
blankets = [s.mat("blanket_%d" % i, c, 0.95, 0.0, surface="fabric_cushion", surface_scale=0.6, surface_keep=0.35)
            for i, c in enumerate(((0.22, 0.26, 0.32), (0.34, 0.18, 0.14), (0.2, 0.28, 0.2), (0.3, 0.3, 0.33)))]
curtain = s.mat("curtain", (0.24, 0.27, 0.22), 0.95, 0.0, surface="fabric_cushion", surface_scale=0.7, surface_keep=0.35)
hazard = s.mat("hazard", (0.72, 0.55, 0.10), 0.7, 0.1, surface="painted_metal", surface_scale=0.8, surface_wear=0.6)
rubber = s.mat("rubber", (0.05, 0.05, 0.05), 0.95, 0.0)
white_paint = s.mat("white_paint", (0.7, 0.7, 0.66), 0.6, 0.2, surface="painted_metal", surface_scale=1.0, surface_wear=0.45)
glow_green = s.mat("glow_green", (0.2, 0.9, 0.4), 0.4, 0.0, glow=(0.2, 0.9, 0.4), glow_strength=2.0)
glow_amber = s.mat("glow_amber", (1.0, 0.6, 0.15), 0.4, 0.0, glow=(1.0, 0.6, 0.15), glow_strength=2.0)
glow_red = s.mat("glow_red", (1.0, 0.15, 0.1), 0.4, 0.0, glow=(1.0, 0.15, 0.1), glow_strength=2.0)
glow_blue = s.mat("glow_blue", (0.12, 0.3, 0.7), 0.4, 0.0, glow=(0.12, 0.3, 0.7), glow_strength=0.35)
glow_warm = s.mat("glow_warm", (1.0, 0.85, 0.6), 0.4, 0.0, glow=(1.0, 0.85, 0.6), glow_strength=1.5)
gauge_face = s.mat("gauge_face", (0.82, 0.8, 0.72), 0.5, 0.0)
mug = s.mat("mug", (0.72, 0.55, 0.10), 0.5, 0.0)

TOP = 2.7
HALF = 3.4
BAY_HALF = 5.4


def solid(lo, hi):
    """What is walked into: a box that is never drawn."""
    return box("solid_", lo, hi, None)


def switches(x0, x1, y, z, rows=2, facing="z", colour=None):
    """A strip of toggles and lit buttons across a panel's face (at z, facing +z; or at x facing +-x)."""
    n = max(2, int((x1 - x0) / 0.07))
    for r in range(rows):
        for i in range(n):
            t = x0 + (x1 - x0) * (i + 0.5) / n
            m = (glow_green if (i + r) % 5 == 0 else glow_amber if (i * 7 + r) % 11 == 0 else dark) if colour is None else colour
            yy = y + r * 0.06
            if facing == "z":
                box("switch", (t - 0.012, yy - 0.012, z), (t + 0.012, yy + 0.012, z + 0.02), m)
            else:
                sg = 1.0 if facing == "+x" else -1.0
                box("switch", (z, yy - 0.012, t - 0.012), (z + sg * 0.02, yy + 0.012, t + 0.012), m)


def gauge(at, facing_yaw, radius=0.06):
    """A round dial with its needle, a real gauge (not a screen), its face towards facing_yaw (the game's: 0 -z, 90 +x, 180 +z)."""
    rim = cyl("gauge_rim", at, radius + 0.012, 0.03, "z", dark, segments=16)
    face = cyl("gauge_face", (at[0], at[1], at[2] + 0.016), radius, 0.005, "z", gauge_face, segments=16)
    needle = box("gauge_needle", (at[0] - 0.004, at[1] - 0.004, at[2] + 0.02), (at[0] + 0.004, at[1] + radius * 0.8, at[2] + 0.024), dark)
    turn = 180.0 - facing_yaw
    if abs(turn) > 1e-3:
        for o in (rim, face, needle):
            o.data.transform(s.G2B @ s.Matrix.Translation(at) @ s.Matrix.Rotation(math.radians(turn), 4, "Y") @
                             s.Matrix.Translation((-at[0], -at[1], -at[2])) @ s.G2B.inverted())
    return face


def pipe_run(points, radius, material, segments=10):
    """A pipe along straight runs between points (each run along one axis), with a joint at each bend."""
    for a, c in zip(points, points[1:]):
        axis = "x" if abs(a[0] - c[0]) > 1e-4 else ("y" if abs(a[1] - c[1]) > 1e-4 else "z")
        length = abs({"x": a[0] - c[0], "y": a[1] - c[1], "z": a[2] - c[2]}[axis])
        mid = ((a[0] + c[0]) / 2, (a[1] + c[1]) / 2, (a[2] + c[2]) / 2)
        cyl("pipe", mid, radius, length, axis, material, segments=segments)
    for p in points[1:-1]:
        cyl("pipe_joint", p, radius * 1.25, radius * 2.6, "y", material, segments=segments)


def clamps(axis, fixed, along, radius, material=dark):
    """Brackets holding a pipe to its wall, along one axis at the given places."""
    for t in along:
        p = list(fixed)
        idx = {"x": 0, "y": 1, "z": 2}[axis]
        p[idx] = t
        cyl("clamp", tuple(p), radius * 1.4, 0.05, axis, material, segments=8)


def cable_tray(x0, x1, y, z0, z1, ceiling=TOP):
    """A tray of cables along the ceiling (from x0..x1 across, z0..z1 along) on hangers up to it."""
    box("tray", (x0, y - 0.06, z0), (x1, y - 0.05, z1), tray)
    box("tray_lip", (x0, y - 0.06, z0), (x0 + 0.01, y - 0.003, z1), tray)
    box("tray_lip", (x1 - 0.01, y - 0.06, z0), (x1, y - 0.003, z1), tray)
    w = x1 - x0
    for k, m in enumerate((cable, cable, cable_y, cable)):
        cx = x0 + w * (k + 0.5) / 4
        cyl("cable", (cx, y - 0.035, (z0 + z1) / 2), 0.018, z1 - z0, "z", m, segments=6)
    n = max(1, int((z1 - z0) / 1.2))
    for i in range(n + 1):
        z = z0 + (z1 - z0) * i / n
        box("hanger", (x0 - 0.01, y - 0.065, z - 0.015), (x1 + 0.01, ceiling, z + 0.015), dark)



def seat(x, z, yaw, tall=False):
    """A crew seat on a pedestal: cushion, arms, its back an open frame for the pack on a suit's back (kit.seat), harness."""
    parts = []
    parts.append(cyl("seat_post", (0, 0.2, 0), 0.07, 0.4, "y", dark, segments=10))
    parts.append(box("seat_foot", (-0.25, 0.0, -0.25), (0.25, 0.04, 0.25), dark, bevel=0.01))
    parts.append(box("seat_pan", (-0.25, 0.4, -0.25), (0.25, 0.47, 0.25), dark, bevel=0.01))
    parts.append(box("seat_cushion", (-0.23, 0.47, -0.24), (0.23, 0.55, 0.22), seat_leather, bevel=0.03))
    h = 1.5 if tall else 1.05
    for sx in (-0.3, 0.26):
        parts.append(box("seat_upright", (sx, 0.42, 0.21), (sx + 0.04, h - 0.02, 0.27), dark, bevel=0.008))
        parts.append(box("harness", (sx + 0.005, 0.7, 0.2), (sx + 0.035, h - 0.2, 0.212), cable_y))
    parts.append(box("seat_back_bar", (-0.28, 0.42, 0.215), (0.28, 0.5, 0.265), dark))
    parts.append(box("seat_back_pad", (-0.22, 0.49, 0.17), (0.22, 0.66, 0.23), seat_leather, bevel=0.025))
    if tall:
        parts.append(box("seat_head_bar", (-0.28, 1.34, 0.22), (0.28, 1.4, 0.26), dark))
        parts.append(box("seat_head_pad", (-0.17, 1.26, 0.17), (0.17, 1.48, 0.235), seat_leather, bevel=0.03))
    for sx in (-0.27, 0.23):
        parts.append(box("seat_arm", (sx, 0.62, -0.18), (sx + 0.04, 0.66, 0.2), seat_leather, bevel=0.01))
        parts.append(box("seat_arm_post", (sx + 0.01, 0.47, 0.12), (sx + 0.03, 0.62, 0.16), dark))
    for o in parts:
        s.place(o, (x, 0.0, z), yaw)
    socket("sit", (x, 0.55, z), yaw)  # (a place to sit: the game lets the crew sit in every one)
    solid((x - 0.26, 0.0, z - 0.26), (x + 0.26, 0.55, z + 0.26))


# =========================================================================================================================
# The cockpit
# =========================================================================================================================
# Open into the nose (you, 2026-12-07: walk right up to the windscreen): the floor runs on under the sloping glass (ShipMap: to
# z -19.05), the nose lined inside, its three panes cut through the lining. The helm under the glass, narrower than the nose so
# there is room either side of it to stand at the outer panes; the two pilots' seats behind it.
NOSE = -17.0
NOSE_FLOOR = -19.05


def nose_outline(half, low, high, top_cut, bottom_cut):
    """promise_hull.py's outline: eight points round a section across the ship."""
    return [(-half + bottom_cut, low), (-half, low + bottom_cut), (-half, high - top_cut), (-half + top_cut, high),
            (half - top_cut, high), (half, high - top_cut), (half, low + bottom_cut), (half - bottom_cut, low)]


def drawn_in(points, by):
    mid = (min(y for _, y in points) + max(y for _, y in points)) / 2.0
    return [(x - by * (1 if x > 0 else -1), y - by * (1 if y > mid else -1)) for x, y in points]


# The hull's nose sections (promise_hull.py's NOSE), the lining 0.12 inside them, from the cockpit's sides forward.
HULL_NOSE = [(-20.0, nose_outline(2.3, -0.3, 1.2, 0.55, 0.5)), (-19.4, nose_outline(3.2, -0.6, 2.2, 1.1, 0.8)),
             (-18.4, nose_outline(3.75, -0.9, 3.0, 0.9, 0.7))]
nose_lining = s.mat("nose_lining", (0.30, 0.33, 0.33), 0.8, 0.0, surface="ship_panel", surface_scale=10.0, surface_keep=0.1)
nose_deck = s.mat("nose_deck", (0.16, 0.17, 0.18), 0.9, 0.0, surface="deck_plate", surface_scale=1.6, surface_keep=0.6)
room = nose_outline(HALF, -0.3, TOP, 0.02, 0.02)
lining = s.loft("nose_lining", [(z, drawn_in(o, 0.12)) for z, o in HULL_NOSE] + [(NOSE, room)], nose_lining, closed=True, cap_start=True)
lining.data.flip_normals()  # (seen from inside)
thick = lining.modifiers.new("thick", "SOLIDIFY")
thick.thickness = 0.03
thick.offset = 1.0
for i, (lo, hi) in enumerate((((-2.25, 1.35, -19.95), (-0.85, 2.85, -18.2)), ((-0.75, 1.35, -19.95), (0.75, 2.85, -18.2)),
                              ((0.85, 1.35, -19.95), (2.25, 2.85, -18.2)))):
    pane = box("pane_cutter_%d" % i, lo, hi, None)
    cut = lining.modifiers.new("pane_%d" % i, "BOOLEAN")
    cut.operation = "DIFFERENCE"
    cut.solver = "EXACT"
    cut.object = pane
bpy.context.view_layer.objects.active = lining
for m in list(lining.modifiers):
    bpy.ops.object.modifier_apply(modifier=m.name)
for o in [o for o in bpy.context.scene.objects if o.name.startswith("pane_cutter_")]:
    bpy.data.objects.remove(o, do_unlink=True)
# Its floor, out to the lining at the deck's height.
floor = lambda half: [(-half, -0.1), (half, -0.1), (half, 0.0), (-half, 0.0)]  # noqa: E731
s.loft("nose_deck", [(NOSE_FLOOR - 0.05, floor(3.1)), (-18.4, floor(3.66)), (NOSE, floor(HALF + 0.02))], nose_deck, closed=True, cap_start=True,
       cap_end=True)
# The windscreen's mullions and its sill, inside.
for x in (-0.8, 0.8):
    s.plate("windscreen_mullion", [(x - 0.053, 1.35, -19.9), (x + 0.053, 1.35, -19.9), (x + 0.053, 2.85, -18.59), (x - 0.053, 2.85, -18.59)], 0.04, dark)

# The helm: a console under the glass, its top level where the screens lie in it, a ledge of switches along its front under the
# glass, a kick recess along its foot.
HELM_FRONT, HELM_BACK, HELM_HALF = -19.5, -18.75, 1.75
box("helm_body", (-HELM_HALF, 0.12, HELM_FRONT), (HELM_HALF, 0.78, HELM_BACK), casing, bevel=0.02)
box("helm_kick", (-HELM_HALF + 0.05, 0.0, HELM_FRONT + 0.05), (HELM_HALF - 0.05, 0.12, HELM_BACK - 0.1), dark)
box("helm_ledge", (-HELM_HALF, 0.78, HELM_FRONT), (HELM_HALF, 0.95, HELM_FRONT + 0.2), casing, bevel=0.015)
box("helm_edge", (-HELM_HALF - 0.02, 0.75, HELM_BACK - 0.08), (HELM_HALF + 0.02, 0.79, HELM_BACK + 0.01), rubber, bevel=0.01)
switches(-1.6, -1.0, 0.83, HELM_FRONT + 0.2, rows=2)
switches(-0.5, 0.5, 0.83, HELM_FRONT + 0.2, rows=2)
switches(1.0, 1.6, 0.83, HELM_FRONT + 0.2, rows=2)
solid((-HELM_HALF, 0.0, HELM_FRONT), (HELM_HALF, 0.95, HELM_BACK + 0.01))
socket("helm", (0.0, 0.795, -19.08))
# The screens either side of the course screen, lying in the console tipped up to the seats (ShipMap::Panels' sizes).
socket("panel_nav", (-1.16, 0.782 + 0.23 * math.sin(math.radians(25.0)), -19.08), 0.0, -65.0)
socket("panel_comms", (1.16, 0.782 + 0.23 * math.sin(math.radians(25.0)), -19.08), 0.0, -65.0)
# Throttles on a pedestal between the seats.
box("throttle_pedestal", (-0.2, 0.0, -18.55), (0.2, 0.7, -17.95), casing, bevel=0.02)
for x in (-0.08, 0.08):
    turned("throttle_lever", (x, 0.8, -18.3), (0.03, 0.18, 0.03), 0.0, bare, pitch=-20.0)
    turned("throttle_knob", (x, 0.89, -18.27), (0.06, 0.04, 0.05), 0.0, rubber, bevel=0.01, pitch=-20.0)
solid((-0.2, 0.0, -18.55), (0.2, 0.7, -17.95))
# The two pilots' seats.
for x in (-1.0, 1.0):
    seat(x, -17.75, 0.0, tall=True)
# A station either side behind the seats: engineering to port, comms to starboard -- a desk against the hull, a raised back
# along the wall with its switches and a dial on its face to the room.
for sgn in (-1.0, 1.0):
    x0, x1 = (-HALF, -HALF + 0.6) if sgn < 0 else (HALF - 0.6, HALF)
    box("station", (x0, 0.0, -12.9), (x1, 0.85, -11.75), casing, bevel=0.02)
    bx0, bx1 = (-HALF, -HALF + 0.22) if sgn < 0 else (HALF - 0.22, HALF)
    box("station_back", (bx0, 0.85, -12.85), (bx1, 1.45, -11.8), casing, bevel=0.015)
    face_x = bx1 if sgn < 0 else bx0
    for k in range(3):
        for i in range(8):
            z = -12.75 + i * 0.13
            m = glow_amber if (i + k) % 4 == 0 else dark
            box("station_switch", (face_x - 0.005 if sgn < 0 else face_x - 0.015, 0.95 + k * 0.1, z), (face_x + 0.015 if sgn < 0 else face_x + 0.005, 0.98 + k * 0.1, z + 0.05), m)
    gauge((face_x + (0.016 if sgn < 0 else -0.016), 1.3, -12.05), 90.0 if sgn < 0 else -90.0, 0.06)
    solid((x0, 0.0, -12.9), (x1, 1.45, -11.75))
    # Cable bundles along the ceiling's edges.
    cable_tray(sgn * 3.0 - 0.15, sgn * 3.0 + 0.15, TOP, NOSE + 0.1, -11.8)
# The chart table behind the pilots (the game's console, its screen on top): a pedestal, a heavy top with a rail.
NAV_Z = -14.4
box("nav_base", (-0.5, 0.0, NAV_Z - 0.22), (0.5, 0.12, NAV_Z + 0.22), dark, bevel=0.02)
box("nav_pedestal", (-0.32, 0.12, NAV_Z - 0.15), (0.32, 0.85, NAV_Z + 0.15), casing, bevel=0.02)
box("nav_top", (-0.62, 0.85, NAV_Z - 0.32), (0.62, 1.05, NAV_Z + 0.32), casing, bevel=0.025)
box("nav_rail", (-0.66, 0.98, NAV_Z - 0.36), (0.66, 1.0, NAV_Z + 0.36), bare, bevel=0.008)
switches(-0.5, 0.5, 0.9, NAV_Z + 0.32, rows=2)
solid((-0.62, 0.0, NAV_Z - 0.32), (0.62, 1.05, NAV_Z + 0.32))
socket("console", (0.0, 0.0, NAV_Z), 180.0)
socket("anchor_cockpit", (0.0, 0.0, -16.0))
s.socket("lamp_wall_0", (-1.8, TOP - 0.14, -15.0))
s.socket("lamp_wall_1", (1.8, TOP - 0.14, -15.0))

# =========================================================================================================================
# The ops room
# =========================================================================================================================
OPS_FRONT = -11.375
# The crew's meeting room: the table down the middle of it, a chair for everybody, the screens forward.
kit.meeting_table(0.0, -8.5, dict(top=top, frame=dark, dark=rubber, glow_a=glow_amber, casing=casing, bare=bare, seat=seat_leather))
socket("anchor_briefing", (0.0, 0.0, -6.4))
for i, x in enumerate((-2.05, 2.05)):
    socket("briefing_screen_%d" % i, (x, 1.55, OPS_FRONT + 0.05))
# The contract terminal's desk on the starboard wall, its screen over it (the game's): drawers, a worn top, a stool.
box("desk", (HALF - 0.55, 0.0, -10.0), (HALF, 0.88, -8.4), furniture, bevel=0.015)
box("desk_top", (HALF - 0.6, 0.88, -10.05), (HALF, 0.92, -8.35), top, bevel=0.01)
for k in range(3):
    box("desk_drawer", (HALF - 0.56, 0.12 + k * 0.25, -9.95), (HALF - 0.55, 0.32 + k * 0.25, -9.25), dark)
    box("desk_handle", (HALF - 0.58, 0.25 + k * 0.25, -9.7), (HALF - 0.56, 0.27 + k * 0.25, -9.5), bare)
socket("terminal_screen", (HALF - 0.035, 1.62, -9.2), 90.0)
solid((HALF - 0.6, 0.0, -10.05), (HALF, 0.92, -8.35))
# Jump seats along the port wall forward of the hatch: fold-down pans, a back pad each, harness.
for i in range(2):
    z = -11.0 + i * 0.85
    box("jump_back", (-HALF, 0.5, z), (-HALF + 0.08, 1.35, z + 0.6), seat_leather, bevel=0.02)
    box("jump_pan", (-HALF + 0.05, 0.45, z + 0.03), (-HALF + 0.48, 0.52, z + 0.57), dark, bevel=0.01)
    box("jump_cushion", (-HALF + 0.07, 0.52, z + 0.05), (-HALF + 0.46, 0.57, z + 0.55), seat_leather, bevel=0.015)
    for zz in (z + 0.18, z + 0.42):
        box("jump_harness", (-HALF + 0.08, 0.7, zz - 0.02), (-HALF + 0.09, 1.3, zz + 0.02), cable_y)
    socket("sit", (-HALF + 0.27, 0.57, z + 0.3), 90.0)
    box("jump_strut", (-HALF, 0.0, z + 0.27), (-HALF + 0.45, 0.45, z + 0.33), dark)
solid((-HALF, 0.0, -11.05), (-HALF + 0.5, 0.57, -9.4))
# A bench along the starboard wall, aft, across from the hatch.
box("bench", (HALF - 0.45, 0.0, -6.9), (HALF, 0.45, -4.4), furniture, bevel=0.015)
box("bench_pad", (HALF - 0.43, 0.45, -6.85), (HALF - 0.02, 0.52, -4.45), cushion, bevel=0.02)
box("bench_back", (HALF - 0.08, 0.52, -6.85), (HALF, 1.05, -4.45), cushion, bevel=0.02)
for z in (-6.45, -5.65, -4.85):
    socket("sit", (HALF - 0.24, 0.52, z), -90.0)
solid((HALF - 0.45, 0.0, -6.9), (HALF, 0.52, -4.4))
# Everybody arriving: aft of the table, two rows of four, looking forward at the screens.
for p in range(8):
    socket("spawn_%d" % p, (-1.3 + (p % 4) * 1.0, 0.1, -5.6 + (p // 4) * 0.9))
s.socket("lamp_ceiling_0", (0.0, TOP - 0.04, -9.5))
s.socket("lamp_ceiling_1", (0.0, TOP - 0.04, -6.0))
cable_tray(HALF - 0.35, HALF - 0.05, TOP, -11.3, -4.2)
# The boarding hatch (the game's, ShipMap): its control inside on the wall aft of it and outside on the hull, its panel by it.
socket("hatch_control_0", (-HALF, 1.3, -5.75), -90.0)
socket("hatch_control_1", (-HALF - 0.25 - 0.3, 1.3, -5.85), 90.0)
socket("panel_hatch", (-HALF + 0.03, 1.75, -5.0), -90.0)

# =========================================================================================================================
# The crew section: the corridor; the bunks and the galley to port; the loadout room to starboard
# =========================================================================================================================
CREW_FRONT = -3.875
CREW_BACK = 3.25
cable_tray(-0.35, 0.35, TOP, CREW_FRONT, CREW_BACK)
s.socket("lamp_ceiling_3", (0.0, TOP - 0.04, -1.8))
s.socket("lamp_ceiling_4", (0.0, TOP - 0.04, 1.9))

# --- The bunks: two stacks of two along the hull, curtains, reading lamps, a shelf each --------------------------------------
BUNK_ROOM_BACK = 0.45
for b_i, (z0, z1) in enumerate(((-3.8, -1.8), (-1.72, 0.28))):
    for zp in (z0 + 0.05, z1 - 0.05):
        box("bunk_post", (-HALF + 0.02, 0.0, zp - 0.03), (-HALF + 0.08, 2.3, zp + 0.03), dark)
        box("bunk_post", (-HALF + 0.9, 0.0, zp - 0.03), (-HALF + 0.96, 2.3, zp + 0.03), dark)
    for l_i, level in enumerate((0.35, 1.45)):
        box("bunk_frame", (-HALF, level, z0), (-HALF + 0.97, level + 0.12, z1), dark, bevel=0.01)
        box("mattress", (-HALF + 0.07, level + 0.12, z0 + 0.05), (-HALF + 0.92, level + 0.28, z1 - 0.05), mattress, bevel=0.04)
        box("blanket", (-HALF + 0.05, level + 0.28, z0 + 0.1), (-HALF + 0.94, level + 0.34, z1 - 0.55), blankets[(b_i * 2 + l_i) % 4], bevel=0.025)
        box("pillow", (-HALF + 0.17, level + 0.28, z1 - 0.5), (-HALF + 0.82, level + 0.41, z1 - 0.12), mattress, bevel=0.05)
        # The curtain on its rail along the open side, drawn back to the head.
        box("curtain_rail", (-HALF + 0.98, level + 1.0, z0 + 0.05), (-HALF + 1.0, level + 1.02, z1 - 0.05), bare)
        # Bunched in folds: overlapping, in and out.
        for k in range(5):
            zc = z1 - 0.08 - k * 0.07
            box("curtain", (-HALF + 0.96 + (k % 2) * 0.025, level + 0.34, zc - 0.1), (-HALF + 0.985 + (k % 2) * 0.025, level + 1.0, zc), curtain, bevel=0.008)
        # A reading lamp at the head, a shelf on the hull with a few things on it.
        box("reading_lamp", (-HALF + 0.02, level + 0.75, z1 - 0.35), (-HALF + 0.08, level + 0.8, z1 - 0.2), dark)
        box("fx_reading_lamp", (-HALF + 0.08, level + 0.75, z1 - 0.34), (-HALF + 0.085, level + 0.79, z1 - 0.21), glow_warm)
        box("bunk_shelf", (-HALF, level + 0.55, z0 + 0.3), (-HALF + 0.14, level + 0.57, z0 + 0.9), furniture)
        box("book", (-HALF + 0.02, level + 0.57, z0 + 0.35), (-HALF + 0.12, level + 0.72, z0 + 0.4), blankets[(b_i + l_i + 1) % 4])
    # Drawers under the lower bunk.
    for k in range(2):
        za = z0 + 0.15 + k * 0.9
        box("bunk_drawer", (-HALF + 0.05, 0.05, za), (-HALF + 0.92, 0.3, za + 0.8), furniture, bevel=0.01)
        box("bunk_drawer_handle", (-HALF + 0.92, 0.17, za + 0.3), (-HALF + 0.94, 0.19, za + 0.5), bare)
    solid((-HALF, 0.0, z0), (-HALF + 0.97, 0.47, z1))
    solid((-HALF, 1.45, z0), (-HALF + 0.97, 1.57, z1))
s.socket("lamp_wall_2", (-2.1, TOP - 0.14, -1.8))

# --- The galley: a counter along the hull with a sink and a hotplate, cupboards over it either side of the porthole, a fridge,
# a fold-down table on the aft bulkhead and two stools --------------------------------------------------------------------
G0, G1 = 0.55, CREW_BACK
box("counter", (-HALF, 0.0, G0 + 0.05), (-HALF + 0.6, 0.88, 2.6), furniture, bevel=0.015)
box("counter_top", (-HALF, 0.88, G0 + 0.03), (-HALF + 0.64, 0.92, 2.62), top, bevel=0.01)
box("sink", (-HALF + 0.12, 0.8, 0.85), (-HALF + 0.5, 0.925, 1.35), bare, bevel=0.01)
cyl("tap", (-HALF + 0.08, 1.0, 1.1), 0.015, 0.18, "y", bare, segments=8)
box("tap_spout", (-HALF + 0.08, 1.08, 1.085), (-HALF + 0.22, 1.1, 1.115), bare)
box("hotplate", (-HALF + 0.08, 0.92, 1.85), (-HALF + 0.55, 0.94, 2.45), rubber)
for zc in (2.0, 2.3):
    cyl("hotplate_ring", (-HALF + 0.3, 0.945, zc), 0.1, 0.005, "y", dark, segments=16)
box("coffee_maker", (-HALF + 0.06, 0.92, 1.45), (-HALF + 0.36, 1.32, 1.72), dark, bevel=0.02)
box("fx_coffee_light", (-HALF + 0.36, 1.2, 1.55), (-HALF + 0.365, 1.23, 1.58), glow_red)
for zz, zz1 in ((G0 + 0.05, 1.45), (2.15, 2.6)):
    box("cupboard", (-HALF, 1.55, zz), (-HALF + 0.38, 2.3, zz1), furniture, bevel=0.015)
    box("cupboard_handle", (-HALF + 0.38, 1.6, zz + 0.1), (-HALF + 0.4, 1.62, zz + 0.3), bare)
box("fridge", (-HALF, 0.0, 2.62), (-HALF + 0.62, 1.95, G1 - 0.02), white_paint, bevel=0.02)
box("fridge_handle", (-HALF + 0.62, 0.9, 2.66), (-HALF + 0.64, 1.5, 2.7), bare)
box("fridge_seam", (-HALF + 0.62, 1.2, 2.63), (-HALF + 0.622, 1.21, G1 - 0.03), dark)
solid((-HALF, 0.0, G0 + 0.03), (-HALF + 0.64, 0.92, 2.62))
solid((-HALF, 0.0, 2.62), (-HALF + 0.62, 1.95, G1 - 0.02))
# The table folds down from the aft bulkhead on a strut; the stools are bolted to the deck.
box("galley_table", (-2.55, 0.72, G1 - 0.6), (-1.25, 0.76, G1 - 0.02), top, bevel=0.01)
box("galley_table_strut", (-1.95, 0.0, G1 - 0.35), (-1.85, 0.72, G1 - 0.25), dark)
solid((-2.55, 0.0, G1 - 0.6), (-1.25, 0.76, G1 - 0.02))
for x in (-2.25, -1.55):
    cyl("stool_post", (x, 0.25, G1 - 0.95), 0.04, 0.5, "y", dark, segments=8)
    cyl("stool_seat", (x, 0.52, G1 - 0.95), 0.17, 0.05, "y", cushion, segments=14)
    socket("sit", (x, 0.545, G1 - 0.95), 180.0)
    cyl("stool_foot", (x, 0.015, G1 - 0.95), 0.15, 0.03, "y", dark, segments=12)
    solid((x - 0.17, 0.0, G1 - 1.12), (x + 0.17, 0.55, G1 - 0.78))
box("porthole_frame", (-HALF, 1.28, 1.48), (-HALF + 0.05, 1.35, 2.12), dark)
box("porthole_frame", (-HALF, 1.85, 1.48), (-HALF + 0.05, 1.92, 2.12), dark)
box("porthole_frame", (-HALF, 1.35, 1.48), (-HALF + 0.05, 1.85, 1.55), dark)
box("porthole_frame", (-HALF, 1.35, 2.05), (-HALF + 0.05, 1.85, 2.12), dark)
s.socket("lamp_ceiling_5", (-2.1, TOP - 0.04, 1.9))
pipe_run([(-HALF + 0.08, 0.6, 0.9), (-HALF + 0.08, 0.6, 0.62), (-HALF + 0.08, TOP - 0.1, 0.62)], 0.03, pipe)

# --- The loadout room: the loadout locker facing the door, a bench and rack on the forward bulkhead; the suit locker's place
box("loadout", (HALF - 0.55, 0.0, -1.85), (HALF, 2.4, -0.15), furniture, bevel=0.02)
box("loadout_door", (HALF - 0.57, 0.08, -1.82), (HALF - 0.55, 2.3, -0.18), dark)
box("loadout_sign", (HALF - 0.575, 2.12, -1.6), (HALF - 0.57, 2.28, -0.4), hazard)
for z in (-1.9, -0.1):
    box("loadout_line", (HALF - 1.6, 0.0, z - 0.04), (HALF - 0.55, 0.004, z + 0.04), hazard)
box("loadout_line", (HALF - 1.68, 0.0, -1.9), (HALF - 1.6, 0.004, -0.1), hazard)
socket("loadout_screen", (HALF - 0.6, 1.5, -1.0), 90.0)
solid((HALF - 0.55, 0.0, -1.85), (HALF, 2.4, -0.15))
box("gear_bench", (1.1, 0.0, CREW_FRONT), (HALF - 0.1, 0.9, CREW_FRONT + 0.7), furniture, bevel=0.015)
box("gear_bench_top", (1.05, 0.9, CREW_FRONT), (HALF - 0.05, 0.92, CREW_FRONT + 0.75), top, bevel=0.01)
box("gear_rack", (1.3, 1.3, CREW_FRONT), (HALF - 0.4, 2.2, CREW_FRONT + 0.3), dark, bevel=0.01)
for i in range(6):
    x = 1.45 + i * 0.27
    box("rack_slot", (x, 1.35, CREW_FRONT + 0.3), (x + 0.04, 2.15, CREW_FRONT + 0.32), bare)
solid((1.05, 0.0, CREW_FRONT), (HALF - 0.05, 0.92, CREW_FRONT + 0.75))
solid((1.3, 1.3, CREW_FRONT), (HALF - 0.4, 2.2, CREW_FRONT + 0.3))
# The suit locker (the game's own model: suit_locker.py) on the starboard wall between the bench and the loadout locker.
socket("suit_locker", (HALF, 0.0, -2.6), 90.0)
s.socket("lamp_ceiling_6", (2.1, TOP - 0.04, -1.6))
# A bench to pull boots on at, aft of the door, across from the gear locker.
with fit.at(0.9, 1.75, 90.0):
    fit.boot_bench(dict(seat=seat_leather, frame=dark, rail=bare, furniture=furniture, bare=bare), 1.5)

# --- Its aft end: the air tanks the bay is pumped into, a scrubber, pipes and gauges ----------------------------------------
U0 = 1.95
for x in (1.4, 1.85, 2.3, 2.75):
    cyl("air_tank", (x, 0.95, 2.98), 0.2, 1.7, "y", pipe_blue, segments=16)
    cyl("air_tank_cap", (x, 1.85, 2.98), 0.11, 0.12, "y", bare, segments=12)
    pipe_run([(x, 1.91, 2.98), (x, 2.35, 2.98)], 0.025, pipe)
pipe_run([(1.3, 2.35, 2.98), (3.1, 2.35, 2.98)], 0.04, pipe)
pipe_run([(3.1, 2.35, 2.98), (3.1, 2.35, U0 + 0.15), (3.1, TOP - 0.05, U0 + 0.15)], 0.04, pipe)
box("tank_strap", (1.15, 1.25, 3.18), (3.0, 1.31, 3.21), dark)
box("scrubber", (2.85, 0.0, U0 + 0.1), (HALF, 1.1, U0 + 0.55), casing, bevel=0.015)
gauge((HALF - 0.03, 1.5, 2.2), -90.0, 0.07)
gauge((HALF - 0.03, 1.5, 2.45), -90.0, 0.07)
solid((1.18, 0.0, 2.76), (2.97, 1.97, CREW_BACK))
solid((2.85, 0.0, U0 + 0.1), (HALF, 1.1, U0 + 0.55))
s.socket("lamp_ceiling_7", (2.1, TOP - 0.04, 2.25))

# =========================================================================================================================
# The bay
# =========================================================================================================================
BAY_FRONT, BAY_BACK, BAY_TOP = 3.5, 19.5, 5.6
socket("panel_bay", (-2.3, 1.6, BAY_FRONT + 0.05), 0.0)
for i, (x, z) in enumerate(((-3.2, 7.5), (-3.2, 15.5), (3.2, 7.5), (3.2, 15.5))):
    s.socket("lamp_flood_%d" % i, (x, BAY_TOP - 0.1, z))
for sgn in (-1.0, 1.0):
    cable_tray(sgn * 5.05 - 0.2, sgn * 5.05 + 0.2, 4.9, BAY_FRONT + 0.3, BAY_BACK - 0.3, BAY_TOP)
    # A hose reel and an extinguisher on each wall.
    cyl("hose_reel", (sgn * (BAY_HALF - 0.15), 1.3, 4.9), 0.35, 0.22, "x", pipe_red, segments=18)
    cyl("hose_hub", (sgn * (BAY_HALF - 0.27), 1.3, 4.9), 0.12, 0.06, "x", dark, segments=12)
    cyl("extinguisher", (sgn * (BAY_HALF - 0.12), 0.55, 6.3), 0.09, 0.6, "y", pipe_red, segments=12)
    box("extinguisher_bracket", (sgn * (BAY_HALF - 0.02), 0.4, 6.25), (sgn * BAY_HALF, 0.9, 6.35), dark)
# A ladder up the starboard wall to the girders, for the floods.
for x in (BAY_HALF - 0.05,):
    for zz in (12.3, 12.75):
        box("ladder_rail", (x - 0.12, 0.0, zz), (x - 0.08, BAY_TOP - 0.3, zz + 0.04), hazard)
    for y in [0.3 + 0.3 * i for i in range(17)]:
        cyl("ladder_rung", (x - 0.1, y, 12.54), 0.015, 0.45, "z", bare, segments=6)
# Floor paint: the shuttle's spot.
for (x0, x1, z0, z1) in ((-0.06, 0.06, 4.0, 4.6), (-0.06, 0.06, 18.4, 19.0)):
    box("bay_mark", (x0, 0.0, z0), (x1, 0.004, z1), white_paint)
s.socket("anchor_hangar", (0.0, 0.0, 11.5))

# =========================================================================================================================
# The engine room
# =========================================================================================================================
E0, E1 = 19.75, 24.5
# The reactor: a heavy round vessel, a lit band through its jacket, coolant loops into the deck and the ceiling.
cyl("reactor_base", (0.0, 0.15, 22.0), 0.95, 0.3, "y", dark, segments=24)
cyl("reactor", (0.0, 1.25, 22.0), 0.8, 1.9, "y", casing, segments=24)
cyl("fx_reactor_band", (0.0, 1.25, 22.0), 0.815, 0.3, "y", glow_blue, segments=24)
cyl("reactor_cap", (0.0, 2.3, 22.0), 0.6, 0.2, "y", dark, segments=24)
cyl("reactor_stack", (0.0, 2.5, 22.0), 0.18, 0.4, "y", pipe, segments=14)
for k in range(6):
    a = k * math.pi / 3
    cyl("reactor_bolt", (math.cos(a) * 0.88, 0.32, 22.0 + math.sin(a) * 0.88), 0.04, 0.06, "y", bare, segments=8)
for sgn in (-1.0, 1.0):
    pipe_run([(sgn * 0.7, 1.7, 22.0), (sgn * 1.6, 1.7, 22.0), (sgn * 1.6, TOP - 0.1, 22.0)], 0.07, pipe_red if sgn < 0 else pipe_blue, 12)
solid((-0.95, 0.0, 21.05), (0.95, 2.4, 22.95))
for sgn in (-1.0, 1.0):
    x0, x1 = (-HALF, -HALF + 0.7) if sgn < 0 else (HALF - 0.7, HALF)
    box("machinery", (x0, 0.0, 20.3), (x1, 1.6, 23.9), casing, bevel=0.02)
    face = x1 if sgn < 0 else x0
    for k in range(3):
        box("machinery_vent", (face - sgn * 0.0 + (0.0 if sgn < 0 else -0.01), 0.3 + k * 0.15, 20.6), (face + (0.01 if sgn < 0 else 0.0), 0.38 + k * 0.15, 21.6), dark)
    gauge((face + (0.03 if sgn < 0 else -0.03), 1.25, 22.6), 90.0 if sgn < 0 else -90.0, 0.07)
    box("fx_machinery_light", (face + (0.0 if sgn < 0 else -0.01), 1.2, 21.5), (face + (0.01 if sgn < 0 else 0.0), 1.3, 21.6), glow_green)
    solid((x0, 0.0, 20.3), (x1, 1.6, 23.9))
    cable_tray(sgn * 3.0 - 0.15, sgn * 3.0 + 0.15, TOP, E0 + 0.1, E1 - 0.1)
s.socket("lamp_ceiling_8", (0.0, TOP - 0.04, 20.6))
s.socket("lamp_wall_3", (0.0, TOP - 0.14, 23.9))

glb, blend = s.args()[0], s.args()[1]
tris = s.finish(glb, blend)
print("INTERIOR TRIANGLES", tris)
