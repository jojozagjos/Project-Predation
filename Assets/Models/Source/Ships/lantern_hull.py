"""CSV Corwin's Lantern -- her outside: a Sable-class freighter. Worn and patched as the Promise is, in the same paint (the crew's
colours: kit.hull_materials), but her own shape: a spaceship, no wings (you, 2026-12-08) -- a tug's blunt head, a sensor beak under a
raked windscreen, her chin sweeping back down to the belly over the folding stair; shoulders out round the bay; then the bare working
end: a low engine block with its propellant tanks strapped on top and a drive pod tucked in behind each shoulder.

Round the rooms lantern_interior.py marks: her body out past +-4.45 (the rooms and their walls) to 5.95 up, the bay's +-5.65; the
engine room's one storey. Plated all over (hullkit.Hull).

    blender --background --factory-startup --python lantern_hull.py -- <out.glb> <out.blend>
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
F = kit.DECK
sec = hk.sec

# =========================================================================================================================
# The body
# =========================================================================================================================
FACE = -18.2            # the windscreen's face
CHIN = -16.6            # where the chin meets the belly
BODY = sec(4.3, -0.9, 5.2, 0.3, 2.5, 4.95, 5.35, 3.9, 6.45)
BAY = sec(5.1, -0.9, 6.5, 0.3, 2.5, 6.15, 5.5, 4.7, 7.05)
TAIL = sec(4.2, -0.9, 5.0, 0.2, 2.3, 4.7, 3.0, 4.2, 3.6)
SECTIONS = [(-21.0, sec(1.3, 1.75, 1.7, 2.0, 2.9, 1.6, 3.0, 1.35, 3.2)),
            (FACE - 0.2, sec(2.6, 0.75, 3.5, 1.5, 3.2, 3.4, 3.4, 3.1, 3.65)),
            (FACE, sec(2.65, 0.65, 3.6, 1.45, 3.4, 3.5, 5.5, 2.9, 6.15)),
            (CHIN, sec(3.9, -0.9, 4.95, 0.3, 2.5, 4.75, 5.35, 3.6, 6.4)),
            (-14.6, BODY), (1.6, BODY), (3.0, BAY), (20.0, BAY), (20.7, TAIL), (25.2, TAIL), (26.0, sec(3.6, -0.5, 4.3, 0.5, 2.0, 4.0, 2.8, 3.6, 3.3))]
h = hk.Hull("shell", SECTIONS, hm, seed=2207)
STERN = 26.0

h.plating(-21.0, FACE - 0.2, step=1.4, split=1.6)
h.plating(FACE, -14.6, step=2.0)
h.plating(-21.0, CHIN, faces=(hk.BELLY,), step=2.0)
h.plating(-14.6, 1.6, step=2.7)
h.plating(1.6, 3.0, step=2.0, pick=lambda f, z, r: accent if f in (hk.PORT_UP, hk.STAR_UP) else secondary)
h.plating(3.0, 20.0, step=3.4)
h.plating(20.7, 25.2, step=2.3, pick=lambda f, z, r: secondary if r.random() < 0.6 else hm["scorch"])
# The windscreen's face: plates either side of it and over it.
for sg in (-1.0, 1.0):
    h.face_plate([(sg * 2.35, 3.75, FACE - 0.19), (sg * 3.2, 3.75, FACE - 0.19), (sg * 3.2, 5.45, FACE - 0.03), (sg * 2.35, 5.45, FACE - 0.03)])
h.face_plate([(-2.6, 5.55, FACE - 0.025), (2.6, 5.55, FACE - 0.025), (2.6, 6.05, FACE + 0.02), (-2.6, 6.05, FACE + 0.02)], secondary)

h.open(*kit.bay_shaft_cutter())
h.notch((-0.6, 0.6, -16.0, -12.0), "-z", -18.4)                            # the stair's hole, on out through her chin
h.open((-1.9, F + 0.9, -19.0), (1.9, F + 2.2, FACE + 0.3), 0.13)           # the windscreen
h.open((-5.6, F + 1.25, -9.5), (-4.4, F + 1.85, -7.0), 0.11)               # the bunk room's window
hk.recess(h, -1.0, 5.2, 0.75, 1.55, -13.6, -8.2, 0.5, hm, "pipes")
for sg in (-1.0, 1.0):
    hk.recess(h, sg, 6.5, 0.75, 1.95, 14.6, 18.9, 0.6, hm, "tanks")

# --- The glass (lit, on the stage only: aboard, the rooms are behind it) ------------------------------------------------------
glass = hm["glass_lit"]
box("stage_fx_glass", (-1.9, F + 0.9, FACE + 0.0), (1.9, F + 2.2, FACE + 0.02), glass)
hk.window_frame_z(-1.9, 1.9, F + 0.9, F + 2.2, FACE - 0.13, hm, mullions=(-0.65, 0.65), deep=0.13)
box("stage_fx_glass", (-4.72, F + 1.25, -9.5), (-4.70, F + 1.85, -7.0), glass)
hk.window_frame_x(-1.0, 5.08, F + 1.25, F + 1.85, -9.5, -7.0, hm)

# --- Her name on the bay's belt, the accent: a short bar each side of it and a band over her beak ------------------------------
for sg in (-1.0, 1.0):
    yaw = -90.0 if sg < 0 else 90.0
    s.text("name", "CORWIN'S LANTERN", (sg * (6.5 + hk.PROUD + 0.004), 1.15, 8.6), yaw, 0.62, hm["lettering"], depth=0.004)
    s.text("registry", "CSV  SB-2207", (sg * (5.2 + hk.PROUD + 0.004), 1.95, -5.6 if sg < 0 else -10.9), yaw, 0.3, hm["lettering"], depth=0.004)
    kit.side_plate(sg * (5.2 + hk.PROUD), 2.2, 2.4, -14.4, 1.4, accent, 0.012, name="stripe")
    kit.side_plate(sg * (6.5 + hk.PROUD), 2.2, 2.4, 3.2, 19.8, accent, 0.012, name="stripe")
# Her modules' parts on her flanks, outside their slots.
for n, sg, z in ((1, 1.0, -5.5), (2, 1.0, -1.7), (3, -1.0, -1.7)):
    fittings.outside(n, sg, 5.2 + hk.PROUD, z, hm)
# The beak's end: its sensor plate, the headlight in it.
box("beak_cap", (-1.2, 2.0, -21.1), (1.2, 2.95, -20.95), secondary, bevel=0.05)
cyl("headlight_rim", (0.0, 2.5, -21.13), 0.26, 0.1, "z", dark, segments=18)
cyl("fx_headlight", (0.0, 2.5, -21.19), 0.19, 0.04, "z", hm["white"], segments=18)

# =========================================================================================================================
# Underneath: the stair's opening, its control post, the bay's floor doors, the lift jets
# =========================================================================================================================
hk.hazard_edges([(-0.92, 0.92, -11.95, -11.65), (-0.92, -0.62, CHIN + 0.05, -11.95), (0.62, 0.92, CHIN + 0.05, -11.95)], hm)
kit.hazard_border(hm, y=-0.985)
kit.belly_control(1.5, -15.9, "-z", hm)
box("stair_lamp_hood", (-0.6, -1.05, -11.6), (0.6, -0.9, -11.35), dark)
box("fx_stair_lamp", (-0.45, -1.08, -11.57), (0.45, -1.05, -11.38), hm["amber"])
kit.lift_jets([(-2.9, -8.6), (2.9, -8.6), (-2.9, 23.2), (2.9, 23.2)], hm)

# =========================================================================================================================
# The working end: the tanks over the engine room, the bells in her stern, a pod behind each shoulder
# =========================================================================================================================
for sg in (-1.0, 1.0):
    hk.tank((sg * 1.75, 4.75, 23.2), 1.3, 5.0, "z", bare, dark, "tank", 24, bands=2)
    for z in (21.9, 24.5):
        kit.slab("tank_saddle", [(sg * 0.5, 3.55, z - 0.14), (sg * 3.0, 3.55, z - 0.14), (sg * 3.0, 4.4, z - 0.14), (sg * 2.4, 4.0, z - 0.14), (sg * 1.1, 4.0, z - 0.14), (sg * 0.5, 4.4, z - 0.14)],
                 [(sg * 0.5, 3.55, z + 0.14), (sg * 3.0, 3.55, z + 0.14), (sg * 3.0, 4.4, z + 0.14), (sg * 2.4, 4.0, z + 0.14), (sg * 1.1, 4.0, z + 0.14), (sg * 0.5, 4.4, z + 0.14)], dark)
    hk.pipe([(sg * 1.75, 5.9, 20.6), (sg * 1.75, 6.3, 20.6), (sg * 1.75, 6.3, 19.8)], 0.11, bare)
    hk.pipe([(sg * 3.3, 4.6, 21.6), (sg * 3.75, 3.9, 21.6), (sg * 3.75, 3.5, 21.6)], 0.09, hm["nozzle"])
box("tank_manifold", (-0.28, 3.55, 21.0), (0.28, 4.3, 25.4), secondary, bevel=0.05)

box("thrust_plate", (-3.3, -0.1, STERN - 0.15), (3.3, 2.85, STERN + 0.12), dark, bevel=0.06)
for i, x in enumerate((-1.65, 1.65)):
    cyl("bell_throat", (x, 1.35, STERN + 0.2), 0.95, 0.3, "z", dark, segments=24)
    s.bell("bell", (x, 1.35, STERN + 0.3), 1.6, 0.8, 1.2, hm["nozzle"], dark, "fx_engine_glow_%d" % (1 + i), hm["engine_glow"], segments=28)

POD_X, POD_Y = 6.75, 2.3
for sg in (-1.0, 1.0):
    x = sg * POD_X
    def ring(r, c=0.42):
        k = r * c
        return [(x - r + k, POD_Y - r), (x - r, POD_Y - r + k), (x - r, POD_Y + r - k), (x - r + k, POD_Y + r), (x + r - k, POD_Y + r),
                (x + r, POD_Y + r - k), (x + r, POD_Y - r + k), (x + r - k, POD_Y - r)]
    pod = hk.Hull("pod", [(18.4, ring(0.95)), (20.2, ring(1.62)), (25.4, ring(1.62)), (26.6, ring(1.3))], hm, seed=31 + int(sg))
    pod.middle_x = x
    pod.middle_y = lambda z: POD_Y
    pod.plating(20.3, 25.4, faces=range(8), step=2.4, split=1.6, pick=lambda f, z, r: hm["scorch"] if z > 23.5 else secondary if r.random() < 0.3 else None)
    pod.plating(25.4, 26.6, faces=range(8), step=1.2, split=1.6, pick=lambda f, z, r: hm["scorch"])
    pod.finish()
    s.bell("pod_bell", (x, POD_Y, 26.6), 1.5, 0.85, 1.2, hm["nozzle"], dark, "fx_engine_glow_%d" % (3 + (sg > 0)), hm["engine_glow"], segments=26)
    # Its two thrust beams into the engine block (through the gap, so it is seen to be held).
    for z0, z1 in ((21.2, 22.2), (23.8, 24.8)):
        a, c = sorted((sg * 4.4, sg * 5.5))
        box("pod_beam", (a, 1.2, z0), (c, 2.2, z1), dark, bevel=0.05)
    box("fx_nav_port" if sg < 0 else "fx_nav_starboard", (x + sg * 1.69 - 0.05, POD_Y - 0.12, 20.7), (x + sg * 1.69 + 0.05, POD_Y + 0.12, 21.3),
        hm["red"] if sg < 0 else hm["green"])

# =========================================================================================================================
# Her back: the spine over the body, a radiator on each of the bay's shoulders, the mast and the sensors behind her head
# =========================================================================================================================
kit.slab("spine", [(-0.85, 6.4, -8.4), (0.85, 6.4, -8.4), (0.85, 6.4, 1.8), (-0.85, 6.4, 1.8)],
         [(-0.55, 6.86, -7.6), (0.55, 6.86, -7.6), (0.55, 6.86, 1.8), (-0.55, 6.86, 1.8)], secondary)
kit.slab("spine_aft", [(-0.85, 7.0, 3.1), (0.85, 7.0, 3.1), (0.85, 7.0, 19.7), (-0.85, 7.0, 19.7)],
         [(-0.55, 7.34, 3.6), (0.55, 7.34, 3.6), (0.55, 7.34, 19.3), (-0.55, 7.34, 19.3)], secondary)
for face in (hk.PORT_SHOULDER, hk.STAR_SHOULDER):
    hk.radiator(hk.on_face(h, face, 4.2, 18.8, 0.12, 0.88), hm, ribs=20)
for sg in (-1.0, 1.0):
    hk.rcs((sg * 2.6, 6.42, -14.0), hm)
    hk.rcs((sg * 3.4, 7.06, 18.9), hm)
hk.dome((-1.9, 6.46, -10.2), 0.62, bare, dark)
box("mast_foot", (1.45, 6.4, -10.75), (2.15, 6.62, -9.65), secondary, bevel=0.04)
cyl("mast", (1.8, 7.45, -10.2), 0.07, 1.9, "y", dark, segments=10)
cyl("mast_arm", (1.8, 7.9, -10.2), 0.035, 0.9, "x", dark, segments=8)
box("fx_mast_light", (1.71, 8.4, -10.29), (1.89, 8.54, -10.11), hm["red"])
box("fx_nav_tail", (-0.1, 4.3, 25.2), (0.1, 4.46, 25.38), hm["white"])
h.finish()

glb, blend = s.args()[0], s.args()[1]
tris = s.finish(glb, blend)
print("HULL TRIANGLES", tris)
