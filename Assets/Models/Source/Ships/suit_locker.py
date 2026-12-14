"""The suit locker (Phase 9): one in every ship, at its "suit_locker" socket -- an open-fronted steel cabinet the crew's suit hangs in,
lit down both sides, with wells for its boots. The game hangs the suit in it (at "suit") until it is put on.

Built standing against a wall at z 0, its open front to +z, the floor at y 0 (so a socket turned as the ship's are faces it out).

    blender --background --factory-startup --python suit_locker.py -- <out.glb> <out.blend>
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import kit
import shiplib as s

s.reset()
pal = kit.interior_materials()
strip = s.mat("glow_strip", (0.85, 0.92, 1.0), 0.4, 0.0, glow=(0.85, 0.92, 1.0), glow_strength=1.4)

W, D, H = 0.52, 0.62, 2.3   # half its width, its depth, its height
T = 0.045                   # its sides

# The carcase: a back with two pressed ribs, sides, a plinth and a head.
s.box("locker_back", (-W + T, 0.1, 0.0), (W - T, H - 0.16, 0.03), pal["casing"])
for x in (-0.2, 0.2):
    s.box("locker_rib", (x - 0.03, 0.14, 0.03), (x + 0.03, H - 0.2, 0.045), pal["casing"], bevel=0.008)
for side in (-1, 1):
    x0, x1 = sorted((side * W, side * (W - T)))
    s.box("locker_side", (x0, 0.0, 0.0), (x1, H, D), pal["furniture"], bevel=0.008)
    # A light strip up the inside of each side, behind its front edge.
    a, b = sorted((side * (W - T), side * (W - T - 0.018)))
    s.box("locker_strip_seat", (a, 0.3, D - 0.085), (b, H - 0.3, D - 0.045), pal["dark"])
    a, b = sorted((side * (W - T - 0.018), side * (W - T - 0.024)))
    s.box("locker_strip", (a, 0.33, D - 0.078), (b, H - 0.33, D - 0.052), strip)
    # Its front edges edged in rubber, and a pull rail at the hand's height.
    s.box("locker_edge", (x0 - 0.002, 0.06, D), (x1 + 0.002, H - 0.05, D + 0.012), pal["dark"], bevel=0.004)
s.box("locker_plinth", (-W + T, 0.0, 0.0), (W - T, 0.1, D - 0.02), pal["dark"], bevel=0.006)
s.box("locker_head", (-W + T, H - 0.16, 0.0), (W - T, H, D), pal["furniture"], bevel=0.008)
s.box("locker_band", (-W + 0.1, H - 0.125, D), (W - 0.1, H - 0.045, D + 0.006), pal["accent"])
# The wells its boots stand in: a tread plate with a raised rim round each.
s.box("locker_tread", (-W + T + 0.02, 0.1, 0.06), (W - T - 0.02, 0.106, D - 0.04), pal["bare"])
for side in (-1, 1):
    cx = side * 0.13
    for lo, hi in (((cx - 0.085, 0.16), (cx - 0.075, 0.54)), ((cx + 0.075, 0.16), (cx + 0.085, 0.54)), ((cx - 0.085, 0.15), (cx + 0.085, 0.16))):
        s.box("boot_rim", (lo[0], 0.106, lo[1]), (hi[0], 0.13, hi[1]), pal["frame"])
# What holds the suit: two padded arms out of the back at the shoulders' height, a hook either side.
for side in (-1, 1):
    s.box("suit_arm_plate", (side * 0.09 - 0.035, 1.36, 0.045), (side * 0.09 + 0.035, 1.46, 0.06), pal["bare"], bevel=0.004)
    s.box("suit_arm", (side * 0.09 - 0.014, 1.4, 0.055), (side * 0.09 + 0.014, 1.425, 0.13), pal["frame"], bevel=0.004)
    s.box("suit_arm_pad", (side * 0.09 - 0.03, 1.385, 0.128), (side * 0.09 + 0.03, 1.44, 0.142), pal["seat"], bevel=0.006)
# Where the suit stands in it, its back to the wall; where somebody stands to use it.
s.socket("suit", (0.0, 0.106, 0.33), 180.0)
s.socket("stand", (0.0, 0.0, D + 0.85), 0.0)
# Solid as one block: its front is open, but nobody walks into it.
s.box("solid_locker", (-W, 0.0, 0.0), (W, H, D), None)

glb, blend = s.args()[0], s.args()[1]
print("LOCKER TRIANGLES", s.finish(glb, blend))
