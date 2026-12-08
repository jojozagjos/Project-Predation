"""ESV Long Watch -- her outside: a Meridian-class twin hull. Worn and patched as the Promise is, in the same paint (the crew's
colours: kit.hull_materials), but her own shape: a spaceship (you, 2026-12-08) -- a tall middle hull round the bay, the bridge's
windows in its nose under a brow, and a short low hull either side of it on links fore and aft, each with a drive in its stern
and the middle's big one between them. The ramp comes down out of the port hull's bow.

Round the rooms longwatch_interior.py marks: the middle +-5.9 (the bay +-5.4, its walls, a gap), its belly at -0.9 and its roof at
6.25; each side hull +-3.125 about x +-11.875 (its rooms 9.25 .. 14.5) to a roof at 3.45.

    blender --background --factory-startup --python longwatch_hull.py -- <out.glb> <out.blend>
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import kit  # noqa: E402
import shiplib as s  # noqa: E402

s.reset()
box, cyl = s.box, s.cyl
hm = kit.hull_materials()
primary, secondary, accent, patch, bare, dark = hm["primary"], hm["secondary"], hm["accent"], hm["patch"], hm["bare"], hm["dark"]
O = kit.outline
MID = O(5.9, -0.9, 6.25, 1.3, 0.6)
NOSE = -13.6
STERN = 26.2
SX, SH = 11.875, 3.125       # the side hulls' middles and half-widths
SIDE_TOP = 3.45
SIDE = O(SH, -0.9, SIDE_TOP, 0.7, 0.6)
SIDE_BOW, SIDE_STERN = -6.6, 23.9


def moved_sections(sections, dx):
    return [(z, [(x + dx, y) for x, y in sec]) for z, sec in sections]


# =========================================================================================================================
# The middle hull
# =========================================================================================================================
mid = kit.shell("shell", [(NOSE, O(4.0, -0.4, 4.4, 0.6, 0.5)), (-11.0, MID), (25.4, MID), (STERN, O(5.0, -0.5, 5.8, 1.0, 0.5))], primary)
kit.cut(mid, [kit.bay_shaft_cutter(), ((-2.8, 0.9, -14.0), (2.8, 2.2, -13.2))])
kit.smooth(mid)
glass = hm["glass_lit"]
box("stage_fx_glass", (-2.8, 0.9, -13.6), (2.8, 2.2, -13.58), glass)
for x in (-0.95, 0.95):
    box("window_mullion", (x - 0.05, 0.9, -13.66), (x + 0.05, 2.2, -13.56), dark)
# The brow over the windows, the nose's slope up to the roof.
kit.slab("brow", [(-3.6, 2.3, -13.9), (3.6, 2.3, -13.9), (4.6, 2.3, -12.6), (-4.6, 2.3, -12.6)],
         [(-3.4, 2.6, -13.7), (3.4, 2.6, -13.7), (4.4, 2.6, -12.6), (-4.4, 2.6, -12.6)], secondary)
s.cyl("headlight_rim", (0.0, 0.4, -13.62), 0.22, 0.12, "z", dark, segments=16)
s.cyl("fx_headlight", (0.0, 0.4, -13.7), 0.16, 0.04, "z", hm["white"], segments=16)
RINGS = [-9.0, -3.4, 3.6, 8.8, 14.2, 19.6, 25.0]
for z in RINGS:
    kit.frame_ring(MID, z, 0.24, 0.05, dark)
for sg in (-1.0, 1.0):
    for i, (z0, z1) in enumerate(zip(RINGS, RINGS[1:])):
        a, c = z0 + 0.3, z1 - 0.3
        kit.side_plate(sg * 5.9, 3.6, 5.3, a, c, patch if (i + (sg < 0)) % 3 == 1 else primary, 0.012)
    kit.side_plate(sg * 5.9, 4.3, 4.55, -10.8, 25.2, accent, 0.03, name="belt")
    s.text("name", "LONG WATCH", (sg * 5.94, 3.9, 11.5), -90.0 if sg < 0 else 90.0, 0.9, hm["lettering"], depth=0.004)
for z0, z1 in ((-10.6, -3.7), (-3.1, 3.3), (3.9, 8.5), (9.1, 13.9), (14.5, 19.3), (19.9, 24.7)):
    kit.top_plate(6.25, -4.6, -0.45, z0, z1, bare if z0 == 9.1 else primary)
    kit.top_plate(6.25, 0.45, 4.6, z0, z1, patch if z0 == -3.1 else primary)
box("roof_keel", (-0.4, 6.25, -10.6), (0.4, 6.5, 25.0), dark, bevel=0.03)

# =========================================================================================================================
# The side hulls, the links across to them
# =========================================================================================================================
RAMP = (-13.0, -10.5, -6.0, -0.5)
for sg in (-1.0, 1.0):
    cx = sg * SX
    sections = [(SIDE_BOW, O(2.5, -0.5, 3.0, 0.5, 0.5)), (-5.9, SIDE), (23.1, SIDE), (SIDE_STERN, O(2.6, -0.5, 3.0, 0.5, 0.5))]
    hull = kit.shell("side_hull", moved_sections(sections, cx), primary)
    cuts = []
    if sg < 0:
        # The ramp's hole in her belly, on out through the bow (the way up it).
        cuts.append(((RAMP[0] - 0.02, -1.3, SIDE_BOW - 0.5), (RAMP[1] + 0.02, -0.45, RAMP[3] + 0.02)))
    else:
        cuts += [((14.0, 1.2, z0), (15.2, 1.8, z0 + 2.0)) for z0 in (-4.5, -0.5)]
    kit.cut(hull, cuts)
    kit.smooth(hull)
    if sg > 0:
        for z0 in (-4.5, -0.5):
            box("stage_fx_glass", (14.96, 1.2, z0), (14.98, 1.8, z0 + 2.0), glass)
            for (y0, y1, a, c) in ((1.1, 1.2, z0 - 0.1, z0 + 2.1), (1.8, 1.9, z0 - 0.1, z0 + 2.1), (1.2, 1.8, z0 - 0.1, z0), (1.2, 1.8, z0 + 2.0, z0 + 2.1)):
                box("window_frame", (14.98, y0, a), (15.08, y1, c), dark)
    for z in (-3.4, 4.1, 10.4, 16.6, 22.6):
        kit.frame_ring([(x + cx, y) for x, y in SIDE], z, 0.2, 0.045, dark)
    for i, (z0, z1) in enumerate(((-3.1, 3.8), (4.4, 10.1), (10.7, 16.3), (16.9, 22.3))):
        for xs in (cx - SH, cx + SH):
            kit.side_plate(xs, -0.2, 1.0, z0, z1, patch if (i + (xs > 0)) % 3 == 2 else primary)
            kit.side_plate(xs, 2.3, 2.9, z0, z1, primary, 0.012)
        kit.top_plate(SIDE_TOP, cx - 2.3, cx + 2.3, z0, z1, primary)
    for xs in (cx - SH, cx + SH):
        kit.side_plate(xs, 1.95, 2.2, -5.7, 23.0, accent, 0.03, name="belt")
    s.text("registry", "ESV  ME-3381", (sg * (SX + SH + 0.04), 1.55, 12.0), -90.0 if sg < 0 else 90.0, 0.28, hm["lettering"], depth=0.004)
    # The links: a box across each gap, fore and aft.
    a, c = sorted((sg * 5.85, sg * (SX - SH + 0.05)))
    for z0, z1 in ((0.75, 3.75), (20.0, 23.0)):
        box("link", (a, -0.6, z0), (c, 3.2, z1), primary, bevel=0.05)
        box("link_band", (a, 2.95, z0 - 0.02), (c, 3.25, z1 + 0.02), secondary)
        box("link_band", (a, -0.65, z0 - 0.02), (c, -0.35, z1 + 0.02), dark)
    # A drive in each side hull's stern.
    box("side_thrust_plate", (cx - 2.2, 0.0, SIDE_STERN - 0.1), (cx + 2.2, 2.6, SIDE_STERN + 0.1), dark, bevel=0.04)
    cyl("bell_throat", (cx, 1.3, SIDE_STERN + 0.15), 0.7, 0.3, "z", dark, segments=24)
    s.bell("bell", (cx, 1.3, SIDE_STERN + 0.25), 1.3, 0.62, 0.92, hm["nozzle"], dark, "fx_engine_glow_%d" % (2 + (sg > 0)), hm["engine_glow"], segments=24)
    # Running lights on the side hulls' bows: red to port, green to starboard.
    box("fx_nav_port" if sg < 0 else "fx_nav_starboard", (cx + sg * SH - 0.06, 2.4, -5.2), (cx + sg * SH + 0.06, 2.65, -4.6), hm["red"] if sg < 0 else hm["green"])
    # Thruster blocks on the side hulls' roofs, fore and aft.
    for z in (-4.6, 21.8):
        box("rcs_block", (cx - 0.55, SIDE_TOP, z - 0.55), (cx + 0.55, SIDE_TOP + 0.5, z + 0.55), secondary, bevel=0.05)
        for dz in (-0.25, 0.25):
            cyl("rcs_nozzle", (cx, SIDE_TOP + 0.55, z + dz), 0.09, 0.12, "y", dark, segments=10)

# =========================================================================================================================
# Underneath: the ramp's opening, its control post, the bay's floor doors, the lift jets
# =========================================================================================================================
def hazard_ring(x0, x1, z0, z1, y=-0.985, w=0.3):
    for (a0, a1, b0, b1, along_x) in ((x0 - w, x1 + w, z1, z1 + w, True), (x0 - w, x0, z0, z1, False), (x1, x1 + w, z0, z1, False)):
        n = max(1, int(round(((a1 - a0) if along_x else (b1 - b0)) / 0.6)))
        for i in range(n):
            t0, t1 = i / n, (i + 1) / n
            if along_x:
                lo, hi = (a0 + (a1 - a0) * t0, y, b0), (a0 + (a1 - a0) * t1, y + 0.035, b1)
            else:
                lo, hi = (a0, y, b0 + (b1 - b0) * t0), (a1, y + 0.035, b0 + (b1 - b0) * t1)
            box("hazard", lo, hi, hm["hazard_y"] if i % 2 == 0 else hm["hazard_k"])


hazard_ring(RAMP[0], RAMP[1], RAMP[2] + 0.1, RAMP[3])
kit.hazard_border(hm, y=-0.985)
kit.belly_control(-14.0, -5.8, "-z", hm)
box("ramp_lamp_hood", (-12.6, -1.05, -0.4), (-10.9, -0.9, -0.15), dark)
box("fx_ramp_lamp", (-12.4, -1.08, -0.37), (-11.1, -1.05, -0.18), hm["amber"])
kit.lift_jets([(-3.0, -9.0), (3.0, -9.0), (-3.0, 23.4), (3.0, 23.4), (-SX, 13.0), (SX, 13.0)], hm)

# =========================================================================================================================
# The middle's drive: one big bell in its stern
# =========================================================================================================================
box("thrust_plate", (-3.8, 0.4, STERN - 0.1), (3.8, 5.0, STERN + 0.12), dark, bevel=0.05)
cyl("bell_throat", (0.0, 2.7, STERN + 0.2), 1.2, 0.3, "z", dark, segments=28)
s.bell("bell", (0.0, 2.7, STERN + 0.3), 2.2, 0.95, 1.6, hm["nozzle"], dark, "fx_engine_glow_1", hm["engine_glow"], segments=30)

# --- On her back: a mast and a dish -------------------------------------------------------------------------------------------
box("mast", (-0.08, 6.25, -8.08), (0.08, 8.0, -7.92), dark)
box("fx_mast_light", (-0.1, 8.0, -8.1), (0.1, 8.15, -7.9), hm["red"])
cyl("dish_post", (2.2, 6.6, -1.0), 0.14, 0.7, "y", dark, segments=12)
cyl("dish", (2.2, 7.05, -1.0), 1.0, 0.14, "y", bare, segments=24, radius2=0.45)
box("fx_nav_tail", (-0.12, 6.5, 24.9), (0.12, 6.75, 25.15), hm["white"])

glb, blend = s.args()[0], s.args()[1]
tris = s.finish(glb, blend)
print("HULL TRIANGLES", tris)
