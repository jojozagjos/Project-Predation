"""CHV Atlas Benedict -- her outside: an Atlas-class carrier. Worn and patched as the Promise is, in the same paint (the crew's
colours: kit.hull_materials), but her own shape and the biggest of them: a spaceship (you, 2026-12-08) built up in tiers. The main hull
is broad and low, a wedge of a prow widening to the decks over her eight module rooms; on it stands the bridge's tower, looking out
over the prow, the upper hall's house behind it, and the long block of the bay running aft out of that, propellant tanks strapped
down in the steps either side; a sensor tower on the starboard step; four drives in her stern. In by a wide ramp out of her port side.

Round the rooms atlas_interior.py marks: the main hull past +-8.25 forward, +-11.75 aft, 2.95 up; the bridge past +-3.75 and the
upper hall past -1.25 .. 8.25, 5.95 up; the bay past +-5.65, 5.95 up. Plated all over (hullkit.Hull).

    blender --background --factory-startup --python atlas_hull.py -- <out.glb> <out.blend>
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fittings  # noqa: E402
import hullkit as hk  # noqa: E402
import kit  # noqa: E402
import shiplib as s  # noqa: E402

s.reset()
box, cyl = s.box, s.cyl
hm = kit.hull_materials()
primary, secondary, accent, patch, bare, dark = hm["primary"], hm["secondary"], hm["accent"], hm["patch"], hm["bare"], hm["dark"]
sec = hk.sec
D = kit.DECK
glass = hm["glass_lit"]

# =========================================================================================================================
# The main hull
# =========================================================================================================================
F = 9.1                 # half across her belt forward, and aft
A = 12.7
ROOF = 3.55
FWD = sec(7.9, -0.9, F, 0.3, 2.1, 8.55, 2.95, 7.2, ROOF)
AFT = sec(11.2, -0.9, A, 0.3, 2.1, 12.1, 2.95, 10.6, ROOF)
STERN = 31.4
SECTIONS = [(-21.5, sec(2.6, 0.35, 3.1, 0.5, 1.1, 3.0, 1.2, 2.7, 1.4)), (-16.8, sec(5.2, -0.6, 6.4, 0.2, 1.7, 6.1, 2.1, 5.2, 2.5)), (-12.2, FWD), (1.2, FWD),
            (3.2, AFT), (29.6, AFT), (STERN, sec(10.0, -0.4, 11.4, 0.4, 1.9, 10.9, 2.7, 9.8, 3.1))]
h = hk.Hull("shell", SECTIONS, hm, seed=1)
h.plating(-21.5, -12.2, faces=hk.ALL + (hk.BELLY,), step=2.4, split=2.6)
h.plating(-12.2, 1.2, step=3.0, split=3.0)
h.plating(1.2, 3.2, step=2.0, split=3.0, pick=lambda f, z, r: accent if f in (hk.PORT_BELT, hk.STAR_BELT) else secondary)
h.plating(3.2, 29.6, step=3.5, split=3.0)
h.plating(29.6, STERN, step=1.8, split=3.0, pick=lambda f, z, r: hm["scorch"])
RAMP = (-8.0, -2.5, -2.75, 0.25)
# The rooms that stand up through her roof and into her tiers -- the bridge, the upper hall, the bay -- open in every skin that meets
# them, back into their walls.
UP = [((-3.62, 2.9, -12.12), (3.62, 5.85, -6.1)), ((-1.12, 2.9, -6.15), (8.12, 5.85, 3.37)), ((-5.52, 2.9, 3.4), (5.52, 5.85, 19.6))]


def open_up(hull, more=0.0):
    for lo, hi in UP:
        hull.open(tuple(v - more for v in lo), tuple(v + more for v in hi))  # (the tiers a hair more than the main hull: not one edge on another)


open_up(h)
h.open(*kit.bay_shaft_cutter())
h.notch(RAMP, "-x", -9.6)
h.open((-9.5, 1.2, -10.0), (-8.5, 1.8, -7.0), 0.11)
box("stage_fx_glass", (-8.5, 1.2, -10.0), (-8.48, 1.8, -7.0), glass)
hk.window_frame_x(-1.0, F, 1.2, 1.8, -10.0, -7.0, hm)
hk.recess(h, 1.0, F, 0.6, 1.7, -10.4, -6.0, 0.55, hm, "pipes")
for sg in (-1.0, 1.0):
    for k, z in enumerate((5.4, 9.4, 13.4, 17.5)):  # (her modules' parts, outside their slots)
        fittings.outside(k + 1 if sg < 0 else k + 5, sg, A + hk.PROUD, z, hm)
    yaw = -90.0 if sg < 0 else 90.0
    s.text("name", "ATLAS BENEDICT", (sg * (A + hk.PROUD + 0.004), 0.72, 24.6), yaw, 1.05, hm["lettering"], depth=0.004)
    s.text("registry", "CHV  AT-0001", (sg * (F + hk.PROUD + 0.004), 1.4, -4.4), yaw, 0.34, hm["lettering"], depth=0.004)
    kit.side_plate(sg * (A + hk.PROUD), 1.86, 2.02, 3.4, 29.4, accent, 0.012, name="stripe")
    box("fx_nav_port" if sg < 0 else "fx_nav_starboard", (sg * (A + 0.06) - 0.05, 1.0, 3.5), (sg * (A + 0.06) + 0.05, 1.3, 4.1), hm["red"] if sg < 0 else hm["green"])
box("prow_cap", (-2.55, 0.5, -21.62), (2.55, 1.28, -21.4), secondary, bevel=0.06)
cyl("headlight_rim", (0.0, 0.9, -21.64), 0.28, 0.12, "z", dark, segments=20)
cyl("fx_headlight", (0.0, 0.9, -21.72), 0.2, 0.04, "z", hm["white"], segments=20)

# =========================================================================================================================
# The tiers: the bridge's tower, the house over the upper hall, the bay's block
# =========================================================================================================================
FACE = -12.35
TOWER_TOP = 6.7
TOWER = [(FACE, sec(5.0, 2.8, 4.9, 3.5, 4.6, 4.5, 5.6, 3.5, 6.35)), (-10.6, sec(5.8, 2.9, 5.4, 3.6, 4.8, 4.9, 5.8, 3.7, TOWER_TOP)),
         (-6.9, sec(6.6, 3.0, 6.0, 3.7, 4.9, 5.4, 5.9, 4.0, TOWER_TOP))]
tower = hk.Hull("tower", TOWER, hm, seed=12)
tower.middle_y = lambda z: 4.6
tower.plating(FACE, -6.9, step=1.9, split=2.6)
for sg in (-1.0, 1.0):
    tower.face_plate([(sg * 3.4, 3.75, FACE), (sg * 4.5, 3.75, FACE), (sg * 4.3, 5.4, FACE), (sg * 3.4, 5.4, FACE)], primary)
tower.face_plate([(-3.2, 5.55, FACE), (3.2, 5.55, FACE), (3.2, 6.15, FACE), (-3.2, 6.15, FACE)], secondary)
tower.open((-3.0, D + 0.9, -13.2), (3.0, D + 2.2, FACE + 0.3), 0.13)
open_up(tower, 0.01)
tower.finish()
box("stage_fx_glass", (-3.0, D + 0.9, FACE + 0.04), (3.0, D + 2.2, FACE + 0.06), glass)
hk.window_frame_z(-3.0, 3.0, D + 0.9, D + 2.2, FACE, hm, mullions=(-1.0, 1.0), deep=0.12)
kit.slab("brow", [(-3.3, 5.36, FACE - 0.02), (3.3, 5.36, FACE - 0.02), (3.4, 5.56, FACE - 0.02), (-3.4, 5.56, FACE - 0.02)],
         [(-3.1, 5.38, FACE - 0.55), (3.1, 5.38, FACE - 0.55), (3.1, 5.48, FACE - 0.55), (-3.1, 5.48, FACE - 0.55)], secondary)

HOUSE = sec(8.35, 3.1, 8.8, 2.74, 5.2, 8.5, 5.95, 6.9, 6.95)
house = hk.Hull("house", [(-7.2, sec(7.2, 3.1, 7.0, 3.6, 4.9, 6.6, 5.7, 5.0, 6.75)), (-6.3, HOUSE), (3.5, HOUSE), (4.5, sec(7.0, 3.2, 6.8, 3.7, 5.0, 6.4, 5.7, 4.9, 7.15))], hm, seed=13)
house.middle_y = lambda z: 4.8
house.plating(-7.2, 4.5, step=2.9, split=3.0)
open_up(house, 0.02)
house.finish()

BLOCK = sec(6.9, 3.2, 6.6, 3.7, 5.0, 6.25, 5.75, 4.7, 7.4)
block = hk.Hull("block", [(3.0, BLOCK), (20.2, BLOCK), (22.4, sec(6.2, 3.2, 5.9, 3.6, 4.2, 5.3, 4.6, 4.2, 5.2)), (28.6, sec(5.4, 3.2, 5.1, 3.5, 3.9, 4.6, 4.2, 3.6, 4.6))], hm, seed=14)
block.middle_y = lambda z: 4.8
block.plating(3.7, 20.2, step=3.3, split=3.0)
block.plating(20.2, 28.6, step=2.8, split=3.0, pick=lambda f, z, r: secondary if r.random() < 0.5 else None)
for face in (hk.PORT_SHOULDER, hk.STAR_SHOULDER):
    hk.radiator(hk.on_face(block, face, 4.6, 19.4, 0.1, 0.9), hm, ribs=22)
open_up(block, 0.03)
block.finish()
kit.slab("spine", [(-1.1, 6.9, -5.6), (1.1, 6.9, -5.6), (1.1, 6.9, 3.4), (-1.1, 6.9, 3.4)],
         [(-0.7, 7.34, -4.8), (0.7, 7.34, -4.8), (0.7, 7.34, 3.4), (-0.7, 7.34, 3.4)], secondary)
box("block_keel", (-0.7, 7.38, 4.0), (0.7, 7.62, 19.4), secondary, bevel=0.05)

# --- In the steps: tanks strapped down along the bay to port, and to starboard with the sensor tower between them --------------
for sg, spans in ((-1.0, ((5.0, 11.6), (12.4, 19.0))), (1.0, ((5.0, 10.2), (14.8, 20.0)))):
    for z0, z1 in spans:
        hk.tank((sg * 8.9, 4.95, (z0 + z1) / 2), 1.2, z1 - z0, "z", bare, dark, "tank", 24, bands=3)
        for k in (0.22, 0.78):
            z = z0 + (z1 - z0) * k
            a, c = sorted((sg * 7.9, sg * 9.9))
            box("tank_cradle", (a, ROOF - 0.05, z - 0.18), (c, 4.1, z + 0.18), dark, bevel=0.04)
        hk.pipe([(sg * 8.9, 4.95, z1 - 0.05), (sg * 8.9, 4.95, z1 + 0.3), (sg * 8.9, 3.5, z1 + 0.3)], 0.11, hm["nozzle"])
kit.slab("sensor_tower", [(7.7, 3.5, 10.9), (10.4, 3.5, 10.9), (10.4, 3.5, 14.1), (7.7, 3.5, 14.1)],
         [(8.2, 8.6, 11.5), (9.9, 8.6, 11.5), (9.9, 8.6, 13.5), (8.2, 8.6, 13.5)], primary)
box("tower_cap", (8.0, 8.58, 11.3), (10.1, 8.8, 13.7), dark, bevel=0.05)
box("tower_band", (8.06, 7.5, 11.28), (10.04, 7.78, 13.72), accent)
hk.dome((9.05, 8.8, 12.9), 0.6, bare, dark)
cyl("mast", (9.05, 9.9, 11.8), 0.07, 2.2, "y", dark, segments=10)
cyl("mast_arm", (9.05, 10.4, 11.8), 0.035, 1.2, "x", dark, segments=8)
box("fx_mast_light", (8.96, 11.0, 11.71), (9.14, 11.14, 11.89), hm["red"])

for sg in (-1.0, 1.0):
    for x, y, z in ((4.0, 2.72, -15.6), (11.2, ROOF, 4.2), (11.2, ROOF, 28.4)):
        hk.rcs((sg * x, y if z > -12 else 2.62, z), hm, size=0.5)

# =========================================================================================================================
# Underneath: the ramp's opening, its control post, the bay's floor doors, the lift jets
# =========================================================================================================================
hk.hazard_edges([(-7.8, RAMP[1] + 0.3, RAMP[2] - 0.32, RAMP[2] - 0.02), (-7.8, RAMP[1] + 0.3, RAMP[3] + 0.02, RAMP[3] + 0.32),
                 (RAMP[1] + 0.02, RAMP[1] + 0.3, RAMP[2] - 0.02, RAMP[3] + 0.02)], hm)
kit.hazard_border(hm, y=-0.985)
kit.belly_control(-7.5, 1.2, "-x", hm)
box("ramp_lamp_hood", (-2.18, -1.05, -2.6), (-1.9, -0.9, 0.1), dark)
box("fx_ramp_lamp", (-2.15, -1.08, -2.4), (-1.93, -1.05, -0.1), hm["amber"])
kit.lift_jets([(-5.0, -10.6), (5.0, -10.6), (-9.0, 22.0), (9.0, 22.0), (-4.0, 28.0), (4.0, 28.0)], hm)

# =========================================================================================================================
# The drives: four bells in her stern, the inner pair the greater
# =========================================================================================================================
box("thrust_plate", (-10.2, 0.0, STERN - 0.15), (10.2, 2.7, STERN + 0.12), dark, bevel=0.06)
for i, (x, r) in enumerate(((-7.6, 1.15), (-2.5, 1.45), (2.5, 1.45), (7.6, 1.15))):
    cyl("bell_throat", (x, 1.3, STERN + 0.2), r * 0.72, 0.3, "z", dark, segments=26)
    s.bell("bell", (x, 1.3, STERN + 0.3), r * 1.5, r * 0.62, r, hm["nozzle"], dark, "fx_engine_glow_%d" % (1 + i), hm["engine_glow"], segments=28)
box("fx_nav_tail", (-0.12, 4.55, 28.2), (0.12, 4.74, 28.42), hm["white"])
h.finish()

glb, blend = s.args()[0], s.args()[1]
tris = s.finish(glb, blend)
print("HULL TRIANGLES", tris)
