"""MV Halloran's Promise -- what is in her rooms (the rooms themselves, floors, walls and doors, are the game's: ShipMap).

In the ship's frame, the same numbers as Game/World/ShipMap.cpp: walls' inside faces at x +-3.4 (the bay +-5.4), the deck at 0,
ceilings at 2.7 (the bay 5.6); the cockpit from the nose wall at z -17 to its bulkhead at -11.625, the ops room to -4.125, the
crew section to 3.25 (a corridor +-0.8 down it: the bunks and the galley to port, the gear room and the utility closet to
starboard), the bay 3.5 to 19.5, the engine room 19.75 to 24.5.

Worn and second-hand: chipped paint, mismatched replacement panels, cable run where it was easiest, tape on the handles.

The game reads, by name:
  sockets   helm, panel_nav, panel_comms, panel_hatch, panel_bay, terminal_screen, loadout_screen, console,
            briefing_screen_0/1, airlock_control_0/1/2, spawn_0..7, suit_locker, anchor_cockpit, anchor_briefing,
            lamp_ceiling_*, lamp_wall_*, lamp_flood_* (the bay's)
  solid_*   what is walked into (boxes)

    blender --background --factory-startup --python promise_interior.py -- <out.glb> <out.blend>
"""

import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import shiplib as s  # noqa: E402

s.reset()
box, cyl, socket, turned = s.box, s.cyl, s.socket, s.turned_box

# --- Materials -----------------------------------------------------------------------------------------------------------
furniture = s.mat("furniture", (0.27, 0.29, 0.3), 0.6, 0.5, surface="painted_metal", surface_scale=1.2, surface_wear=0.45)
casing = s.mat("console_casing", (0.24, 0.25, 0.27), 0.55, 0.5, surface="console_casing", surface_scale=1.2, surface_keep=0.3)
painted = s.mat("painted_wall", (0.33, 0.35, 0.34), 0.7, 0.3, surface="painted_metal", surface_scale=1.5, surface_wear=0.55)
patch = s.mat("patch_panel", (0.30, 0.33, 0.27), 0.7, 0.3, surface="painted_metal", surface_scale=1.2, surface_wear=0.7)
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
tape = s.mat("tape", (0.12, 0.12, 0.13), 0.9, 0.0)
white_paint = s.mat("white_paint", (0.7, 0.7, 0.66), 0.6, 0.2, surface="painted_metal", surface_scale=1.0, surface_wear=0.45)
glow_green = s.mat("glow_green", (0.2, 0.9, 0.4), 0.4, 0.0, glow=(0.2, 0.9, 0.4), glow_strength=2.0)
glow_amber = s.mat("glow_amber", (1.0, 0.6, 0.15), 0.4, 0.0, glow=(1.0, 0.6, 0.15), glow_strength=2.0)
glow_red = s.mat("glow_red", (1.0, 0.15, 0.1), 0.4, 0.0, glow=(1.0, 0.15, 0.1), glow_strength=2.0)
glow_blue = s.mat("glow_blue", (0.12, 0.3, 0.7), 0.4, 0.0, glow=(0.12, 0.3, 0.7), glow_strength=0.35)
glow_warm = s.mat("glow_warm", (1.0, 0.85, 0.6), 0.4, 0.0, glow=(1.0, 0.85, 0.6), glow_strength=1.5)
gauge_face = s.mat("gauge_face", (0.82, 0.8, 0.72), 0.5, 0.0)
cork = s.mat("cork", (0.42, 0.3, 0.18), 0.9, 0.0)
paper = s.mat("paper", (0.85, 0.83, 0.76), 0.9, 0.0)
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


def cable_tray(x0, x1, y, z0, z1):
    """A tray of cables along the ceiling (from x0..x1 across, z0..z1 along) on hangers."""
    box("tray", (x0, y - 0.06, z0), (x1, y - 0.05, z1), tray)
    box("tray_lip", (x0, y - 0.06, z0), (x0 + 0.01, y, z1), tray)
    box("tray_lip", (x1 - 0.01, y - 0.06, z0), (x1, y, z1), tray)
    w = x1 - x0
    for k, m in enumerate((cable, cable, cable_y, cable)):
        cx = x0 + w * (k + 0.5) / 4
        cyl("cable", (cx, y - 0.035, (z0 + z1) / 2), 0.018, z1 - z0, "z", m, segments=6)
    n = max(1, int((z1 - z0) / 1.2))
    for i in range(n + 1):
        z = z0 + (z1 - z0) * i / n
        box("hanger", (x0 - 0.01, y - 0.065, z - 0.015), (x1 + 0.01, TOP, z + 0.015), dark)


def wall_patch(x, y0, y1, z0, z1, material=patch):
    """A replacement panel riveted over a wall's inside face at x (its sign: which wall), a little proud of it."""
    sg = 1.0 if x > 0 else -1.0
    box("wall_patch", (x - sg * 0.012, y0, z0), (x, y1, z1), material, bevel=0.004)


def seat(x, z, yaw, tall=False):
    """A crew seat on a pedestal: cushion, back (a headrest when tall), arms, harness."""
    parts = []
    parts.append(cyl("seat_post", (0, 0.2, 0), 0.07, 0.4, "y", dark, segments=10))
    parts.append(box("seat_foot", (-0.25, 0.0, -0.25), (0.25, 0.04, 0.25), dark, bevel=0.01))
    parts.append(box("seat_pan", (-0.25, 0.4, -0.25), (0.25, 0.47, 0.25), dark, bevel=0.01))
    parts.append(box("seat_cushion", (-0.23, 0.47, -0.24), (0.23, 0.55, 0.22), seat_leather, bevel=0.03))
    h = 1.3 if tall else 0.98
    parts.append(box("seat_back", (-0.24, 0.5, 0.2), (0.24, h, 0.28), dark, bevel=0.02))
    parts.append(box("seat_back_pad", (-0.21, 0.58, 0.16), (0.21, h - 0.06, 0.21), seat_leather, bevel=0.025))
    for sx in (-0.27, 0.23):
        parts.append(box("seat_arm", (sx, 0.62, -0.18), (sx + 0.04, 0.66, 0.2), seat_leather, bevel=0.01))
        parts.append(box("seat_arm_post", (sx + 0.01, 0.47, 0.12), (sx + 0.03, 0.62, 0.16), dark))
    for sx in (-0.12, 0.12):
        parts.append(box("harness", (sx - 0.025, 0.6, 0.155), (sx + 0.025, h - 0.12, 0.165), cable_y))
    for o in parts:
        s.place(o, (x, 0.0, z), yaw)
    solid((x - 0.26, 0.0, z - 0.26), (x + 0.26, 0.55, z + 0.26))


# =========================================================================================================================
# The cockpit
# =========================================================================================================================
NOSE = -17.0
# The helm: a console across the front under the windscreen; its top level where the screens lie in it, rising at the back to
# a ledge of switches under the glass; a kick recess along its foot.
box("helm_body", (-2.9, 0.12, NOSE), (2.9, 0.75, -16.2), casing, bevel=0.02)
box("helm_kick", (-2.85, 0.0, NOSE), (2.85, 0.12, -16.3), dark)
box("helm_ledge", (-2.9, 0.75, NOSE), (2.9, 0.92, -16.78), casing, bevel=0.015)
box("helm_edge", (-2.92, 0.72, -16.24), (2.92, 0.76, -16.16), rubber, bevel=0.01)
# Through the front wall, the nose (the hull raked forward under its sloping windscreen): the glare shield running on into it
# to the foot of the glass, dark so it does not reflect, with what collects on a dash -- a clipboard, a mug, a tray of odds.
box("nose_shield", (-2.6, 0.8, -19.1), (2.6, 0.93, NOSE), dark)
box("nose_shield_lip", (-2.6, 0.93, -19.1), (2.6, 1.0, -19.02), rubber)
box("dash_clipboard", (-1.9, 0.93, -18.2), (-1.55, 0.95, -17.75), casing)
box("dash_clipboard_paper", (-1.88, 0.95, -18.18), (-1.57, 0.955, -17.77), paper)
cyl("dash_mug", (1.4, 1.0, -17.6), 0.045, 0.13, "y", casing, segments=10)
box("dash_tray", (0.4, 0.93, -18.6), (0.95, 0.98, -18.25), rubber)
switches(-2.7, -2.05, 0.8, -16.78, rows=2)
switches(-0.6, 0.6, 0.8, -16.78, rows=2)
switches(2.05, 2.7, 0.8, -16.78, rows=2)
# Throttles between the seats and either side, and a gauge or two that are real dials.
for x in (-0.75, 0.75):
    box("throttle_base", (x - 0.09, 0.75, -16.45), (x + 0.09, 0.8, -16.25), dark, bevel=0.01)
    turned("throttle_lever", (x, 0.88, -16.36), (0.03, 0.18, 0.03), 0.0, bare, pitch=-20.0)
    turned("throttle_knob", (x, 0.97, -16.32), (0.07, 0.04, 0.05), 0.0, rubber, bevel=0.01, pitch=-20.0)
for x in (-2.35, 2.35):
    gauge((x, 0.86, -16.775), 180.0, 0.055)
# Tape over a cracked corner, a mug left on the ledge.
box("tape", (2.55, 0.92, -16.95), (2.8, 0.923, -16.85), tape)
cyl("mug", (-2.6, 0.97, -16.88), 0.045, 0.1, "y", mug, segments=12)
solid((-2.9, 0.0, NOSE), (2.9, 0.75, -16.2))
socket("helm", (0.0, 0.765, -16.55))
# The screens either side of the course screen, lying in the console tipped up to the seats (ShipMap::Panels' sizes).
socket("panel_nav", (-1.5, 0.752 + 0.23 * math.sin(math.radians(25.0)), -16.58), 0.0, -65.0)
socket("panel_comms", (1.5, 0.752 + 0.23 * math.sin(math.radians(25.0)), -16.58), 0.0, -65.0)
# The two pilots' seats.
for x in (-1.1, 1.1):
    seat(x, -15.1, 0.0, tall=True)
# The overhead panel over the seats: switches and breakers in rows.
box("overhead", (-1.6, TOP - 0.18, -16.4), (1.6, TOP, -14.6), casing, bevel=0.02)
for k in range(4):
    z = -16.2 + k * 0.42
    for i in range(14):
        x = -1.45 + i * 0.21
        m = glow_green if (i + k) % 6 == 0 else glow_red if (i * 3 + k) % 13 == 0 else dark
        box("breaker", (x, TOP - 0.2, z), (x + 0.05, TOP - 0.18, z + 0.08), m)
# A station either side behind the seats: engineering to port, comms to starboard; a sloping face of switches, a stool.
for sgn in (-1.0, 1.0):
    x0, x1 = (-HALF, -HALF + 0.6) if sgn < 0 else (HALF - 0.6, HALF)
    box("station", (x0, 0.0, -12.9), (x1, 0.85, -11.75), casing, bevel=0.02)
    face_x = x1 if sgn < 0 else x0
    turned("station_face", (face_x - sgn * 0.0 + (0.08 if sgn < 0 else -0.08), 1.0, -12.32), (0.12, 0.35, 1.1), 0.0, casing, bevel=0.01,
           roll=sgn * 25.0)
    for k in range(3):
        for i in range(8):
            z = -12.75 + i * 0.13
            m = glow_amber if (i + k) % 4 == 0 else dark
            box("station_switch", (face_x + (0.02 if sgn < 0 else -0.04), 0.9 + k * 0.08, z), (face_x + (0.04 if sgn < 0 else -0.02), 0.93 + k * 0.08, z + 0.05), m)
    gauge((face_x + (0.05 if sgn < 0 else -0.05), 1.3, -12.0), -90.0 if sgn > 0 else 90.0, 0.06)
    solid((x0, 0.0, -12.9), (x1, 0.85, -11.75))
    # Cable bundles along the ceiling's edges.
    cable_tray(sgn * 3.0 - 0.15, sgn * 3.0 + 0.15, TOP, -16.9, -11.8)
socket("anchor_cockpit", (0.0, 0.0, -14.5))
s.socket("lamp_wall_0", (-1.8, TOP - 0.14, -14.0))
s.socket("lamp_wall_1", (1.8, TOP - 0.14, -14.0))
wall_patch(-HALF, 0.2, 0.85, -15.6, -14.2)

# =========================================================================================================================
# The ops room
# =========================================================================================================================
OPS_FRONT = -11.375
# The navigation table in the middle (the game's console, its screen on top): a pedestal, a heavy top with a rail.
NAV_Z = -8.6
box("nav_base", (-0.5, 0.0, NAV_Z - 0.22), (0.5, 0.12, NAV_Z + 0.22), dark, bevel=0.02)
box("nav_pedestal", (-0.32, 0.12, NAV_Z - 0.15), (0.32, 0.85, NAV_Z + 0.15), casing, bevel=0.02)
box("nav_top", (-0.62, 0.85, NAV_Z - 0.32), (0.62, 1.05, NAV_Z + 0.32), casing, bevel=0.025)
box("nav_rail", (-0.66, 0.98, NAV_Z - 0.36), (0.66, 1.0, NAV_Z + 0.36), bare, bevel=0.008)
switches(-0.5, 0.5, 0.9, NAV_Z + 0.32, rows=2)
solid((-0.62, 0.0, NAV_Z - 0.32), (0.62, 1.05, NAV_Z + 0.32))
socket("console", (0.0, 0.0, NAV_Z), 180.0)
socket("anchor_briefing", (0.0, 0.0, -8.0))
for i, x in enumerate((-2.05, 2.05)):
    socket("briefing_screen_%d" % i, (x, 1.55, OPS_FRONT + 0.05))
# The contract terminal's desk on the starboard wall, its screen over it (the game's): drawers, a worn top, a stool.
box("desk", (HALF - 0.55, 0.0, -10.0), (HALF, 0.88, -8.4), furniture, bevel=0.015)
box("desk_top", (HALF - 0.6, 0.88, -10.05), (HALF, 0.92, -8.35), top, bevel=0.01)
for k in range(3):
    box("desk_drawer", (HALF - 0.56, 0.12 + k * 0.25, -9.95), (HALF - 0.55, 0.32 + k * 0.25, -9.25), dark)
    box("desk_handle", (HALF - 0.58, 0.25 + k * 0.25, -9.7), (HALF - 0.56, 0.27 + k * 0.25, -9.5), bare)
socket("terminal_screen", (HALF - 0.035, 1.62, -9.2), 90.0)
box("paperwork", (HALF - 0.45, 0.92, -8.9), (HALF - 0.15, 0.93, -8.55), paper)
solid((HALF - 0.6, 0.0, -10.05), (HALF, 0.92, -8.35))
# Jump seats along the port wall forward of the airlock: fold-down pans, a back pad each, harness.
for i in range(3):
    z = -11.0 + i * 0.85
    box("jump_back", (-HALF, 0.5, z), (-HALF + 0.08, 1.35, z + 0.6), seat_leather, bevel=0.02)
    box("jump_pan", (-HALF + 0.05, 0.45, z + 0.03), (-HALF + 0.48, 0.52, z + 0.57), dark, bevel=0.01)
    box("jump_cushion", (-HALF + 0.07, 0.52, z + 0.05), (-HALF + 0.46, 0.57, z + 0.55), seat_leather, bevel=0.015)
    for zz in (z + 0.18, z + 0.42):
        box("jump_harness", (-HALF + 0.08, 0.7, zz - 0.02), (-HALF + 0.09, 1.3, zz + 0.02), cable_y)
    box("jump_strut", (-HALF, 0.0, z + 0.27), (-HALF + 0.45, 0.45, z + 0.33), dark)
solid((-HALF, 0.0, -11.05), (-HALF + 0.5, 0.57, -8.55))
# The mess bench and table to starboard, aft: bolted down, cup rings and all.
box("bench", (HALF - 0.45, 0.0, -6.9), (HALF, 0.45, -4.4), furniture, bevel=0.015)
box("bench_pad", (HALF - 0.43, 0.45, -6.85), (HALF - 0.02, 0.52, -4.45), cushion, bevel=0.02)
box("bench_back", (HALF - 0.08, 0.52, -6.85), (HALF, 1.05, -4.45), cushion, bevel=0.02)
box("table_leg", (HALF - 0.95, 0.0, -5.7), (HALF - 0.85, 0.72, -5.6), dark)
box("table_top", (HALF - 1.25, 0.72, -6.45), (HALF - 0.55, 0.76, -4.85), top, bevel=0.01)
cyl("mug", (HALF - 0.95, 0.81, -5.5), 0.045, 0.1, "y", mug, segments=12)
solid((HALF - 0.45, 0.0, -6.9), (HALF, 0.52, -4.4))
solid((HALF - 1.25, 0.0, -6.45), (HALF - 0.55, 0.76, -4.85))
# A corkboard of old notices by the terminal, between it and the bench.
box("corkboard", (HALF - 0.02, 1.2, -7.9), (HALF, 1.8, -7.1), cork)
for k, (y, z) in enumerate(((1.62, -7.8), (1.4, -7.5), (1.55, -7.3))):
    box("notice", (HALF - 0.025, y - 0.12, z), (HALF - 0.02, y + 0.12, z + 0.2), paper)
# Everybody arriving: aft of the table, two rows of four, looking forward at the screens.
for p in range(8):
    socket("spawn_%d" % p, (-1.3 + (p % 4) * 1.0, 0.1, -5.6 + (p // 4) * 0.9))
s.socket("lamp_ceiling_0", (0.0, TOP - 0.04, -9.5))
s.socket("lamp_ceiling_1", (0.0, TOP - 0.04, -6.0))
cable_tray(HALF - 0.35, HALF - 0.05, TOP, -11.3, -4.2)
pipe_run([(-HALF + 0.12, TOP - 0.12, -11.3), (-HALF + 0.12, TOP - 0.12, -8.6)], 0.05, pipe_blue)
clamps("z", (-HALF + 0.12, TOP - 0.12, 0), [-11.0, -9.6], 0.05)
wall_patch(HALF, 1.95, 2.45, -7.0, -5.2)
# The boarding airlock's chamber: grab bars, an emergency locker, the floor striped where the hatch swings, its panel (game's).
socket("panel_hatch", (-2.0 + 0.1 + 0.05, 1.75, -5.75), -90.0)
socket("airlock_control_0", (-HALF + 0.03, 1.25, -6.2 + 0.3), -90.0)
socket("airlock_control_1", (-HALF - 0.25 - 0.3, 1.25, -6.2 + 0.35), 90.0)
socket("airlock_control_2", (-2.0 + 0.1 + 0.03, 1.25, -6.35 + 0.35), -90.0)
for z in (-7.75, -6.05):
    cyl("grab_bar", (-HALF + 0.08, 1.2, z), 0.02, 0.9, "y", hazard, segments=8)
    box("grab_bar_mount", (-HALF, 0.78, z - 0.03), (-HALF + 0.08, 0.8, z + 0.03), dark)
    box("grab_bar_mount", (-HALF, 1.6, z - 0.03), (-HALF + 0.08, 1.62, z + 0.03), dark)
box("emergency_locker", (-2.75, 0.6, -8.3), (-2.2, 1.6, -8.0), hazard, bevel=0.01)
box("emergency_locker_door", (-2.73, 0.65, -8.0), (-2.22, 1.55, -7.98), white_paint)
solid((-2.75, 0.6, -8.3), (-2.2, 1.6, -7.98))
for i in range(6):
    x0 = -HALF + 0.05 + i * 0.22
    box("lock_floor_stripe", (x0, 0.0, -7.6), (x0 + 0.11, 0.004, -6.2), hazard)
s.socket("lamp_ceiling_2", (-2.75, TOP - 0.04, -6.8))

# =========================================================================================================================
# The crew section: the corridor; the bunks and the galley to port; the gear room and the utility closet to starboard
# =========================================================================================================================
CREW_FRONT = -3.875
CREW_BACK = 3.25
cable_tray(-0.35, 0.35, TOP, CREW_FRONT, CREW_BACK)
s.socket("lamp_ceiling_3", (0.0, TOP - 0.04, -1.8))
s.socket("lamp_ceiling_4", (0.0, TOP - 0.04, 1.9))
# Handrails along the corridor's walls.
for sgn in (-1.0, 1.0):
    cyl("handrail", (sgn * 0.74, 1.0, (CREW_FRONT + CREW_BACK) / 2), 0.02, CREW_BACK - CREW_FRONT - 0.2, "z", bare, segments=8)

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
# Pin-ups and a photo by the berths, a mirror by the door.
box("photo", (-0.92, 1.45, -1.9), (-0.91, 1.6, -1.75), paper)
box("mirror_frame", (-0.92, 1.3, 0.05), (-0.91, 1.75, 0.35), dark)
box("mirror", (-0.925, 1.33, 0.08), (-0.92, 1.72, 0.32), s.mat("mirror", (0.6, 0.62, 0.65), 0.1, 1.0))
s.socket("lamp_wall_2", (-2.1, TOP - 0.14, -1.8))
pipe_run([(-HALF + 0.1, TOP - 0.1, CREW_FRONT + 0.1), (-HALF + 0.1, TOP - 0.1, BUNK_ROOM_BACK - 0.1)], 0.045, pipe)
clamps("z", (-HALF + 0.1, TOP - 0.1, 0), [-3.0, -1.0], 0.045)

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
    cyl("stool_foot", (x, 0.015, G1 - 0.95), 0.15, 0.03, "y", dark, segments=12)
    solid((x - 0.17, 0.0, G1 - 1.12), (x + 0.17, 0.55, G1 - 0.78))
box("porthole_frame", (-HALF, 1.28, 1.48), (-HALF + 0.05, 1.35, 2.12), dark)
box("porthole_frame", (-HALF, 1.85, 1.48), (-HALF + 0.05, 1.92, 2.12), dark)
box("porthole_frame", (-HALF, 1.35, 1.48), (-HALF + 0.05, 1.85, 1.55), dark)
box("porthole_frame", (-HALF, 1.35, 2.05), (-HALF + 0.05, 1.85, 2.12), dark)
s.socket("lamp_ceiling_5", (-2.1, TOP - 0.04, 1.9))
pipe_run([(-HALF + 0.08, 0.6, 0.9), (-HALF + 0.08, 0.6, 0.62), (-HALF + 0.08, TOP - 0.1, 0.62)], 0.03, pipe)

# --- The gear room: the loadout locker facing the door, a bench and rack on the forward bulkhead, hooks; the suit locker's place
box("loadout", (HALF - 0.55, 0.0, -1.85), (HALF, 2.4, -0.15), furniture, bevel=0.02)
box("loadout_door_l", (HALF - 0.57, 0.08, -1.82), (HALF - 0.55, 2.3, -1.02), dark)
box("loadout_door_r", (HALF - 0.57, 0.08, -0.98), (HALF - 0.55, 2.3, -0.18), dark)
box("loadout_shelf", (HALF - 0.75, 0.95, -1.7), (HALF - 0.55, 1.0, -0.3), dark)
box("loadout_sign", (HALF - 0.575, 2.12, -1.6), (HALF - 0.57, 2.28, -0.4), hazard)
for z in (-1.9, -0.1):
    box("loadout_line", (HALF - 1.6, 0.0, z - 0.04), (HALF - 0.55, 0.004, z + 0.04), hazard)
box("loadout_line", (HALF - 1.68, 0.0, -1.9), (HALF - 1.6, 0.004, -0.1), hazard)
socket("loadout_screen", (HALF - 0.565, 1.5, -1.0), 90.0)
solid((HALF - 0.55, 0.0, -1.85), (HALF, 2.4, -0.15))
box("gear_bench", (1.1, 0.0, CREW_FRONT), (HALF - 0.1, 0.9, CREW_FRONT + 0.7), furniture, bevel=0.015)
box("gear_bench_top", (1.05, 0.9, CREW_FRONT), (HALF - 0.05, 0.92, CREW_FRONT + 0.75), top, bevel=0.01)
box("gear_rack", (1.3, 1.3, CREW_FRONT), (HALF - 0.4, 2.2, CREW_FRONT + 0.3), dark, bevel=0.01)
for i in range(6):
    x = 1.45 + i * 0.27
    box("rack_slot", (x, 1.35, CREW_FRONT + 0.3), (x + 0.04, 2.15, CREW_FRONT + 0.32), bare)
solid((1.05, 0.0, CREW_FRONT), (HALF - 0.05, 0.92, CREW_FRONT + 0.75))
solid((1.3, 1.3, CREW_FRONT), (HALF - 0.4, 2.2, CREW_FRONT + 0.3))
for z in (-3.0, -2.6, -2.2):
    box("hook", (HALF - 0.08, 1.75, z), (HALF, 1.79, z + 0.03), bare)
# (The suit locker, Phase 9, stands here on the starboard wall between the bench and the loadout locker.)
socket("suit_locker", (HALF, 0.0, -2.6), 90.0)
s.socket("lamp_ceiling_6", (2.1, TOP - 0.04, -1.6))
wall_patch(HALF, 0.15, 0.7, -3.0, -2.0)

# --- The utility closet: the air tanks the bay is pumped into, a scrubber, pipes and gauges ---------------------------------
U0 = 2.05
for x in (1.4, 1.85, 2.3, 2.75):
    cyl("air_tank", (x, 0.95, 2.98), 0.2, 1.7, "y", pipe_blue, segments=16)
    cyl("air_tank_cap", (x, 1.85, 2.98), 0.11, 0.12, "y", bare, segments=12)
    pipe_run([(x, 1.91, 2.98), (x, 2.35, 2.98)], 0.025, pipe)
pipe_run([(1.3, 2.35, 2.98), (3.1, 2.35, 2.98)], 0.04, pipe)
pipe_run([(3.1, 2.35, 2.98), (3.1, 2.35, U0 + 0.15), (3.1, TOP - 0.05, U0 + 0.15)], 0.04, pipe)
box("tank_strap", (1.15, 1.25, 3.18), (3.0, 1.31, 3.21), dark)
box("scrubber", (2.85, 0.0, U0 + 0.1), (HALF, 1.1, U0 + 0.55), casing, bevel=0.015)
gauge((HALF - 0.03, 1.5, 2.25), -90.0, 0.07)
gauge((HALF - 0.03, 1.5, 2.6), -90.0, 0.07)
solid((1.18, 0.0, 2.76), (2.97, 1.97, CREW_BACK))
solid((2.85, 0.0, U0 + 0.1), (HALF, 1.1, U0 + 0.55))
s.socket("lamp_ceiling_7", (2.1, TOP - 0.04, 2.7))

# =========================================================================================================================
# The bay
# =========================================================================================================================
BAY_FRONT, BAY_BACK, BAY_TOP = 3.5, 19.5, 5.6
socket("panel_bay", (-2.3, 1.6, BAY_FRONT + 0.05), 0.0)
for i, (x, z) in enumerate(((-3.2, 7.5), (-3.2, 15.5), (3.2, 7.5), (3.2, 15.5))):
    s.socket("lamp_flood_%d" % i, (x, BAY_TOP - 0.1, z))
for sgn in (-1.0, 1.0):
    cable_tray(sgn * 5.05 - 0.2, sgn * 5.05 + 0.2, 4.9, BAY_FRONT + 0.3, BAY_BACK - 0.3)
    # A hose reel and an extinguisher on each wall, a tool board to port.
    cyl("hose_reel", (sgn * (BAY_HALF - 0.15), 1.3, 4.9), 0.35, 0.22, "x", pipe_red, segments=18)
    cyl("hose_hub", (sgn * (BAY_HALF - 0.27), 1.3, 4.9), 0.12, 0.06, "x", dark, segments=12)
    cyl("extinguisher", (sgn * (BAY_HALF - 0.12), 0.55, 6.3), 0.09, 0.6, "y", pipe_red, segments=12)
    box("extinguisher_bracket", (sgn * (BAY_HALF - 0.02), 0.4, 6.25), (sgn * BAY_HALF, 0.9, 6.35), dark)
box("tool_board", (-BAY_HALF, 1.0, 10.0), (-BAY_HALF + 0.03, 2.0, 11.6), cork)
for k in range(7):
    z = 10.15 + k * 0.2
    box("tool", (-BAY_HALF + 0.03, 1.25 + (k % 3) * 0.2, z), (-BAY_HALF + 0.06, 1.55 + (k % 3) * 0.2, z + 0.05), bare if k % 2 else pipe_red)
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
wall_patch(-HALF, 1.8, 2.4, 20.5, 22.0, bare)
s.socket("lamp_ceiling_8", (0.0, TOP - 0.04, 20.6))
s.socket("lamp_wall_3", (0.0, TOP - 0.14, 23.9))

glb, blend = s.args()[0], s.args()[1]
tris = s.finish(glb, blend)
print("INTERIOR TRIANGLES", tris)
