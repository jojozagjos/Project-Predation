"""ESV Long Watch -- her outside: a Meridian-class twin hull. Worn and patched as the Promise is, in the same paint (the crew's
colours: kit.hull_materials), but her own shape: a spaceship (you, 2026-12-08) -- three hulls side by side. The middle one is a
spearhead: a long keen prow under the bridge's windows, its back rising in one line to the bay, a fin of antennas on the ridge; on
either side a slim hull with a chisel bow, carried on two thick links, the long propellant tanks slung in the gaps between them; a
drive in each stern. The gangway comes down out of the port hull's bow.

Round the rooms longwatch_interior.py marks: the middle past +-5.65 (2.95 up to the hall, 5.95 over the bay); each side hull past
+-2.9 about x +-11.875 and 2.95 up; the links' rooms between. Plated all over (hullkit.Hull).

    blender --background --factory-startup --python longwatch_hull.py -- <out.glb> <out.blend>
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
# The middle hull
# =========================================================================================================================
FACE = -13.4
# (Their bellies wide enough that the floors' edges, half a metre thick, are inside the slope up from them.)
BAY = sec(5.65, -0.9, 6.5, 0.3, 2.5, 6.15, 5.5, 4.4, 7.1)
TAIL = sec(5.65, -0.9, 6.2, 0.3, 2.3, 5.9, 3.0, 4.6, 4.2)
STERN = 26.2
SECTIONS = [(-19.6, sec(0.7, 0.0, 0.9, 0.15, 0.35, 0.85, 0.4, 0.6, 0.5)),
            (FACE - 0.2, sec(3.5, -0.8, 4.3, -0.2, 0.5, 4.1, 0.6, 3.7, 0.74)),
            (FACE, sec(3.5, -0.82, 4.4, -0.2, 1.7, 4.1, 2.7, 3.3, 3.3)),
            (-6.4, sec(5.65, -0.9, 6.3, 0.2, 2.2, 5.9, 3.3, 4.0, 4.7)),
            (3.2, BAY), (20.0, BAY), (20.7, TAIL), (25.2, TAIL), (STERN, sec(4.2, -0.5, 5.2, 0.4, 2.1, 4.9, 2.9, 4.0, 3.7))]
mid = hk.Hull("shell", SECTIONS, hm, seed=3381)
mid.plating(-19.6, FACE - 0.2, faces=hk.ALL + (hk.BELLY,), step=2.1, split=1.9)
mid.plating(FACE, -6.4, step=2.4)
mid.plating(-6.4, 3.2, step=2.4)
mid.plating(3.2, 20.0, step=3.4)
mid.plating(20.7, 25.2, step=2.3, pick=lambda f, z, r: hm["scorch"] if z > 23.0 else secondary if r.random() < 0.5 else None)
for sg in (-1.0, 1.0):
    mid.face_plate([(sg * 3.1, 0.85, FACE - 0.19), (sg * 3.95, 0.85, FACE - 0.19), (sg * 3.95, 2.6, FACE - 0.05), (sg * 3.1, 2.6, FACE - 0.05)])
mid.face_plate([(-3.0, 2.5, FACE - 0.06), (3.0, 2.5, FACE - 0.06), (3.0, 3.15, FACE - 0.01), (-3.0, 3.15, FACE - 0.01)], secondary)
# The links' rooms run out through her skin and the side hulls': each open there, back into the links' walls.
LINKS = [((5.3, -0.06, z0 - 0.1), (9.35, 2.72, z1 + 0.1)) for z0, z1 in ((1.25, 3.25), (20.5, 22.5))]


def open_links(hull, *sides):
    for side in sides:
        for lo, hi in LINKS:
            a, c = sorted((side * lo[0], side * hi[0]))
            hull.open((a, lo[1], lo[2]), (c, hi[1], hi[2]))


open_links(mid, -1.0, 1.0)
mid.open(*kit.bay_shaft_cutter())
mid.open((-2.8, 0.9, -14.4), (2.8, 2.2, FACE + 0.35), 0.13)
glass = hm["glass_lit"]
box("stage_fx_glass", (-2.8, 0.9, FACE + 0.04), (2.8, 2.2, FACE + 0.06), glass)
hk.window_frame_z(-2.8, 2.8, 0.9, 2.2, FACE - 0.1, hm, mullions=(-0.95, 0.95), deep=0.15)
# The prow's end: a blunt dark cap, the headlight under the windows on its back.
box("prow_cap", (-0.62, 0.06, -19.72), (0.62, 0.46, -19.5), secondary, bevel=0.05)
kit.slab("lamp_block", [(-0.4, 0.5, -17.2), (0.4, 0.5, -17.2), (0.4, 0.7, -14.8), (-0.4, 0.7, -14.8)],
         [(-0.3, 0.86, -16.9), (0.3, 0.86, -16.9), (0.3, 0.92, -15.2), (-0.3, 0.92, -15.2)], secondary)
cyl("headlight_rim", (0.0, 0.66, -17.05), 0.17, 0.18, "z", dark, segments=18)
cyl("fx_headlight", (0.0, 0.66, -17.16), 0.125, 0.04, "z", hm["white"], segments=18)
for sg in (-1.0, 1.0):
    hk.radiator(hk.on_face(mid, hk.PORT_SHOULDER if sg < 0 else hk.STAR_SHOULDER, 4.4, 18.8, 0.12, 0.88), hm, ribs=20)
    # Her name high on the bay's sides, over the side hulls.
    hk.face_text(mid, hk.PORT_UP if sg < 0 else hk.STAR_UP, 11.5, 0.55 if sg < 0 else 0.45, "LONG WATCH", 1.25, hm["lettering"])
# The ridge: a spine up her back, the mast and the antennas in a fin on it.
kit.slab("spine", [(-0.7, 4.62, -5.8), (0.7, 4.62, -5.8), (0.7, 7.02, 3.2), (-0.7, 7.02, 3.2)],
         [(-0.42, 5.05, -5.2), (0.42, 5.05, -5.2), (0.42, 7.4, 3.2), (-0.42, 7.4, 3.2)], secondary)
kit.slab("spine_aft", [(-0.7, 7.05, 3.25), (0.7, 7.05, 3.25), (0.7, 7.05, 19.6), (-0.7, 7.05, 19.6)],
         [(-0.42, 7.4, 3.25), (0.42, 7.4, 3.25), (0.42, 7.4, 19.2), (-0.42, 7.4, 19.2)], secondary)
kit.slab("antenna_base", [(-0.3, 7.36, 6.0), (0.3, 7.36, 6.0), (0.3, 7.36, 9.4), (-0.3, 7.36, 9.4)],
         [(-0.12, 8.4, 7.4), (0.12, 8.4, 7.4), (0.12, 8.4, 9.2), (-0.12, 8.4, 9.2)], primary)
for z, top in ((7.8, 9.4), (8.4, 9.9), (9.0, 9.2)):
    cyl("antenna", (0.0, (8.3 + top) / 2, z), 0.035, top - 8.3, "y", dark, segments=8)
box("fx_mast_light", (-0.08, 9.9, 8.32), (0.08, 10.02, 8.48), hm["red"])
hk.dome((0.0, 7.4, 13.5), 0.75, bare, dark)

# =========================================================================================================================
# The side hulls, the links to them, the tanks in the gaps
# =========================================================================================================================
SX = 11.875
RAMP = (-13.0, -10.5, -6.0, -0.5)
BOW = -7.0
for sg in (-1.0, 1.0):
    cx = sg * SX
    yaw = -90.0 if sg < 0 else 90.0
    side = lambda *a: sec(*a, dx=cx)  # noqa: E731
    SIDE = side(2.9, -0.9, 3.4, 0.3, 2.1, 3.15, 2.95, 2.3, 3.6)
    hull = hk.Hull("side_hull", [(-11.6, side(1.1, 1.0, 1.3, 1.15, 1.7, 1.25, 1.8, 0.9, 2.0)), (BOW, side(2.75, -0.82, 3.2, 0.3, 2.1, 3.0, 2.9, 2.1, 3.45)),
                                 (-5.4, SIDE), (22.9, SIDE), (24.3, side(2.2, -0.4, 2.7, 0.4, 1.9, 2.5, 2.6, 1.9, 3.0))], hm, seed=77 + int(sg))
    hull.middle_x = cx
    open_links(hull, sg)
    hull.plating(-11.6, BOW, faces=hk.ALL + (hk.BELLY,), step=2.2, split=1.8)
    hull.plating(BOW, 22.9, step=3.1)
    hull.plating(22.9, 24.3, step=1.4, pick=lambda f, z, r: hm["scorch"])
    if sg < 0:
        hull.notch(RAMP, "-z", -11.8)
    else:
        for z0 in (-4.5, -0.5):
            hull.open((14.9, 1.2, z0), (15.8, 1.8, z0 + 2.0), 0.11)
            box("stage_fx_glass", (15.0, 1.2, z0), (15.02, 1.8, z0 + 2.0), glass)
            hk.window_frame_x(1.0, SX + 3.4, 1.2, 1.8, z0, z0 + 2.0, hm)
    for k, z in enumerate((7.25, 13.5, 19.75)):  # (her modules' parts, outside their slots)
        fittings.outside(k + 1 if sg < 0 else k + 4, sg, SX + 3.4 + hk.PROUD, z, hm, length=3.4)
    s.text("registry", "ESV  ME-3381", (sg * (SX + 3.4 + hk.PROUD + 0.004), 1.35, 4.3), yaw, 0.28, hm["lettering"], depth=0.004)
    kit.side_plate(sg * (SX + 3.4 + hk.PROUD), 1.88, 2.02, -5.2, 22.7, accent, 0.012, name="stripe")
    hull.finish()
    box("bow_cap", (cx - 0.95, 1.12, -11.72), (cx + 0.95, 1.8, -11.5), secondary, bevel=0.05)
    # The links: thick struts faired into both hulls, their rooms inside.
    for k, (z0, z1) in enumerate(((1.25, 3.25), (20.5, 22.5))):
        link = hk.Hull("link", [(z0 - 0.75, [(sg * a, y) for a, y in ((5.6, 0.2), (5.6, 2.4), (9.2, 2.4), (9.2, 0.2))]),
                                                               (z0 - 0.3, [(sg * a, y) for a, y in ((5.6, -0.55), (5.6, 3.1), (9.2, 3.1), (9.2, -0.55))]),
                                                               (z1 + 0.3, [(sg * a, y) for a, y in ((5.6, -0.55), (5.6, 3.1), (9.2, 3.1), (9.2, -0.55))]),
                                                               (z1 + 0.75, [(sg * a, y) for a, y in ((5.6, 0.2), (5.6, 2.4), (9.2, 2.4), (9.2, 0.2))])], hm, seed=5 + k)
        open_links(link, sg)
        link.finish()
        a, c = sorted((sg * 6.75, sg * 8.3))
        box("link_plate", (a, 3.09, z0 - 0.2), (c, 3.14, z1 + 0.2), primary, bevel=0.02)
    # A propellant tank slung in the gap, held by a saddle from the middle hull at each end.
    hk.tank((sg * 7.5, 1.25, 11.75), 0.92, 14.6, "z", bare, dark, "tank", 22, bands=5)
    for z in (6.4, 11.75, 17.1):
        a, c = sorted((sg * 6.45, sg * 8.5))
        box("tank_saddle", (a, 0.1, z - 0.2), (c, 0.62, z + 0.2), dark, bevel=0.04)
    hk.pipe([(sg * 7.5, 1.25, 4.6), (sg * 7.5, 1.25, 3.7)], 0.14, hm["nozzle"])
    hk.pipe([(sg * 7.5, 1.25, 18.9), (sg * 7.5, 1.25, 20.0)], 0.14, hm["nozzle"])
    # A drive in the stern.
    box("side_thrust_plate", (cx - 1.8, -0.1, 24.2), (cx + 1.8, 2.5, 24.42), dark, bevel=0.05)
    cyl("bell_throat", (cx, 1.2, 24.5), 0.78, 0.3, "z", dark, segments=24)
    s.bell("bell", (cx, 1.2, 24.6), 1.4, 0.66, 1.05, hm["nozzle"], dark, "fx_engine_glow_%d" % (2 + (sg > 0)), hm["engine_glow"], segments=26)
    box("fx_nav_port" if sg < 0 else "fx_nav_starboard", (cx + sg * 3.46 - 0.05, 1.3, -4.9), (cx + sg * 3.46 + 0.05, 1.55, -4.6 if sg > 0 else -4.3),
        hm["red"] if sg < 0 else hm["green"])
    for z in (-4.4, 21.6):
        hk.rcs((cx, 3.6, z), hm)

# =========================================================================================================================
# The middle's stern: one great drive and two small
# =========================================================================================================================
box("thrust_plate", (-4.3, 0.0, STERN - 0.15), (4.3, 3.2, STERN + 0.12), dark, bevel=0.06)
cyl("bell_throat", (0.0, 1.6, STERN + 0.2), 1.15, 0.3, "z", dark, segments=28)
s.bell("bell", (0.0, 1.6, STERN + 0.3), 2.2, 0.95, 1.6, hm["nozzle"], dark, "fx_engine_glow_1", hm["engine_glow"], segments=32)
for sg in (-1.0, 1.0):
    s.bell("vernier", (sg * 3.2, 1.0, STERN + 0.1), 0.8, 0.36, 0.56, hm["nozzle"], dark, "fx_engine_glow_%d" % (4 + (sg > 0)), hm["engine_glow"], segments=20)
hk.tank((0.0, 4.95, 23.0), 1.0, 6.6, "x", bare, dark, "tank", 22, bands=2)
for x in (-1.6, 1.6):
    box("tank_cradle", (x - 0.18, 4.15, 22.2), (x + 0.18, 4.6, 23.8), dark, bevel=0.04)
box("fx_nav_tail", (-0.1, 4.2, 24.9), (0.1, 4.36, 25.08), hm["white"])
mid.finish()

# =========================================================================================================================
# Underneath: the ramp's opening, its control post, the bay's floor doors, the lift jets
# =========================================================================================================================
hk.hazard_edges([(RAMP[0] - 0.3, RAMP[1] + 0.3, RAMP[3] + 0.02, RAMP[3] + 0.32), (RAMP[0] - 0.32, RAMP[0] - 0.02, RAMP[2] + 0.1, RAMP[3] + 0.02),
                 (RAMP[1] + 0.02, RAMP[1] + 0.32, RAMP[2] + 0.1, RAMP[3] + 0.02)], hm)
kit.hazard_border(hm, y=-0.985)
kit.belly_control(-14.0, -5.0, "-z", hm)
box("ramp_lamp_hood", (-12.6, -1.05, -0.16), (-10.9, -0.9, 0.1), dark)
box("fx_ramp_lamp", (-12.4, -1.08, -0.13), (-11.1, -1.05, 0.06), hm["amber"])
kit.lift_jets([(-3.2, -8.6), (3.2, -8.6), (-3.2, 23.2), (3.2, 23.2), (-SX, 13.0), (SX, 13.0)], hm)

glb, blend = s.args()[0], s.args()[1]
tris = s.finish(glb, blend)
print("HULL TRIANGLES", tris)
