"""CSV Corwin's Lantern -- her outside: a Sable-class freighter. Worn and patched as the Promise is, in the same paint (the crew's
colours: kit.hull_materials), but her own shape: a spaceship, no wings (you, 2026-12-08) -- a blunt, flat-sided body, the flight
deck out over a porch at her bow that the folding stair comes down into, the bay amidships with the gear's fairings low along it,
and her drive aft: two bells in her stern and a nacelle down each flank.

Round the rooms lantern_interior.py marks: her body +-4.7 (the rooms +-4.2, their walls, a gap), its belly at -0.9 and its roof at
6.25 (two decks forward, the bay's two storeys); the bay's sides out to +-5.9.

    blender --background --factory-startup --python lantern_hull.py -- <out.glb> <out.blend>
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
F = kit.DECK


# =========================================================================================================================
# The body
# =========================================================================================================================
R = kit.rounded
O = kit.outline  # (her body cut square at its edges, as a ship's hull plates are, not rounded)
BODY = O(4.7, -0.9, 6.25, 0.9, 0.6)
BAYS = O(5.9, -0.9, 6.25, 1.5, 0.9)
CHIN = 2.4              # the flight deck's underside, out over the porch
FRONT = -16.35          # the hall's front, the porch's back
STERN = 25.9
NOSE = -21.4            # her prow, the windscreen set back into it
SECTIONS = [(NOSE, O(3.6, 2.6, 5.9, 0.7, 0.5)), (-19.9, O(4.3, CHIN, 6.2, 0.9, 0.5)), (-16.6, O(4.7, CHIN, 6.25, 0.9, 0.6)),
            (FRONT, BODY), (2.6, BODY), (2.9, BAYS), (20.1, BAYS), (20.4, BODY), (25.1, BODY), (STERN, O(4.2, -0.5, 5.8, 0.8, 0.5))]
sh = kit.shell("shell", SECTIONS, primary)

cutters = [kit.bay_shaft_cutter(),
           # The stair's hole in her belly, on out through the hall's front into the porch (the way up it).
           ((-0.62, -1.3, -16.8), (0.62, -0.45, -11.95)),
           # The flight deck's front window, the bunk room's.
           ((-1.9, F + 0.9, -21.8), (1.9, F + 2.2, -21.0)),
           ((-5.0, F + 1.25, -11.5), (-4.0, F + 1.85, -9.0))]
kit.cut(sh, cutters)
kit.smooth(sh)

# --- The glass (lit, on the stage only: aboard, the rooms are behind it) ------------------------------------------------------
glass = hm["glass_lit"]
box("stage_fx_glass", (-1.9, F + 0.9, -21.37), (1.9, F + 2.2, -21.35), glass)
for x in (-0.65, 0.65):
    box("window_mullion", (x - 0.05, F + 0.9, -21.42), (x + 0.05, F + 2.2, -21.3), dark)
box("visor", (-2.3, F + 2.2, -21.6), (2.3, F + 2.38, -21.35), secondary, bevel=0.03)
box("stage_fx_glass", (-4.68, F + 1.25, -11.5), (-4.66, F + 1.85, -9.0), glass)
for (y0, y1) in ((F + 1.15, F + 1.25), (F + 1.85, F + 1.95)):
    box("window_frame", (-4.78, y0, -11.6), (-4.68, y1, -8.9), dark)
for z0, z1 in ((-11.6, -11.5), (-9.0, -8.9)):
    box("window_frame", (-4.78, F + 1.25, z0), (-4.68, F + 1.85, z1), dark)

# --- Frames round her, plating between them ------------------------------------------------------------------------------------
RINGS = [-15.9, -11.4, -6.9, -2.4]
for z in RINGS + [22.8]:
    kit.frame_ring(BODY, z, 0.2, 0.045, dark)
for z in (5.2, 8.8, 14.2, 17.8):
    kit.frame_ring(BAYS, z, 0.24, 0.05, dark)
spans = list(zip(RINGS, RINGS[1:] + [2.3]))
for sg in (-1.0, 1.0):
    for i, (z0, z1) in enumerate(spans):
        a, c = z0 + 0.25, z1 - 0.25
        kit.side_plate(sg * 4.7, -0.2, 1.85, a, c, patch if (i + (sg > 0)) % 3 == 1 else primary)
        bunk_window = sg < 0 and i == 1
        if not bunk_window:
            kit.side_plate(sg * 4.7, 2.35, 4.6, a, c, bare if (i == 2 and sg > 0) else primary, 0.012)
        kit.top_plate(6.25, sg * 0.25 if sg > 0 else -3.6, 3.6 if sg > 0 else -0.25, a, c, patch if (i == 2 and sg < 0) else primary)
    # The crew's colour along her: a belt down the body and the bay.
    kit.side_plate(sg * 4.7, 1.95, 2.2, -16.1, 2.5, accent, 0.03, name="belt")
    kit.side_plate(sg * 5.9, 1.95, 2.2, 3.0, 20.0, accent, 0.03, name="belt")
    kit.side_plate(sg * 4.7, 1.95, 2.2, 20.5, 25.0, accent, 0.03, name="belt")
    # The bay's sides: a panel between each pair of frames, her name.
    for z0, z1 in ((3.1, 5.0), (5.4, 8.6), (9.0, 14.0), (14.4, 17.6), (18.0, 19.9)):
        kit.side_plate(sg * 5.9, 0.1, 1.8, z0, z1, primary)
        kit.side_plate(sg * 5.9, 2.35, 4.6, z0, z1, patch if (sg < 0 and z0 == 14.4) else primary)
    kit.side_plate(sg * 5.9, -0.1, 0.1, 3.0, 20.0, secondary, 0.03, name="strake")
    s.text("name", "CORWIN'S LANTERN", (sg * 5.94, 2.75, 11.5), -90.0 if sg < 0 else 90.0, 0.62, hm["lettering"], depth=0.004)
    s.text("registry", "CSV  SB-2207", (sg * 4.74, 2.5, -13.6), -90.0 if sg < 0 else 90.0, 0.24, hm["lettering"], depth=0.004)
    # Aft, plating round the engine room.
    kit.side_plate(sg * 4.7, -0.2, 1.85, 21.0, 24.6, secondary)
for z0, z1 in ((3.2, 8.6), (9.0, 14.0), (14.4, 19.8), (20.6, 25.0)):
    kit.top_plate(6.25, -2.9, -0.3, z0, z1, primary)
    kit.top_plate(6.25, 0.3, 2.9, z0, z1, bare if z0 == 9.0 else primary)
# The chin: a dark band across the porch's roof, a headlight in it; a bumper across the hall's front at the foot.
box("chin_band", (-3.4, 2.62, -21.5), (3.4, 2.9, -21.3), secondary, bevel=0.03)
s.cyl("headlight_rim", (0.0, 3.25, -21.45), 0.22, 0.12, "z", dark, segments=16)
s.cyl("fx_headlight", (0.0, 3.25, -21.53), 0.16, 0.04, "z", hm["white"], segments=16)
for sg in (-1.0, 1.0):
    box("bumper", (sg * 0.75 if sg > 0 else -3.6, -0.75, FRONT - 0.3), (3.6 if sg > 0 else -0.75, -0.45, FRONT - 0.05), dark, bevel=0.03)

# =========================================================================================================================
# Underneath: the stair's opening, its control post, the bay's floor doors, the lift jets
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


hazard_ring(-0.62, 0.62, FRONT + 0.1, -11.95)
kit.hazard_border(hm, y=-0.985)
kit.belly_control(1.5, -15.9, "-z", hm)
box("stair_lamp_hood", (-0.6, -1.05, -11.85), (0.6, -0.9, -11.6), dark)
box("fx_stair_lamp", (-0.45, -1.08, -11.82), (0.45, -1.05, -11.63), hm["amber"])
kit.lift_jets([(-3.0, -9.0), (3.0, -9.0), (-3.0, 23.4), (3.0, 23.4)], hm)

# =========================================================================================================================
# The drive: two bells in her stern, a nacelle down each flank on a strut from the bay's side
# =========================================================================================================================
s.box("thrust_plate", (-3.4, 0.2, STERN - 0.1), (3.4, 4.0, STERN + 0.12), dark, bevel=0.05)
for i, x in enumerate((-1.75, 1.75)):
    cyl("bell_throat", (x, 2.1, STERN + 0.2), 0.9, 0.3, "z", dark, segments=24)
    s.bell("bell", (x, 2.1, STERN + 0.3), 1.6, 0.85, 1.2, hm["nozzle"], dark, "fx_engine_glow_%d" % (1 + i), hm["engine_glow"], segments=26)
NACELLE_X, NACELLE_Y = 7.75, 3.5
for sg in (-1.0, 1.0):
    x = sg * NACELLE_X
    nac = kit.shell("nacelle", [(5.0, O(0.6, -0.6, 0.6, 0.3, 0.3)), (6.4, O(1.35, -1.35, 1.35, 0.5, 0.5)), (24.0, O(1.35, -1.35, 1.35, 0.5, 0.5)),
                                (25.6, O(1.1, -1.1, 1.1, 0.4, 0.4))], primary, thickness=0.04)
    nac.data.transform(s.G2B @ s.Matrix.Translation((x, NACELLE_Y, 0.0)) @ s.G2B.inverted())
    kit.smooth(nac)
    # The strut from the bay's side (and the engine room's, aft) out to it.
    inner = sg * 5.85
    for z0, z1 in ((8.0, 12.5), (17.0, 23.5)):
        kit.slab("nacelle_strut", [(inner, NACELLE_Y - 0.25, z0), (inner, NACELLE_Y - 0.25, z1), (x - sg * 1.1, NACELLE_Y - 0.15, z1 - 0.6),
                                   (x - sg * 1.1, NACELLE_Y - 0.15, z0 + 0.6)],
                 [(inner, NACELLE_Y + 0.25, z0), (inner, NACELLE_Y + 0.25, z1), (x - sg * 1.1, NACELLE_Y + 0.15, z1 - 0.6),
                  (x - sg * 1.1, NACELLE_Y + 0.15, z0 + 0.6)], secondary)
    cyl("nacelle_intake", (x, NACELLE_Y, 5.05), 0.45, 0.12, "z", dark, segments=20)
    cyl("nacelle_band", (x, NACELLE_Y, 9.0), 1.42, 0.3, "z", accent, segments=24)
    cyl("nacelle_band", (x, NACELLE_Y, 22.8), 1.42, 0.22, "z", dark, segments=24)
    s.bell("nacelle_bell", (x, NACELLE_Y, 25.6), 1.3, 0.8, 1.05, hm["nozzle"], dark, "fx_engine_glow_%d" % (3 + (sg > 0)), hm["engine_glow"],
           segments=24)
    box("scorch", (x - 1.37, NACELLE_Y - 0.2, 23.6), (x + 1.37, NACELLE_Y + 1.37, 24.9), hm["scorch"])
    # Running lights on the nacelles' outer sides: red to port, green to starboard.
    box("fx_nav_port" if sg < 0 else "fx_nav_starboard", (x + sg * 1.36 - 0.06, NACELLE_Y + 0.2, 18.0), (x + sg * 1.36 + 0.06, NACELLE_Y + 0.45, 18.6),
        hm["red"] if sg < 0 else hm["green"])
    box("scorch", (sg * 4.7 - (0.02 if sg < 0 else 0.0), 0.2, 23.6), (sg * 4.7 + (0.0 if sg < 0 else 0.02), 4.0, 25.0), hm["scorch"])

# --- Thruster blocks at her corners (her own small turns) -----------------------------------------------------------------------
for sg in (-1.0, 1.0):
    for (z, y) in ((-17.6, 6.2), (21.5, 6.2)):
        x0, x1 = sorted((sg * 2.4, sg * 3.4))
        box("rcs_block", (x0, y, z - 0.55), (x1, y + 0.5, z + 0.55), secondary, bevel=0.05)
        for dz in (-0.25, 0.25):
            cyl("rcs_nozzle", (sg * 2.9, y + 0.55, z + dz), 0.09, 0.12, "y", dark, segments=10)

# --- The gear's fairings low along the bay's sides (her main legs fold into them) ------------------------------------------------
for sg in (-1.0, 1.0):
    spon = kit.shell("sponson", [(2.6, R(0.35, -0.6, 0.6, 0.2, 0.2)), (4.2, R(0.75, -0.9, 1.5, 0.5, 0.3)), (19.4, R(0.75, -0.9, 1.5, 0.5, 0.3)),
                                 (21.0, R(0.3, -0.5, 0.5, 0.15, 0.15))], secondary, thickness=0.04)
    spon.data.transform(s.G2B @ s.Matrix.Translation((sg * 6.4, 0.0, 0.0)) @ s.G2B.inverted())
    kit.smooth(spon)
    for z0, z1 in ((5.0, 9.0), (10.2, 13.6), (16.6, 18.8)):
        kit.side_plate(sg * 7.15, -0.4, 1.0, z0, z1, patch if (z0 == 10.2) == (sg > 0) else primary, 0.015)

# --- On her back: a spine over the bay, a mast and a dish forward ---------------------------------------------------------------
kit.slab("spine", [(-1.3, 6.24, 2.4), (1.3, 6.24, 2.4), (1.3, 6.24, 20.0), (-1.3, 6.24, 20.0)],
         [(-0.8, 6.8, 3.2), (0.8, 6.8, 3.2), (0.8, 6.8, 19.6), (-0.8, 6.8, 19.6)], secondary, bevel=0.04)
for z in (5.0, 9.0, 13.0, 17.0):
    box("spine_clamp", (-1.05, 6.5, z - 0.08), (1.05, 6.88, z + 0.08), dark)
box("mast", (-0.08, 6.25, -13.08), (0.08, 8.0, -12.92), dark)
box("fx_mast_light", (-0.1, 8.0, -13.1), (0.1, 8.15, -12.9), hm["red"])
cyl("dish_post", (1.8, 6.55, -9.0), 0.12, 0.6, "y", dark, segments=12)
cyl("dish", (1.8, 6.95, -9.0), 0.75, 0.12, "y", bare, segments=24, radius2=0.35)
box("fx_nav_tail", (-0.12, 6.25, 24.6), (0.12, 6.5, 24.85), hm["white"])

glb, blend = s.args()[0], s.args()[1]
tris = s.finish(glb, blend)
print("HULL TRIANGLES", tris)
