"""MV Galloway Star -- her outside: a Tarrant T-60 hauler. Worn and patched as the Promise is, in the same paint (the crew's colours:
kit.hull_materials), but her own shape: a spaceship (you, 2026-12-08) -- a low, wide wedge forward with the bridge's windows in its
blunt nose, rising aft into the tall block round the bay and the engine room, two heat radiators leaning out from its roof and three
drives in her stern. The folding stair comes down out of her port side.

Round the rooms galloway_interior.py marks: her hull +-6.5 (the rooms +-6.0, their walls, a gap), its belly at -0.9; the wedge's roof
3.45 (one deck), the block's 6.4 (the bay's two storeys).

    blender --background --factory-startup --python galloway_hull.py -- <out.glb> <out.blend>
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
W = 6.5
LOW_TOP = 3.45
TALL_TOP = 6.4

# =========================================================================================================================
# The hull: the wedge forward, the block aft
# =========================================================================================================================
LOW = O(W, -0.9, LOW_TOP, 0.7, 0.6)
TALL = O(W, -0.9, TALL_TOP, 1.3, 0.6)
NOSE = -17.3
STERN = 26.3
SECTIONS = [(NOSE, O(4.0, -0.5, 3.2, 0.6, 0.6)), (-14.0, LOW), (0.4, LOW), (3.2, TALL), (25.4, TALL), (STERN, O(5.6, -0.5, 5.9, 1.0, 0.5))]
sh = kit.shell("shell", SECTIONS, primary)
HOLE = (-6.0, -2.0, 0.4, 1.6)
cutters = [kit.bay_shaft_cutter(),
           # The stair's hole in her belly, on out through her side (the way up it from beside her).
           ((-6.8, -1.3, HOLE[2] - 0.02), (HOLE[1] + 0.02, -0.45, HOLE[3] + 0.02)),
           # The bridge's windows, the bunk room's.
           ((-2.8, 0.9, -17.7), (2.8, 2.2, -17.0)),
           ((-7.0, 1.2, -4.6), (-6.0, 1.8, -2.6))]
kit.cut(sh, cutters)
kit.smooth(sh)

# --- The glass (lit, on the stage only: aboard, the rooms are behind it) ------------------------------------------------------
glass = hm["glass_lit"]
box("stage_fx_glass", (-2.8, 0.9, -17.3), (2.8, 2.2, -17.28), glass)
for x in (-0.95, 0.95):
    box("window_mullion", (x - 0.05, 0.9, -17.36), (x + 0.05, 2.2, -17.26), dark)
box("visor", (-3.3, 2.2, -17.6), (3.3, 2.36, -17.3), secondary, bevel=0.03)
box("stage_fx_glass", (-6.48, 1.2, -4.6), (-6.46, 1.8, -2.6), glass)
for (y0, y1, z0, z1) in ((1.1, 1.2, -4.7, -2.5), (1.8, 1.9, -4.7, -2.5), (1.2, 1.8, -4.7, -4.6), (1.2, 1.8, -2.6, -2.5)):
    box("window_frame", (-6.58, y0, z0), (-6.48, y1, z1), dark)

# --- Frames round her, plating between them ------------------------------------------------------------------------------------
LOW_RINGS = [-13.6, -9.0, -4.4]
for z in LOW_RINGS:
    kit.frame_ring(LOW, z, 0.2, 0.045, dark)
TALL_RINGS = [3.6, 8.8, 14.2, 19.6, 25.0]
for z in TALL_RINGS:
    kit.frame_ring(TALL, z, 0.24, 0.05, dark)
for sg in (-1.0, 1.0):
    for i, (z0, z1) in enumerate(zip(LOW_RINGS, LOW_RINGS[1:] + [0.2])):
        a, c = z0 + 0.25, z1 - 0.25
        bunk_window = sg < 0 and i == 2
        kit.side_plate(sg * W, -0.2, 0.95, a, c, patch if (i + (sg > 0)) % 3 == 1 else primary)
        if not bunk_window:
            kit.side_plate(sg * W, 1.15, 2.6, a, c, primary, 0.012)
        kit.top_plate(LOW_TOP, sg * 0.3 if sg > 0 else -5.5, 5.5 if sg > 0 else -0.3, a, c, patch if (i == 1 and sg < 0) else primary)
    for i, (z0, z1) in enumerate(zip(TALL_RINGS, TALL_RINGS[1:])):
        a, c = z0 + 0.3, z1 - 0.3
        kit.side_plate(sg * W, -0.2, 1.8, a, c, patch if (i + (sg < 0)) % 3 == 2 else primary)
        kit.side_plate(sg * W, 2.3, 5.4, a, c, primary, 0.012)
    # The crew's colour along her: a belt down the wedge and on along the block.
    kit.side_plate(sg * W, 1.0, 1.12, -13.9, 0.3, accent, 0.03, name="belt")
    kit.side_plate(sg * W, 1.95, 2.2, 3.4, 25.3, accent, 0.03, name="belt")
    s.text("name", "GALLOWAY STAR", (sg * (W + 0.04), 3.3, 11.5), -90.0 if sg < 0 else 90.0, 0.9, hm["lettering"], depth=0.004)
    s.text("registry", "MV  TR-6014", (sg * (W + 0.04), 1.65, -11.2), -90.0 if sg < 0 else 90.0, 0.28, hm["lettering"], depth=0.004)
# The block's roof: plates either side of a dark keel down the middle.
for z0, z1 in ((3.9, 8.5), (9.1, 13.9), (14.5, 19.3), (19.9, 24.7)):
    kit.top_plate(TALL_TOP, -5.0, -0.45, z0, z1, bare if z0 == 9.1 else primary)
    kit.top_plate(TALL_TOP, 0.45, 5.0, z0, z1, primary)
box("roof_keel", (-0.4, TALL_TOP, 3.6), (0.4, TALL_TOP + 0.25, 25.0), dark, bevel=0.03)
# The nose: a dark band across its foot, a headlight in it.
box("chin_band", (-3.8, -0.45, -17.45), (3.8, -0.1, -17.2), secondary, bevel=0.03)
s.cyl("headlight_rim", (0.0, 0.35, -17.32), 0.22, 0.12, "z", dark, segments=16)
s.cyl("fx_headlight", (0.0, 0.35, -17.4), 0.16, 0.04, "z", hm["white"], segments=16)
# The step up from the wedge to the block: a dark band across it.
kit.slab("step_band", [(-5.8, LOW_TOP - 0.02, 0.5), (5.8, LOW_TOP - 0.02, 0.5), (5.8, LOW_TOP + 0.25, 0.75), (-5.8, LOW_TOP + 0.25, 0.75)],
         [(-5.8, LOW_TOP + 0.08, 0.4), (5.8, LOW_TOP + 0.08, 0.4), (5.8, LOW_TOP + 0.35, 0.65), (-5.8, LOW_TOP + 0.35, 0.65)], secondary)

# =========================================================================================================================
# Underneath: the stair's opening, its control post, the bay's floor doors, the lift jets
# =========================================================================================================================
def hazard_ring(x0, x1, z0, z1, y=-0.985, w=0.3):
    for (a0, a1, b0, b1, along_x) in ((x0, x1 + w, z0 - w, z0, True), (x0, x1 + w, z1, z1 + w, True), (x1, x1 + w, z0, z1, False)):
        n = max(1, int(round(((a1 - a0) if along_x else (b1 - b0)) / 0.6)))
        for i in range(n):
            t0, t1 = i / n, (i + 1) / n
            if along_x:
                lo, hi = (a0 + (a1 - a0) * t0, y, b0), (a0 + (a1 - a0) * t1, y + 0.035, b1)
            else:
                lo, hi = (a0, y, b0 + (b1 - b0) * t0), (a1, y + 0.035, b0 + (b1 - b0) * t1)
            box("hazard", lo, hi, hm["hazard_y"] if i % 2 == 0 else hm["hazard_k"])


hazard_ring(-5.8, HOLE[1], HOLE[2], HOLE[3])
kit.hazard_border(hm, y=-0.985)
kit.belly_control(-5.7, 2.4, "-x", hm)
box("stair_lamp_hood", (-1.9, -1.05, 0.5), (-1.65, -0.9, 1.5), dark)
box("fx_stair_lamp", (-1.88, -1.08, 0.6), (-1.68, -1.05, 1.4), hm["amber"])
kit.lift_jets([(-4.0, -13.0), (4.0, -13.0), (-4.0, 23.5), (4.0, 23.5)], hm)

# =========================================================================================================================
# The drives: three bells in her stern
# =========================================================================================================================
box("thrust_plate", (-5.4, 0.6, STERN - 0.1), (5.4, 4.8, STERN + 0.12), dark, bevel=0.05)
for i, (x, r) in enumerate(((-3.6, 1.05), (0.0, 1.3), (3.6, 1.05))):
    cyl("bell_throat", (x, 2.7, STERN + 0.2), r * 0.75, 0.3, "z", dark, segments=24)
    s.bell("bell", (x, 2.7, STERN + 0.3), r * 1.6, r * 0.6, r, hm["nozzle"], dark, "fx_engine_glow_%d" % (1 + i), hm["engine_glow"], segments=26)
for sg in (-1.0, 1.0):
    box("scorch", (sg * W - (0.02 if sg < 0 else 0.0), 0.4, 24.0), (sg * W + (0.0 if sg < 0 else 0.02), 5.0, 25.4), hm["scorch"])

# =========================================================================================================================
# The heat radiators: a panel leaning out from each side of the block's roof, ribbed, on struts
# =========================================================================================================================
for sg in (-1.0, 1.0):
    xi, xo = sg * 4.2, sg * 6.9
    y0, y1 = TALL_TOP, TALL_TOP + 2.6
    def leaning(off):
        return [(xi + off, y0, 6.0), (xi + off, y0, 18.5), (xo + off, y1, 17.5), (xo + off, y1, 7.0)]
    kit.slab("radiator", leaning(-0.05), leaning(0.05), bare)
    for k in range(7):
        z = 7.2 + k * 1.6
        kit.slab("radiator_rib", [(xi - 0.09, y0 + 0.02, z - 0.05), (xi - 0.09, y0 + 0.02, z + 0.05), (xo - 0.09, y1 - 0.05, z + 0.05),
                                  (xo - 0.09, y1 - 0.05, z - 0.05)],
                 [(xi + 0.09, y0 + 0.02, z - 0.05), (xi + 0.09, y0 + 0.02, z + 0.05), (xo + 0.09, y1 - 0.05, z + 0.05), (xo + 0.09, y1 - 0.05, z - 0.05)],
                 dark)
    box("radiator_root", (min(xi, sg * 3.7) - 0.0, TALL_TOP, 5.8), (max(xi, sg * 3.7), TALL_TOP + 0.35, 18.7), secondary, bevel=0.04)
    # Running lights on the wedge's flanks: red to port, green to starboard.
    box("fx_nav_port" if sg < 0 else "fx_nav_starboard", (sg * (W + 0.02) - 0.06, 2.75, -13.2), (sg * (W + 0.02) + 0.06, 3.0, -12.6),
        hm["red"] if sg < 0 else hm["green"])

# --- Thruster blocks at her corners -------------------------------------------------------------------------------------------
for sg in (-1.0, 1.0):
    for (z, y, x) in ((-12.2, LOW_TOP, 4.8), (24.0, TALL_TOP, 4.6)):
        x0, x1 = sorted((sg * (x - 0.5), sg * (x + 0.5)))
        box("rcs_block", (x0, y, z - 0.55), (x1, y + 0.5, z + 0.55), secondary, bevel=0.05)
        for dz in (-0.25, 0.25):
            cyl("rcs_nozzle", (sg * x, y + 0.55, z + dz), 0.09, 0.12, "y", dark, segments=10)

# --- On her back: a mast over the bridge, a dish on the block -----------------------------------------------------------------
box("mast", (-0.08, LOW_TOP, -10.08), (0.08, LOW_TOP + 1.8, -9.92), dark)
box("fx_mast_light", (-0.1, LOW_TOP + 1.8, -10.1), (0.1, LOW_TOP + 1.95, -9.9), hm["red"])
cyl("dish_post", (0.0, TALL_TOP + 0.5, 21.5), 0.14, 0.7, "y", dark, segments=12)
cyl("dish", (0.0, TALL_TOP + 0.95, 21.5), 0.95, 0.14, "y", bare, segments=24, radius2=0.45)
box("fx_nav_tail", (-0.12, TALL_TOP + 0.25, 25.2), (0.12, TALL_TOP + 0.5, 25.45), hm["white"])

glb, blend = s.args()[0], s.args()[1]
tris = s.finish(glb, blend)
print("HULL TRIANGLES", tris)
