"""CHV Atlas Benedict -- her outside: an Atlas-class carrier. Worn and patched as the Promise is, in the same paint (the crew's
colours: kit.hull_materials), but her own shape and the biggest of them: a spaceship (you, 2026-12-08) -- a broad flat top deck over
her whole length, out past her narrower bow on brackets and the bridge's windows under its overhang; the wider body aft round the
bay and her eight module slots; a mast tower on the deck's starboard edge; four drives in her stern. In by a wide ramp out of her
port side.

Round the rooms atlas_interior.py marks: forward +-8.5 (the rooms +-8.0), aft +-12.0 (the slots out to 11.5); her belly at -0.9,
her top 6.4 (two decks), the deck over it.

    blender --background --factory-startup --python atlas_hull.py -- <out.glb> <out.blend>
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
D = kit.DECK
TOP = 6.4
FWD = O(8.5, -0.9, TOP, 0.8, 0.6)
AFT = O(12.0, -0.9, TOP, 1.0, 0.6)
NOSE = -12.6
STERN = 31.0
DECK = (12.6, -15.5, 30.6)   # the top deck's half-width, its bow and its stern

# =========================================================================================================================
# The body
# =========================================================================================================================
sh = kit.shell("shell", [(NOSE, O(8.4, -0.7, 6.2, 0.7, 0.5)), (-12.0, FWD), (2.0, FWD), (3.2, AFT), (30.2, AFT),
                         (STERN, O(11.0, -0.5, 6.0, 0.8, 0.5))], primary)
RAMP = (-8.0, -2.5, -2.75, 0.25)
kit.cut(sh, [kit.bay_shaft_cutter(),
             # The ramp's hole in her belly, on out through her side (the way up it from beside her).
             ((-8.8, -1.3, RAMP[2] - 0.02), (RAMP[1] + 0.02, -0.45, RAMP[3] + 0.02)),
             # The bridge's windows, the bunk room's.
             ((-3.0, D + 0.9, -13.0), (3.0, D + 2.2, -12.2)),
             ((-9.0, 1.2, -10.0), (-8.0, 1.8, -7.0))])
kit.smooth(sh)

glass = hm["glass_lit"]
box("stage_fx_glass", (-3.0, D + 0.9, -12.6), (3.0, D + 2.2, -12.58), glass)
for x in (-1.0, 1.0):
    box("window_mullion", (x - 0.05, D + 0.9, -12.66), (x + 0.05, D + 2.2, -12.56), dark)
box("stage_fx_glass", (-8.48, 1.2, -10.0), (-8.46, 1.8, -7.0), glass)
for (y0, y1, z0, z1) in ((1.1, 1.2, -10.1, -6.9), (1.8, 1.9, -10.1, -6.9), (1.2, 1.8, -10.1, -10.0), (1.2, 1.8, -7.0, -6.9)):
    box("window_frame", (-8.58, y0, z0), (-8.48, y1, z1), dark)
s.cyl("headlight_rim", (0.0, 1.0, -12.62), 0.22, 0.12, "z", dark, segments=16)
s.cyl("fx_headlight", (0.0, 1.0, -12.7), 0.16, 0.04, "z", hm["white"], segments=16)
box("chin_band", (-7.6, -0.6, -12.75), (7.6, -0.3, -12.5), secondary, bevel=0.03)

# --- Frames round her, plating between them ------------------------------------------------------------------------------------
F_RINGS = [-9.0, -4.4, 0.4]
A_RINGS = [3.6, 8.8, 14.2, 19.6, 25.0, 29.8]
for z in F_RINGS:
    kit.frame_ring(FWD, z, 0.22, 0.045, dark)
for z in A_RINGS:
    kit.frame_ring(AFT, z, 0.24, 0.05, dark)
for sg in (-1.0, 1.0):
    for i, (z0, z1) in enumerate(zip([-11.8] + F_RINGS, F_RINGS + [2.0])):
        a, c = z0 + 0.25, z1 - 0.25
        bunk_window = sg < 0 and i == 1
        kit.side_plate(sg * 8.5, -0.2, 0.95, a, c, patch if (i + (sg > 0)) % 3 == 1 else primary)
        if not bunk_window:
            kit.side_plate(sg * 8.5, 2.2, 5.4, a, c, primary, 0.012)
    for i, (z0, z1) in enumerate(zip(A_RINGS, A_RINGS[1:])):
        a, c = z0 + 0.3, z1 - 0.3
        kit.side_plate(sg * 12.0, -0.2, 1.8, a, c, patch if (i + (sg < 0)) % 3 == 2 else primary)
        kit.side_plate(sg * 12.0, 2.3, 5.2, a, c, primary, 0.012)
    kit.side_plate(sg * 8.5, 1.95, 2.2, -11.8, 1.9, accent, 0.03, name="belt")
    kit.side_plate(sg * 12.0, 1.95, 2.2, 3.4, 30.0, accent, 0.03, name="belt")
    s.text("name", "ATLAS BENEDICT", (sg * 12.04, 3.4, 16.0), -90.0 if sg < 0 else 90.0, 1.0, hm["lettering"], depth=0.004)
    s.text("registry", "CHV  AT-0001", (sg * 8.54, 1.55, -6.5), -90.0 if sg < 0 else 90.0, 0.3, hm["lettering"], depth=0.004)
    # The shoulder where she widens: a dark band down it.
    kit.slab("shoulder_band", [(sg * 8.5, -0.3, 2.0), (sg * 8.5, 5.8, 2.0), (sg * 12.0, 5.8, 3.2), (sg * 12.0, -0.3, 3.2)],
             [(sg * 8.5, -0.3, 2.25), (sg * 8.5, 5.8, 2.25), (sg * 12.0, 5.8, 3.45), (sg * 12.0, -0.3, 3.45)], secondary)

# =========================================================================================================================
# The top deck: over her whole length, out past the narrower bow on brackets; a line down it, hazard paint across its bow
# =========================================================================================================================
DW, D0, D1 = DECK
box("top_deck", (-DW, TOP - 0.02, D0), (DW, TOP + 0.22, D1), secondary, bevel=0.06)
box("deck_line", (-0.15, TOP + 0.22, D0 + 1.0), (0.15, TOP + 0.24, D1 - 1.0), accent)
for i in range(int(2 * DW / 0.9)):
    x0 = -DW + 0.2 + i * 0.9
    box("deck_hazard", (x0, TOP + 0.22, D0 + 0.3), (x0 + 0.45, TOP + 0.24, D0 + 0.9), hm["hazard_y"])
for sg in (-1.0, 1.0):
    for z in (-13.5, -8.0, -2.5):
        kit.slab("deck_bracket", [(sg * 8.5, 3.2, z - 0.2), (sg * 8.5, TOP, z - 0.2), (sg * (DW - 0.3), TOP, z - 0.2), (sg * 8.5, 3.2, z - 0.2)],
                 [(sg * 8.5, 3.2, z + 0.2), (sg * 8.5, TOP, z + 0.2), (sg * (DW - 0.3), TOP, z + 0.2), (sg * 8.5, 3.2, z + 0.2)], dark)
    # Running lights on the deck's edges, forward: red to port, green to starboard.
    box("fx_nav_port" if sg < 0 else "fx_nav_starboard", (sg * (DW + 0.02) - 0.06, TOP + 0.02, -12.0), (sg * (DW + 0.02) + 0.06, TOP + 0.2, -11.2),
        hm["red"] if sg < 0 else hm["green"])
    # Thruster blocks at the deck's corners.
    for z in (-14.4, 29.5):
        x0, x1 = sorted((sg * (DW - 1.6), sg * (DW - 0.4)))
        box("rcs_block", (x0, TOP + 0.22, z - 0.55), (x1, TOP + 0.72, z + 0.55), secondary, bevel=0.05)
        for dz in (-0.25, 0.25):
            cyl("rcs_nozzle", (sg * (DW - 1.0), TOP + 0.77, z + dz), 0.09, 0.12, "y", dark, segments=10)

# --- The mast tower on the deck's starboard edge ------------------------------------------------------------------------------
box("tower", (9.2, TOP + 0.22, 9.0), (11.8, TOP + 3.6, 17.0), primary, bevel=0.08)
box("tower_band", (9.15, TOP + 2.9, 8.95), (11.85, TOP + 3.2, 17.05), accent)
box("tower_cap", (9.1, TOP + 3.6, 8.9), (11.9, TOP + 3.8, 17.1), dark, bevel=0.04)
box("mast", (10.42, TOP + 3.8, 12.92), (10.58, TOP + 6.2, 13.08), dark)
box("fx_mast_light", (10.4, TOP + 6.2, 12.9), (10.6, TOP + 6.35, 13.1), hm["red"])
cyl("dish_post", (10.5, TOP + 4.15, 15.6), 0.14, 0.7, "y", dark, segments=12)
cyl("dish", (10.5, TOP + 4.6, 15.6), 1.1, 0.14, "y", bare, segments=24, radius2=0.5)

# =========================================================================================================================
# Underneath: the ramp's opening, its control post, the bay's floor doors, the lift jets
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


hazard_ring(-7.9, RAMP[1], RAMP[2], RAMP[3])
kit.hazard_border(hm, y=-0.985)
kit.belly_control(-7.7, 1.2, "-x", hm)
box("ramp_lamp_hood", (-2.4, -1.05, -2.6), (-2.15, -0.9, 0.1), dark)
box("fx_ramp_lamp", (-2.38, -1.08, -2.4), (-2.18, -1.05, -0.1), hm["amber"])
kit.lift_jets([(-5.0, -9.5), (5.0, -9.5), (-9.5, 22.0), (9.5, 22.0), (-4.0, 28.0), (4.0, 28.0)], hm)

# =========================================================================================================================
# The drives: four bells in her stern
# =========================================================================================================================
box("thrust_plate", (-9.8, 0.4, STERN - 0.1), (9.8, 5.4, STERN + 0.12), dark, bevel=0.05)
for i, x in enumerate((-7.3, -2.45, 2.45, 7.3)):
    cyl("bell_throat", (x, 2.9, STERN + 0.2), 0.9, 0.3, "z", dark, segments=26)
    s.bell("bell", (x, 2.9, STERN + 0.3), 1.9, 0.82, 1.25, hm["nozzle"], dark, "fx_engine_glow_%d" % (1 + i), hm["engine_glow"], segments=26)
for sg in (-1.0, 1.0):
    box("scorch", (sg * 12.0 - (0.02 if sg < 0 else 0.0), 0.4, 28.4), (sg * 12.0 + (0.0 if sg < 0 else 0.02), 5.2, 30.0), hm["scorch"])
box("fx_nav_tail", (-0.12, TOP + 0.24, 30.2), (0.12, TOP + 0.5, 30.45), hm["white"])

glb, blend = s.args()[0], s.args()[1]
tris = s.finish(glb, blend)
print("HULL TRIANGLES", tris)
