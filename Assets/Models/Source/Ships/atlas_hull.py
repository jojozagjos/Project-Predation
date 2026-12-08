"""CHV Atlas Benedict -- her outside: an Atlas-class carrier. Worn and patched as the Promise is, in the same paint (the crew's
colours: kit.hull_materials), but her own shape and the biggest of them -- a broad flat hull three decks deep under a flat top, its
bow a prow under the observation room's windows; an island over her starboard side, stepped, the bridge on its forward half; an
engine sponson out either side aft on swept pylons, two drives in each. In by two ramps in her belly amidships, one either side.

Round the rooms atlas_interior.py marks (the plan they share: atlas_plan.py): the hull +-W, its belly at -0.9, its top at TOP; the
island from 1.45 to 14.1 across, on deck 3 from -14.55 to 3.8, on deck 4 the bridge's half to -5.7. Bow to stern -69.5 .. 47
(ShipSpec::kLargestShip).

    blender --background --factory-startup --python atlas_hull.py -- <out.glb> <out.blend>
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import atlas_plan as p  # noqa: E402
import kit  # noqa: E402
import shiplib as s  # noqa: E402

s.reset()
box, cyl = s.box, s.cyl
hm = kit.hull_materials()
primary, secondary, accent, patch, bare, dark = hm["primary"], hm["secondary"], hm["accent"], hm["patch"], hm["bare"], hm["dark"]
glass = hm["glass_lit"]
R = kit.rounded
D = kit.DECK
W, TOP = p.W, p.TOP
BODY = R(W, -0.9, TOP, 1.0, 0.6)
FACE = -62.52       # the upper decks' front, the observation room's windows in it
AFT = 44.6
STERN = 45.6

# =========================================================================================================================
# The hull: a prow under the upper decks' front, the long flat body, the stern
# =========================================================================================================================
SECTIONS = [(-69.5, R(3.0, 0.4, 2.8, 0.8, 0.5)), (-67.6, R(7.5, -0.5, 4.6, 1.2, 0.5)), (-65.2, R(11.5, -0.9, 5.7, 1.4, 0.6)),
            (FACE - 0.05, R(W, -0.9, 6.2, 1.4, 0.6)), (FACE, BODY), (AFT, BODY), (STERN, R(13.0, -0.5, 8.6, 1.0, 0.5))]
sh = kit.shell("shell", SECTIONS, primary)
cutters = [kit.bay_shaft_cutter()]
for x0, x1, z0, z1 in p.RAMPS:
    # Each ramp's hole, on out through the foot of her side (where it comes down, and the way out over it).
    cutters.append(((-W - 1.0 if x0 < 0 else x0 - 0.02, -1.3, z0 - 0.02), (x1 + 0.02 if x0 < 0 else W + 1.0, -0.45, z1 + 0.02)))
for xf, z0, z1, y0, y1 in p.SIDE:
    a, c = sorted((xf * 0.99, xf + (1.0 if xf > 0 else -1.0) * 1.2))
    cutters.append(((a, y0, z0), (c, y1, z1)))
for zf, x0, x1, y0, y1 in p.FORWARD[:3]:
    cutters.append(((x0, y0, FACE - 0.6), (x1, y1, zf)))
kit.cut(sh, cutters)
kit.smooth(sh)

# Glass in the side windows, frames over and under them.
for xf, z0, z1, y0, y1 in p.SIDE:
    sg = 1.0 if xf > 0 else -1.0
    ox = sg * W
    a, c = sorted((ox - sg * 0.02, ox - sg * 0.04))
    box("stage_fx_glass", (a, y0, z0), (c, y1, z1), glass)
    f0, f1 = sorted((ox - sg * 0.02, ox + sg * 0.08))
    box("window_frame", (f0, y0 - 0.1, z0 - 0.1), (f1, y0, z1 + 0.1), dark)
    box("window_frame", (f0, y1, z0 - 0.1), (f1, y1 + 0.1, z1 + 0.1), dark)
# The observation room's windows across her front, mullions between them, a visor over.
for zf, x0, x1, y0, y1 in p.FORWARD[:3]:
    box("stage_fx_glass", (x0, y0, FACE + 0.02), (x1, y1, FACE + 0.04), glass)
for x in (-2.9, 2.9):
    box("window_mullion", (x - 0.3, 2 * D + 0.9, FACE - 0.08), (x + 0.3, 2 * D + 2.3, FACE + 0.02), dark)
box("visor", (-9.0, 2 * D + 2.5, FACE - 0.8), (9.0, 2 * D + 2.65, FACE + 0.02), secondary, bevel=0.03)

# --- Frames round her and plating between them, clear of the windows; the crew's colour along her top --------------------------
RINGS = [-50.1, -38.1, -26.1, -14.1, -6.1, 3.4, 19.6, 29.4, 41.0]
for z in RINGS:
    kit.frame_ring(BODY, z, 0.26, 0.05, dark)
SPANS = list(zip([FACE + 0.3] + RINGS, RINGS + [AFT - 0.2]))
for sg in (-1.0, 1.0):
    for i, (z0, z1) in enumerate(SPANS):
        a, c = z0 + 0.3, z1 - 0.3
        for k, (y0, y1) in enumerate(((-0.25, 0.95), (2.1, 3.9), (5.15, 6.8))):
            ramp_here = k == 0 and c > 22.0 and a < 26.5
            if not ramp_here:
                kit.side_plate(sg * W, y0, y1, a, c, patch if (i + k + (sg > 0)) % 5 == 2 else bare if (i * 3 + k) % 7 == 4 else primary,
                               0.018 if k == 0 else 0.012)
    kit.side_plate(sg * W, 8.2, 8.45, FACE + 0.2, AFT - 0.2, accent, 0.03, name="belt")
    s.text("name", "ATLAS BENEDICT", (sg * (W + 0.04), 3.0, -20.0), -90.0 if sg < 0 else 90.0, 1.2, hm["lettering"], depth=0.004)
    s.text("registry", "CHV  CA-1150", (sg * (W + 0.04), 5.95, -44.0), -90.0 if sg < 0 else 90.0, 0.4, hm["lettering"], depth=0.004)
    box("fx_nav_port" if sg < 0 else "fx_nav_starboard", (sg * (W + 0.02) - 0.1, 5.4, -61.0), (sg * (W + 0.02) + 0.1, 5.6, -60.6),
        hm["red"] if sg < 0 else hm["green"])
# The prow: a headlight in its nose, a bumper under it.
cyl("headlight_rim", (0.0, 1.6, -69.55), 0.25, 0.12, "z", dark, segments=16)
cyl("fx_headlight", (0.0, 1.6, -69.63), 0.18, 0.04, "z", hm["white"], segments=16)
kit.slab("bumper", [(-2.8, 0.35, -69.45), (2.8, 0.35, -69.45), (2.8, 0.35, -69.0), (-2.8, 0.35, -69.0)],
         [(-2.8, 0.75, -69.6), (2.8, 0.75, -69.6), (2.8, 0.75, -69.0), (-2.8, 0.75, -69.0)], dark, bevel=0.02)

# --- Her top: plated, a line down the middle and along either edge ------------------------------------------------------------
for z0, z1 in SPANS:
    for x0, x1, m in ((-12.6, -6.6, primary), (-6.2, -0.3, bare if z0 > 0 else primary), (0.3, 6.2, primary), (6.6, 12.6, patch if z0 < -30 else primary)):
        if not (x1 > 1.2 and z1 > -15.0 and z0 < 4.4):   # (not under the island)
            kit.top_plate(TOP, x0, x1, z0 + 0.3, z1 - 0.3, m)
z = FACE + 2.0
while z < AFT - 3.0:
    if not (-15.0 < z < 4.4):
        box("deck_line", (-0.2, TOP + 0.018, z), (0.2, TOP + 0.034, z + 3.0), hm["white"])
    z += 6.0
for sg in (-1.0, 1.0):
    a, c = sorted((sg * 12.8, sg * 13.2))
    box("deck_edge", (a, TOP + 0.018, FACE + 1.0), (c, TOP + 0.034, AFT - 1.0), hm["hazard_y"])

# =========================================================================================================================
# The island over her starboard side: deck 3 its whole length, deck 4 (the bridge) its forward half
# =========================================================================================================================
IN3, IN4, OUT = 1.45, 2.1, 14.1
ISLAND_FRONT, ISLAND_BACK, BRIDGE_BACK = -14.55, 3.8, -5.7
low = kit.shell("island", [(ISLAND_FRONT, R((OUT - IN3) / 2, 9.0, 12.3, 0.5, 0.1)), (ISLAND_BACK, R((OUT - IN3) / 2, 9.0, 12.3, 0.5, 0.1))],
                primary)
kit.moved(low, x=(OUT + IN3) / 2)
island_cuts = []
for xf, z0, z1, y0, y1 in p.ISLAND_SIDE:
    if y0 < 4 * D:
        a, c = (xf - 0.1, OUT + 0.5) if xf > 5.0 else (IN3 - 0.5, xf + 0.1)
        island_cuts.append(((a, y0, z0), (c, y1, z1)))
kit.cut(low, island_cuts)
kit.smooth(low)
high = kit.shell("bridge", [(ISLAND_FRONT, R((OUT - IN4) / 2, 12.0, 15.1, 0.6, 0.1)), (BRIDGE_BACK, R((OUT - IN4) / 2, 12.0, 15.1, 0.6, 0.1))],
                 primary)
kit.moved(high, x=(OUT + IN4) / 2)
bridge_cuts = [((xf - 0.1, y0, z0), (OUT + 0.5, y1, z1)) for xf, z0, z1, y0, y1 in p.ISLAND_SIDE if y0 > 4 * D]
bridge_cuts += [((x0, y0, ISLAND_FRONT - 0.5), (x1, y1, zf)) for zf, x0, x1, y0, y1 in p.FORWARD[3:]]
bridge_cuts += [((x0, y0, zf), (x1, y1, BRIDGE_BACK + 0.5)) for zf, x0, x1, y0, y1 in p.AFTWARD]
kit.cut(high, bridge_cuts)
kit.smooth(high)
for xf, z0, z1, y0, y1 in p.ISLAND_SIDE:
    sg = 1.0 if xf > 5.0 else -1.0
    ox = OUT if sg > 0 else IN3
    a, c = sorted((ox - sg * 0.02, ox - sg * 0.04))
    box("stage_fx_glass", (a, y0, z0), (c, y1, z1), glass)
    f0, f1 = sorted((ox - sg * 0.02, ox + sg * 0.08))
    box("window_frame", (f0, y0 - 0.1, z0 - 0.1), (f1, y0, z1 + 0.1), dark)
    box("window_frame", (f0, y1, z0 - 0.1), (f1, y1 + 0.1, z1 + 0.1), dark)
for zf, x0, x1, y0, y1 in p.FORWARD[3:]:
    box("stage_fx_glass", (x0, y0, ISLAND_FRONT + 0.02), (x1, y1, ISLAND_FRONT + 0.04), glass)
box("window_mullion", (9.3, 4 * D + 0.9, ISLAND_FRONT - 0.08), (9.9, 4 * D + 2.3, ISLAND_FRONT + 0.02), dark)
box("visor", (IN4 + 0.4, 4 * D + 2.5, ISLAND_FRONT - 0.8), (OUT - 0.2, 4 * D + 2.65, ISLAND_FRONT + 0.02), secondary, bevel=0.03)
for zf, x0, x1, y0, y1 in p.AFTWARD:
    box("stage_fx_glass", (x0, y0, BRIDGE_BACK - 0.04), (x1, y1, BRIDGE_BACK - 0.02), glass)
# Its sides plated, the crew's colour round it at the bridge's floor; on its roofs the mast, a dish, the sensors' fit.
for z0, z1 in ((ISLAND_FRONT + 0.4, -7.2), (-4.8, ISLAND_BACK - 0.4)):
    kit.side_plate(OUT, 9.4, 10.8, z0, z1, primary if z0 < -8 else patch, 0.012)
kit.side_plate(OUT, 11.95, 12.2, ISLAND_FRONT + 0.2, ISLAND_BACK - 0.2, accent, 0.03, name="belt")
kit.side_plate(IN3, 11.95, 12.2, ISLAND_FRONT + 0.2, ISLAND_BACK - 0.2, accent, 0.03, name="belt")
box("island_roof", (IN3 + 0.3, 12.3, BRIDGE_BACK + 0.2), (OUT - 0.3, 12.42, ISLAND_BACK - 0.3), secondary)
box("bridge_roof", (IN4 + 0.3, 15.1, ISLAND_FRONT + 0.3), (OUT - 0.3, 15.22, BRIDGE_BACK - 0.3), secondary)
cyl("mast", (9.0, 17.3, -9.0), 0.14, 4.4, "y", dark, segments=10)
for y in (16.6, 18.2):
    box("mast_yard", (7.4, y, -9.08), (10.6, y + 0.08, -8.92), dark)
box("fx_mast_light", (8.9, 19.5, -9.1), (9.1, 19.7, -8.9), hm["white"])
box("sensors1_dish_mount", (7.8, 12.42, -1.2), (8.2, 13.2, -0.8), dark)
cyl("sensors1_dish", (8.0, 13.55, -1.0), 1.5, 0.16, "y", primary, segments=24, radius2=1.1)
for x in (4.2, 12.0):
    s.plate("sensors3_fin", [(x, 15.22, -12.5), (x, 16.4, -11.5), (x, 16.4, -9.8), (x, 15.22, -9.0)], 0.08, secondary)

# =========================================================================================================================
# The engine sponsons, out either side aft on swept pylons; two drives in each
# =========================================================================================================================
NX, NY = 21.5, 6.2
NAC = R(3.6, -3.6, 3.6, 2.2, 2.2)
for sg in (-1.0, 1.0):
    nac = kit.shell("sponson", [(6.0, R(2.0, -2.0, 2.0, 1.2, 1.2)), (8.8, NAC), (40.5, NAC), (44.3, R(3.0, -3.0, 3.0, 1.8, 1.8))], primary)
    kit.moved(nac, x=sg * NX, y=NY)
    cyl("intake", (sg * NX, NY, 5.98), 1.5, 0.08, "z", dark, segments=24)
    for zr in (12.0, 20.0, 28.0, 36.0):
        kit.moved(kit.moved(kit.frame_ring(NAC, zr, 0.24, 0.05, dark), y=NY), x=sg * NX)
    ox = sg * (NX + 3.6)
    for z0, z1 in ((12.4, 19.6), (20.4, 27.6), (28.4, 35.6)):
        kit.side_plate(ox, NY - 1.2, NY + 1.2, z0, z1, patch if z0 == 20.4 else primary, 0.012)
    kit.side_plate(ox, NY + 1.5, NY + 1.7, 9.0, 40.0, accent, 0.03, name="belt")
    a, c = sorted((ox, ox + sg * 0.02))
    box("scorch", (a, NY - 2.6, 38.6), (c, NY + 2.6, 40.4), hm["scorch"])
    # The pylon: from her side under the flight deck's edge out to the sponson, swept back.
    xi, xo = sg * (W - 0.1), sg * (NX - 3.3)
    kit.slab("pylon", [(xi, 5.2, 13.0), (xi, 5.2, 37.0), (xi, 7.8, 37.0), (xi, 7.8, 13.0)],
             [(xo, 5.7, 17.0), (xo, 5.7, 39.0), (xo, 7.3, 39.0), (xo, 7.3, 17.0)], secondary, bevel=0.04)
    box("thrust_plate", (sg * NX - 3.0, NY - 2.6, 44.2), (sg * NX + 3.0, NY + 2.6, 44.42), dark, bevel=0.05)
    for k, dx in enumerate((-1.55, 1.55)):
        x = sg * NX + dx
        cyl("bell_throat", (x, NY, 44.5), 0.9, 0.3, "z", dark, segments=24)
        s.bell("bell", (x, NY, 44.6), 2.0, 0.85, 1.3, hm["nozzle"], dark, "fx_engine_glow_%d" % (k + (2 if sg > 0 else 0)), hm["engine_glow"],
               segments=26)
        cyl("drive2_ring", (x, NY, 45.2), 1.0, 0.3, "z", dark, segments=24)
    box("fx_nav_port" if sg < 0 else "fx_nav_starboard", (ox - 0.1, NY + 2.4, 39.5), (ox + 0.1, NY + 2.6, 39.9), hm["red"] if sg < 0 else hm["green"])

# Her stern: a plate across it, the tail light.
box("stern_plate", (-12.0, 0.2, STERN - 0.1), (12.0, 8.0, STERN + 0.1), secondary, bevel=0.05)
for x in (-6.0, 6.0):
    box("stern_vent", (x - 2.5, 2.0, STERN + 0.1), (x + 2.5, 5.0, STERN + 0.25), dark, bevel=0.04)
box("fx_nav_tail", (-0.1, 8.4, STERN - 0.1), (0.1, 8.6, STERN + 0.1), hm["white"])

# =========================================================================================================================
# Underneath: the ramps' openings and their control, the bay's floor doors, the lift jets
# =========================================================================================================================
def hazard_round(x0, x1, z0, z1, inboard, y=-0.985, w=0.3):
    """Hazard paint along a ramp's opening's forward and aft edges and its inboard end (the outboard end is her side)."""
    runs = [(x0 - w, x1 + w, z0 - w, z0, True), (x0 - w, x1 + w, z1, z1 + w, True)]
    runs.append((x1, x1 + w, z0, z1, False) if inboard > 0 else (x0 - w, x0, z0, z1, False))
    for (a0, a1, b0, b1, along_x) in runs:
        n = max(1, int(round(((a1 - a0) if along_x else (b1 - b0)) / 0.6)))
        for i in range(n):
            t0, t1 = i / n, (i + 1) / n
            if along_x:
                lo, hi = (a0 + (a1 - a0) * t0, y, b0), (a0 + (a1 - a0) * t1, y + 0.035, b1)
            else:
                lo, hi = (a0, y, b0 + (b1 - b0) * t0), (a1, y + 0.035, b0 + (b1 - b0) * t1)
            box("hazard", lo, hi, hm["hazard_y"] if i % 2 == 0 else hm["hazard_k"])


for x0, x1, z0, z1 in p.RAMPS:
    sg = -1.0 if x0 < 0 else 1.0
    hazard_round(max(x0, -W + 0.6), min(x1, W - 0.6), z0, z1, -sg)
    a, c = sorted((sg * (W + 0.02), sg * (W + 0.2)))
    box("ramp_lamp_hood", (a, 0.2, z0 + 0.6), (c, 0.35, z1 - 0.6), dark)
    a, c = sorted((sg * (W + 0.03), sg * (W + 0.17)))
    box("fx_ramp_lamp", (a, 0.17, z0 + 0.8), (c, 0.2, z1 - 0.8), hm["amber"])
kit.hazard_border(hm, y=-0.985)
kit.belly_control(-13.4, 21.9, "-x", hm)
kit.lift_jets([(-6.0, -45.0), (6.0, -45.0), (-6.0, -20.0), (6.0, -20.0), (-6.0, 34.0), (6.0, 34.0)], hm)

glb, blend = s.args()[0], s.args()[1]
tris = s.finish(glb, blend)
print("HULL TRIANGLES", tris)
