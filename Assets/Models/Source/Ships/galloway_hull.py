"""MV Galloway Star -- her outside: a Tarrant T-60 tower hauler. Worn and patched as the Promise is, in the same paint (the crew's
colours: kit.hull_materials), but her own shape -- a long low hull, a raked bow under a raised forecastle, hatch covers over four
holds and two derricks between them, the bay amidships, and over her stern a four-deck tower with the bridge across its top, out
wider than her hull on braces and over the bay, looking forward along her; three drives in her stern.

Round the rooms galloway_interior.py marks: the hull +-6.5 (the holds +-6.0, their walls, a gap), its belly at -0.9 and its deck at
6.25; the forecastle 7.4; the tower +-6.5 to 12.3, the bridge +-8.5. Bow to stern -42 .. 47 (ShipSpec::kLargestShip).

    blender --background --factory-startup --python galloway_hull.py -- <out.glb> <out.blend>
"""

import math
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
W = 6.5
DECK_TOP = 6.25

# =========================================================================================================================
# The hull: a raked bow under the forecastle, the long body, the stern
# =========================================================================================================================
BODY = R(W, -0.9, DECK_TOP, 1.4, 0.6)
FORECASTLE = 7.4
AFT = 42.5           # the body's end, round the engine room (to 42.0)
STERN = 44.0
SECTIONS = [(-42.0, R(1.0, 1.6, 7.0, 0.4, 0.35)), (-40.6, R(3.4, -0.3, 7.2, 1.0, 0.5)), (-38.4, R(5.9, -0.9, FORECASTLE, 1.3, 0.6)),
            (-36.5, R(W, -0.9, FORECASTLE, 1.4, 0.6)), (-36.45, BODY), (AFT, BODY), (STERN, R(5.4, -0.4, 5.6, 1.1, 0.5))]
sh = kit.shell("shell", SECTIONS, primary)
RAMP = (-6.0, -1.4, 21.5, 24.5)
cutters = [kit.bay_shaft_cutter(),
           # The ramp's hole, on out through the foot of her port side (where it comes down, and the way out over it).
           ((-7.5, -1.3, RAMP[2] - 0.02), (RAMP[1] + 0.02, -0.45, RAMP[3] + 0.02)),
           # The tower's first deck (the mess) is down inside her hull: its windows through her side.
           ((-7.0, D + 1.1, 20.5), (-6.0, D + 1.9, 24.5)), ((-7.0, D + 1.1, 26.5), (-6.0, D + 1.9, 30.5))]
kit.cut(sh, cutters)
kit.smooth(sh)

# --- Frames round her and plating between them; the crew's colour along her ---------------------------------------------------
RINGS = [-35.6, -28.8, -21.4, -14.0, -6.4, 2.0, 19.6, 25.5, 31.4, 37.0, 41.4]   # (none across the mess's windows)
for z in RINGS:
    kit.frame_ring(BODY, z, 0.24, 0.05, dark)
for sg in (-1.0, 1.0):
    for i, (z0, z1) in enumerate(zip(RINGS, RINGS[1:])):
        a, c = z0 + 0.3, z1 - 0.3
        ramp_here = sg < 0 and c > RAMP[2] - 0.6 and a < RAMP[3] + 0.6
        if not ramp_here:
            kit.side_plate(sg * W, -0.25, 1.85, a, c, patch if (i + (sg > 0)) % 4 == 2 else primary)
        if not (sg < 0 and 18.5 < z0 < 31.0):  # (the mess's windows)
            kit.side_plate(sg * W, 2.35, 4.75, a, c, bare if (i == 6 and sg > 0) else patch if (i == 8 and sg > 0) else primary, 0.012)
    kit.side_plate(sg * W, 1.95, 2.2, -36.2, AFT - 0.2, accent, 0.03, name="belt")
    s.text("name", "GALLOWAY STAR", (sg * (W + 0.04), 3.05, -21.4), -90.0 if sg < 0 else 90.0, 1.0, hm["lettering"], depth=0.004)
    s.text("registry", "MV  TR-6014", (sg * (W + 0.04), 5.45, -32.2), -90.0 if sg < 0 else 90.0, 0.32, hm["lettering"], depth=0.004)
# The forecastle's deck, and the deck over the ready room and the bay.
for z0, z1 in ((-39.6, -38.0), (-37.7, -36.6)):
    kit.top_plate(FORECASTLE, -4.6, -0.25, z0, z1, primary)
    kit.top_plate(FORECASTLE, 0.25, 4.6, z0, z1, primary if z0 < -38 else bare)
for z0, z1 in ((-6.0, -1.6), (-1.2, 3.0), (3.3, 8.4), (8.8, 14.0), (14.4, 19.0)):
    kit.top_plate(DECK_TOP, -5.0, -0.3, z0, z1, primary)
    kit.top_plate(DECK_TOP, 0.3, 5.0, z0, z1, patch if z0 == 14.4 else primary)
# A bumper round her prow.
kit.slab("bumper", [(-3.3, -0.35, -40.55), (3.3, -0.35, -40.55), (3.3, -0.35, -40.2), (-3.3, -0.35, -40.2)],
         [(-3.3, 0.05, -40.7), (3.3, 0.05, -40.7), (3.3, 0.05, -40.2), (-3.3, 0.05, -40.2)], dark, bevel=0.02)
cyl("headlight_rim", (0.0, 4.2, -41.93), 0.2, 0.12, "z", dark, segments=16)
cyl("fx_headlight", (0.0, 4.2, -42.01), 0.15, 0.04, "z", hm["white"], segments=16)

# --- The holds' hatch covers along her deck, two derricks between them ----------------------------------------------------------
for z0, z1 in ((-35.6, -29.2), (-28.4, -21.7), (-21.0, -14.4), (-13.6, -6.9)):
    for sg in (-1.0, 1.0):
        x0, x1 = sorted((sg * 1.1, sg * 5.4))
        box("hatch_cover", (x0, DECK_TOP, z0), (x1, DECK_TOP + 0.45, z1), secondary, bevel=0.06)
        for k in range(1, 4):
            zz = z0 + (z1 - z0) * k / 4
            box("hatch_rib", (x0 + 0.1, DECK_TOP + 0.45, zz - 0.07), (x1 - 0.1, DECK_TOP + 0.53, zz + 0.07), dark)
        box("hatch_coaming", (x0 - 0.12, DECK_TOP, z0 - 0.12), (x1 + 0.12, DECK_TOP + 0.2, z1 + 0.12), dark)
box("catwalk", (-0.9, DECK_TOP, -36.3), (0.9, DECK_TOP + 0.12, -6.6), dark)
for zc, swing in ((-28.8, -1.0), (-14.0, 1.0)):
    cyl("derrick_post", (0.0, DECK_TOP + 3.2, zc), 0.38, 6.4, "y", accent, segments=16)
    cyl("derrick_cap", (0.0, DECK_TOP + 6.5, zc), 0.5, 0.25, "y", dark, segments=16)
    cyl("derrick_foot", (0.0, DECK_TOP + 0.2, zc), 0.7, 0.4, "y", dark, segments=16)
    # The boom, stowed low along her, resting in a crutch over the hatch covers.
    length = 6.0
    angle = 12.0
    cz = zc + swing * length / 2 * math.cos(math.radians(angle))
    cy = DECK_TOP + 1.4 + length / 2 * math.sin(math.radians(angle))
    s.turned_box("derrick_boom", (0.0, cy, cz), (0.32, 0.32, length), 0.0, accent, pitch=-swing * angle)
    tip_z = zc + swing * length * math.cos(math.radians(angle))
    tip_y = DECK_TOP + 1.4 + length * math.sin(math.radians(angle))
    box("derrick_crutch", (-0.12, DECK_TOP + 0.53, tip_z - 0.12), (0.12, tip_y - 0.15, tip_z + 0.12), dark)

# =========================================================================================================================
# The tower over her stern, the bridge across its top
# =========================================================================================================================
TOWER = R(W, 5.0, 12.3, 0.8, 0.1)
tower = kit.shell("tower", [(19.25, TOWER), (36.0, TOWER)], primary)
BRIDGE = R(8.5, 8.45, 12.35, 0.6, 0.3)
bridge = kit.shell("bridge", [(10.9, R(8.2, 8.7, 12.1, 0.5, 0.25)), (11.05, BRIDGE), (19.5, BRIDGE)], primary)
B = 3 * D
TOWER_WINDOWS = [(D + 1.1, D + 1.9, 20.5, 24.5), (D + 1.1, D + 1.9, 26.5, 30.5), (B + 1.0, B + 2.0, 21.5, 29.5)] + \
    [(2 * D + 1.2, 2 * D + 1.8, z0, z0 + 1.6) for z0 in (20.7, 24.7, 28.7, 32.7)]
kit.cut(tower, [((-7.0, y0, z0), (-6.0, y1, z1)) for y0, y1, z0, z1 in TOWER_WINDOWS])
kit.smooth(tower)
FRONT_PANES = ((-7.2, -2.6), (-2.2, 2.2), (2.6, 7.2))
bridge_cuts = [((x0, B + 0.9, 10.3), (x1, B + 2.3, 11.5)) for x0, x1 in FRONT_PANES]
bridge_cuts += [((-9.2, B + 0.9, 12.5), (-8.0, B + 2.3, 18.5)), ((8.0, B + 0.9, 12.5), (9.2, B + 2.3, 18.5))]
kit.cut(bridge, bridge_cuts)
kit.smooth(bridge)
glass = hm["glass_lit"]
for x0, x1 in FRONT_PANES:
    box("stage_fx_glass", (x0, B + 0.9, 11.1), (x1, B + 2.3, 11.12), glass)
for x in (-2.4, 2.4):
    box("window_mullion", (x - 0.2, B + 0.9, 10.95), (x + 0.2, B + 2.3, 11.1), dark)
box("visor", (-8.3, B + 2.5, 10.4), (8.3, B + 2.65, 11.5), secondary, bevel=0.03)
for sg in (-1.0, 1.0):
    a, c = sorted((sg * 8.47, sg * 8.49))
    box("stage_fx_glass", (a, B + 0.9, 12.5), (c, B + 2.3, 18.5), glass)
    # The bridge's underside braced down to her deck over the bay.
    for zb in (12.5, 18.0):
        s.turned_box("bridge_brace", (sg * 6.6, (DECK_TOP + 8.45) / 2 + 0.1, zb), (0.35, 3.0, 0.35), 0.0, dark, roll=-sg * 40.0)
    box("bridge_tip", (sg * 8.5 - 0.15, B + 2.6, 12.1), (sg * 8.5 + 0.15, B + 2.9, 19.1), accent)
    box("fx_nav_port" if sg < 0 else "fx_nav_starboard", (sg * 8.62 - 0.1, B + 2.4, 18.8), (sg * 8.62 + 0.1, B + 2.6, 19.1),
        hm["red"] if sg < 0 else hm["green"])
for y0, y1, z0, z1 in TOWER_WINDOWS:
    box("stage_fx_glass", (-W + 0.01, y0, z0), (-W + 0.03, y1, z1), glass)
    box("window_frame", (-W - 0.08, y0 - 0.1, z0 - 0.1), (-W + 0.02, y0, z1 + 0.1), dark)
    box("window_frame", (-W - 0.08, y1, z0 - 0.1), (-W + 0.02, y1 + 0.1, z1 + 0.1), dark)
# The tower's sides plated, a band of the crew's colour round it under the bridge, its back.
for sg in (-1.0, 1.0):
    for z0, z1 in ((19.8, 27.5), (27.9, 35.7)):
        if sg > 0:
            kit.side_plate(W, 6.6, 8.6, z0, z1, primary if z0 == 19.8 else patch, 0.012)
            kit.side_plate(W, 9.6, 11.6, z0, z1, primary, 0.012)
    kit.side_plate(sg * W, 8.75, 9.0, 19.4, 35.8, accent, 0.03, name="belt")
kit.end_plate(36.0, -5.6, 5.6, 6.6, 11.6, secondary)
# On its roof: the mast, a dish, the sensors' fit, two stacks.
box("tower_roof", (-5.8, 12.3, 19.9), (5.8, 12.45, 35.5), secondary)
cyl("mast", (0.0, 14.6, 24.5), 0.12, 4.4, "y", dark, segments=10)
for y in (14.0, 15.6):
    box("mast_yard", (-1.4, y, 24.42), (1.4, y + 0.08, 24.58), dark)
box("fx_mast_light", (-0.1, 16.8, 24.4), (0.1, 17.0, 24.6), hm["white"])
box("sensors1_dish_mount", (-0.2, 12.45, 30.3), (0.2, 13.2, 30.7), dark)
cyl("sensors1_dish", (0.0, 13.55, 30.5), 1.2, 0.16, "y", primary, segments=24, radius2=0.9)
for x in (-3.4, 3.4):
    cyl("stack", (x, 13.9, 32.5), 0.55, 3.0, "y", secondary, segments=18)
    cyl("stack_band", (x, 14.9, 32.5), 0.57, 0.3, "y", accent, segments=18)
    cyl("stack_top", (x, 15.45, 32.5), 0.6, 0.12, "y", dark, segments=18)
for sg in (-1.0, 1.0):
    s.plate("sensors3_fin", [(sg * 4.8, 12.45, 21.5), (sg * 4.8, 13.6, 22.5), (sg * 4.8, 13.6, 23.9), (sg * 4.8, 12.45, 24.7)], 0.08, secondary)

# =========================================================================================================================
# Underneath: the ramp's opening and its control, the bay's floor doors, the lift jets
# =========================================================================================================================
def hazard_ring(x0, x1, z0, z1, y=-0.985, w=0.3):
    for (a0, a1, b0, b1, along_x) in ((x0 - w, x1 + w, z0 - w, z0, True), (x0 - w, x1 + w, z1, z1 + w, True), (x1, x1 + w, z0, z1, False)):
        n = max(1, int(round(((a1 - a0) if along_x else (b1 - b0)) / 0.6)))
        for i in range(n):
            t0, t1 = i / n, (i + 1) / n
            if along_x:
                lo, hi = (a0 + (a1 - a0) * t0, y, b0), (a0 + (a1 - a0) * t1, y + 0.035, b1)
            else:
                lo, hi = (a0, y, b0 + (b1 - b0) * t0), (a1, y + 0.035, b0 + (b1 - b0) * t1)
            box("hazard", lo, hi, hm["hazard_y"] if i % 2 == 0 else hm["hazard_k"])


hazard_ring(RAMP[0] + 0.3, RAMP[1], RAMP[2], RAMP[3])
kit.hazard_border(hm, y=-0.985)
kit.belly_control(-5.9, 20.7, "-x", hm)
box("ramp_lamp_hood", (-6.62, 0.2, RAMP[2] + 0.6), (-6.45, 0.35, RAMP[3] - 0.6), dark)
box("fx_ramp_lamp", (-6.6, 0.17, RAMP[2] + 0.8), (-6.47, 0.2, RAMP[3] - 0.8), hm["amber"])
kit.lift_jets([(-3.0, -30.0), (3.0, -30.0), (-3.0, -10.0), (3.0, -10.0), (-3.0, 37.5), (3.0, 37.5)], hm)

# =========================================================================================================================
# Aft: three drives in her stern
# =========================================================================================================================
box("thrust_plate", (-5.4, 0.0, STERN - 0.1), (5.4, 5.0, STERN + 0.12), dark, bevel=0.05)
for i, (x, y, r) in enumerate(((-3.3, 2.3, 1.25), (0.0, 2.6, 1.55), (3.3, 2.3, 1.25))):
    cyl("bell_throat", (x, y, STERN + 0.2), r * 0.75, 0.3, "z", dark, segments=24)
    s.bell("bell", (x, y, STERN + 0.3), r * 1.6, r * 0.6, r, hm["nozzle"], dark, "fx_engine_glow_%d" % i, hm["engine_glow"], segments=26)
    cyl("drive2_ring", (x, y, STERN + 0.9), r * 0.85, 0.3, "z", dark, segments=24)
for sg in (-1.0, 1.0):
    box("scorch", (sg * W - (0.02 if sg < 0 else 0.0), 0.0, AFT - 2.3), (sg * W + (0.0 if sg < 0 else 0.02), 4.6, AFT), hm["scorch"])
box("fx_nav_tail", (-0.1, 5.4, STERN - 0.2), (0.1, 5.6, STERN), hm["white"])

glb, blend = s.args()[0], s.args()[1]
tris = s.finish(glb, blend)
print("HULL TRIANGLES", tris)
