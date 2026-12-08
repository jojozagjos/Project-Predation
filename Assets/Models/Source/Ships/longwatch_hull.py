"""ESV Long Watch -- her outside: a Meridian-class twin hull. Worn and patched as the Promise is, in the same paint (the crew's
colours: kit.hull_materials), but her own shape -- two long low hulls with pointed bows, fifteen metres either side of her middle;
between them the raised middle over the bay with her command pod on top; a flat cross deck joining the three, the corridors across
under it; two drives in the stern of each hull.

Round the rooms longwatch_interior.py marks: each hull +-5 about x +-15 (the rooms +-4.5, their walls, a gap), its belly at -0.9 and
its roof at 3.4; the middle +-5.9 to 6.25; the pod +-6.5 from 5.8 to 9.3.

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
R = kit.rounded
D = kit.DECK
HX = 15.0
HULL = R(5.0, -0.9, 3.4, 1.2, 0.6)
MID = R(5.9, -0.9, 6.25, 1.5, 0.6)
POD = R(6.5, 5.8, 9.3, 0.9, 0.3)   # (its underside over the upper hall's ceiling, 5.7)
STERN = 42.6
glass = hm["glass_lit"]

# =========================================================================================================================
# The hulls
# =========================================================================================================================
for sg in (-1.0, 1.0):
    hx = sg * HX
    hull = kit.shell("hull", [(-47.0, R(0.8, 0.6, 2.2, 0.3, 0.3)), (-44.0, R(3.2, -0.4, 3.1, 1.0, 0.5)), (-40.6, HULL), (41.0, HULL),
                              (STERN, R(4.6, -0.7, 3.2, 1.0, 0.5))], primary)
    kit.moved(hull, x=hx)
    ox = hx + sg * 5.0  # its outer side
    cuts = []
    if sg < 0:
        windows = [(-26.5, -23.0, 1.1, 1.9), (-10.0, -6.0, 1.1, 1.9), (0.0, 4.0, 1.1, 1.9)]
        # The ramp's hole in her port stern, on out through the stern (where it comes down, and the way out over it).
        cuts.append(((-16.52, -1.3, 35.98), (-13.48, -0.45, 44.0)))
    else:
        windows = [(-37.0, -31.0, 1.1, 1.9), (-1.5, 5.5, 1.1, 1.9)]
        windows += [(z0 + 1.8, z0 + 3.0, 1.25, 1.85) for z0 in [-28.0 + 4.0 * i for i in range(6)] + [8.0 + 4.0 * i for i in range(6)]]
    for z0, z1, y0, y1 in windows:
        a, c = sorted((ox - sg * 0.6, ox + sg * 0.6))
        cuts.append(((a, y0, z0), (c, y1, z1)))
    kit.cut(hull, cuts)
    kit.smooth(hull)
    for z0, z1, y0, y1 in windows:
        a, c = sorted((ox - sg * 0.02, ox - sg * 0.04))
        box("stage_fx_glass", (a, y0, z0), (c, y1, z1), glass)
        f0, f1 = sorted((ox - sg * 0.02, ox + sg * 0.08))
        box("window_frame", (f0, y0 - 0.1, z0 - 0.1), (f1, y0, z1 + 0.1), dark)
        box("window_frame", (f0, y1, z0 - 0.1), (f1, y1 + 0.1, z1 + 0.1), dark)
    # Frames round it, plating between, the crew's colour along it.
    rings = [-36.0, -28.2, -16.1, -4.1, 7.9, 19.9, 30.1, 38.0]
    for z in rings:
        kit.moved(kit.frame_ring(HULL, z, 0.22, 0.045, dark), x=hx)
    for i, (z0, z1) in enumerate(zip(rings, rings[1:])):
        for side in (-1.0, 1.0):
            x = hx + side * 5.0
            kit.side_plate(x, -0.25, 0.95, z0 + 0.3, z1 - 0.3, patch if (i + (side > 0) + (sg > 0)) % 4 == 1 else primary)
        kit.top_plate(3.4, hx - 3.6, hx - 0.2, z0 + 0.3, z1 - 0.3, primary if i % 3 else bare)
        kit.top_plate(3.4, hx + 0.2, hx + 3.6, z0 + 0.3, z1 - 0.3, patch if (i == 2) == (sg > 0) else primary)
    for side in (-1.0, 1.0):
        kit.side_plate(hx + side * 5.0, 1.0, 1.2 if side * sg < 0 else 1.05, -40.0, 41.0, accent, 0.03, name="belt")
    s.text("name", "LONG WATCH", (ox + sg * 0.04, 2.15, -12.0), -90.0 if sg < 0 else 90.0, 0.95, hm["lettering"], depth=0.004)
    s.text("registry", "ESV  MR-3381", (ox + sg * 0.04, 2.35, -35.0), -90.0 if sg < 0 else 90.0, 0.28, hm["lettering"], depth=0.004)
    # Its bow: a bumper, a lamp on its outer side; its drives.
    box("fx_nav_port" if sg < 0 else "fx_nav_starboard", (ox - 0.1, 2.6, -40.4), (ox + 0.1, 2.8, -40.1), hm["red"] if sg < 0 else hm["green"])
    box("thrust_plate", (hx - 4.2, -0.4, STERN - 0.1), (hx + 4.2, 3.0, STERN + 0.12), dark, bevel=0.05)
    for k, dx in enumerate((-2.2, 2.2)):
        cyl("bell_throat", (hx + dx, 1.3, STERN + 0.2), 0.8, 0.3, "z", dark, segments=24)
        s.bell("bell", (hx + dx, 1.3, STERN + 0.3), 1.6, 0.75, 1.15, hm["nozzle"], dark, "fx_engine_glow_%d" % (k + (2 if sg > 0 else 0)),
               hm["engine_glow"], segments=24)
        cyl("drive2_ring", (hx + dx, 1.3, STERN + 0.9), 0.95, 0.3, "z", dark, segments=24)
    for side in (-1.0, 1.0):
        x = hx + side * 5.0
        box("scorch", (min(x, x + side * 0.02), 0.0, 38.6), (max(x, x + side * 0.02), 2.8, 41.0), hm["scorch"])

# =========================================================================================================================
# The middle over the bay, and the pod on top
# =========================================================================================================================
mid = kit.shell("middle", [(-14.2, R(4.4, -0.3, 5.3, 1.2, 0.5)), (-12.6, MID), (28.4, MID), (29.8, R(4.6, -0.5, 5.4, 1.2, 0.5))], primary)
mid_windows = [(-11.0, -4.0)]
kit.cut(mid, [kit.bay_shaft_cutter()] + [((sg * 6.5 if sg < 0 else 5.4, D + 1.1, z0), (-5.4 if sg < 0 else 6.5, D + 1.9, z1))
                                         for sg in (-1.0, 1.0) for z0, z1 in mid_windows])
kit.smooth(mid)
pod = kit.shell("pod", [(-12.55, R(6.2, 5.7, 9.0, 0.8, 0.25)), (-12.4, POD), (-1.55, POD), (-1.0, R(5.8, 5.6, 8.6, 0.7, 0.2))], primary)
PANES = ((-5.4, -1.9), (-1.5, 1.5), (1.9, 5.4))
pod_cuts = [((x0, 2 * D + 0.9, -13.2), (x1, 2 * D + 2.2, -12.3)) for x0, x1 in PANES]
pod_cuts += [((-7.0, 2 * D + 0.9, -11.0), (-6.0, 2 * D + 2.2, -3.0)), ((6.0, 2 * D + 0.9, -11.0), (7.0, 2 * D + 2.2, -3.0))]
kit.cut(pod, pod_cuts)
kit.smooth(pod)
for x0, x1 in PANES:
    box("stage_fx_glass", (x0, 2 * D + 0.9, -12.5), (x1, 2 * D + 2.2, -12.48), glass)
for x in (-1.7, 1.7):
    box("window_mullion", (x - 0.2, 2 * D + 0.9, -12.6), (x + 0.2, 2 * D + 2.2, -12.45), dark)
box("visor", (-6.2, 2 * D + 2.45, -13.1), (6.2, 2 * D + 2.6, -12.3), secondary, bevel=0.03)
for sg in (-1.0, 1.0):
    a, c = sorted((sg * 6.47, sg * 6.49))
    box("stage_fx_glass", (a, 2 * D + 0.9, -11.0), (c, 2 * D + 2.2, -3.0), glass)
    a, c = sorted((sg * 5.87, sg * 5.89))
    for z0, z1 in mid_windows:
        box("stage_fx_glass", (a, D + 1.1, z0), (c, D + 1.9, z1), glass)
    # The middle's sides: plating, the band.
    for z0, z1 in ((-12.0, -4.6), (4.0, 11.0), (12.0, 19.0), (20.0, 28.0)):
        kit.side_plate(sg * 5.9, 3.6 if z0 < -5 else 0.2, 4.6 if z0 < -5 else 4.6, z0, z1, primary if z0 != 12.0 else patch, 0.012)
    kit.side_plate(sg * 5.9, 5.0, 5.3, -12.4, 28.2, accent, 0.03, name="belt")
    kit.side_plate(sg * 6.5, 8.45, 8.7, -12.3, -1.6, accent, 0.03, name="belt")
for z0, z1 in ((0.0, 8.6), (9.0, 18.0), (18.4, 28.0)):
    kit.top_plate(6.25, -4.4, -0.3, z0, z1, primary)
    kit.top_plate(6.25, 0.3, 4.4, z0, z1, bare if z0 == 9.0 else primary)
# On the pod's roof: a mast, a dish, the sensors' fit.
box("pod_roof", (-5.6, 9.3, -11.6), (5.6, 9.42, -2.4), secondary)
cyl("mast", (0.0, 11.3, -4.0), 0.12, 4.0, "y", dark, segments=10)
box("mast_yard", (-1.6, 12.4, -4.08), (1.6, 12.48, -3.92), dark)
box("fx_mast_light", (-0.1, 13.3, -4.1), (0.1, 13.5, -3.9), hm["white"])
box("sensors1_dish_mount", (-0.2, 6.25, 14.6), (0.2, 7.0, 15.0), dark)
cyl("sensors1_dish", (0.0, 7.35, 14.8), 1.3, 0.16, "y", primary, segments=24, radius2=1.0)
for sg in (-1.0, 1.0):
    s.plate("sensors3_fin", [(sg * 3.4, 9.42, -10.0), (sg * 3.4, 10.5, -9.0), (sg * 3.4, 10.5, -7.6), (sg * 3.4, 9.42, -6.8)], 0.08, secondary)

# =========================================================================================================================
# The cross deck joining the hulls and the middle, the corridors under it
# =========================================================================================================================
for sg in (-1.0, 1.0):
    a, c = sorted((sg * 5.8, sg * 10.2))
    box("cross_deck", (a, 3.05, -14.0), (c, 3.45, 28.0), secondary, bevel=0.04)
    box("cross_deck_edge", (a, 3.0, -14.1), (c, 3.5, -13.9), dark)
    box("cross_deck_edge", (a, 3.0, 27.9), (c, 3.5, 28.1), dark)
    for z0, z1 in ((-8.5, -4.5), (21.5, 25.5)):
        box("link_tube", (a, -0.6, z0), (c, 3.1, z1), primary, bevel=0.15)
        for zz in (z0 + 0.1, z1 - 0.1):
            box("link_ring", (a, -0.65, zz - 0.08), (c, 3.12, zz + 0.08), dark)
    for zz in (-12.0, -1.0, 9.0, 16.0):
        box("cross_rib", (a, 2.75, zz - 0.15), (c, 3.05, zz + 0.15), dark)

# =========================================================================================================================
# Underneath: the ramp's opening and its control, the bay's floor doors, the lift jets
# =========================================================================================================================
def hazard_ring(x0, x1, z0, z1, y=-0.985, w=0.3):
    for (a0, a1, b0, b1, along_x) in ((x0 - w, x1 + w, z0 - w, z0, True), (x0 - w, x0, z0, z1, False), (x1, x1 + w, z0, z1, False)):
        n = max(1, int(round(((a1 - a0) if along_x else (b1 - b0)) / 0.6)))
        for i in range(n):
            t0, t1 = i / n, (i + 1) / n
            if along_x:
                lo, hi = (a0 + (a1 - a0) * t0, y, b0), (a0 + (a1 - a0) * t1, y + 0.035, b1)
            else:
                lo, hi = (a0, y, b0 + (b1 - b0) * t0), (a1, y + 0.035, b0 + (b1 - b0) * t1)
            box("hazard", lo, hi, hm["hazard_y"] if i % 2 == 0 else hm["hazard_k"])


hazard_ring(-16.5, -13.5, 36.0, 42.0)
kit.hazard_border(hm, y=-0.985)
kit.belly_control(-12.0, 41.4, "+z", hm)
box("ramp_lamp_hood", (-16.0, 2.6, 42.5), (-14.0, 2.75, 42.75), dark)
box("fx_ramp_lamp", (-15.8, 2.57, 42.52), (-14.2, 2.6, 42.73), hm["amber"])
kit.lift_jets([(sg * HX + dx, z) for sg in (-1.0, 1.0) for dx, z in ((0.0, -36.0), (-2.4, 2.0), (2.4, 2.0), (0.0, 33.0))], hm)

glb, blend = s.args()[0], s.args()[1]
tris = s.finish(glb, blend)
print("HULL TRIANGLES", tris)
