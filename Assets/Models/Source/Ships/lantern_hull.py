"""CSV Corwin's Lantern -- her outside: a Sable-class high-wing freighter. Worn and patched as the Promise is, in the same paint (the
crew's colours: kit.hull_materials), but her own shape -- a long flat-topped body, the flight deck out over a sloping chin with the
ramp under it, a wing across her back with four engine pods slung under it, a tall fin and tailplane aft.

Round the rooms lantern_interior.py marks: her body +-4.7 (the rooms +-4.2, their walls, a gap), its belly at -0.9 and its roof at
6.25 the whole way (two decks forward, the bay's two storeys aft); the bay's sides out to +-5.9.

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


# =========================================================================================================================
# The body
# =========================================================================================================================
R = kit.rounded
BODY = R(4.7, -0.9, 6.25, 1.7, 0.6)
BAYS = R(5.9, -0.9, 6.25, 1.7, 0.6)
CHIN_TOP = 2.4          # the flight deck's underside, out ahead of the hall under it
NOSE = -34.5
STERN = 28.4
SECTIONS = [(NOSE, R(3.4, 2.95, 5.75, 0.9, 0.45)), (-33.6, R(4.7, CHIN_TOP, 6.25, 1.7, 0.6)), (-31.0, R(4.7, -0.6, 6.25, 1.7, 0.6)),
            (-30.5, BODY), (1.4, BODY), (2.9, BAYS), (20.1, BAYS), (21.6, BODY), (27.5, BODY), (STERN, R(4.1, -0.45, 5.8, 1.4, 0.45))]
sh = kit.shell("shell", SECTIONS, primary)

cutters = [kit.bay_shaft_cutter(),
           # The ramp's hole in her belly, on out through the foot of her chin (where it comes down, and the way out over it).
           ((-1.62, -1.3, -31.4), (1.62, -0.45, -23.95)),
           # The flight deck's front window and its sides.
           ((-2.2, 3.9, -35.0), (2.2, 5.3, -33.3))]
F = kit.DECK
CABIN_WINDOWS = {-1.0: [-23.0, -18.5, -14.0, -9.5, -5.0], 1.0: [-23.0, -18.5, -14.0]}
for sg in (-1.0, 1.0):
    lo, hi = sorted((sg * 4.0, sg * 5.0))
    cutters.append(((lo, F + 0.9, -32.0), (hi, F + 2.1, -27.6)))
    cutters.append(((lo, F + 1.1, -1.6), (hi, F + 1.9, 1.4)))
    for z0 in CABIN_WINDOWS[sg]:
        cutters.append(((lo, F + 1.25, z0), (hi, F + 1.85, z0 + 1.2)))
cutters.append(((4.0, 1.1, -19.0), (5.0, 1.8, -15.2)))
kit.cut(sh, cutters)
kit.smooth(sh)

# --- The glass (lit, on the stage only: aboard, the rooms are behind it) ------------------------------------------------------
glass = hm["glass_lit"]
box("stage_fx_glass", (-2.2, 3.9, -34.42), (2.2, 5.3, -34.4), glass)
for x in (-0.75, 0.75):
    box("window_mullion", (x - 0.05, 3.9, -34.56), (x + 0.05, 5.3, -34.38), dark)
for sg in (-1.0, 1.0):
    x = sg * 4.69
    a, c = sorted((x, x - sg * 0.02))
    box("stage_fx_glass", (a, F + 0.9, -32.0), (c, F + 2.1, -27.6), glass)
    box("stage_fx_glass", (a, F + 1.1, -1.6), (c, F + 1.9, 1.4), glass)
    for z0 in CABIN_WINDOWS[sg]:
        box("stage_fx_glass", (a, F + 1.25, z0), (c, F + 1.85, z0 + 1.2), glass)
    # Their frames: a dark rim round each.
    for (y0, y1, z0, z1) in [(F + 0.9, F + 2.1, -32.0, -27.6), (F + 1.1, F + 1.9, -1.6, 1.4)] + \
            [(F + 1.25, F + 1.85, z0, z0 + 1.2) for z0 in CABIN_WINDOWS[sg]]:
        o0, o1 = sorted((sg * 4.69, sg * 4.79))
        box("window_frame", (o0, y0 - 0.1, z0 - 0.1), (o1, y0, z1 + 0.1), dark)
        box("window_frame", (o0, y1, z0 - 0.1), (o1, y1 + 0.1, z1 + 0.1), dark)
        box("window_frame", (o0, y0, z0 - 0.1), (o1, y1, z0), dark)
        box("window_frame", (o0, y0, z1), (o1, y1, z1 + 0.1), dark)
box("stage_fx_glass", (4.67, 1.1, -19.0), (4.69, 1.8, -15.2), glass)

# --- Frames round her, plating between them ------------------------------------------------------------------------------------
RINGS = [-30.2, -25.6, -20.0, -15.6, -11.0, -6.6, -2.4]
for z in RINGS + [22.4, 26.2]:
    kit.frame_ring(BODY, z, 0.2, 0.045, dark)
for z in (5.2, 8.8, 14.2, 17.8):
    kit.frame_ring(BAYS, z, 0.24, 0.05, dark)
spans = list(zip(RINGS, RINGS[1:] + [1.2]))
for sg in (-1.0, 1.0):
    for i, (z0, z1) in enumerate(spans):
        a, c = z0 + 0.25, z1 - 0.25
        mess_window = sg > 0 and c > -19.2 and a < -15.0
        if not mess_window:
            kit.side_plate(sg * 4.7, -0.2, 1.85, a, c, patch if (i + (sg > 0)) % 4 == 1 else primary)
        kit.side_plate(sg * 4.7, 2.35, 3.75, a, c, bare if (i == 3 and sg < 0) else primary, 0.012)
        kit.top_plate(6.25, sg * 0.25 if sg > 0 else -2.9, 2.9 if sg > 0 else -0.25, a, c, patch if (i == 4 and sg > 0) else primary)
    # The crew's colour along her: a belt down the body and the bay.
    kit.side_plate(sg * 4.7, 1.95, 2.2, -30.4, 1.3, accent, 0.03, name="belt")
    kit.side_plate(sg * 5.9, 1.95, 2.2, 3.0, 20.0, accent, 0.03, name="belt")
    kit.side_plate(sg * 4.7, 1.95, 2.2, 21.7, 27.4, accent, 0.03, name="belt")
    # The bay's sides: a panel between each pair of frames, a dark band over them, her name.
    for z0, z1 in ((3.1, 5.0), (5.4, 8.6), (9.0, 14.0), (14.4, 17.6), (18.0, 19.9)):
        kit.side_plate(sg * 5.9, -0.4, 1.8, z0, z1, primary)
        kit.side_plate(sg * 5.9, 2.35, 4.3, z0, z1, patch if (sg < 0 and z0 == 14.4) else primary)
    kit.side_plate(sg * 5.9, -0.6, -0.4, 3.0, 20.0, secondary, 0.03, name="strake")
    s.text("name", "CORWIN'S LANTERN", (sg * 5.94, 2.75, 11.5), -90.0 if sg < 0 else 90.0, 0.62, hm["lettering"], depth=0.004)
    s.text("registry", "CSV  SB-2207", (sg * 4.74, 2.5, -22.6), -90.0 if sg < 0 else 90.0, 0.24, hm["lettering"], depth=0.004)
    # Aft, plating round the engine room and the drive's housing.
    kit.side_plate(sg * 4.7, -0.2, 1.85, 22.6, 26.0, secondary)
    kit.side_plate(sg * 4.7, 2.35, 4.2, 22.6, 26.0, primary, 0.012)
for z0, z1 in ((3.2, 8.6), (9.0, 14.0), (14.4, 19.8), (21.8, 27.2)):
    kit.top_plate(6.25, -2.9, -0.3, z0, z1, primary)
    kit.top_plate(6.25, 0.3, 2.9, z0, z1, bare if z0 == 9.0 else primary)
# The chin: a dark band under the flight deck's windows, a bumper across its foot.
box("chin_band", (-3.2, 2.42, -33.9), (3.2, 2.6, -33.4), secondary, bevel=0.03)
for sg in (-1.0, 1.0):
    box("bumper", (sg * 1.75 if sg > 0 else -3.4, -0.75, -31.2), (3.4 if sg > 0 else -1.75, -0.45, -30.85), dark, bevel=0.03)
s.cyl("headlight_rim", (0.0, 2.75, -33.75), 0.22, 0.12, "z", dark, segments=16)
s.cyl("fx_headlight", (0.0, 2.75, -33.83), 0.16, 0.04, "z", hm["white"], segments=16)

# =========================================================================================================================
# Underneath: the ramp's opening, its control post, the bay's floor doors, the lift jets
# =========================================================================================================================
def hazard_ring(x0, x1, z0, z1, y=-0.985, w=0.3):
    for (a0, a1, b0, b1, along_x) in ((x0 - w, x1 + w, z0 - w, z0, True), (x0 - w, x1 + w, z1, z1 + w, True),
                                      (x0 - w, x0, z0, z1, False), (x1, x1 + w, z0, z1, False)):
        n = max(1, int(round(((a1 - a0) if along_x else (b1 - b0)) / 0.6)))
        for i in range(n):
            t0, t1 = i / n, (i + 1) / n
            if along_x:
                lo, hi = (a0 + (a1 - a0) * t0, y, b0), (a0 + (a1 - a0) * t1, y + 0.035, b1)
            else:
                lo, hi = (a0, y, b0 + (b1 - b0) * t0), (a1, y + 0.035, b0 + (b1 - b0) * t1)
            box("hazard", lo, hi, hm["hazard_y"] if i % 2 == 0 else hm["hazard_k"])


hazard_ring(-1.62, 1.62, -30.0, -23.95)
kit.hazard_border(hm, y=-0.985)
kit.belly_control(2.6, -28.6, "-z", hm)
box("ramp_lamp_hood", (-0.9, -1.05, -23.85), (0.9, -0.9, -23.6), dark)
box("fx_ramp_lamp", (-0.7, -1.08, -23.82), (0.7, -1.05, -23.63), hm["amber"])
kit.lift_jets([(-3.3, -27.2), (3.3, -27.2), (-3.0, 25.6), (3.0, 25.6)], hm)

# =========================================================================================================================
# The wing across her back, four engine pods under it
# =========================================================================================================================
WING_Y = 6.25
ROOT = (-16.0, -3.6)          # the leading and trailing edges at her side
TIP = (-9.2, -5.2)            # and at the tip
SPAN = 22.0
for sg in (-1.0, 1.0):
    xr, xt = sg * 3.0, sg * SPAN
    droop = -0.7
    bottom = [(xr, WING_Y, ROOT[0]), (xt, WING_Y + 0.55 + droop, TIP[0]), (xt, WING_Y + 0.55 + droop, TIP[1]), (xr, WING_Y, ROOT[1])]
    top = [(xr, WING_Y + 1.25, ROOT[0] + 0.6), (xt, WING_Y + 0.95 + droop, TIP[0] + 0.3), (xt, WING_Y + 0.95 + droop, TIP[1] - 0.1),
           (xr, WING_Y + 0.9, ROOT[1] - 0.2)]
    kit.slab("wing", bottom, top, primary, bevel=0.03)
    # The leading edge in the dark paint, the crew's colour at the tip, a lamp on it: red to port, green to starboard.
    kit.slab("wing_edge", [(xr, WING_Y - 0.02, ROOT[0] - 0.02), (xt, WING_Y + 0.53 + droop, TIP[0] - 0.02), (xt, WING_Y + 0.53 + droop, TIP[0] + 0.5),
                       (xr, WING_Y - 0.02, ROOT[0] + 0.6)],
         [(xr, WING_Y + 1.27, ROOT[0] + 0.58), (xt, WING_Y + 0.97 + droop, TIP[0] + 0.28), (xt, WING_Y + 0.97 + droop, TIP[0] + 0.5),
          (xr, WING_Y + 1.27, ROOT[0] + 0.62)], secondary)
    tx0, tx1 = sorted((sg * (SPAN - 1.6), sg * (SPAN + 0.02)))
    box("wing_tip", (tx0, WING_Y + 0.5 + droop, TIP[0] - 0.05), (tx1, WING_Y + 1.0 + droop, TIP[1] + 0.05), accent, bevel=0.02)
    box("fx_nav_port" if sg < 0 else "fx_nav_starboard", (sg * (SPAN + 0.02) - 0.1, WING_Y + 0.65 + droop, TIP[0] + 0.2),
        (sg * (SPAN + 0.02) + 0.1, WING_Y + 0.85 + droop, TIP[0] + 0.45), hm["red"] if sg < 0 else hm["green"])
    # Patches across the top, where the panels were replaced.
    box("wing_patch", (sg * 9.0 - 1.2, WING_Y + 1.12 + droop * 0.3, -12.4), (sg * 9.0 + 1.2, WING_Y + 1.16 + droop * 0.3, -9.6), patch)
    # The pods: slung under the wing on pylons, a bell aft; the outer ones a little further back.
    for k, (px, pz) in enumerate(((7.5, -14.8), (14.0, -13.2))):
        x = sg * px
        y = WING_Y - 1.6 + droop * px / SPAN
        length = 7.4
        pod = kit.shell("pod", [(pz, R(0.55, -0.55, 0.55, 0.3, 0.3)), (pz + 0.9, R(1.05, -1.05, 1.05, 0.55, 0.55)),
                                (pz + length - 1.2, R(1.05, -1.05, 1.05, 0.55, 0.55)), (pz + length, R(0.85, -0.85, 0.85, 0.45, 0.45))],
                        primary, thickness=0.04)
        pod.data.transform(s.G2B @ s.Matrix.Translation((x, y, 0.0)) @ s.G2B.inverted())
        kit.smooth(pod)
        kit.slab("pylon", [(x - 0.12, y + 0.9, pz + 1.4), (x - 0.12, y + 0.9, pz + 5.8), (x - 0.12, WING_Y + 0.2 + droop * px / SPAN, pz + 5.2),
                       (x - 0.12, WING_Y + 0.2 + droop * px / SPAN, pz + 2.4)],
             [(x + 0.12, y + 0.9, pz + 1.4), (x + 0.12, y + 0.9, pz + 5.8), (x + 0.12, WING_Y + 0.2 + droop * px / SPAN, pz + 5.2),
              (x + 0.12, WING_Y + 0.2 + droop * px / SPAN, pz + 2.4)], secondary)
        cyl("pod_intake", (x, y, pz + 0.05), 0.5, 0.12, "z", dark, segments=20)
        cyl("pod_band", (x, y, pz + 2.2), 1.09, 0.3, "z", accent if k == 0 else secondary, segments=24)
        cyl("pod_band", (x, y, pz + length - 1.6), 1.08, 0.22, "z", dark, segments=24)
        glow = "fx_engine_glow_%d" % (1 + k * 2 + (sg > 0))
        s.bell("pod_bell", (x, y, pz + length), 1.3, 0.62, 0.82, hm["nozzle"], dark, glow, hm["engine_glow"], segments=24)
        cyl("drive2_pod_ring", (x, y, pz + length - 0.7), 1.1, 0.35, "z", dark, segments=24)
        cyl("drive4_burner_bell", (x, y, pz + length + 1.55), 0.8, 0.6, "z", hm["nozzle"], segments=24, cap=False, radius2=1.0, wall=0.04)
        box("scorch", (x - 1.07, y - 0.2, pz + length - 1.5), (x + 1.07, y + 1.07, pz + length - 0.3), hm["scorch"])
# The wing's root fairing along her roof.
kit.slab("wing_root", [(-3.1, WING_Y - 0.02, ROOT[0] - 0.8), (3.1, WING_Y - 0.02, ROOT[0] - 0.8), (3.1, WING_Y - 0.02, ROOT[1] + 1.0),
                   (-3.1, WING_Y - 0.02, ROOT[1] + 1.0)],
     [(-2.6, WING_Y + 1.0, ROOT[0] + 0.4), (2.6, WING_Y + 1.0, ROOT[0] + 0.4), (2.6, WING_Y + 0.85, ROOT[1]), (-2.6, WING_Y + 0.85, ROOT[1])],
     secondary, bevel=0.05)

# =========================================================================================================================
# Aft: the fin and tailplane, the main drive under them
# =========================================================================================================================
FIN = [(6.25, 19.6), (6.25, 27.6), (13.2, 28.6), (13.2, 25.2)]
kit.slab("fin", [(-0.32, y, z) for y, z in FIN], [(0.32, y, z) for y, z in FIN], primary, bevel=0.03)
kit.slab("fin_edge", [(-0.34, 6.25, 19.3), (-0.34, 6.25, 20.2), (-0.34, 13.2, 25.6), (-0.34, 13.2, 25.0)],
     [(0.34, 6.25, 19.3), (0.34, 6.25, 20.2), (0.34, 13.2, 25.6), (0.34, 13.2, 25.0)], secondary)
for sg in (-1.0, 1.0):
    a, c = sorted((sg * 0.33, sg * 0.35))
    s.plate("fin_band", [(a if sg < 0 else c, 10.6, 24.0), (a if sg < 0 else c, 10.6, 28.25), (a if sg < 0 else c, 11.2, 28.45),
                         (a if sg < 0 else c, 11.2, 24.4)], 0.01, accent)
    xr, xt = sg * 0.3, sg * 7.6
    kit.slab("tailplane", [(xr, 13.0, 24.9), (xt, 13.05, 26.9), (xt, 13.05, 28.6), (xr, 13.0, 28.6)],
         [(xr, 13.55, 25.1), (xt, 13.35, 27.0), (xt, 13.35, 28.5), (xr, 13.55, 28.5)], primary, bevel=0.02)
    box("tail_tip", (sg * 7.62 - 0.08, 13.0, 26.9), (sg * 7.62 + 0.08, 13.4, 28.6), accent)
box("fx_nav_tail", (-0.12, 13.6, 28.4), (0.12, 13.85, 28.65), hm["white"])
s.box("thrust_plate", (-3.6, 0.0, STERN - 0.1), (3.6, 4.2, STERN + 0.12), dark, bevel=0.05)
for i, x in enumerate((-1.9, 1.9)):
    cyl("bell_throat", (x, 2.0, STERN + 0.2), 0.95, 0.3, "z", dark, segments=24)
    s.bell("bell", (x, 2.0, STERN + 0.3), 1.8, 0.9, 1.3, hm["nozzle"], dark, "fx_engine_glow_%d" % (5 + i), hm["engine_glow"], segments=26)
for sg in (-1.0, 1.0):
    box("scorch", (sg * 4.7 - (0.02 if sg < 0 else 0.0), 0.0, 25.8), (sg * 4.7 + (0.0 if sg < 0 else 0.02), 4.0, 27.5), hm["scorch"])

# --- The gear's fairings low along the bay's sides (her main legs fold into them), a spine from the wing to the fin ----------------
for sg in (-1.0, 1.0):
    spon = kit.shell("sponson", [(2.6, R(0.35, -0.6, 0.6, 0.2, 0.2)), (4.2, R(0.75, -0.9, 1.5, 0.5, 0.3)), (19.4, R(0.75, -0.9, 1.5, 0.5, 0.3)),
                                 (21.6, R(0.3, -0.5, 0.5, 0.15, 0.15))], secondary, thickness=0.04)
    spon.data.transform(s.G2B @ s.Matrix.Translation((sg * 6.4, 0.0, 0.0)) @ s.G2B.inverted())
    kit.smooth(spon)
    for z0, z1 in ((5.0, 9.0), (10.2, 13.6), (16.6, 18.8)):
        kit.side_plate(sg * 7.15, -0.4, 1.0, z0, z1, patch if (z0 == 10.2) == (sg > 0) else primary, 0.015)
kit.slab("spine", [(-1.3, 6.24, -3.0), (1.3, 6.24, -3.0), (1.3, 6.24, 20.0), (-1.3, 6.24, 20.0)],
     [(-0.8, 6.9, -2.2), (0.8, 6.9, -2.2), (0.8, 6.9, 19.6), (-0.8, 6.9, 19.6)], secondary, bevel=0.04)
for z in (1.0, 5.0, 9.0, 13.0, 17.0):
    box("spine_clamp", (-1.05, 6.6, z - 0.08), (1.05, 6.98, z + 0.08), dark)

# --- On her back: a mast and a dish; the sensors' fit growing on the wing's root ---------------------------------------------
box("mast", (-0.08, 6.25, -24.08), (0.08, 8.0, -23.92), dark)
box("fx_mast_light", (-0.1, 8.0, -24.1), (0.1, 8.15, -23.9), hm["red"])
box("sensors1_dish_mount", (-0.2, 7.2, -6.0), (0.2, 7.8, -5.6), dark)
cyl("sensors1_dish", (0.0, 8.2, -5.8), 1.1, 0.16, "y", primary, segments=24, radius2=0.85)
cyl("sensors1_dish_horn", (0.0, 8.5, -5.8), 0.05, 0.6, "y", dark, segments=8)
for sg in (-1.0, 1.0):
    s.plate("sensors3_fin", [(sg * 2.0, 6.25, 6.0), (sg * 2.0, 7.6, 7.2), (sg * 2.0, 7.6, 8.4), (sg * 2.0, 6.25, 9.2)], 0.08, secondary)

glb, blend = s.args()[0], s.args()[1]
tris = s.finish(glb, blend)
print("HULL TRIANGLES", tris)
