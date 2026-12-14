"""MV Galloway Star -- her outside: a Tarrant T-60 hauler. Worn and patched as the Promise is, in the same paint (the crew's colours:
kit.hull_materials), but her own shape: a spaceship (you, 2026-12-08) that is plainly a beast of burden -- a low, broad shovel-nosed
forward hull with the bridge's windows over the shovel, two rows of cargo containers clamped along its back either side of a girder,
the tall block of the bay rising behind them under its radiators, and a low tail with her propellant tanks strapped across it and
three drives under. The boarding ladder comes down out of her port side.

Round the rooms galloway_interior.py marks: the forward hull out past +-6.25 and 2.95 up (one deck), the bay's block past +-5.65 and
5.95 up, the tail (two module rooms and the engine room) one deck again. Plated all over (hullkit.Hull).

    blender --background --factory-startup --python galloway_hull.py -- <out.glb> <out.blend>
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

# =========================================================================================================================
# The body
# =========================================================================================================================
FACE = -17.3            # the bridge windows' face
B = 6.9                 # half across her belt
LOW = sec(5.9, -0.9, B, 0.3, 2.1, 6.45, 2.95, 5.4, 3.5)
TALL = sec(5.9, -0.9, 7.2, 0.3, 2.4, 6.7, 5.3, 5.0, 7.0)
TAIL = sec(5.9, -0.9, B, 0.3, 2.1, 6.45, 2.95, 5.6, 3.5)
STERN = 26.4
SECTIONS = [(-20.4, sec(2.7, -0.45, 3.0, -0.3, -0.05, 2.9, 0.0, 2.75, 0.06)),
            (FACE - 0.2, sec(3.9, -0.86, 4.7, -0.3, 0.45, 4.6, 0.55, 4.3, 0.68)),
            (FACE, sec(3.9, -0.88, 4.75, -0.25, 1.9, 4.5, 2.7, 3.7, 3.2)),
            (-12.6, LOW), (2.0, LOW), (3.0, TALL), (20.0, TALL), (20.6, TAIL), (25.5, TAIL), (STERN, sec(5.0, -0.5, 6.0, 0.4, 1.9, 5.6, 2.7, 5.0, 3.1))]
h = hk.Hull("shell", SECTIONS, hm, seed=6014)
h.plating(-20.4, FACE - 0.2, faces=hk.ALL + (hk.BELLY,), step=1.5, split=2.2, pick=lambda f, z, r: secondary if f == hk.ROOF and r.random() < 0.5 else None)
h.plating(FACE, -12.6, step=2.3)
h.plating(-12.6, 2.0, step=2.9, pick=lambda f, z, r: dark if f == hk.ROOF and z > -9.6 else None)
h.plating(2.0, 3.0, step=1.0, pick=lambda f, z, r: accent if f in (hk.PORT_UP, hk.STAR_UP) else secondary)
h.plating(3.0, 20.0, step=3.4)
h.plating(20.6, 25.5, step=2.4, pick=lambda f, z, r: hm["scorch"] if z > 23.4 else secondary if r.random() < 0.5 else None)
h.plating(25.5, STERN, step=1.0, pick=lambda f, z, r: hm["scorch"])
for sg in (-1.0, 1.0):
    h.face_plate([(sg * 3.15, 0.8, FACE - 0.19), (sg * 4.35, 0.8, FACE - 0.19), (sg * 4.35, 2.5, FACE - 0.05), (sg * 3.15, 2.5, FACE - 0.05)])
h.face_plate([(-3.4, 2.5, FACE - 0.05), (3.4, 2.5, FACE - 0.05), (3.4, 3.05, FACE - 0.01), (-3.4, 3.05, FACE - 0.01)], secondary)

HOLE = (-6.0, -2.0, 0.4, 1.6)
h.open(*kit.bay_shaft_cutter())
h.notch(HOLE, "-x", -7.3)
h.open((-2.8, 0.9, -18.2), (2.8, 2.2, FACE + 0.3), 0.13)
h.open((-7.2, 1.2, -4.6), (-6.2, 1.8, -2.6), 0.11)
hk.recess(h, -1.0, B, 0.6, 1.7, -10.8, -7.2, 0.5, hm, "louvres")
for sg in (-1.0, 1.0):
    hk.recess(h, sg, 7.2, 0.7, 1.9, 4.4, 8.4, 0.6, hm, "pipes")

glass = hm["glass_lit"]
box("stage_fx_glass", (-2.8, 0.9, FACE + 0.04), (2.8, 2.2, FACE + 0.06), glass)
hk.window_frame_z(-2.8, 2.8, 0.9, 2.2, FACE - 0.1, hm, mullions=(-0.95, 0.95), deep=0.15)
box("stage_fx_glass", (-6.5, 1.2, -4.6), (-6.48, 1.8, -2.6), glass)
hk.window_frame_x(-1.0, B, 1.2, 1.8, -4.6, -2.6, hm)
# A sun-guard over the windows, out from the brow.
kit.slab("brow", [(-3.2, 2.38, FACE - 0.12), (3.2, 2.38, FACE - 0.12), (3.5, 2.6, FACE + 0.0), (-3.5, 2.6, FACE + 0.0)],
         [(-3.0, 2.42, FACE - 0.6), (3.0, 2.42, FACE - 0.6), (3.0, 2.52, FACE - 0.6), (-3.0, 2.52, FACE - 0.6)], secondary)

for sg in (-1.0, 1.0):
    yaw = -90.0 if sg < 0 else 90.0
    s.text("name", "GALLOWAY STAR", (sg * (7.2 + hk.PROUD + 0.004), 0.95, 13.8), yaw, 0.9, hm["lettering"], depth=0.004)
    s.text("registry", "MV  TR-6014", (sg * (B + hk.PROUD + 0.004), 1.35, -0.4 if sg > 0 else -6.0), yaw, 0.32, hm["lettering"], depth=0.004)
    kit.side_plate(sg * (7.2 + hk.PROUD), 2.12, 2.3, 3.2, 19.8, accent, 0.012, name="stripe")
# Her modules' parts on her flanks, outside their slots.
for n, sg, z in ((1, 1.0, -8.9), (2, 1.0, -4.2), (3, -1.0, 23.0), (4, 1.0, 23.0)):
    fittings.outside(n, sg, B + hk.PROUD, z, hm)
# The shovel's lip, hazard striped; the headlight over it in a block of its own.
for i in range(10):
    x0 = -2.7 + i * 0.54
    box("lip", (x0, -0.4, -20.5), (x0 + 0.54, 0.02, -20.36), hm["hazard_y"] if i % 2 == 0 else hm["hazard_k"])
kit.slab("lamp_block", [(-0.45, 0.05, -20.1), (0.45, 0.05, -20.1), (0.45, 0.45, -18.6), (-0.45, 0.45, -18.6)],
         [(-0.35, 0.62, -19.9), (0.35, 0.62, -19.9), (0.35, 0.72, -18.8), (-0.35, 0.72, -18.8)], secondary)
cyl("headlight_rim", (0.0, 0.36, -20.0), 0.2, 0.2, "z", dark, segments=18)
cyl("fx_headlight", (0.0, 0.36, -20.12), 0.15, 0.04, "z", hm["white"], segments=18)

# =========================================================================================================================
# Her back: the containers along the forward hull, the girder between them, the block's radiators
# =========================================================================================================================
hk.truss(0.0, 3.62, 5.3, -9.4, 2.6, bare, half=0.42)
colours = ((primary, patch, accent), (secondary, primary, primary))
for side, sg in enumerate((-1.0, 1.0)):
    for k in range(3):
        z0 = -9.2 + k * 3.75
        a, c = sorted((sg * 0.95, sg * 3.95))
        hk.container(a, c, 3.72, 5.95 if (k, side) != (0, 1) else 5.0, z0, z0 + 3.4, colours[side][k], hm)
        for x in (a + 0.5, c - 0.5):
            box("container_foot", (x - 0.15, 3.45, z0 + 0.4), (x + 0.15, 3.74, z0 + 3.0), dark)
for face in (hk.PORT_SHOULDER, hk.STAR_SHOULDER):
    hk.radiator(hk.on_face(h, face, 4.0, 19.0, 0.1, 0.9), hm, ribs=18)
box("roof_keel", (-0.5, 6.98, 3.4), (0.5, 7.22, 19.6), secondary, bevel=0.05)
hk.dome((0.0, 7.2, 17.8), 0.8, bare, dark)
for sg in (-1.0, 1.0):
    hk.rcs((sg * 4.4, 3.5, -11.4), hm)
    hk.rcs((sg * 4.0, 7.02, 19.0), hm)
    kit.side_plate(sg * (B + hk.PROUD), 1.9, 2.02, -12.3, 1.8, accent, 0.012, name="stripe")
    box("fx_nav_port" if sg < 0 else "fx_nav_starboard", (sg * (B + 0.06) - 0.05, 0.75, -12.2), (sg * (B + 0.06) + 0.05, 1.0, -11.6),
        hm["red"] if sg < 0 else hm["green"])
box("mast_foot", (1.6, 3.46, -11.6), (2.2, 3.72, -10.6), secondary, bevel=0.04)
cyl("mast", (1.9, 4.7, -11.1), 0.07, 2.2, "y", dark, segments=10)
box("fx_mast_light", (1.81, 5.8, -11.19), (1.99, 5.94, -11.01), hm["red"])

# =========================================================================================================================
# The tail: two propellant tanks strapped across it, three drives in her stern
# =========================================================================================================================
for z in (21.95, 24.6):
    hk.tank((0.0, 4.75, z), 1.22, 9.6, "x", bare, dark, "tank", 24, bands=3)
for x in (-3.0, 0.0, 3.0):
    box("tank_cradle", (x - 0.16, 3.45, 20.85), (x + 0.16, 4.15, 25.5), dark, bevel=0.04)
for x in (-1.0, 1.0):
    hk.pipe([(x * 4.7, 4.75, 21.95), (x * 5.2, 4.75, 21.95), (x * 5.2, 4.75, 24.6), (x * 4.7, 4.75, 24.6)], 0.1, hm["nozzle"])
for x in (-5.2, 5.2):
    hk.pipe([(x, 4.75, 23.3), (x, 3.4, 23.3)], 0.1, hm["nozzle"])
box("thrust_plate", (-5.2, 0.0, STERN - 0.15), (5.2, 2.6, STERN + 0.12), dark, bevel=0.06)
for i, (x, r) in enumerate(((-3.5, 1.05), (0.0, 1.3), (3.5, 1.05))):
    cyl("bell_throat", (x, 1.2, STERN + 0.2), r * 0.75, 0.3, "z", dark, segments=24)
    s.bell("bell", (x, 1.2, STERN + 0.3), r * 1.6, r * 0.6, r, hm["nozzle"], dark, "fx_engine_glow_%d" % (1 + i), hm["engine_glow"], segments=28)
box("fx_nav_tail", (-0.1, 3.45, 25.6), (0.1, 3.62, 25.78), hm["white"])

# =========================================================================================================================
# Underneath: the stair's opening, its control post, the bay's floor doors, the lift jets
# =========================================================================================================================
hk.hazard_edges([(-5.8, HOLE[1] + 0.3, HOLE[2] - 0.32, HOLE[2] - 0.02), (-5.8, HOLE[1] + 0.3, HOLE[3] + 0.02, HOLE[3] + 0.32),
                 (HOLE[1] + 0.02, HOLE[1] + 0.3, HOLE[2] - 0.02, HOLE[3] + 0.02)], hm)
kit.hazard_border(hm, y=-0.985)
kit.belly_control(-5.7, 2.4, "-x", hm)
box("stair_lamp_hood", (-1.68, -1.05, 0.5), (-1.4, -0.9, 1.5), dark)
box("fx_stair_lamp", (-1.65, -1.08, 0.6), (-1.43, -1.05, 1.4), hm["amber"])
kit.lift_jets([(-4.0, -12.6), (4.0, -12.6), (-3.6, 22.4), (3.6, 22.4)], hm)
h.finish()

glb, blend = s.args()[0], s.args()[1]
tris = s.finish(glb, blend)
print("HULL TRIANGLES", tris)
