"""The facilities' furniture"""

import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from mathutils import Vector, noise  # noqa: E402

from clutter import clutter, stored  # noqa: E402
from parts import *  # noqa: E402,F403
from proplib import Prop, export  # noqa: E402

# The way in, and offices
def reception():
    p = Prop("reception", 3)
    w, back = 2.4, 0.9
    c = -back + 0.85
    # The counter
    p.box("DarkPlastic", (-w / 2 + 0.05, 0, -back + 0.04), (w / 2 - 0.05, 0.1, -back + 0.1), 0.004)
    p.box("Wood", (-w / 2, 0.1, -back), (w / 2, 1.0, -back + 0.05), 0.006)
    for i in range(24):
        x = -w / 2 + 0.06 + (w - 0.12) * i / 23
        p.box("Wood", (x - 0.022, 0.12, -back - 0.016), (x + 0.022, 0.97, -back + 0.004), 0.004, tint=(0.8, 0.78, 0.76) if i % 2 else WHITE)
    p.box("Screen", (-w / 2 + 0.03, 0.985, -back - 0.012), (w / 2 - 0.03, 0.997, -back + 0.01), 0)
    for x0 in (-w / 2, w / 2 - 0.05):
        p.box("Wood", (x0, 0.0, -back + 0.05), (x0 + 0.05, 1.0, c), 0.006)
    p.prism("Plastic", [(-w / 2 - 0.03, -back - 0.05), (w / 2 + 0.03, -back - 0.05), (w / 2 + 0.03, c), (w / 2 - 0.16, c), (w / 2 - 0.16, -back + 0.28),
                        (-w / 2 + 0.16, -back + 0.28), (-w / 2 + 0.16, c), (-w / 2 - 0.03, c)], "y", 1.0, 1.045, 0.008, 2)
    p.box("Wood", (-w / 2 + 0.05, 0.71, -back + 0.06), (w / 2 - 0.05, 0.745, c), 0.005)
    # Under the worktop, drawers facing whoever sits there
    p.box("Steel", (-0.97, 0.05, -back + 0.12), (-0.51, 0.712, c - 0.06), 0.004)
    with p.at((-0.74, 0, c - 0.06), yaw=180):
        for i in range(3):
            drawer_front(p, (-0.21, 0.08 + i * 0.205), (0.21, 0.275 + i * 0.205), 0.0, label=False)
    monitor(p, (0.35, 0.745, -back + 0.36), 0.5, 0.3, facing=1, page="scr_login")
    keyboard(p, (0.35, 0.745, -back + 0.66), facing=1)
    mouse(p, (0.06, 0.745, -back + 0.66))
    # A telephone, a bell on the counter
    with p.at((0.92, 0.745, -back + 0.6), yaw=190):
        p.prism("DarkPlastic", [(-0.1, 0.0), (-0.1, 0.02), (0.09, 0.06), (0.09, 0.0)], "x", -0.09, 0.09, 0.006)
        p.tube("DarkPlastic", [(-0.055, 0.038, -0.08), (-0.055, 0.066, -0.06), (-0.055, 0.09, 0.06), (-0.055, 0.074, 0.085)], 0.018, 8, bend=0.02)
        for r in range(4):
            for k in range(3):
                z = -0.06 + r * 0.032
                p.box("Plastic", (0.005 + k * 0.026, 0.03 + r * 0.0067, z), (0.023 + k * 0.026, 0.037 + r * 0.0067, z + 0.02), 0.001, tint=GREY)
    p.lathe("Steel", [(0.0, 0.0), (0.045, 0.0), (0.045, 0.008), (0.04, 0.012), (0.034, 0.03), (0.02, 0.042), (0.006, 0.045), (0.005, 0.055), (0.0, 0.055)], (-0.75, 1.045, -back + 0.1), seg=18)
    chair(p, (0.35, 0, c + 0.42), -1)
    return [p]

def seat():
    p = Prop("seat", 4)
    w, back = 1.6, 0.275
    for i in range(3):
        x = -w / 2 + w * (i + 0.5) / 3
        p.cushion("Fabric", (x, 0.445, -0.04), (w / 3 - 0.012, 0.11, 0.47), k=6, cuts=5, sag=0.012, wrinkle=0.004, seed=i)
        p.cushion("Fabric", (x, 0.71, back - 0.1), (w / 3 - 0.012, 0.42, 0.095), k=6, cuts=5, wrinkle=0.004, pitch=8, seed=i + 5)
    p.box("DarkSteel", (-w / 2 + 0.04, 0.36, -0.2), (w / 2 - 0.04, 0.39, 0.16), 0.005)
    p.tube("DarkSteel", [(-w / 2 + 0.14, 0.72, 0.222), (w / 2 - 0.14, 0.72, 0.222)], 0.013, 8)
    for x in (-w / 2 + 0.14, w / 2 - 0.14):
        p.tube("DarkSteel", [(x, 0.012, -back + 0.03), (x, 0.37, -0.12), (x, 0.37, 0.14), (x, 0.85, back - 0.03)], 0.016, 8, bend=0.05)
        p.tube("DarkSteel", [(x, 0.37, 0.05), (x, 0.012, back - 0.04)], 0.016, 8)
        for z in (-back + 0.03, back - 0.04):
            p.cyl("DarkPlastic", (x, 0.007, z), 0.024, 0.014, seg=10)
    for s in (-1, 1):
        x = s * (w / 2 - 0.02)
        p.tube("DarkSteel", [(x, 0.375, 0.12), (x, 0.64, 0.12), (x, 0.64, -0.19), (x, 0.375, -0.19)], 0.013, 8, bend=0.05)
        p.box("Wood", (x - 0.025, 0.645, -0.2), (x + 0.025, 0.665, 0.13), 0.006)
    return [p]

def plant_pot():
    p = Prop("plant_pot", 5)
    p.lathe("Porcelain", [(0.0, 0.0), (0.17, 0.0), (0.18, 0.012), (0.235, 0.37), (0.255, 0.375), (0.26, 0.385), (0.26, 0.43), (0.252, 0.44),
                          (0.232, 0.44), (0.226, 0.43), (0.222, 0.38), (0.0, 0.378)], seg=28, tint=(0.5, 0.51, 0.52))

    def soil(u, v):
        a, r = u * 2 * math.pi, (1 - v) * 0.224
        x, z = r * math.cos(a), r * math.sin(a)
        return (x, 0.385 + 0.02 * noise.noise(Vector((x * 14, z * 14, 2))) + 0.015 * v, z)
    p.sheet("Cardboard", 16, 5, soil, tint=(0.22, 0.16, 0.12))
    return [p]

def noticeboard():
    p = Prop("noticeboard", 6)
    b = 0.03
    p.box("Cardboard", (-0.69, 1.08, b - 0.022), (0.69, 1.94, b - 0.006), 0)
    for lo, hi in (((-0.72, 1.05), (0.72, 1.085)), ((-0.72, 1.935), (0.72, 1.97)), ((-0.72, 1.05), (-0.685, 1.97)), ((0.685, 1.05), (0.72, 1.97))):
        p.box("Steel", (lo[0], lo[1], b - 0.032), (hi[0], hi[1], b), 0.004)
    out = [p]
    # What is pinned to one, each about its middle
    for i, (name, page, w, h) in enumerate((("pin_page", "page_log", 0.21, 0.297), ("pin_safety", "page_safety", 0.21, 0.297), ("pin_plan", "page_plan", 0.42, 0.297), ("pin_note", "note_a", 0.1, 0.1))):
        q = Prop(name, 400 + i)

        def leaf(u, v, w=w, h=h):
            # Its foot a little off the board
            return ((0.5 - u) * w, (0.5 - v) * h, -0.0012 - 0.011 * v * v * (0.55 + 0.45 * math.cos(u * 5.0 + w * 9)))
        q.sheet("Print", 4, 5, leaf, page=page)
        for x in ((-w / 2 + 0.016, w / 2 - 0.016) if w > 0.3 else (0.0,)):
            q.lathe("Plastic", [(0.0, -0.015), (0.0065, -0.013), (0.0045, -0.004), (0.0075, 0.0)], (x, h / 2 - 0.013, -0.001), "z", 8)
        out.append(q)
    return out
    return [p]

def desk_frame(p, w, top, front, back):
    p.box("Wood", (-w / 2, top, front), (w / 2, top + 0.028, back), 0.005, 2)
    p.box("DarkPlastic", (-w / 2 + 0.003, top - 0.003, front + 0.003), (w / 2 - 0.003, top + 0.001, back - 0.003), 0)
    for s in (-1, 1):
        x = s * (w / 2 - 0.07)
        p.box("DarkSteel", (x - 0.035, 0.0, front + 0.04), (x + 0.035, 0.028, back - 0.03), 0.008)
        p.box("DarkSteel", (x - 0.03, 0.02, back - 0.26), (x + 0.03, top - 0.03, back - 0.18), 0.008)
        p.box("DarkSteel", (x - 0.025, top - 0.045, front + 0.08), (x + 0.025, top, back - 0.04), 0.006)
    p.box("DarkSteel", (-w / 2 + 0.08, top - 0.06, back - 0.24), (w / 2 - 0.08, top - 0.012, back - 0.2), 0.004)
    p.box("Plastic", (-w / 2 + 0.095, 0.34, back - 0.182), (w / 2 - 0.095, top - 0.045, back - 0.167), 0.003, tint=GREY)

def pedestal(p, x0, x1, z0, z1, high=0.6, drawers=3):
    paint = (0.9, 0.92, 0.95)
    p.box("Enamel", (x0, 0.045, z0), (x1, high, z1), 0.006, tint=paint)
    each = (high - 0.06) / drawers
    for i in range(drawers):
        drawer_front(p, (x0 + 0.006, 0.052 + i * each), (x1 - 0.006, 0.046 + (i + 1) * each), z0, "Enamel", paint, label=False)
    for x in (x0 + 0.04, x1 - 0.04):
        for z in (z0 + 0.04, z1 - 0.04):
            p.cyl("DarkPlastic", (x, 0.024, z), 0.022, 0.02, axis="x", seg=8)

def desk():
    out = []
    for n, name in enumerate(("desk_a", "desk_b", "desk_c")):
        p = Prop(name, 10 + n)
        w, back, top = 1.5, 0.65, 0.72
        front = back - 0.75
        desk_frame(p, w, top, front, back)
        pedestal(p, 0.26, 0.64, front + 0.1, back - 0.17)
        chair(p, ((-0.1, 0.14, -0.2)[n], 0, -back + 0.31), 1)
        out.append(p)
    return out

def cabinet():
    w, back, h = 0.9, 0.3, 1.9
    paint = (0.82, 0.86, 0.9)
    # Two filing cabinets side by side, four drawers each
    a = Prop("cabinet_a", 20)
    for x0 in (-w / 2 + 0.003, 0.003):
        x1 = x0 + w / 2 - 0.006
        a.box("DarkPlastic", (x0 + 0.02, 0, -back + 0.05), (x1 - 0.02, 0.06, back - 0.02), 0)
        a.box("Enamel", (x0, 0.05, -back + 0.02), (x1, 1.36, back), 0.006, tint=paint)
        for i in range(4):
            drawer_front(a, (x0 + 0.012, 0.075 + i * 0.318), (x1 - 0.012, 0.385 + i * 0.318), -back + 0.02, "Enamel", paint)
        a.cyl("Steel", (x1 - 0.05, 1.325, -back + 0.003), 0.009, 0.012, axis="z", seg=10)
    for i, t in enumerate((GREEN, BLUE, DARK, RED)):
        binder(a, (-0.36 + i * 0.079, 1.36, -0.12), t, page=("binder_a", "binder_b", "binder_c", "binder_d")[i])
    carton(a, (0.06, 1.361, -0.18), (0.4, 1.6, 0.22))
    # A steel cupboard with two doors, louvred, a long handle on each
    b = Prop("cabinet_b", 21)
    b.box("DarkPlastic", (-w / 2 + 0.03, 0, -back + 0.05), (w / 2 - 0.03, 0.07, back - 0.02), 0)
    b.box("Enamel", (-w / 2, 0.06, -back + 0.02), (w / 2, h, back), 0.007, tint=paint)
    for s in (-1, 1):
        x0, x1 = (-w / 2 + 0.01, -0.003) if s < 0 else (0.003, w / 2 - 0.01)
        b.box("Enamel", (x0, 0.08, -back + 0.004), (x1, h - 0.02, -back + 0.021), 0.005, tint=paint)
        for i in range(5):
            for y in (0.2, h - 0.32):
                b.box("DarkSteel", (x0 + 0.1, y + i * 0.028, -back), (x1 - 0.1, y + i * 0.028 + 0.009, -back + 0.006), 0.002, pitch=20)
        b.handle("DarkSteel", (s * 0.05, 0.9, -back + 0.004), (s * 0.05, 1.12, -back + 0.004), (0, 0, -0.03), 0.007)
        for y in (0.3, 0.95, 1.6):
            b.cyl("DarkSteel", (s * (w / 2 - 0.006), y, -back + 0.004), 0.007, 0.07, seg=8)
    b.card("drawer", (0.21, 1.42, -back + 0.0045), 0.16, 0.072)
    return [a, b]

def console():
    p = Prop("console", 22)
    w, back = 1.8, 0.7
    front = back - 0.85
    # Its plinth set back, its body, a sloping desk with a padded edge
    p.box("DarkPlastic", (-w / 2 + 0.06, 0, front + 0.2), (w / 2 - 0.06, 0.1, back - 0.02), 0.004)
    p.prism("DarkPlastic", [(front + 0.22, 0.09), (front + 0.2, 0.64), (front + 0.02, 0.69), (front, 0.73), (front + 0.56, 0.845), (back - 0.2, 0.86),
                            (back - 0.12, 1.15), (back, 1.15), (back, 0.09)], "x", -w / 2, w / 2, 0.01, 2)
    for x0 in (-w / 2, w / 2 - 0.016):
        p.prism("Steel", [(front + 0.19, 0.0), (front + 0.16, 0.66), (front - 0.01, 0.71), (front - 0.012, 0.755), (front + 0.56, 0.872), (back - 0.215, 0.885),
                          (back - 0.135, 1.17), (back, 1.17), (back, 0.0)], "x", x0 + (0.0 if x0 > 0 else -0.0) + math.copysign(0.006, x0), x0 + 0.016 + math.copysign(0.006, x0), 0.004, tint=GREY)
    with p.at((0, 0.735, front + 0.01), pitch=-math.degrees(math.atan2(0.115, 0.56))):
        p.box("Plastic", (-w / 2 + 0.03, 0.0, 0.07), (w / 2 - 0.03, 0.012, 0.55), 0.004, tint=GREY)
        p.cushion("DarkPlastic", (0, 0.006, 0.03), (w - 0.06, 0.035, 0.075), k=4, cuts=3)
        keyboard(p, (0, 0.012, 0.17))
        mouse(p, (0.32, 0.012, 0.17))
        # Banks of keys either side, a row of knobs over them
        for s in (-1, 1):
            p.box("DarkPlastic", (s * 0.63 - 0.2, 0.011, 0.1), (s * 0.63 + 0.2, 0.018, 0.5), 0.003)
            for r in range(5):
                for k in range(6):
                    x, z = s * 0.63 - 0.155 + k * 0.062, 0.14 + r * 0.05
                    roll = p.rng.random()
                    if r == 4:
                        p.cyl("DarkSteel", (x, 0.032, z + 0.04), 0.015, 0.028, seg=10, bevel=0.003)
                        p.box("Plastic", (x - 0.0015, 0.045, z + 0.028), (x + 0.0015, 0.047, z + 0.04), 0)
                    elif roll < 0.18:
                        p.box("Screen", (x - 0.02, 0.016, z - 0.016), (x + 0.02, 0.028, z + 0.016), 0.003)
                    else:
                        p.box("Plastic", (x - 0.02, 0.016, z - 0.016), (x + 0.02, 0.028, z + 0.016), 0.003, tint=[GREY, GREY, DARK, RED, YELLOW, GREEN][int(roll * 5.9)])
    with p.at((0, 0.865, back - 0.2), pitch=math.degrees(math.atan2(0.08, 0.29))):
        for i in range(3):
            x = -0.56 + i * 0.56
            p.box("DarkPlastic", (x - 0.262, 0.005, -0.03), (x + 0.262, 0.285, -0.001), 0.006)
            p.card(("scr_chart", "scr_status", "scr_log")[i], (x, 0.145, -0.0295), 0.48, 0.262)
    chair(p, (0, 0, -back + 0.29), 1)
    return [p]

def wallscreen():
    p = Prop("wallscreen", 23)
    w, b = 2.2, 0.04
    p.box("DarkSteel", (-0.4, 1.35, b - 0.03), (0.4, 1.95, b), 0.003)
    p.box("DarkPlastic", (-w / 2, 1.03, b - 0.07), (w / 2, 2.27, b - 0.022), 0.008, 2)
    p.card("scr_wall", (0, 1.654, b - 0.0695), w - 0.044, 1.188)
    return [p]

# Laboratories
def lab_base(p, w, back, top):
    p.box("DarkPlastic", (-w / 2 + 0.04, 0, -back + 0.1), (w / 2 - 0.04, 0.09, back - 0.02), 0)
    p.box("Plastic", (-w / 2 + 0.02, 0.085, -back + 0.06), (w / 2 - 0.02, top - 0.035, back), 0.005)
    front = (0.8, 0.88, 0.95)
    for i in range(4):
        x0 = -w / 2 + 0.03 + i * (w - 0.06) / 4
        x1 = x0 + (w - 0.06) / 4 - 0.008
        if i % 2 == 0:
            for k in range(4):
                drawer_front(p, (x0, 0.1 + k * 0.188), (x1, 0.28 + k * 0.188), -back + 0.06, "Plastic", front, label=False)
        else:
            p.box("Plastic", (x0, 0.1, -back + 0.046), (x1, top - 0.052, -back + 0.06), 0.004, tint=front)
            p.handle("Steel", (x1 - 0.05, 0.5, -back + 0.046), (x1 - 0.05, 0.66, -back + 0.046), (0, 0, -0.026), 0.0055)
    # A dark resin top, an upstand at its back
    p.box("DarkPlastic", (-w / 2, top - 0.035, -back), (w / 2, top, back), 0.006, 2)
    p.box("DarkPlastic", (-w / 2, top - 0.004, back - 0.02), (w / 2, top + 0.09, back), 0.004)

def microscope(p, at, yaw=0.0):
    with p.at(at, yaw=yaw):
        p.prism("Plastic", [(-0.09, -0.12), (0.09, -0.12), (0.1, 0.02), (0.07, 0.12), (-0.07, 0.12), (-0.1, 0.02)], "y", 0.0, 0.035, 0.008, 2)
        p.prism("Plastic", [(0.05, 0.03), (0.11, 0.03), (0.115, 0.28), (0.05, 0.36), (-0.04, 0.37), (-0.05, 0.31), (0.03, 0.28), (0.06, 0.2)], "x", -0.03, 0.03, 0.01, 2)
        p.box("DarkPlastic", (-0.075, 0.13, -0.1), (0.075, 0.145, 0.06), 0.003)
        p.box("Glazing", (-0.035, 0.145, -0.045), (0.035, 0.1475, -0.01), 0)
        p.lathe("DarkSteel", [(0.0, -0.035), (0.028, -0.03), (0.035, 0.0), (0.03, 0.02), (0.0, 0.02)], (0, 0.3, -0.025), seg=14)
        for k in range(3):
            p.lathe("Steel", [(0.0, -0.06), (0.006, -0.06), (0.011, -0.04), (0.012, 0.0), (0.0, 0.0)], ((k - 1) * 0.018, 0.282, -0.025), seg=10, roll=(k - 1) * 18)
        for s in (-1, 1):
            p.lathe("DarkPlastic", [(0.0, 0.0), (0.014, 0.0), (0.014, 0.1), (0.018, 0.105), (0.018, 0.13), (0.012, 0.135), (0.0, 0.132)], (s * 0.03, 0.34, -0.02), seg=12, pitch=-38)
            p.cyl("DarkPlastic", (s * 0.045, 0.09, 0.075), 0.026, 0.024, axis="x", seg=16, bevel=0.003)

def lab_bench():
    w, back, top = 2.2, 0.4, 0.9
    a = Prop("lab_bench_a", 30)
    lab_base(a, w, back, top)
    microscope(a, (-0.72, top, -0.02), 12)
    # A rack of tubes, an analyser with its screen, bottles, papers
    with a.at((-0.22, top, -0.08), yaw=-6):
        for y in (0.004, 0.06):
            a.box("Plastic", (-0.15, y, -0.04), (0.15, y + 0.006, 0.04), 0.002, tint=BLUE)
        for s in (-1, 1):
            a.box("Plastic", (s * 0.147 - 0.004, 0.0, -0.04), (s * 0.147 + 0.004, 0.066, 0.04), 0.002, tint=BLUE)
        for i in range(8):
            for z in (-0.02, 0.02):
                if a.rng.random() < 0.75:
                    a.lathe("Porcelain", [(0.0, 0.012), (0.006, 0.014), (0.0085, 0.022), (0.0085, 0.11), (0.0, 0.11)], (-0.122 + i * 0.035, 0, z), seg=8, tint=(0.8, 0.9, 0.9))
                    a.cyl("Plastic", (-0.122 + i * 0.035, 0.117, z), 0.0095, 0.016, seg=8, tint=[RED, BLUE, YELLOW][a.rng.randrange(3)])
    a.box("Plastic", (0.16, top, 0.0), (0.62, top + 0.33, back - 0.05), 0.018, 3)
    a.box("DarkPlastic", (0.19, top + 0.04, -0.004), (0.59, top + 0.29, 0.004), 0.004)
    a.card("scr_lab", (0.315, top + 0.2, -0.0035), 0.21, 0.14)
    for k in range(6):
        x, y = 0.45 + (k % 2) * 0.06, top + 0.23 - (k // 2) * 0.05
        a.box("Plastic", (x, y, -0.012), (x + 0.045, y + 0.035, -0.003), 0.002, tint=[GREEN, GREY, RED][k % 3])
    a.box("DarkPlastic", (0.22, top + 0.05, -0.02), (0.56, top + 0.1, -0.002), 0.004)
    bottle(a, (0.76, top, 0.12), 0.048, 0.24, tint=(0.5, 0.3, 0.12), cap=BLACK)
    bottle(a, (0.88, top, 0.05), 0.04, 0.19, cap=BLUE)
    bottle(a, (0.97, top, 0.16), 0.045, 0.22, cap=RED)
    papers(a, (-0.46, top, -0.2), 2, 14)

    b = Prop("lab_bench_b", 31)
    lab_base(b, w, back, top)
    # A centrifuge, a stand with flasks, a laptop open, a box of gloves
    b.lathe("Plastic", [(0.0, 0.0), (0.19, 0.0), (0.205, 0.02), (0.205, 0.16), (0.19, 0.2), (0.17, 0.215), (0.0, 0.215)], (-0.78, top, 0.08), seg=28)
    b.lathe("DarkPlastic", [(0.0, 0.212), (0.172, 0.213), (0.16, 0.235), (0.1, 0.262), (0.0, 0.27)], (-0.78, top, 0.08), seg=28)
    b.box("DarkPlastic", (-0.845, top + 0.05, -0.134), (-0.715, top + 0.12, -0.1), 0.004)
    b.card("scr_rpm", (-0.78, top + 0.085, -0.1335), 0.11, 0.055)
    b.handle("Steel", (-0.82, top + 0.2, -0.09), (-0.74, top + 0.2, -0.09), (0, 0.02, -0.03), 0.005)
    with b.at((-0.3, top, 0.12)):
        b.box("DarkSteel", (-0.09, 0, -0.1), (0.09, 0.018, 0.06), 0.004)
        b.cyl("Steel", (0, 0.3, 0.04), 0.006, 0.58, seg=8)
        for y in (0.2, 0.42):
            b.tube("Steel", [(0, y, 0.04), (0, y, -0.05)], 0.004, 6)
            b.tube("Steel", [(-0.024, y, -0.09), (-0.022, y, -0.051), (0.022, y, -0.051), (0.024, y, -0.09)], 0.004, 6, bend=0.01)
        b.lathe("Porcelain", [(0.0, 0.0), (0.05, 0.004), (0.055, 0.02), (0.02, 0.1), (0.017, 0.16), (0.021, 0.165), (0.0, 0.165)], (0, 0.09, -0.07), seg=16, tint=(0.7, 0.85, 0.8))
        b.lathe("Porcelain", [(0.0, 0.0), (0.03, 0.004), (0.042, 0.035), (0.03, 0.065), (0.012, 0.085), (0.012, 0.15), (0.0, 0.15)], (0, 0.33, -0.07), seg=16, tint=(0.8, 0.86, 0.9))
    with b.at((0.16, top, -0.08), yaw=-8):
        b.box("DarkSteel", (-0.17, 0, -0.12), (0.17, 0.016, 0.12), 0.005)
        keyboard(b, (0, 0.006, 0.02), 0.3)
        with b.at((0, 0.016, 0.12), pitch=18):
            b.box("DarkSteel", (-0.17, 0, -0.003), (0.17, 0.23, 0.004), 0.003)
            b.card("scr_table", (0, 0.118, -0.0025), 0.32, 0.176)
    carton(b, (0.5, top, 0.06), (0.74, top + 0.11, 0.2), tape=False, tint=(0.6, 0.8, 1.0))
    b.cushion("Plastic", (0.62, top + 0.12, 0.13), (0.1, 0.05, 0.06), k=2.4, cuts=3, wrinkle=0.02, tint=(0.4, 0.55, 0.8))
    dish = [(0.0, 0.0), (0.043, 0.0), (0.045, 0.002), (0.045, 0.013), (0.0, 0.013)]
    for i in range(7):
        b.lathe("Porcelain", dish, (0.9 + 0.003 * math.sin(i * 2.1), top + i * 0.0145, 0.08 + 0.003 * math.cos(i * 3)), seg=16, tint=(0.85, 0.9, 0.85))
    for i in range(3):
        b.lathe("Porcelain", dish, (0.82 + i * 0.1, top, -0.15 - 0.03 * (i % 2)), seg=16, tint=(0.75, 0.6, 0.5))
    return [a, b]

def fume_hood():
    p = Prop("fume_hood", 33)
    w, back = 1.5, 0.425
    p.box("DarkPlastic", (-w / 2 + 0.03, 0, -back + 0.08), (w / 2 - 0.03, 0.09, back), 0)
    p.box("Plastic", (-w / 2, 0.085, -back + 0.03), (w / 2, 0.86, back), 0.006)
    for s in (-1, 1):
        x0, x1 = (-w / 2 + 0.02, -0.004) if s < 0 else (0.004, w / 2 - 0.02)
        p.box("Plastic", (x0, 0.11, -back + 0.014), (x1, 0.76, -back + 0.031), 0.004, tint=(0.8, 0.88, 0.95))
        p.handle("Steel", (s * 0.05, 0.5, -back + 0.014), (s * 0.05, 0.66, -back + 0.014), (0, 0, -0.026), 0.0055)
    for i in range(3):
        p.lathe("Plastic", [(0.0, -0.035), (0.018, -0.035), (0.024, -0.02), (0.02, 0.0), (0.0, 0.0)], (-0.5 + i * 0.1, 0.81, -back + 0.03), "z", 12, tint=[RED, BLUE, YELLOW][i])
    p.box("DarkPlastic", (-w / 2, 0.86, -back), (w / 2, 0.9, back), 0.006)
    for x0 in (-w / 2, w / 2 - 0.07):
        p.prism("Plastic", [(-back + 0.03, 0.9), (-back + 0.1, 0.96), (-back + 0.1, 2.3), (back, 2.3), (back, 0.9)], "x", x0, x0 + 0.07, 0.005)
    p.box("Plastic", (-w / 2 + 0.07, 1.95, -back + 0.1), (w / 2 - 0.07, 2.3, back), 0.005)
    p.box("Plastic", (-w / 2 + 0.07, 0.9, back - 0.03), (w / 2 - 0.07, 1.95, back), 0, tint=GREY)
    for i in range(3):
        p.box("DarkPlastic", (-w / 2 + 0.16, 1.1 + i * 0.3, back - 0.034), (w / 2 - 0.16, 1.125 + i * 0.3, back - 0.028), 0)
    p.box("Screen", (-0.45, 1.915, -back + 0.14), (0.45, 1.948, -back + 0.2), 0)
    # The sash, half down, in its frame, a grip along its foot
    z = -back + 0.112
    p.box("Glass", (-w / 2 + 0.09, 1.47, z), (w / 2 - 0.09, 1.95, z + 0.005), 0)
    p.box("Steel", (-w / 2 + 0.07, 1.43, z - 0.008), (w / 2 - 0.07, 1.475, z + 0.012), 0.005)
    p.handle("Steel", (-0.3, 1.45, z - 0.008), (0.3, 1.45, z - 0.008), (0, 0, -0.028), 0.007)
    for s in (-1, 1):
        p.box("Steel", (s * (w / 2 - 0.085) - 0.012, 0.92, z - 0.006), (s * (w / 2 - 0.085) + 0.012, 1.95, z + 0.012), 0.002)
    p.cyl("Steel", (0, 2.6, back - 0.28), 0.12, 0.6, seg=24)
    for y in (2.32, 2.75):
        p.cyl("Steel", (0, y, back - 0.28), 0.13, 0.03, seg=24, bevel=0.004)
    bottle(p, (-0.36, 0.9, 0.14), 0.05, 0.25, tint=(0.5, 0.3, 0.12), cap=BLACK)
    bottle(p, (-0.23, 0.9, 0.2), 0.04, 0.18, cap=RED)
    p.box("DarkSteel", (0.02, 0.9, 0.0), (0.22, 0.93, 0.2), 0.006)
    p.lathe("Porcelain", [(0.0, 0.0), (0.06, 0.0), (0.063, 0.004), (0.063, 0.13), (0.059, 0.13), (0.058, 0.01), (0.0, 0.01)], (0.12, 0.93, 0.1), seg=18, tint=(0.75, 0.85, 0.85))
    return [p]

# Where people live
def bed_frame(p, w, back, y):
    """Side rails and the slats between them, under a mattress at y."""
    for s in (-1, 1):
        x = s * (w / 2 - 0.02)
        p.box("DarkSteel", (x - 0.015, y - 0.05, -back + 0.03), (x + 0.015, y, back - 0.03), 0.003)
    for i in range(9):
        z = -back + 0.12 + i * (2 * back - 0.24) / 8
        p.box("DarkSteel", (-w / 2 + 0.03, y - 0.008, z - 0.025), (w / 2 - 0.03, y + 0.004, z + 0.025), 0.002)

def bed():
    out = []
    for n, name in enumerate(("bed_a", "bed_b", "bed_c")):
        p = Prop(name, 40 + n)
        w, back = 0.95, 1.025
        bed_frame(p, w, back, 0.33)
        # A tubular head and foot, rails down them
        for z, high in ((back - 0.025, 0.95), (-back + 0.025, 0.6)):
            x = w / 2 - 0.025
            p.tube("DarkSteel", [(-x, 0.015, z), (-x, high, z), (x, high, z), (x, 0.015, z)], 0.019, 10, bend=0.09)
            p.tube("DarkSteel", [(-x, 0.4, z), (x, 0.4, z)], 0.011, 8)
            for k in range(4):
                xx = -x + (k + 1) * 2 * x / 5
                p.tube("DarkSteel", [(xx, 0.4, z), (xx, high, z)], 0.008, 6)
            for s in (-1, 1):
                p.cyl("DarkPlastic", (s * x, 0.012, z), 0.026, 0.024, seg=10, bevel=0.004)
        mattress(p, w - 0.05, -back + 0.05, back - 0.05, 0.33, 0.17, n * 3.0)
        top = 0.492
        if n == 0:
            pillow(p, (0.0, top + 0.055, back - 0.29), 1.0, 2)
            blanket(p, w - 0.05, -back + 0.05, back - 0.62, top, 0.2, 0.7)
        elif n == 1:
            pillow(p, (0.07, top + 0.055, back - 0.31), 4.0, -14, 3)
            blanket(p, w - 0.05, -back + 0.06, back - 0.82, top, 0.15, 5.3, thrown=True)
        else:
            # Stripped: the blankets folded at its foot, the pillow on them
            for i, (kind, t) in enumerate((("Fabric", WHITE), ("Fabric", (0.8, 0.8, 0.8)), ("Bedding", WHITE))):
                p.cushion(kind, (0.01 * i, top + 0.03 + i * 0.052, -back + 0.36), (0.6 - 0.02 * i, 0.056, 0.42), k=9, cuts=4, wrinkle=0.006, tint=t, seed=i * 2.0)
            pillow(p, (0.0, top + 0.215, -back + 0.37), 7.0, 6)
        out.append(p)
    return out

def bunk():
    out = []
    for n, name in enumerate(("bunk_a", "bunk_b")):
        p = Prop(name, 50 + n)
        w, back = 0.95, 1.025
        for s in (-1, 1):
            for z in (-back + 0.025, back - 0.025):
                x = s * (w / 2 - 0.025)
                p.box("DarkSteel", (x - 0.022, 0.015, z - 0.022), (x + 0.022, 1.8, z + 0.022), 0.005)
                p.cyl("DarkPlastic", (x, 0.01, z), 0.03, 0.02, seg=10)
                p.box("DarkPlastic", (x - 0.023, 1.795, z - 0.023), (x + 0.023, 1.81, z + 0.023), 0.004)
        for b, y in enumerate((0.3, 1.3)):
            bed_frame(p, w, back, y)
            for z in (-back + 0.025, back - 0.025):
                for dy in (0.0, 0.2):
                    p.tube("DarkSteel", [(-w / 2 + 0.04, y + dy, z), (w / 2 - 0.04, y + dy, z)], 0.012, 8)
            mattress(p, w - 0.08, -back + 0.05, back - 0.05, y, 0.14, b * 3.0 + n)
            top = y + 0.133
            made = (b + n) % 2 == 0
            pillow(p, (0.02 * b, top + 0.045, back - 0.29), 2.0 + b + n * 4, 4 - 9 * b, size=(0.56, 0.12, 0.36))
            blanket(p, w - 0.08, -back + 0.06, back - (0.6 if made else 0.85), top, 0.12, 1.7 + b * 4 + n, thrown=not made)
        # The upper one's guard rails, and the ladder up its open side
        for s in (-1, 1):
            x, end = s * (w / 2 - 0.012), -back + (0.75 if s > 0 else 0.05)
            p.tube("DarkSteel", [(x, 1.3, back - 0.05), (x, 1.62, back - 0.05), (x, 1.62, end), (x, 1.3, end)], 0.012, 8, bend=0.06)
        x = w / 2 + 0.005
        for z in (-back + 0.2, -back + 0.58):
            p.tube("DarkSteel", [(x, 0.02, z), (x, 1.66, z)], 0.013, 8)
        for i in range(5):
            p.tube("DarkSteel", [(x, 0.3 + i * 0.28, -back + 0.2), (x, 0.3 + i * 0.28, -back + 0.58)], 0.011, 8)
        out.append(p)
    return out

def table():
    out = []
    w = 1.8
    for name in ("table",):
        p = Prop(name, 60)
        p.box("Plastic", (-w / 2, 0.725, -0.4), (w / 2, 0.755, 0.4), 0.008, 2, tint=(0.95, 0.93, 0.88))
        p.box("DarkPlastic", (-w / 2 + 0.006, 0.718, -0.394), (w / 2 - 0.006, 0.728, 0.394), 0)
        for s in (-1, 1):
            x = s * (w / 2 - 0.3)
            p.tube("DarkSteel", [(x, 0.03, -0.9), (x, 0.03, 0.9)], 0.022, 10)
            for t in (-1, 1):
                p.tube("DarkSteel", [(x, 0.03, t * 0.85), (x, 0.43, t * 0.85)], 0.02, 10)
                p.tube("DarkSteel", [(x, 0.03, t * 0.12), (x, 0.715, t * 0.3)], 0.02, 10)
                p.cyl("DarkPlastic", (x, 0.012, t * 0.9), 0.03, 0.024, seg=10, bevel=0.004)
            p.box("DarkSteel", (x - 0.02, 0.7, -0.36), (x + 0.02, 0.722, 0.36), 0.003)
        p.tube("DarkSteel", [(-w / 2 + 0.3, 0.03, 0), (w / 2 - 0.3, 0.03, 0)], 0.018, 8)
        for t in (-1, 1):
            p.box("Wood", (-w / 2 + 0.05, 0.43, t * 0.85 - 0.155), (w / 2 - 0.05, 0.465, t * 0.85 + 0.155), 0.012, 3)
        out.append(p)
    return out

def counter_base(p, w, back, doors):
    p.box("DarkPlastic", (-w / 2 + 0.02, 0, -back + 0.1), (w / 2 - 0.02, 0.095, back), 0)
    p.box("Plastic", (-w / 2, 0.09, -back + 0.05), (w / 2, 0.66, back), 0.003)
    p.box("Plastic", (-w / 2, 0.655, -back + 0.05), (w / 2, 0.865, -back + 0.08), 0)
    for x0 in (-w / 2, w / 2 - 0.02):
        p.box("Plastic", (x0, 0.655, -back + 0.05), (x0 + 0.02, 0.865, back), 0)
    each = w / doors
    for i in range(doors):
        x0, x1 = -w / 2 + i * each + 0.004, -w / 2 + (i + 1) * each - 0.004
        p.box("Plastic", (x0, 0.1, -back + 0.032), (x1, 0.69, -back + 0.05), 0.004, tint=DOOR)
        p.box("Plastic", (x0, 0.7, -back + 0.032), (x1, 0.855, -back + 0.05), 0.004, tint=DOOR)
        x = x1 - 0.045 if i % 2 == 0 else x0 + 0.045
        p.handle("Steel", (x, 0.5, -back + 0.032), (x, 0.64, -back + 0.032), (0, 0, -0.026), 0.0055)
        mid = (x0 + x1) / 2
        p.handle("Steel", (mid - 0.07, 0.78, -back + 0.032), (mid + 0.07, 0.78, -back + 0.032), (0, 0, -0.026), 0.0055)

def counter():
    w, back, y = 2.2, 0.325, 0.905
    stone = (0.35, 0.36, 0.37)
    a = Prop("counter_a", 70)
    counter_base(a, w, back, 4)
    top_with_hole(a, w, back, 0.865, y, (-0.36, -0.17, 0.12, 0.19), stone)
    sink(a, -0.12, y, 0.01, 0.46, 0.35)
    tap(a, (-0.12, y, 0.25))
    a.box("Porcelain", (-w / 2, y, back - 0.018), (w / 2, y + 0.08, back), 0.003, tint=stone)
    # A cloth over its edge
    def cloth(u, v):
        x = -0.85 + (1 - u) * 0.24
        if v < 0.5:
            return (x, y + 0.006, -0.1 - v * 2 * (back - 0.094))
        return (x, y + 0.006 - (v - 0.5) * 0.46, -back - 0.006 - 0.006 * math.sin(u * 9 + v * 4))
    a.sheet("Bedding", 8, 12, cloth, thick=0.005, tint=(0.8, 0.6, 0.5))

    b = Prop("counter_b", 71)
    counter_base(b, w, back, 4)
    b.box("Porcelain", (-w / 2, 0.865, -back), (w / 2, y, back), 0.005, tint=stone)
    b.box("Porcelain", (-w / 2, y, back - 0.018), (w / 2, y + 0.08, back), 0.003, tint=stone)
    return [a, b]

def cooker():
    p = Prop("cooker", 72)
    w, back = 0.9, 0.325
    for s in (-1, 1):
        for z in (-back + 0.1, back - 0.06):
            p.cyl("DarkSteel", (s * (w / 2 - 0.06), 0.04, z), 0.02, 0.08, seg=10)
    p.box("Steel", (-w / 2, 0.08, -back + 0.04), (w / 2, 0.9, back), 0.006)
    # The oven's door, its window and its rail
    p.box("Steel", (-w / 2 + 0.012, 0.26, -back + 0.008), (w / 2 - 0.012, 0.735, -back + 0.04), 0.008, 2)
    p.box("DarkPlastic", (-w / 2 + 0.1, 0.32, -back + 0.005), (w / 2 - 0.1, 0.62, -back + 0.01), 0.004)
    p.box("Glazing", (-w / 2 + 0.13, 0.345, -back + 0.003), (w / 2 - 0.13, 0.595, -back + 0.0065), 0)
    p.handle("Steel", (-w / 2 + 0.08, 0.69, -back + 0.008), (w / 2 - 0.08, 0.69, -back + 0.008), (0, 0, -0.042), 0.01)
    p.box("Steel", (-w / 2 + 0.012, 0.095, -back + 0.018), (w / 2 - 0.012, 0.245, -back + 0.04), 0.006)
    p.box("DarkPlastic", (-w / 2 + 0.01, 0.755, -back + 0.022), (w / 2 - 0.01, 0.885, -back + 0.042), 0.004)
    for i in range(6):
        x = -0.34 + i * 0.125 + (0.055 if i > 2 else 0)
        p.lathe("Steel", [(0.0, -0.032), (0.023, -0.03), (0.028, -0.006), (0.026, 0.0), (0.0, 0.0)], (x, 0.82, -back + 0.022), "z", 16)
        p.box("DarkPlastic", (x - 0.002, 0.826, -back - 0.0112), (x + 0.002, 0.842, -back - 0.009), 0)
    p.box("DarkSteel", (-w / 2 + 0.004, 0.895, -back + 0.02), (w / 2 - 0.004, 0.915, back - 0.01), 0.005)
    for i in range(4):
        x, z = (-0.215 if i % 2 == 0 else 0.215), (-0.12 if i < 2 else 0.145)
        p.lathe("DarkSteel", [(0.075, 0.0), (0.06, 0.012), (0.045, 0.02), (0.035, 0.028), (0.0, 0.028)], (x, 0.914, z), seg=18)
        for k in range(4):
            a = math.pi / 4 + k * math.pi / 2
            c, s = math.cos(a), math.sin(a)
            p.tube("DarkSteel", [(x + c * 0.03, 0.948, z + s * 0.03), (x + c * 0.13, 0.948, z + s * 0.13), (x + c * 0.135, 0.915, z + s * 0.135)], 0.006, 5, bend=0.012)
        p.tube("DarkSteel", [(x + 0.1 * math.cos(2 * math.pi * k / 16), 0.946, z + 0.1 * math.sin(2 * math.pi * k / 16)) for k in range(16)], 0.0055, 5, closed=True)
    p.box("Steel", (-w / 2, 0.9, back - 0.02), (w / 2, 1.05, back), 0.005)
    # A pan left on it
    p.lathe("Steel", [(0.0, 0.0), (0.1, 0.0), (0.108, 0.01), (0.112, 0.1), (0.115, 0.103), (0.108, 0.103), (0.104, 0.012), (0.0, 0.008)], (-0.215, 0.954, 0.145), seg=24)
    p.tube("DarkPlastic", [(-0.31, 1.035, 0.09), (-0.44, 1.05, 0.0)], 0.011, 8)
    return [p]

def fridge():
    p = Prop("fridge", 73)
    w, back, h = 0.9, 0.375, 2.0
    p.box("DarkPlastic", (-w / 2 + 0.02, 0.0, -back + 0.1), (w / 2 - 0.02, 0.08, back - 0.002), 0)
    p.box("Plastic", (-w / 2, 0.06, -back + 0.06), (w / 2, h, back), 0.01, 2)
    for y0, y1 in ((0.075, 0.72), (0.732, h - 0.008)):
        p.box("Plastic", (-w / 2, y0, -back), (w / 2, y1, -back + 0.052), 0.014, 3)
        p.box("DarkPlastic", (-w / 2 + 0.015, y0 + 0.01, -back + 0.048), (w / 2 - 0.015, y1 - 0.01, -back + 0.066), 0)
    for y0, y1 in ((0.45, 0.67), (0.8, 1.2)):
        p.handle("Steel", (-w / 2 + 0.07, y0, -back), (-w / 2 + 0.07, y1, -back), (0, 0, -0.045), 0.011)
    p.box("DarkPlastic", (0.12, 1.72, -back - 0.002), (0.34, 1.8, -back + 0.002), 0.002)
    p.card("scr_temp", (0.18, 1.76, -back - 0.0015), 0.08, 0.04)
    # Notes held on by magnets
    for i, (x, y, page) in enumerate(((-0.16, 1.5, "note_c"), (0.05, 1.38, "page_stores"))):
        w_, h_ = ((0.1, 0.1), (0.148, 0.21))[i]
        with p.at((x, y, -back + 0.0005), roll=(-5, 8)[i]):
            p.card(page, (0, 0, 0), w_, h_)
            p.cyl("Plastic", (0, h_ / 2 - 0.015, -0.004), 0.012, 0.006, axis="z", seg=10, tint=(RED, BLUE)[i])
    return [p]

# Washrooms and the medical bay
def basin():
    p = Prop("basin", 80)
    back = 0.25
    y, cz = 0.86, -0.005
    # An oval bowl in a slab square at its back and round in front
    outer = [(0.0, -0.2), (0.35, -0.2), (0.62, -0.15), (0.9, -0.08), (1.0, -0.03), (1.0, -0.008), (0.985, 0.0)]
    bowl = [(1.0, 0.0), (0.95, -0.006), (0.88, -0.05), (0.7, -0.1), (0.4, -0.125), (0.0, -0.13)]

    def slab(a):
        c, s = math.cos(a), math.sin(a)
        r = (abs(c) ** (6.0 if s > 0 else 2.7) + abs(s) ** (6.0 if s > 0 else 2.7)) ** (-1 / (6.0 if s > 0 else 2.7))
        return c * r * 0.3, s * r * 0.245

    def hollow(a):
        return math.cos(a) * 0.235, math.sin(a) * 0.15 - 0.045
    p.sheet("Porcelain", 40, 7, lambda u, v: (lambda q, e: (q[0] * e[0], y + e[1], cz + q[1] * e[0]))(slab(-u * 2 * math.pi), along(outer, v)), flip=True)

    def flat(u, v):
        a = -u * 2 * math.pi
        o, i = slab(a), hollow(a)
        return (o[0] * 0.985 * (1 - v) + i[0] * v, y, cz + o[1] * 0.985 * (1 - v) + i[1] * v)
    p.sheet("Porcelain", 40, 1, flat, flip=True)

    def inside(u, v):
        a = -u * 2 * math.pi
        e = along(bowl, v)
        h = hollow(a)
        return (h[0] * e[0], y + e[1], cz - 0.045 + (h[1] + 0.045) * e[0])
    p.sheet("Porcelain", 40, 6, inside, flip=True)
    p.lathe("Porcelain", [(0.0, 0.0), (0.105, 0.0), (0.11, 0.012), (0.085, 0.06), (0.07, 0.3), (0.075, 0.6), (0.11, 0.72), (0.0, 0.72)], (0, 0, back - 0.14), seg=24, oval=(1.0, 0.9))
    p.cyl("Steel", (0, y - 0.127, cz - 0.045), 0.02, 0.006, seg=14)
    p.cyl("Steel", (0, y + 0.01, back - 0.065), 0.024, 0.02, seg=16, bevel=0.003)
    p.tube("Steel", [(0, y + 0.01, back - 0.065), (0, y + 0.12, back - 0.07), (0, y + 0.11, back - 0.19)], 0.012, 10, bend=0.05)
    p.tube("Steel", [(0, y + 0.085, back - 0.068), (0, y + 0.135, back - 0.06), (0, y + 0.15, back - 0.1)], 0.006, 8, bend=0.012)
    # A soap dispenser on the wall beside it
    p.box("Steel", (0.27, 1.02, back - 0.01), (0.32, 1.15, back), 0.002)
    p.box("Plastic", (0.25, 1.0, back - 0.085), (0.34, 1.17, back - 0.008), 0.014, 2)
    p.box("DarkPlastic", (0.275, 1.004, back - 0.093), (0.315, 1.04, back - 0.05), 0.005)
    p.cyl("DarkPlastic", (0.295, 0.995, back - 0.065), 0.007, 0.024, seg=10)
    return [p]

def toilet():
    """A cubicle with its pan, and its door (the game hangs it, swinging out: x across from its hinge's edge, y up from its foot)."""
    p = Prop("toilet", 81)
    w, back = 1.0, 0.75
    panel = (0.8, 0.86, 0.88)
    for s in (-1, 1):
        p.box("Plastic", (s * w / 2 - 0.013, 0.16, -back + 0.02), (s * w / 2 + 0.013, 2.0, back), 0.003, tint=panel)
        for z in (-back + 0.1, back - 0.12):
            p.cyl("Steel", (s * (w / 2 - 0.001), 0.08, z), 0.013, 0.17, seg=10)
            p.cyl("Steel", (s * (w / 2 - 0.001), 0.006, z), 0.026, 0.012, seg=12)
            p.box("Steel", (s * (w / 2 - 0.001) - 0.02, 0.15, z - 0.03), (s * (w / 2 - 0.001) + 0.02, 0.2, z + 0.03), 0.003)
        # Its edges capped, and the corners it is held by at the back
        p.box("Steel", (s * w / 2 - 0.017, 1.985, -back + 0.028), (s * w / 2 + 0.017, 2.012, back), 0.004)
        p.box("Steel", (s * w / 2 - 0.0165, 0.15, -back + 0.028), (s * w / 2 + 0.0165, 0.172, back), 0.003)
        for y in (0.35, 1.05, 1.75):
            p.box("Steel", (min(s * (w / 2 - 0.013), s * (w / 2 - 0.05)), y, back - 0.044), (max(s * (w / 2 - 0.013), s * (w / 2 - 0.05)), y + 0.06, back - 0.0405), 0)
            p.box("Steel", (min(s * (w / 2 - 0.0165), s * (w / 2 - 0.013)), y, back - 0.08), (max(s * (w / 2 - 0.0165), s * (w / 2 - 0.013)), y + 0.06, back - 0.04), 0)
    # The back, down to the floor, with the rails it is fixed by behind it
    p.box("Plastic", (-w / 2 + 0.013, 0.02, back - 0.04), (w / 2 - 0.013, 2.0, back - 0.018), 0.003, tint=panel)
    p.box("Steel", (-w / 2 + 0.017, 1.99, back - 0.044), (w / 2 - 0.017, 2.012, back - 0.002), 0.003)
    p.box("DarkSteel", (-w / 2 + 0.013, 0.0, back - 0.043), (w / 2 - 0.013, 0.09, back - 0.015), 0.003)
    for y in (0.4, 1.1, 1.8):
        p.box("Steel", (-w / 2 + 0.013, y, back - 0.018), (w / 2 - 0.013, y + 0.05, back - 0.003), 0.002)
    p.cyl("Steel", (0.28, 0.98, back - 0.011), 0.008, 1.94, seg=10)
    # The front: posts, the door's hinges on the one, its keep on the other
    for x0 in (-w / 2, w / 2 - 0.14):
        p.box("Plastic", (x0, 0.16, -back), (x0 + 0.14, 2.0, -back + 0.026), 0.003, tint=panel)
    p.box("Steel", (-w / 2, 2.0, -back - 0.002), (w / 2, 2.035, -back + 0.028), 0.004)
    for y in (0.4, 1.7):
        p.cyl("Steel", (-w / 2 + 0.145, y, -back + 0.013), 0.011, 0.09, seg=8)
    p.box("Steel", (w / 2 - 0.145, 1.02, -back - 0.004), (w / 2 - 0.13, 1.08, -back + 0.03), 0.002)
    q = Prop("stall_door", 181)
    q.box("Plastic", (-0.355, 0.0, -0.012), (0.355, 1.77, 0.012), 0.003, tint=(0.35, 0.5, 0.58))
    for z, s in ((-0.012, -1), (0.012, 1)):
        q.cyl("Steel", (0.285, 0.87, z + s * 0.006), 0.022, 0.014, axis="z", seg=16, bevel=0.003)
    q.box("Plastic", (0.27, 0.867, -0.0265), (0.3, 0.873, -0.0245), 0, tint=GREEN)
    q.box("Steel", (0.25, 0.84, 0.012), (0.35, 0.9, 0.022), 0.002)
    # A plate along its foot, a hook to hang a coat by, a stop
    for z0, z1 in ((-0.0135, -0.012), (0.012, 0.0135)):
        q.box("Steel", (-0.34, 0.02, z0), (0.34, 0.2, z1), 0)
    q.box("Steel", (-0.02, 1.58, 0.012), (0.02, 1.66, 0.016), 0.002)
    q.tube("Steel", [(0, 1.64, 0.014), (0, 1.62, 0.055), (0, 1.66, 0.07)], 0.006, 8, bend=0.012)
    q.tube("Steel", [(0, 1.6, 0.014), (0, 1.585, 0.035), (0, 1.605, 0.045)], 0.005, 8, bend=0.01)
    for y in (0.22, 1.52):
        q.box("Steel", (-0.356, y, -0.0145), (-0.26, y + 0.07, 0.0145), 0.002)
    # The pan: an oval bowl flowing down to its foot
    cz = back - 0.47
    prof = [(0.11, 0.0, 0.2, 0.05), (0.108, 0.06, 0.19, 0.05), (0.1, 0.14, 0.17, 0.04), (0.125, 0.24, 0.2, 0.02), (0.17, 0.33, 0.235, 0.0), (0.185, 0.375, 0.25, 0.0), (0.185, 0.395, 0.25, 0.0),
            (0.15, 0.4, 0.21, -0.01), (0.135, 0.38, 0.19, -0.01), (0.12, 0.28, 0.16, -0.01), (0.06, 0.2, 0.08, 0.02), (0.0, 0.19, 0.0, 0.03)]

    def pan(u, v):
        a = -u * 2 * math.pi
        wide, y, deep, off = along(prof, v)
        return (math.cos(a) * wide, y, cz + off + math.sin(a) * deep)
    p.sheet("Porcelain", 30, 22, pan, flip=True)

    def ring(u, v):
        a = -u * 2 * math.pi
        r, y = along([(0.252, 0.0), (0.252, 0.013), (0.244, 0.022), (0.158, 0.022), (0.15, 0.013), (0.15, 0.0)], v)
        return (math.cos(a) * r * 0.76, 0.4 + y, cz + math.sin(a) * r)
    p.sheet("Plastic", 30, 5, ring, flip=True)
    with p.at((0, 0.43, cz + 0.2), pitch=80):  # The lid up, against the cistern
        p.cushion("Plastic", (0, 0.0, -0.22), (0.385, 0.02, 0.46), k=2.8, cuts=5)
    for s in (-1, 1):
        p.cyl("Steel", (s * 0.07, 0.418, cz + 0.22), 0.01, 0.05, axis="x", seg=8)
    p.box("Porcelain", (-0.19, 0.42, back - 0.21), (0.19, 0.8, back - 0.045), 0.02, 3)
    p.box("Porcelain", (-0.2, 0.8, back - 0.22), (0.2, 0.83, back - 0.042), 0.01, 2)
    p.box("Porcelain", (-0.1, 0.2, cz + 0.2), (0.1, 0.43, back - 0.06), 0.03, 3)
    p.cyl("Steel", (0, 0.834, back - 0.13), 0.025, 0.01, seg=16, bevel=0.002)
    # The water to it and what it drains by, through the back
    p.tube("Steel", [(-0.24, 0.3, back - 0.042), (-0.24, 0.3, back - 0.1), (-0.24, 0.52, back - 0.1), (-0.185, 0.52, back - 0.1)], 0.008, 10, bend=0.025)
    p.cyl("Steel", (-0.24, 0.3, back - 0.05), 0.02, 0.014, axis="z", seg=14, bevel=0.002)
    p.cyl("Steel", (-0.262, 0.4, back - 0.1), 0.01, 0.03, axis="x", seg=10)
    p.cyl("Porcelain", (0, 0.16, back - 0.11), 0.05, 0.15, axis="z", seg=20)
    p.cyl("Plastic", (0, 0.16, back - 0.05), 0.066, 0.02, axis="z", seg=20, bevel=0.004)
    # A brush in its pot, and a bin
    p.lathe("Plastic", [(0.0, 0.0), (0.05, 0.0), (0.054, 0.1), (0.05, 0.13), (0.03, 0.135), (0.0, 0.135)], (0.32, 0.0, back - 0.14), seg=18)
    p.cyl("Steel", (0.32, 0.28, back - 0.14), 0.006, 0.3, seg=8)
    p.lathe("Plastic", [(0.0, -0.05), (0.012, -0.045), (0.012, 0.04), (0.0, 0.045)], (0.32, 0.44, back - 0.14), seg=12)
    p.box("Plastic", (-0.43, 0.0, 0.02), (-0.27, 0.36, 0.26), 0.02, 2, tint=GREY)
    p.box("DarkPlastic", (-0.435, 0.36, 0.015), (-0.265, 0.4, 0.265), 0.012, 2)
    # A roll on its holder
    p.tube("Steel", [(w / 2 - 0.01, 0.72, 0.35), (w / 2 - 0.075, 0.72, 0.35), (w / 2 - 0.075, 0.72, 0.22)], 0.007, 8, bend=0.02)
    p.lathe("Paper", [(0.0, -0.05), (0.055, -0.05), (0.055, 0.05), (0.0, 0.05)], (w / 2 - 0.075, 0.72, 0.28), "z", 18)
    p.box("Paper", (w / 2 - 0.1305, 0.62, 0.232), (w / 2 - 0.129, 0.725, 0.328), 0)
    return [p, q]

def shower():
    """A shower with its door (the game hangs it, swinging out: x across from its hinge's edge, y up from its foot)."""
    p = Prop("shower", 82)
    w, back = 1.0, 0.5
    tile = (0.8, 0.87, 0.9)
    # The tray with its lip, the walls tiled, the mixer
    p.box("Porcelain", (-w / 2, 0, -back), (w / 2, 0.05, back), 0.006)
    for lo, hi in (((-w / 2, -back), (w / 2, -back + 0.06)), ((-w / 2, back - 0.05), (w / 2, back)), ((-w / 2, -back), (-w / 2 + 0.05, back)), ((w / 2 - 0.05, -back), (w / 2, back))):
        p.box("Porcelain", (lo[0], 0.03, lo[1]), (hi[0], 0.1, hi[1]), 0.012, 2)
    p.lathe("Steel", [(0.05, 0.0), (0.045, 0.006), (0.0, 0.006)], (0, 0.05, 0.1), seg=20)
    for k in range(4):
        p.box("DarkSteel", (-0.03, 0.0555, 0.08 + k * 0.012), (0.03, 0.057, 0.085 + k * 0.012), 0)
    for s in (-1, 1):
        p.box("Plastic", (s * w / 2 - 0.012, 0.1, -back + 0.02), (s * w / 2 + 0.012, 2.05, back), 0.003, tint=tile)
    p.box("Plastic", (-w / 2 + 0.006, 0.1, back - 0.012), (w / 2 - 0.006, 2.048, back - 0.0005), 0, tint=tile)
    for i in range(13):
        p.box("Plastic", (-w / 2 + 0.012, 0.1 + i * 0.15, back - 0.0132), (w / 2 - 0.012, 0.104 + i * 0.15, back - 0.0115), 0, tint=GREY)
    for i in range(6):
        p.box("Plastic", (-0.375 + i * 0.15, 0.1, back - 0.0132), (-0.371 + i * 0.15, 2.046, back - 0.0115), 0, tint=GREY)
    z = back - 0.05
    p.tube("Steel", [(-0.09, 1.08, z), (0.09, 1.08, z)], 0.022, 12)
    for s in (-1, 1):
        p.lathe("Steel", [(0.0, -0.02), (0.024, -0.02), (0.028, 0.0), (0.024, 0.03), (0.0, 0.032)], (s * 0.1, 1.08, z), "x", 14)
    p.tube("Steel", [(0, 1.09, z), (0, 2.0, z), (0, 2.0, z - 0.26), (0, 1.96, z - 0.26)], 0.01, 10, bend=0.07)
    p.lathe("Steel", [(0.0, -0.003), (0.092, 0.0), (0.09, 0.008), (0.02, 0.018), (0.014, 0.03), (0.0, 0.03)], (0, 1.935, z - 0.26), seg=24)
    p.box("Steel", (0.2, 1.2, back - 0.11), (0.42, 1.212, back - 0.01), 0.004)
    for y in (1.16, 1.84):
        p.tube("Steel", [(0, y, z), (0, y, back - 0.008)], 0.007, 8)
    for s in (-1, 1):
        p.tube("Steel", [(s * 0.06, 1.08, z), (s * 0.06, 1.08, back - 0.008)], 0.012, 10)
    bottle(p, (0.27, 1.212, back - 0.06), 0.028, 0.17, "Plastic", BLUE, cap=WHITE)
    bottle(p, (0.35, 1.212, back - 0.06), 0.026, 0.14, "Plastic", CREAM, cap=GREEN)
    # Over its door
    p.box("Steel", (-w / 2, 2.03, -back + 0.005), (w / 2, 2.06, -back + 0.055), 0.004)
    for y in (0.45, 1.7):
        p.cyl("Steel", (-w / 2 + 0.02, y, -back + 0.03), 0.013, 0.09, seg=8)
    # The door: frosted, in a steel frame, a bar to pull it by
    q = Prop("shower_door", 182)
    dw, dh = 0.94, 1.9
    q.box("Plastic", (-dw / 2 + 0.03, 0.03, -0.006), (dw / 2 - 0.03, dh - 0.03, 0.006), 0, tint=(0.78, 0.84, 0.86))
    for lo, hi in (((-dw / 2, 0.0), (-dw / 2 + 0.035, dh)), ((dw / 2 - 0.035, 0.0), (dw / 2, dh)), ((-dw / 2, 0.0), (dw / 2, 0.035)), ((-dw / 2, dh - 0.035), (dw / 2, dh))):
        q.box("Steel", (lo[0], lo[1], -0.012), (hi[0], hi[1], 0.012), 0.003)
    for s in (-1, 1):
        q.tube("Steel", [(dw / 2 - 0.09, 0.75, s * 0.004), (dw / 2 - 0.09, 0.75, s * 0.045), (dw / 2 - 0.09, 1.25, s * 0.045), (dw / 2 - 0.09, 1.25, s * 0.004)], 0.011, 10, bend=0.03)
    return [p, q]

def med_bed():
    p = Prop("med_bed", 90)
    w, back = 0.95, 1.05
    # On castors, its base under covers on two columns
    for s in (-1, 1):
        for z in (-back + 0.16, back - 0.16):
            swivel_wheel(p, (s * (w / 2 - 0.1), 0, z), 0.06)
        p.box("Steel", (s * (w / 2 - 0.1) - 0.025, 0.13, -back + 0.1), (s * (w / 2 - 0.1) + 0.025, 0.18, back - 0.1), 0.008)
    p.box("Plastic", (-w / 2 + 0.11, 0.14, -0.55), (w / 2 - 0.11, 0.2, 0.55), 0.02, 2)
    for z in (-0.38, 0.38):
        p.box("DarkSteel", (-0.16, 0.19, z - 0.08), (0.16, 0.42, z + 0.08), 0.01)
    p.box("Plastic", (-w / 2 + 0.05, 0.4, -back + 0.04), (w / 2 - 0.05, 0.475, back - 0.04), 0.015, 2)
    hinge = back - 0.85
    p.cushion("Bedding", (0, 0.534, (-back + 0.06 + hinge) / 2), (w - 0.12, 0.14, hinge + back - 0.06), k=12, cuts=6, sag=0.01, wrinkle=0.004)
    with p.at((0, 0.5, hinge), pitch=-32):
        p.cushion("Bedding", (0, 0.04, 0.4), (w - 0.12, 0.14, 0.82), k=12, cuts=6, sag=0.01, wrinkle=0.004)
        p.box("Plastic", (-w / 2 + 0.08, -0.06, 0.02), (w / 2 - 0.08, -0.03, 0.78), 0.01)
        p.cushion("Bedding", (0, 0.145, 0.62), (0.56, 0.13, 0.36), k=3.4, cuts=7, pinch=0.62, wrinkle=0.02, seed=3)
    blanket(p, w - 0.12, -back + 0.07, hinge - 0.25, 0.6, 0.17, 2.2, (0.7, 1.0, 0.95))
    for s in (-1, 1):
        x = s * (w / 2 - 0.015)
        p.tube("Plastic", [(x, 0.46, -0.35), (x, 0.82, -0.35), (x, 0.82, 0.16), (x, 0.46, 0.16)], 0.016, 8, bend=0.09)
        p.tube("Plastic", [(x, 0.64, -0.35), (x, 0.64, 0.16)], 0.011, 8)
    for z, high in ((-back + 0.03, 0.78), (back - 0.03, 0.98)):
        p.prism("Plastic", [(-w / 2 + 0.03, 0.42), (-w / 2 + 0.03, high - 0.1), (-w / 2 + 0.13, high), (w / 2 - 0.13, high), (w / 2 - 0.03, high - 0.1), (w / 2 - 0.03, 0.42)],
                "z", z - 0.016, z + 0.016, 0.01, 2, tint=(0.85, 0.95, 1.0))
    # The drip: its pole on a bracket at the head, the bag, the line down
    x, z = w / 2 + 0.06, back - 0.2
    p.box("Steel", (w / 2 - 0.07, 0.44, z - 0.015), (x + 0.015, 0.47, z + 0.015), 0.003)
    p.cyl("Steel", (x, 1.18, z), 0.009, 1.5, seg=10)
    p.tube("Steel", [(x, 1.92, z), (x, 1.93, z - 0.09), (x, 1.96, z - 0.1)], 0.005, 6, bend=0.02)
    p.cushion("Bedding", (x, 1.8, z - 0.09), (0.1, 0.19, 0.035), k=4, cuts=3, tint=(0.85, 0.95, 1.0))
    p.tube("Plastic", [(x, 1.71, z - 0.09), (x, 1.4, z - 0.07), (x - 0.1, 1.0, z - 0.1), (x - 0.22, 0.75, z - 0.2)], 0.003, 5, bend=0.1)
    return [p]

# Stores, workshops and plant
def shelving():
    p = Prop("shelving", 95)
    w, back, h = 2.0, 0.275, 2.2
    for sx in (-1, 1):
        for sz in (-1, 1):
            x, z = sx * (w / 2 - 0.02), sz * (back - 0.02)
            # An angle upright, holes down its face
            p.box("Steel", (x - 0.02, 0.0, z + sz * 0.016 - 0.002), (x + 0.02, h, z + sz * 0.016 + 0.002), 0.001)
            p.box("Steel", (x + sx * 0.018 - 0.002, 0.0, z - 0.02), (x + sx * 0.018 + 0.002, h, z + 0.02), 0.001)
            for k in range(20):
                p.box("DarkPlastic", (x - 0.006, 0.12 + k * 0.1, z + sz * 0.018 - 0.0006), (x + 0.006, 0.15 + k * 0.1, z + sz * 0.018 + 0.0008), 0)
            p.box("DarkPlastic", (x - 0.024, 0.0, z - 0.024), (x + 0.024, 0.03, z + 0.024), 0.003)
    for i in range(4):
        y = 0.12 + i * 0.65
        if y > h:
            break
        p.box("Enamel", (-w / 2 + 0.005, y, -back + 0.004), (w / 2 - 0.005, y + 0.03, back - 0.004), 0.004, tint=(0.9, 0.9, 0.92))
        p.card("shelf", (-0.74 + 0.4 * i, y + 0.015, -back + 0.0045), 0.12, 0.024)
    for s in (-1, 1):
        p.tube("Steel", [(s * (w / 2 - 0.004), 0.2, -back + 0.03), (s * (w / 2 - 0.004), 1.4, back - 0.03)], 0.004, 4)
    return [p]

def pallet_boards(p, w, d):
    pale, mid = (1.0, 0.95, 0.85), (0.9, 0.85, 0.75)
    for z in (-d / 2 + 0.05, 0.0, d / 2 - 0.05):
        p.box("Wood", (-w / 2, 0, z - 0.045), (w / 2, 0.018, z + 0.045), 0.003, tint=pale)
        for x in (-w / 2 + 0.06, 0.0, w / 2 - 0.06):
            p.box("Wood", (x - 0.06, 0.018, z - 0.045), (x + 0.06, 0.105, z + 0.045), 0.003, tint=mid)
        p.box("Wood", (-w / 2, 0.105, z - 0.045), (w / 2, 0.127, z + 0.045), 0.002, tint=mid)
    for i in range(7):
        x = -w / 2 + 0.05 + i * (w - 0.1) / 6
        p.box("Wood", (x - 0.048, 0.127, -d / 2), (x + 0.048, 0.145, d / 2), 0.003, tint=[pale, (0.85, 0.8, 0.7), (0.95, 0.88, 0.78)][i % 3])

def pallet():
    w, d = 1.2, 1.0
    # Cartons in two layers, one gone
    a = Prop("pallet_a", 110)
    pallet_boards(a, w, d)
    for layer in range(2):
        for i in range(2):
            for k in range(2):
                if layer == 1 and i == 1 and k == 0:
                    continue
                j = 0.006 * a.rng.random()
                x0, y0, z0 = -w / 2 + 0.02 + i * 0.585 + j, 0.146 + layer * 0.452, -d / 2 + 0.02 + k * 0.485 + j
                carton(a, (x0, y0, z0), (x0 + 0.57, y0 + 0.45, z0 + 0.47))
    # Sacks, each course laid across the one under it
    b = Prop("pallet_b", 111)
    pallet_boards(b, w, d)
    for layer in range(4):
        for i in range(3):
            for k in range(2):
                if layer == 3 and (i + k) % 2:
                    continue
                across = layer % 2 == 1
                x, z = (-0.29 + k * 0.58, -0.32 + i * 0.32) if across else (-0.385 + i * 0.385, -0.245 + k * 0.49)
                b.cushion("Bedding", (x, 0.205 + layer * 0.118, z), (0.56, 0.135, 0.33) if across else (0.38, 0.135, 0.49), k=3.8, cuts=4, pinch=0.3, wrinkle=0.015,
                          yaw=(b.rng.random() - 0.5) * 7, seed=layer * 5.0 + i + k * 2, tint=(0.8, 0.7, 0.52))
    # A slatted crate
    c = Prop("pallet_c", 112)
    pallet_boards(c, w, d)
    y0, y1 = 0.146, 0.95
    for s in (-1, 1):
        z, x_ = s * (d / 2 - 0.05), s * (w / 2 - 0.05)
        for k in range(5):
            y = y0 + 0.01 + k * 0.16 + (0.029 if k == 4 else 0.0)
            c.box("Wood", (-w / 2 + 0.04, y, z - 0.011), (w / 2 - 0.04, y + 0.125, z + 0.011), 0.003, tint=(1, 0.93 - 0.05 * (k % 3), 0.82))
            c.box("Wood", (x_ - 0.011, y, -d / 2 + 0.06), (x_ + 0.011, y + 0.125, d / 2 - 0.06), 0.003, tint=(0.95, 0.88 + 0.04 * (k % 2), 0.78))
        for x in (-w / 2 + 0.09, 0.0, w / 2 - 0.09):
            c.box("Wood", (x - 0.045, y0, s * (d / 2 - 0.028) - 0.011), (x + 0.045, y1, s * (d / 2 - 0.028) + 0.011), 0.003, tint=(0.85, 0.8, 0.7))
    for i in range(8):
        x = -w / 2 + 0.1 + i * (w - 0.2) / 7
        c.box("Wood", (x - 0.066, y1, -d / 2 + 0.02), (x + 0.066, y1 + 0.02, d / 2 - 0.02), 0.003, tint=(1, 0.95 - 0.06 * (i % 3), 0.85))
    return [a, b, c]

def workbench():
    p = Prop("workbench", 115)
    w, back, top = 2.0, 0.375, 0.9
    for i in range(4):
        z = -back + 0.094 + i * 0.1875
        p.box("Wood", (-w / 2, top - 0.05, z - 0.092), (w / 2, top, z + 0.092), 0.005, tint=[(0.9, 0.85, 0.8), WHITE, (0.8, 0.76, 0.7), (0.95, 0.9, 0.86)][i])
    for sx in (-1, 1):
        x = sx * (w / 2 - 0.07)
        for sz in (-1, 1):
            z = sz * (back - 0.06)
            p.box("DarkSteel", (x - 0.03, 0.0, z - 0.03), (x + 0.03, top - 0.05, z + 0.03), 0.004)
            p.box("DarkSteel", (x - 0.045, 0.0, z - 0.045), (x + 0.045, 0.01, z + 0.045), 0.002)
        p.box("DarkSteel", (x - 0.02, top - 0.11, -back + 0.06), (x + 0.02, top - 0.05, back - 0.06), 0.003)
    for z in (-back + 0.06, back - 0.06):
        p.box("DarkSteel", (-w / 2 + 0.07, top - 0.11, z - 0.02), (w / 2 - 0.07, top - 0.05, z + 0.02), 0.003)
    p.box("Steel", (-w / 2 + 0.06, 0.16, -back + 0.05), (w / 2 - 0.06, 0.185, back - 0.05), 0.004)
    # Under it a chest of drawers and a carton
    red = (1, 0.2, 0.15)
    p.box("Paint", (0.4, 0.186, -back + 0.1), (0.86, 0.76, back - 0.1), 0.006, tint=red)
    for i in range(5):
        p.box("Paint", (0.41, 0.2 + i * 0.11, -back + 0.088), (0.85, 0.3 + i * 0.11, -back + 0.101), 0.003, tint=red)
        p.box("Steel", (0.45, 0.275 + i * 0.11, -back + 0.076), (0.81, 0.288 + i * 0.11, -back + 0.09), 0.002)
    carton(p, (-0.8, 0.186, -0.22), (-0.38, 0.46, 0.2))
    blue = (0.3, 0.5, 0.8)
    with p.at((0.66, top, -back + 0.14)):
        p.box("DarkSteel", (-0.08, 0.0, -0.06), (0.08, 0.02, 0.14), 0.004)
        p.box("Plastic", (-0.05, 0.02, -0.01), (0.05, 0.1, 0.13), 0.012, 2, tint=blue)
        p.box("Plastic", (-0.07, 0.07, 0.0), (0.07, 0.15, 0.04), 0.006, tint=blue)
        p.box("Plastic", (-0.07, 0.07, -0.1), (0.07, 0.15, -0.055), 0.006, tint=blue)
        p.box("Steel", (-0.07, 0.115, -0.056), (0.07, 0.155, -0.048), 0.001)
        p.box("Steel", (-0.07, 0.115, -0.006), (0.07, 0.155, 0.002), 0.001)
        p.box("DarkSteel", (-0.025, 0.04, -0.15), (0.025, 0.08, 0.02), 0.004)
        p.cyl("Steel", (0, 0.06, -0.18), 0.013, 0.07, axis="z", seg=10)
        p.cyl("Steel", (0, 0.06, -0.205), 0.006, 0.22, axis="x", seg=8)
    # The board over it
    z = back - 0.012
    p.box("Enamel", (-w / 2 + 0.08, 1.15, z), (w / 2 - 0.08, 1.95, back), 0.004, tint=(0.6, 0.66, 0.72))
    # On two uprights off the bench's back rail, behind it
    for sx in (-1, 1):
        x = sx * (w / 2 - 0.2)
        p.box("DarkSteel", (x - 0.022, 0.8, back + 0.0005), (x + 0.022, 1.93, back + 0.026), 0.002)
        for y in (1.19, 1.91):
            p.bolt("Steel", (x, y, z - 0.002), "z", 0.009, 0.007)
    for r in range(7):
        for k in range(17):
            x, y = -w / 2 + 0.155 + k * 0.105, 1.215 + r * 0.11
            p.box("DarkPlastic", (x, y, z - 0.0006), (x + 0.012, y + 0.012, z + 0.001), 0)
    return [p]

def loose():
    """What is left about on desks, tables and counters, each about its own foot, its front towards -z."""
    made = []

    def new(name):
        made.append(Prop(name, 500 + len(made)))
        return made[-1]
    monitor(new("set_monitor"), (0, 0, 0))
    p = new("set_keys")
    keyboard(p, (0, 0, 0))
    mouse(p, (0.3, 0, 0))
    p = new("set_lamp")
    p.cyl("DarkSteel", (0, 0.01, 0), 0.075, 0.02, seg=20, bevel=0.005)
    p.tube("DarkSteel", [(0, 0.02, 0), (0.0, 0.3, 0.06)], 0.007, 6)
    p.tube("DarkSteel", [(0, 0.3, 0.06), (0.0, 0.46, -0.18)], 0.007, 6)
    p.cyl("Steel", (0, 0.3, 0.06), 0.013, 0.03, axis="x", seg=10)
    p.lathe("DarkSteel", [(0.0, 0.07), (0.02, 0.07), (0.028, 0.045), (0.062, 0.0), (0.058, 0.0), (0.024, 0.04), (0.0, 0.05)], (0, 0.415, -0.2), seg=16, pitch=-20)
    p = new("set_trays")
    for i in range(3):
        y = 0.01 + i * 0.065
        p.box("Plastic", (-0.13, y, -0.17), (0.13, y + 0.004, 0.17), 0, tint=DARK)
        for x in (-0.13, 0.127):
            p.box("Plastic", (x, y, -0.17), (x + 0.003, y + 0.06, 0.17), 0, tint=DARK)
        papers(p, (0, y + 0.004, 0), 2 + i * 2, 0, page=PAGES[i])
    # Shut, its lid a hair over its keys, hinged along the back
    p = new("set_laptop")
    p.box("DarkSteel", (-0.18, 0.003, -0.125), (0.18, 0.0135, 0.125), 0.004, 2)
    p.box("DarkPlastic", (-0.174, 0.012, -0.119), (0.174, 0.0165, 0.122), 0.0)
    p.box("DarkSteel", (-0.18, 0.0155, -0.125), (0.18, 0.0225, 0.122), 0.003, 2)
    p.box("Steel", (-0.02, 0.022, -0.012), (0.02, 0.0228, 0.012), 0.0)
    for x in (-0.12, 0.12):
        p.cyl("DarkPlastic", (x, 0.014, 0.1225), 0.0065, 0.07, axis="x", seg=12)
        for z in (-0.1, 0.1):
            p.box("DarkPlastic", (x * 1.25 - 0.012, 0.0, z - 0.006), (x * 1.25 + 0.012, 0.004, z + 0.006), 0.0)
    papers(new("set_papers"), (0, 0, 0), 5, 0, page="page_stores")
    papers(new("set_paper"), (0, 0, 0), 1, 0, page="page_log")
    mug(new("set_mug"), (0, 0, 0))
    p = new("set_mug_over")
    with p.at((0.0, 0.041, 0.0), roll=90):
        mug(p, (0, -0.05, 0))
    binder(new("set_binder"), (0, 0, -0.125), WHITE)
    p = new("set_tray")
    p.box("Plastic", (-0.2, 0.0, -0.145), (0.2, 0.006, 0.145), 0.002, tint=BLUE)
    for lo, hi in (((-0.2, -0.15), (0.2, -0.14)), ((-0.2, 0.14), (0.2, 0.15)), ((-0.205, -0.15), (-0.195, 0.15)), ((0.195, -0.15), (0.205, 0.15))):
        p.box("Plastic", (lo[0], 0.0, lo[1]), (hi[0], 0.02, hi[1]), 0.003, tint=BLUE)
    p.lathe("Porcelain", [(0.0, 0.008), (0.07, 0.008), (0.105, 0.022), (0.107, 0.025), (0.07, 0.014), (0.0, 0.012)], (-0.05, 0, 0.01), seg=20)
    for k in range(2):
        p.box("Steel", (0.085 + k * 0.02, 0.007, -0.11), (0.093 + k * 0.02, 0.01, 0.02), 0.001)
    bottle(new("set_bottle"), (0, 0, 0), 0.028, 0.18, "Plastic", WHITE, cap=DARK)
    p = new("set_cards")
    for i in range(9):
        with p.at((p.rng.random() * 0.4 - 0.2, 0.0012 * i, p.rng.random() * 0.22 - 0.11), yaw=p.rng.random() * 360):
            p.box("Paper", (-0.032, 0, -0.044), (0.032, 0.001, 0.044), 0, tint=WHITE if i % 3 else (0.55, 0.12, 0.12))
    # A rack for plates to dry in, its wires 45 mm apart from x -0.18, and a plate stood in one
    p = new("set_rack")
    for z in (-0.13, 0.13):
        for y in (0.015, 0.1):
            p.tube("Steel", [(-0.2, y, z), (0.2, y, z)], 0.004, 6)
        for x in (-0.2, 0.2):
            p.tube("Steel", [(x, 0.0, z), (x, 0.1, z)], 0.004, 6)
    for k in range(9):
        x = -0.18 + k * 0.045
        p.tube("Steel", [(x, 0.1, -0.13), (x, 0.02, -0.12), (x, 0.02, 0.12), (x, 0.1, 0.13)], 0.0025, 5, bend=0.03)
    plate = [(0.0, 0.0), (0.065, 0.0), (0.11, 0.014), (0.112, 0.017), (0.065, 0.006), (0.0, 0.005)]
    new("set_plate_up").lathe("Porcelain", plate, (0, 0.135, 0), "x", 20)
    new("set_plate").lathe("Porcelain", plate, (0, 0, 0), "y", 20)
    p = new("set_microwave")
    p.box("DarkPlastic", (-0.26, 0.012, -0.195), (0.26, 0.31, 0.195), 0.01, 2)
    p.box("Glazing", (-0.23, 0.045, -0.201), (0.12, 0.28, -0.194), 0.003)
    p.handle("Steel", (0.135, 0.06, -0.195), (0.135, 0.26, -0.195), (0, 0, -0.028), 0.006)
    p.card("scr_zero", (0.2, 0.26, -0.1945), 0.08, 0.04)
    for r in range(4):
        for k in range(3):
            p.box("Plastic", (0.16 + k * 0.028, 0.2 - r * 0.035, -0.2), (0.182 + k * 0.028, 0.222 - r * 0.035, -0.193), 0.001, tint=GREY)
    for x in (-0.22, 0.22):
        for z in (-0.155, 0.145):
            p.cyl("DarkPlastic", (x, 0.006, z), 0.015, 0.013, seg=8)
    p = new("set_kettle")
    p.lathe("Steel", [(0.0, 0.0), (0.085, 0.0), (0.09, 0.01), (0.078, 0.16), (0.06, 0.195), (0.0, 0.2)], (0, 0.018, 0), seg=22)
    p.cyl("DarkPlastic", (0, 0.009, 0), 0.085, 0.018, seg=22)
    p.cyl("DarkPlastic", (0, 0.225, 0), 0.012, 0.02, seg=10)
    p.tube("DarkPlastic", [(-0.06, 0.19, 0), (-0.13, 0.19, 0), (-0.135, 0.05, 0), (-0.085, 0.045, 0)], 0.012, 8, bend=0.04)
    p.lathe("Steel", [(0.0, 0.0), (0.02, 0.0), (0.012, 0.07), (0.0, 0.07)], (0.07, 0.14, 0), seg=10, roll=-58)
    p = new("set_jar")
    p.lathe("Porcelain", [(0.0, 0.0), (0.046, 0.0), (0.05, 0.005), (0.05, 0.14), (0.0, 0.14)], (0, 0, 0), seg=16)
    p.cyl("Steel", (0, 0.15, 0), 0.0515, 0.02, seg=16, bevel=0.003)
    p = new("set_board")
    p.box("Wood", (-0.18, 0.0, -0.12), (0.18, 0.02, 0.12), 0.006, 2)
    p.box("Steel", (-0.1, 0.021, -0.02), (0.1, 0.0225, 0.01), 0, yaw=14)
    p.box("DarkPlastic", (-0.21, 0.02, -0.02), (-0.09, 0.036, 0.004), 0.005, yaw=14)
    blue = (0.3, 0.5, 0.8)
    p = new("set_motor")  # a small motor, off its mount
    p.cyl("Plastic", (0, 0.085, 0), 0.085, 0.16, axis="x", seg=22, bevel=0.01, tint=blue)
    p.cyl("Steel", (0.12, 0.085, 0), 0.055, 0.09, axis="x", seg=18, bevel=0.006)
    p.cyl("Steel", (0.19, 0.085, 0), 0.012, 0.08, axis="x", seg=10)
    p.box("DarkSteel", (-0.06, 0.0, -0.07), (0.06, 0.02, 0.07), 0.003)
    for i in range(6):
        p.bolt("Steel", (0.23 + 0.05 * p.rng.random() + i * 0.02, 0.004, -0.2 + 0.06 * p.rng.random()), "y", 0.008, 0.008)
    p = new("set_tin")
    p.lathe("Steel", [(0.0, 0.0), (0.045, 0.0), (0.045, 0.1), (0.042, 0.1), (0.041, 0.004), (0.0, 0.004)], seg=18)
    for k in range(4):
        with p.at((0, 0.01, 0), pitch=(k - 1.5) * 9, roll=(k % 2 - 0.5) * 16):
            p.cyl("Plastic", (0, 0.17, 0), 0.01, 0.09, seg=8, bevel=0.003, tint=[YELLOW, RED, BLACK, GREEN][k])
            p.cyl("Steel", (0, 0.062, 0), 0.0035, 0.136, seg=6)
    # Hung on the board over a workbench, each from its top, its back at z 0
    p = new("hung_spanners")
    for i in range(6):
        x, long = -0.19 + i * 0.075, 0.3 - i * 0.03
        p.box("Steel", (x - 0.008, -long, -0.009), (x + 0.008, 0.0, -0.003), 0.002)
        p.cyl("Steel", (x, 0.0, -0.006), 0.02, 0.007, axis="z", seg=10)
        p.cyl("Steel", (x, -long, -0.006), 0.017, 0.007, axis="z", seg=6)
    p = new("hung_drivers")
    for i in range(5):
        x = -0.12 + i * 0.06
        p.cyl("Plastic", (x, -0.05, -0.014), 0.014, 0.1, seg=8, bevel=0.004, tint=[RED, YELLOW, BLUE, GREEN, DARK][i])
        p.cyl("Steel", (x, -0.17, -0.014), 0.004, 0.16, seg=6)
    p = new("hung_hammer")
    with p.at((0.0, -0.21, -0.016)):
        p.cyl("Wood", (0, 0.06, 0), 0.014, 0.3, seg=8, bevel=0.003)
        p.cyl("DarkSteel", (0.03, 0.2, 0), 0.016, 0.08, axis="x", seg=10, bevel=0.003)
        p.box("DarkSteel", (-0.07, 0.19, -0.012), (0.0, 0.212, 0.012), 0.004, roll=14)
    saw(new("hung_saw"))
    p = new("hung_cable")
    for k in range(3):
        p.tube("DarkPlastic", [((0.1 + 0.006 * k) * math.cos(2 * math.pi * j / 40), -0.115 + (0.11 + 0.005 * k) * math.sin(2 * math.pi * j / 40), -0.03 + 0.012 * k) for j in range(40)],
               0.006, 6, closed=True)
    return made

def saw(p):
    """A hand saw, hung by its handle: its blade narrowing to the toe, toothed along its lower edge."""
    with p.at((0.0, -0.12, -0.014), roll=-4):
        heel, toe, n = 0.17, -0.3, 47
        top = [(heel, 0.075), (toe + 0.06, 0.005), (toe, -0.022)]
        low = []
        for k in range(n):
            x0 = toe + (heel - toe) * k / n
            x1 = toe + (heel - toe) * (k + 1) / n
            y = lambda x: -0.055 - 0.028 * (x - toe) / (heel - toe)
            low += [(x0, y(x0)), (x0 + (x1 - x0) * 0.72, y(x1) - 0.0065)]
        p.prism("Steel", [(toe, -0.022)] + low + [(heel, -0.083)] + top[:2], "z", -0.0008, 0.0008, 0)
        # Its handle: cheeks over the blade, and a loop for the hand
        wood = (0.95, 0.62, 0.36)
        p.prism("Wood", [(0.125, 0.07), (0.115, 0.02), (0.135, -0.03), (0.12, -0.078), (0.19, -0.088), (0.205, 0.0), (0.195, 0.088), (0.15, 0.09)], "z", -0.0105, 0.0105, 0.004, tint=wood)
        p.tube("Wood", [(0.17, 0.076, 0), (0.235, 0.086, 0), (0.272, 0.055, 0), (0.262, 0.0, 0), (0.272, -0.055, 0), (0.24, -0.09, 0), (0.17, -0.074, 0)], 0.0165, 10, bend=0.03, flat=0.7, tint=wood)
        for x, y in ((0.15, 0.052), (0.16, 0.0), (0.15, -0.052)):
            p.cyl("Steel", (x, y, 0), 0.0075, 0.0235, axis="z", seg=12)

def drum():
    out = []
    for name, kind, tint in (("drum_a", "Plastic", (0.08, 0.2, 0.45)), ("drum_b", "Paint", WHITE), ("drum_c", "Plastic", (0.28, 0.31, 0.3)), ("drum_hot", "Paint", (0.86, 0.56, 0.03))):
        p = Prop(name, 120)
        r, h = 0.29, 0.88
        prof = [(0.0, 0.012), (r * 0.94, 0.012), (r * 0.95, 0.0), (r, 0.0), (r, 0.018), (r * 0.975, 0.026)]
        for y in (0.3, 0.585):
            prof += [(r * 0.975, y - 0.022), (r * 0.995, y - 0.01), (r * 0.995, y + 0.01), (r * 0.975, y + 0.022)]
        prof += [(r * 0.975, h - 0.026), (r, h - 0.018), (r, h), (r * 0.95, h), (r * 0.94, h - 0.014), (0.0, h - 0.014)]
        p.lathe(kind, prof, seg=28, tint=tint, sharp=30)
        p.cyl("Steel", (0.15, h - 0.006, 0.09), 0.032, 0.014, seg=8)
        p.cyl("Steel", (-0.17, h - 0.008, -0.06), 0.017, 0.012, seg=8)

        # A label round its front
        def wrap(kind, a0, a1, y0, y1, out_, n):
            p.sheet(kind, n, 1, lambda u, v: (math.sin(a1 + (a0 - a1) * u) * r * out_, y0 + (y1 - y0) * (1 - v), -math.cos(a1 + (a0 - a1) * u) * r * out_), page="drum")
        if name != "drum_hot":
            wrap("Print", -0.62, 0.62, 0.36, 0.53, 0.98, 10)
            out.append(p)
            continue
        # A trefoil on two sides of it, between its ribs, and its lid clamped down
        for side in (0.0, math.pi):
            def on(x, y):
                a = side + x / r
                return (math.sin(a) * r * 0.981, 0.4425 + y, -math.cos(a) * r * 0.981)
            p.sheet("DarkPlastic", 18, 2, lambda u, v: on(math.cos(u * 2 * math.pi) * 0.02 * v, math.sin(u * 2 * math.pi) * 0.02 * v), flip=True)
            for blade in range(3):
                mid = math.radians(90 + 120 * blade)
                p.sheet("DarkPlastic", 10, 6, lambda u, v, mid=mid: on(math.cos(mid + (u - 0.5) * math.pi / 3) * (0.03 + 0.075 * v), math.sin(mid + (u - 0.5) * math.pi / 3) * (0.03 + 0.075 * v)), flip=True)
        p.lathe("DarkSteel", [(r * 1.0, h - 0.03), (r * 1.03, h - 0.026), (r * 1.03, h - 0.002), (r * 0.985, h + 0.003)], seg=28, sharp=30)
        out.append(p)
    return out

def generator():
    p = Prop("generator", 125)
    w = 2.2
    slate = (0.24, 0.26, 0.29)
    # The skid: two channels and cross members on rubber feet
    for z in (-0.42, 0.42):
        p.box("DarkSteel", (-w / 2, 0.04, z - 0.05), (w / 2, 0.16, z + 0.05), 0.006)
        for x in (-0.9, 0.0, 0.9):
            p.cyl("DarkPlastic", (x, 0.02, z), 0.05, 0.04, seg=14)
    for x in (-1.05, -0.35, 0.35, 1.05):
        p.box("DarkSteel", (x - 0.04, 0.06, -0.42), (x + 0.04, 0.14, 0.42), 0.004)
    # The engine
    p.box("Paint", (-0.52, 0.34, -0.22), (0.3, 0.74, 0.22), 0.014, 2)
    p.box("DarkSteel", (-0.46, 0.14, -0.16), (0.24, 0.35, 0.16), 0.02, 2)
    for i in range(4):
        x = -0.42 + i * 0.2
        p.box("DarkSteel", (x - 0.085, 0.74, -0.15), (x + 0.085, 0.86, 0.15), 0.02, 2)
        p.bolt("Steel", (x, 0.865, 0.0), "y", 0.014, 0.02)
        p.cyl("Steel", (x, 0.79, -0.18), 0.012, 0.09, axis="z", seg=8)
        p.tube("Steel", [(x, 0.79, -0.2), (x, 0.74, -0.27), (x + 0.05, 0.6, -0.27), (0.05, 0.5, -0.27)], 0.006, 6, bend=0.04)
        for z in (-0.222, 0.222):
            p.box("Paint", (x - 0.06, 0.4, z - 0.008), (x + 0.06, 0.68, z + 0.008), 0.006)
    p.box("DarkSteel", (-0.1, 0.42, -0.33), (0.22, 0.56, -0.2), 0.012)
    p.card("plate", (-0.3, 0.62, -0.2295), 0.14, 0.086)
    # The exhaust manifold, the turbo, the stack up out of it
    p.tube("DarkSteel", [(-0.46, 0.66, 0.27), (0.24, 0.66, 0.27)], 0.045, 10)
    for i in range(4):
        p.tube("DarkSteel", [(-0.42 + i * 0.2, 0.66, 0.21), (-0.42 + i * 0.2, 0.66, 0.27)], 0.032, 8)
    p.lathe("DarkSteel", [(0.0, -0.05), (0.07, -0.05), (0.1, -0.02), (0.1, 0.03), (0.07, 0.06), (0.0, 0.06)], (-0.1, 0.78, 0.31), "x", 18)
    p.tube("DarkSteel", [(-0.1, 0.84, 0.31), (-0.1, 1.06, 0.31), (-0.1, 1.2, 0.2), (-0.1, 1.6, 0.2)], 0.05, 14, bend=0.1)
    p.cyl("Steel", (-0.1, 1.36, 0.2), 0.085, 0.3, seg=18, bevel=0.02)
    p.cyl("DarkPlastic", (0.12, 0.96, 0.0), 0.09, 0.3, axis="x", seg=18, bevel=0.015)
    # The radiator in its frame, its fins, the cap, the hose
    p.box("DarkSteel", (-0.98, 0.16, -0.5), (-0.9, 1.16, 0.5), 0.01)
    for i in range(22):
        y = 0.24 + i * 0.039
        p.box("Steel", (-1.0, y, -0.43), (-0.975, y + 0.014, 0.43), 0)
    for s in (-1, 1):
        p.box("DarkSteel", (-1.01, 0.16, s * 0.47 - 0.035), (-0.97, 1.16, s * 0.47 + 0.035), 0.005)
    p.box("DarkSteel", (-1.01, 1.08, -0.5), (-0.89, 1.17, 0.5), 0.012)
    p.cyl("Steel", (-0.95, 1.185, 0.2), 0.035, 0.03, seg=14, bevel=0.005)
    p.sheet("DarkPlastic", 26, 2, lambda u, v: (-0.9 + v * 0.2, 0.62 + math.sin(u * 2 * math.pi) * (0.36 - 0.03 * v), math.cos(u * 2 * math.pi) * (0.36 - 0.03 * v)), thick=0.012)
    for k in range(7):
        with p.at((-0.76, 0.62, 0), pitch=k * 360 / 7):
            p.box("DarkSteel", (-0.004, 0.04, -0.05), (0.004, 0.3, 0.05), 0.002, yaw=28)
    p.cyl("Steel", (-0.66, 0.62, 0), 0.05, 0.36, axis="x", seg=14)
    p.tube("DarkPlastic", [(-0.9, 1.0, -0.2), (-0.75, 1.0, -0.2), (-0.6, 0.8, -0.1), (-0.5, 0.72, -0.1)], 0.03, 10, bend=0.1)
    # The alternator
    p.cyl("Plastic", (0.4, 0.54, 0), 0.25, 0.2, axis="x", seg=26, bevel=0.015, tint=slate)
    p.cyl("Paint", (0.72, 0.54, 0), 0.28, 0.5, axis="x", seg=26, bevel=0.02)
    for k in range(18):
        with p.at((0.72, 0.54, 0), pitch=k * 20):
            p.box("Paint", (-0.2, 0.275, -0.006), (0.2, 0.3, 0.006), 0.002)
    p.cyl("DarkSteel", (0.985, 0.54, 0), 0.22, 0.05, axis="x", seg=24, bevel=0.01)
    p.box("Paint", (0.5, 0.14, -0.2), (0.94, 0.3, 0.2), 0.01)
    p.box("Plastic", (0.53, 0.79, -0.17), (0.915, 1.06, 0.17), 0.012, 2, tint=GREY)
    p.box("Plastic", (0.5, 0.92, -0.52), (0.98, 1.36, -0.36), 0.012, 2, tint=GREY)
    p.box("DarkSteel", (0.7, 0.14, -0.46), (0.78, 0.94, -0.4), 0.006)
    p.card("scr_gen", (0.645, 1.255, -0.519), 0.19, 0.11, 0.003)
    p.card("plate", (0.9, 1.11, -0.5195), 0.1, 0.06)
    for k in range(3):
        dial(p, (0.8 + (k % 2) * 0.09, 1.28 - (k // 2) * 0.09, -0.52), 0.03)
    for k, t in enumerate((GREEN, RED, YELLOW, BLACK)):
        p.lathe("Plastic", [(0.0, -0.02), (0.014, -0.02), (0.016, -0.006), (0.02, 0.0)], (0.58 + k * 0.06, 1.1, -0.52), "z", 12, tint=t)
    p.lathe("Plastic", [(0.0, -0.035), (0.03, -0.035), (0.034, -0.024), (0.016, -0.018), (0.016, 0.0)], (0.9, 1.02, -0.52), "z", 16, tint=RED)
    p.tube("DarkPlastic", [(0.62, 0.95, -0.44), (0.62, 0.88, -0.4), (0.62, 0.9, -0.2), (0.62, 0.92, -0.16)], 0.018, 8, bend=0.05)
    return [p]

def pump():
    p = Prop("pump", 126)
    w = 1.2
    blue = (0.1, 0.24, 0.42)
    p.box("DarkSteel", (-w / 2, 0.0, -0.3), (w / 2, 0.06, 0.3), 0.008)
    for x in (-0.52, 0.52):
        for z in (-0.24, 0.24):
            p.bolt("Steel", (x, 0.066, z), "y", 0.02, 0.02)
    # The motor, finned, its fan cowl and its terminal box
    p.cyl("Plastic", (-0.27, 0.36, 0), 0.185, 0.46, axis="x", seg=26, bevel=0.015, tint=blue)
    for k in range(20):
        with p.at((-0.27, 0.36, 0), pitch=k * 18):
            p.box("Plastic", (-0.2, 0.18, -0.004), (0.2, 0.205, 0.004), 0.0015, tint=blue)
    p.lathe("DarkSteel", [(0.0, -0.06), (0.12, -0.06), (0.19, -0.03), (0.2, 0.06), (0.0, 0.06)], (-0.52, 0.36, 0), "x", 26)
    for s in (-1, 1):
        p.box("Plastic", (-0.42, 0.06, s * 0.13 - 0.03), (-0.12, 0.2, s * 0.13 + 0.03), 0.008, tint=blue)
    p.box("Plastic", (-0.36, 0.53, -0.08), (-0.18, 0.64, 0.08), 0.01, 2, tint=GREY)
    p.cyl("Plastic", (0.06, 0.36, 0), 0.12, 0.2, axis="x", seg=20, bevel=0.01, tint=YELLOW)
    p.lathe("Plastic", [(0.0, -0.1), (0.1, -0.1), (0.14, -0.07), (0.21, -0.06), (0.23, -0.03), (0.23, 0.03), (0.21, 0.06), (0.14, 0.07), (0.1, 0.09), (0.0, 0.09)], (0.3, 0.36, 0), "x", 30, tint=blue)
    for k in range(10):
        a = 2 * math.pi * k / 10
        p.bolt("Steel", (0.365, 0.36 + math.sin(a) * 0.175, math.cos(a) * 0.175), "x", 0.012, 0.02)
    p.box("Plastic", (0.22, 0.06, -0.1), (0.38, 0.2, 0.1), 0.008, tint=blue)
    p.tube("Plastic", [(0.3, 0.45, 0.14), (0.3, 0.76, 0.14)], 0.06, 16, tint=blue)
    flange(p, (0.3, 0.77, 0.14), 0.1, "y", "Plastic", tint=blue)
    flange(p, (0.3, 0.8, 0.14), 0.1, "y", "Steel")
    p.tube("Steel", [(0.3, 0.8, 0.14), (0.3, 1.0, 0.14)], 0.058, 16)
    p.tube("Plastic", [(0.36, 0.36, 0), (0.5, 0.36, 0)], 0.07, 16, tint=blue)
    flange(p, (0.5, 0.36, 0), 0.11, "x", "Plastic", tint=blue)
    flange(p, (0.53, 0.36, 0), 0.11, "x", "Steel")
    p.tube("Steel", [(0.53, 0.36, 0), (0.6, 0.36, 0)], 0.066, 16)
    p.tube("Steel", [(0.3, 0.62, 0.08), (0.3, 0.62, 0.03), (0.3, 0.74, 0.03), (0.3, 0.74, -0.002)], 0.008, 8, bend=0.02)
    dial(p, (0.3, 0.74, 0.0), 0.04)
    return [p]

def patch_bay(p, x0, x1, y, z, seed):
    """A panel of sockets over a switch, a lead from each to each hanging in front of them."""
    for lo, hi in ((0.002, 0.05), (0.054, 0.12), (0.124, 0.174)):
        p.box("DarkSteel", (x0, y + lo, z), (x1, y + hi, z + 0.022), 0.002, tint=WHITE if lo < 0.05 or lo > 0.1 else (0.6, 0.62, 0.66))
    tints = (BLUE, BLUE, YELLOW, GREY, BLUE, RED, GREY, YELLOW)
    top, low = y + 0.149, y + 0.026
    for k in range(12):
        x = x1 - 0.045 - k * 0.043
        for yy in (top, low):
            p.box("DarkPlastic", (x - 0.011, yy - 0.008, z - 0.001), (x + 0.011, yy + 0.008, z + 0.002), 0)
            p.box("Screen", (x - 0.004, yy + 0.011, z - 0.001), (x - 0.001, yy + 0.014, z + 0.002), 0)
        if (k * 5 + seed) % 7 == 0:
            continue
        t = tints[(k + seed) % 8]
        hang = 0.004 * ((k * 3 + seed) % 4)
        for yy in (top, low):
            p.box("Plastic", (x - 0.006, yy - 0.0055, z - 0.018), (x + 0.006, yy + 0.0055, z), 0.0015, tint=t)
        p.tube("Plastic", [(x, top, z - 0.014), (x, top - 0.004, z - 0.04 - hang), (x, low + 0.018, z - 0.044 - hang), (x, low, z - 0.014)], 0.0032, 6, bend=0.03, tint=t)
    # One lead out to the loom
    p.tube("Plastic", [(x1 - 0.02, y + 0.087, z), (x1 - 0.02, y + 0.087, z - 0.03), (x1 + 0.035, y + 0.06, z - 0.03), (x1 + 0.035, y + 0.0, z - 0.022)], 0.0042, 6, bend=0.03, tint=GREY)

def rack():
    out = []
    for n, name in enumerate(("rack_a", "rack_b")):
        p = Prop(name, 130 + n)
        w, back, h = 0.7, 0.55, 2.1
        # A cabinet: its frame, sides and roof
        p.box("DarkPlastic", (-w / 2, 0.04, -back + 0.03), (w / 2, h, back - 0.03), 0.006, 2)
        for sx in (-1, 1):
            for sz in (-1, 1):
                x, z = sx * (w / 2 - 0.03), sz * (back - 0.016)
                p.cyl("DarkSteel", (sx * (w / 2 - 0.06), 0.02, sz * (back - 0.1)), 0.022, 0.04, seg=10)
                p.box("DarkSteel", (x - 0.03, 0.05, z - 0.016), (x + 0.03, h - 0.01, z + 0.016), 0.004)
        for yaw in (0.0, 180.0):
            with p.at((0, 0, 0), yaw=yaw):
                y, z = 0.12, -back + 0.026
                x0, x1 = -w / 2 + 0.065, w / 2 - 0.065
                patched = [0.56, 1.0, 1.44] if n == 1 and yaw == 0.0 else []
                while True:
                    if patched and y >= patched[0]:
                        patch_bay(p, x0, x1, y, z - 0.012, len(patched))
                        patched.pop(0)
                        y += 0.176
                        continue
                    roll = p.rng.random()
                    u = 0.044 if roll < 0.4 else 0.088 if roll < 0.85 else 0.176
                    if y + u > h - 0.08:
                        break
                    if roll > 0.94:  # A gap, left for later
                        y += u
                        continue
                    p.box("DarkSteel", (x0, y + 0.002, z - 0.012), (x1, y + u - 0.002, z + 0.01), 0.002, tint=WHITE if roll < 0.3 else (0.6, 0.62, 0.66))
                    if u < 0.05:
                        for k in range(10):
                            p.box("DarkPlastic", (x0 + 0.07 + k * 0.034, y + 0.014, z - 0.0128), (x0 + 0.096 + k * 0.034, y + 0.03, z - 0.0115), 0)
                    else:
                        for k in range(6):
                            for r in range(int(u / 0.04)):
                                xx, yy = x0 + 0.05 + k * 0.072, y + 0.01 + r * 0.037
                                p.box("DarkPlastic", (xx, yy, z - 0.018), (xx + 0.064, yy + 0.03, z - 0.011), 0)
                                p.box("Steel", (xx + 0.006, yy + 0.004, z - 0.021), (xx + 0.012, yy + 0.026, z - 0.016), 0)
                    for k in range(p.rng.randrange(1, 4)):
                        p.box("Screen", (x0 + 0.012 + k * 0.013, y + u * 0.5 - 0.003, z - 0.0135), (x0 + 0.019 + k * 0.013, y + u * 0.5 + 0.004, z - 0.011), 0)
                    y += u
                # The loom the patch leads go down in, strapped to the upright
                if n == 1 and yaw == 0.0:
                    xx, zz = w / 2 - 0.03, -back - 0.014
                    for k, (dx, dz) in enumerate(((-0.008, 0.0), (0.008, 0.0), (0.0, -0.009))):
                        p.tube("Plastic", [(xx + dx, 0.16, zz + dz), (xx + dx, 1.94, zz + dz)], 0.0078, 7, tint=(BLUE, GREY, BLACK)[k])
                    for k in range(7):
                        p.box("DarkPlastic", (xx - 0.019, 0.24 + k * 0.27, zz - 0.019), (xx + 0.019, 0.258 + k * 0.27, zz + 0.016), 0.003)
        for k in range(3):
            p.lathe("DarkSteel", [(0.085, 0.0), (0.02, 0.004), (0.0, 0.004)], (0, h + 0.001, -0.3 + k * 0.3), seg=18)
        out.append(p)
    return out

def racking():
    p = Prop("racking", 135)
    w, back, h = 2.2, 0.55, 2.6
    navy = (0.08, 0.2, 0.5)
    for sx in (-1, 1):
        x = sx * (w / 2 - 0.045)
        for sz in (-1, 1):
            z = sz * (back - 0.04)
            p.box("Plastic", (x - 0.04, 0.0, z - 0.032), (x + 0.04, h, z + 0.032), 0.006, tint=navy)
            p.box("DarkSteel", (x - 0.06, 0.0, z - 0.05), (x + 0.06, 0.008, z + 0.05), 0.002)
            for k in range(24):
                for dx in (-0.018, 0.018):
                    p.box("DarkPlastic", (x + dx - 0.006, 0.1 + k * 0.1, z + sz * 0.032 - 0.0008), (x + dx + 0.006, 0.125 + k * 0.1, z + sz * 0.032 + 0.0008), 0)
        for k in range(5):
            s = 1 if k % 2 else -1
            p.tube("Steel", [(x, 0.2 + k * 0.46, -s * (back - 0.07)), (x, min(0.66 + k * 0.46, h - 0.1), s * (back - 0.07))], 0.014, 6)
        for y in (0.2, 2.5):
            p.tube("Steel", [(x, y, -back + 0.07), (x, y, back - 0.07)], 0.014, 6)
    for y in (0.1, 1.25, 2.4):
        for sz in (-1, 1):
            z = sz * (back - 0.04)
            p.prism("Paint", [(z - 0.025, y), (z + 0.025, y), (z + 0.025, y + 0.1), (z + 0.008, y + 0.1), (z + 0.008, y + 0.082), (z - 0.025, y + 0.082)], "x", -w / 2 + 0.085, w / 2 - 0.085, 0.003)
            for sx in (-1, 1):
                x = sx * (w / 2 - 0.088)
                p.box("Paint", (x - 0.004, y - 0.05, z - 0.03), (x + 0.004, y + 0.14, z + 0.03), 0.002)
        p.card("shelf", (-0.32, y + 0.042, -back + 0.0155), 0.17, 0.034)
    return [p]

def terminal_bench():
    p = Prop("terminal_bench", 140)
    w, back, top = 1.6, 0.4, 0.92
    paint = (0.85, 0.88, 0.92)
    p.box("DarkPlastic", (-w / 2 + 0.06, 0, -back + 0.12), (w / 2 - 0.06, 0.08, back - 0.02), 0)
    p.box("Enamel", (-w / 2 + 0.03, 0.075, -back + 0.06), (w / 2 - 0.03, top - 0.036, back), 0.006, tint=paint)
    for i in range(3):
        x0 = -w / 2 + 0.045 + i * (w - 0.09) / 3
        x1 = x0 + (w - 0.09) / 3 - 0.01
        if i == 1:
            for k in range(3):
                drawer_front(p, (x0, 0.09 + k * 0.262), (x1, 0.345 + k * 0.262), -back + 0.06, "Enamel", paint)
        else:
            p.box("Enamel", (x0, 0.09, -back + 0.044), (x1, top - 0.05, -back + 0.06), 0.005, tint=paint)
            for k in range(6):
                p.box("DarkSteel", (x0 + 0.1, 0.2 + k * 0.03, -back + 0.041), (x1 - 0.1, 0.21 + k * 0.03, -back + 0.047), 0.002)
            x = x1 - 0.04 if i == 0 else x0 + 0.04
            p.handle("DarkSteel", (x, 0.5, -back + 0.044), (x, 0.66, -back + 0.044), (0, 0, -0.026), 0.006)
    p.box("DarkPlastic", (-w / 2, top - 0.036, -back), (w / 2, top, back), 0.008, 2)
    return [p]

# On the sea's floor
def suit_rack():
    p = Prop("suit_rack", 145)
    w, back = 1.6, 0.3
    for s in (-1, 1):
        x = s * (w / 2 - 0.04)
        p.tube("DarkSteel", [(x, 0.02, -back + 0.06), (x, 0.02, back - 0.03), (x, 1.98, back - 0.03)], 0.02, 10, bend=0.05)
        p.tube("DarkSteel", [(x, 1.72, back - 0.03), (x, 1.72, back - 0.32)], 0.016, 8)
        p.tube("DarkSteel", [(x, 1.9, back - 0.03), (x, 1.9, -back + 0.13)], 0.016, 8)
    p.tube("Steel", [(-w / 2 + 0.03, 1.72, back - 0.3), (w / 2 - 0.03, 1.72, back - 0.3)], 0.016, 10)
    for k in range(6):
        z = -back + 0.15 + k * 0.08
        p.tube("DarkSteel", [(-w / 2 + 0.03, 1.915, z), (w / 2 - 0.03, 1.915, z)], 0.008, 6)
    p.box("DarkSteel", (-w / 2 + 0.04, 0.02, -back + 0.05), (w / 2 - 0.04, 0.04, back - 0.03), 0.004)
    return [p]

def chamber():
    p = Prop("chamber", 150)
    back, r = 0.85, 0.72
    axis = 0.22 + r
    shell = (0.95, 0.97, 1.0)
    for x in (-0.62, 0.45):
        p.prism("DarkSteel", [(-0.6, 0.0), (0.6, 0.0), (0.6, 0.1), (0.5, axis - 0.5), (0.3, axis - 0.64), (-0.3, axis - 0.64), (-0.5, axis - 0.5), (-0.6, 0.1)], "x", x - 0.06, x + 0.06, 0.008)
    p.lathe("Plastic", [(0.0, -1.06), (0.3, -1.04), (0.55, -0.96), (0.68, -0.84), (r, -0.7), (r, 0.66), (0.0, 0.66)], (0.0, axis, 0), "x", 40, tint=shell)
    for x in (-0.62, -0.1, 0.45):
        p.lathe("Plastic", [(0.0, -0.032), (r, -0.03), (r + 0.025, -0.024), (r + 0.025, 0.024), (r, 0.03), (0.0, 0.032)], (x, axis, 0), "x", 40, tint=shell)
    # The door end
    p.lathe("Steel", [(0.0, 0.0), (r + 0.05, 0.0), (r + 0.06, 0.01), (r + 0.06, 0.09), (r + 0.05, 0.1), (0.0, 0.1)], (0.64, axis, 0), "x", 40)
    p.lathe("Plastic", [(0.0, -0.02), (0.575, -0.02), (0.575, 0.0), (0.56, 0.03), (0.45, 0.06), (0.2, 0.095), (0.0, 0.1)], (0.755, axis, 0), "x", 36, tint=shell)
    for k in range(10):
        a = 2 * math.pi * (k + 0.5) / 10
        with p.at((0.75, axis + math.sin(a) * 0.63, math.cos(a) * 0.63), pitch=-math.degrees(a)):
            p.box("DarkSteel", (0.0, -0.035, -0.06), (0.05, 0.035, 0.05), 0.008)
            p.bolt("Steel", (0.055, 0, 0.0), "x", 0.018, 0.02)
    p.lathe("Steel", [(0.0, 0.0), (0.15, 0.0), (0.15, 0.02), (0.115, 0.03), (0.0, 0.03)], (0.825, axis + 0.24, 0), "x", 24)
    p.cyl("Glazing", (0.847, axis + 0.24, 0), 0.112, 0.02, axis="x", seg=22)
    p.cyl("DarkSteel", (0.88, axis - 0.1, 0), 0.03, 0.12, axis="x", seg=12)
    p.tube("DarkSteel", [(0.94, axis - 0.1 + 0.16 * math.sin(2 * math.pi * k / 24), 0.16 * math.cos(2 * math.pi * k / 24)) for k in range(24)], 0.014, 8, closed=True)
    for k in range(3):
        a = 2 * math.pi * k / 3 + 0.4
        p.tube("DarkSteel", [(0.94, axis - 0.1, 0), (0.94, axis - 0.1 + 0.16 * math.sin(a), 0.16 * math.cos(a))], 0.01, 6)
    p.box("Steel", (0.72, axis - 0.2, 0.6), (0.82, axis + 0.2, 0.76), 0.02, 2)
    # A viewport in each side, pipes along its top with their valves
    for s in (-1, 1):
        p.cyl("Steel", (-0.35, axis + 0.12, s * (r - 0.005)), 0.165, 0.06, axis="z", seg=24, bevel=0.01)
        p.cyl("Glazing", (-0.35, axis + 0.12, s * (r + 0.022)), 0.122, 0.012, axis="z", seg=22)
    for k, z in enumerate((-0.12, 0.0, 0.12)):
        y = axis + math.sqrt(r * r - z * z) + 0.045
        p.tube("Steel", [(-0.7, y - 0.12, z), (-0.7, y, z), (0.4 - k * 0.1, y, z), (0.4 - k * 0.1, y - 0.1, z)], 0.02, 10, bend=0.05)
        p.lathe("Plastic", [(0.0, 0.0), (0.035, 0.0), (0.04, 0.01), (0.035, 0.02), (0.0, 0.02)], (-0.3 + k * 0.22, y + 0.06, z), seg=14, tint=RED if k == 1 else BLUE)
        p.cyl("Steel", (-0.3 + k * 0.22, y + 0.03, z), 0.01, 0.06, seg=8)
    p.box("Plastic", (0.02, 0.78, -back), (0.42, 1.3, -back + 0.12), 0.014, 2, tint=GREY)
    p.box("DarkSteel", (0.14, 0.0, -back + 0.03), (0.3, 0.8, -back + 0.1), 0.006)
    p.card("scr_chamber", (0.22, 1.19, -back + 0.0005), 0.32, 0.14, 0.003)
    for k in range(3):
        dial(p, (0.1 + k * 0.12, 1.03, -back), 0.034)
        p.lathe("Plastic", [(0.0, -0.03), (0.022, -0.03), (0.024, -0.01), (0.014, 0.0)], (0.1 + k * 0.12, 0.88, -back), "z", 14, tint=[RED, GREEN, BLACK][k])
    return [p]

def tank():
    p = Prop("tank", 152)
    w, back, h = 1.8, 0.4, 1.45
    # The stand with its doors
    p.box("DarkPlastic", (-w / 2 + 0.03, 0, -back + 0.07), (w / 2 - 0.03, 0.08, back - 0.02), 0)
    p.box("DarkSteel", (-w / 2, 0.075, -back + 0.02), (w / 2, 0.7, back), 0.008)
    for i in range(3):
        x0 = -w / 2 + 0.015 + i * (w - 0.03) / 3
        x1 = x0 + (w - 0.03) / 3 - 0.008
        p.box("DarkSteel", (x0, 0.09, -back + 0.004), (x1, 0.67, -back + 0.021), 0.005)
        p.handle("Steel", (x1 - 0.05, 0.48, -back + 0.004), (x1 - 0.05, 0.62, -back + 0.004), (0, 0, -0.026), 0.0055)
    p.box("DarkPlastic", (-w / 2 - 0.004, 0.695, -back + 0.004), (w / 2 + 0.004, 0.725, back), 0.006)
    for s in (-1, 1):
        for z in (-back + 0.022, back - 0.022):
            x = s * (w / 2 - 0.014)
            p.box("DarkPlastic", (x - 0.012, 0.72, z - 0.012), (x + 0.012, h - 0.08, z + 0.012), 0.003)

    def gravel(u, v):
        x, z = (u - 0.5) * (w - 0.06), (0.5 - v) * (2 * back - 0.08)
        return (x, 0.755 + 0.035 * noise.noise(Vector((x * 3, z * 3, 1))) + 0.012 * noise.noise(Vector((x * 22, z * 22, 3))), z)
    p.sheet("Cardboard", 40, 14, gravel, tint=(0.8, 0.75, 0.62), flip=True)
    for k in range(6):
        rr = 0.06 + 0.06 * p.rng.random()
        p.cushion("Rubble", (-0.7 + k * 0.28 + 0.05 * p.rng.random(), 0.77, -0.1 + 0.25 * p.rng.random()), (rr * 2, rr * 1.4, rr * 1.6), k=2.2, cuts=3, wrinkle=0.05, seed=k * 3.0, yaw=k * 50)
    p.box("DarkPlastic", (-w / 2 - 0.004, h - 0.09, -back + 0.004), (w / 2 + 0.004, h - 0.01, back), 0.01, 2)
    p.box("DarkPlastic", (-0.5, h - 0.012, -0.16), (0.5, h, 0.16), 0.004)
    p.tube("DarkPlastic", [(w / 2 - 0.12, h - 0.08, back - 0.06), (w / 2 - 0.12, 0.85, back - 0.06)], 0.02, 10)
    return [p]

# Mirrors
def mirrors():
    """What is round a mirror; the glass is the game's (FacilityFurniture), for what it shows."""
    # A metre across and a metre high about its own middle, its back at z 0
    a = Prop("mirror_frame", 142)
    for lo, hi in (((-0.5, -0.5), (0.5, -0.485)), ((-0.5, 0.485), (0.5, 0.5)), ((-0.5, -0.5), (-0.485, 0.5)), ((0.485, -0.5), (0.5, 0.5))):
        a.box("Steel", (lo[0], lo[1], -0.026), (hi[0], hi[1], 0.0), 0.003)
    a.box("DarkSteel", (-0.488, -0.488, -0.012), (0.488, 0.488, -0.002), 0)
    # Under a wide one
    b = Prop("mirror_shelf", 143)
    b.box("Steel", (-0.5, 0.0, -0.11), (0.5, 0.014, 0.0), 0.004)
    for x in (-0.4, 0.4):
        b.box("Steel", (x - 0.008, -0.05, -0.08), (x + 0.008, 0.002, 0.0), 0.003)
    return [a, b]

if __name__ == "__main__":
    export([reception, seat, plant_pot, noticeboard, desk, cabinet, console, wallscreen, lab_bench, fume_hood, bed, bunk, table, counter, cooker, fridge, basin,
            toilet, shower, med_bed, shelving, stored, pallet, workbench, loose, drum, generator, pump, rack, racking, terminal_bench, mirrors, suit_rack, chamber, tank,
            clutter], "furniture")
