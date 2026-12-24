"""The small things in the facilities' rooms"""

import math

from mathutils import Vector, noise

from parts import *  # noqa: F403
from proplib import Prop

def stored():
    """Each about its foot's middle, its front towards -z."""
    a = Prop("carton_a", 100)
    carton(a, (-0.2, 0, -0.15), (0.2, 0.28, 0.15))
    b = Prop("carton_b", 101)
    carton(b, (-0.15, 0, -0.15), (0.15, 0.2, 0.15), tint=(0.85, 0.82, 0.78))
    # A stacking tote with its lid, ribbed
    c = Prop("tote", 102)
    c.prism("Plastic", [(-0.17, 0.0), (0.17, 0.0), (0.19, 0.25), (-0.19, 0.25)], "x", -0.26, 0.26, 0.012, 2, tint=BLUE)
    c.box("Plastic", (-0.285, 0.25, -0.205), (0.285, 0.275, 0.205), 0.008, 2, tint=(0.25, 0.27, 0.3))
    for x in (-0.16, 0.0, 0.16):
        for s in (-1, 1):
            c.box("Plastic", (x - 0.012, 0.03, s * 0.184 - 0.008), (x + 0.012, 0.245, s * 0.184 + 0.008), 0.003, pitch=s * 4.5, tint=BLUE)
    c.card("tote", (-0.08, 0.135, -0.1805), 0.11, 0.055, 0.003, pitch=-4.5)
    d = Prop("toolbox", 103)
    d.prism("Plastic", [(-0.11, 0.0), (0.11, 0.0), (0.11, 0.15), (0.05, 0.21), (-0.05, 0.21), (-0.11, 0.15)], "x", -0.24, 0.24, 0.006, tint=RED)
    d.box("DarkSteel", (-0.243, 0.142, -0.113), (0.243, 0.15, 0.113), 0.002)
    d.handle("DarkSteel", (-0.1, 0.21, 0), (0.1, 0.21, 0), (0, 0.045, 0), 0.009)
    for x in (-0.14, 0.14):
        d.box("Steel", (x - 0.018, 0.115, -0.12), (x + 0.018, 0.17, -0.108), 0.003)
    e = Prop("jerrycan", 104)
    olive = (0.22, 0.26, 0.16)
    e.box("Plastic", (-0.17, 0.0, -0.08), (0.17, 0.4, 0.08), 0.03, 3, tint=olive)
    e.tube("Plastic", [(-0.12, 0.39, 0), (-0.12, 0.46, 0), (0.05, 0.46, 0), (0.05, 0.39, 0)], 0.012, 8, bend=0.03, tint=olive)
    e.cyl("DarkSteel", (0.12, 0.415, 0), 0.028, 0.04, seg=14, bevel=0.004)
    for s in (-1, 1):
        e.box("Plastic", (-0.1, 0.1, s * 0.08 - 0.006), (0.1, 0.3, s * 0.08 + 0.006), 0.005, tint=olive)
    f = Prop("cans", 105)
    for i, (x, z) in enumerate(((-0.11, 0.05), (0.02, 0.06), (0.13, 0.03), (-0.04, -0.08), (0.09, -0.09))):
        r, h = 0.052, 0.12 if i % 2 else 0.15
        f.lathe("Plastic", [(0.0, 0.0), (r, 0.0), (r, 0.006), (r * 0.96, 0.01), (r * 0.96, h - 0.01), (r, h - 0.006), (r, h), (r * 0.9, h), (r * 0.9, h - 0.006), (0.0, h - 0.006)],
                (x, 0, z), seg=14, tint=[BLUE, RED, GREY][i % 3])
    g = Prop("sacks", 106)
    for i, (x, y, z, yaw) in enumerate(((-0.13, 0.07, 0.0, 4), (0.16, 0.07, 0.01, -6), (0.02, 0.19, 0.0, 12))):
        g.cushion("Bedding", (x, y, z), (0.32, 0.14, 0.46), k=3.6, cuts=5, pinch=0.35, wrinkle=0.02, yaw=yaw, seed=i * 3.0, tint=(0.75, 0.65, 0.5))
    return [a, b, c, d, e, f, g]

def bin_():
    p = Prop("bin", 200)
    p.lathe("DarkPlastic", [(0.0, 0.0), (0.11, 0.0), (0.115, 0.005), (0.145, 0.3), (0.15, 0.305), (0.15, 0.315), (0.14, 0.315), (0.108, 0.012), (0.0, 0.012)], seg=22)
    for k in range(8):
        p.cushion("Paper", (0.06 * math.cos(k * 1.3), 0.05 + 0.026 * k, 0.06 * math.sin(k * 1.3)), (0.09, 0.08, 0.085), k=2.1, cuts=2, wrinkle=0.06, seed=k * 2.0, yaw=k * 40)
    return p

def extinguisher():
    p = Prop("extinguisher", 201)  # on its bracket on the wall
    p.box("DarkSteel", (-0.04, 0.85, -0.02), (0.04, 1.2, 0.0), 0.003)
    p.lathe("Plastic", [(0.0, 0.0), (0.07, 0.0), (0.078, 0.012), (0.078, 0.37), (0.06, 0.42), (0.025, 0.445), (0.0, 0.445)], (0, 0.76, -0.1), seg=22, tint=RED)
    p.sheet("Print", 10, 1, lambda u, v: (math.sin((0.5 - u) * 2.1) * 0.0788, 1.075 - v * 0.15, -0.1 - math.cos((0.5 - u) * 2.1) * 0.0788), page="extinguisher")
    p.cyl("Steel", (0, 1.225, -0.1), 0.018, 0.05, seg=12)
    p.box("DarkSteel", (-0.012, 1.24, -0.2), (0.012, 1.252, -0.08), 0.003, pitch=10)
    p.box("DarkSteel", (-0.012, 1.262, -0.2), (0.012, 1.274, -0.08), 0.003, pitch=-6)
    p.tube("DarkPlastic", [(0.02, 1.22, -0.1), (0.1, 1.2, -0.1), (0.1, 0.98, -0.11), (0.085, 0.86, -0.12)], 0.011, 8, bend=0.06)
    p.lathe("DarkPlastic", [(0.0, 0.0), (0.022, 0.0), (0.012, 0.09), (0.0, 0.09)], (0.083, 0.78, -0.125), seg=10)
    return p

def first_aid():
    p = Prop("first_aid", 202)
    p.box("Plastic", (-0.18, 1.3, -0.12), (0.18, 1.64, 0.0), 0.012, 2)
    p.card("cross", (-0.02, 1.47, -0.1195), 0.19, 0.19)
    p.box("DarkSteel", (0.15, 1.45, -0.128), (0.17, 1.5, -0.118), 0.003)
    return p

def clock():
    """Its hands about its own middle, upright, for the game to turn."""
    p = Prop("clock", 203)
    y = 2.15
    p.lathe("DarkPlastic", [(0.0, -0.02), (0.14, -0.02), (0.143, -0.04), (0.155, -0.036), (0.158, -0.01), (0.152, 0.0), (0.0, 0.0)], (0, y, 0), "z", 36)
    p.card("clock", (0, y, -0.0195), 0.284, 0.284, 0.002, round_=36)
    p.cyl("DarkPlastic", (0, y, -0.027), 0.006, 0.013, axis="z", seg=12)
    hands = []
    for name, long, wide, z in (("clock_hour", 0.066, 0.0055, -0.0245), ("clock_minute", 0.104, 0.004, -0.0285)):
        h = Prop(name, 203)
        h.prism("DarkPlastic", [(-wide, -0.022), (wide, -0.022), (wide * 0.6, long), (-wide * 0.6, long)], "z", z - 0.001, z + 0.001, 0)
        hands.append(h)
    return [p] + hands

def trolley():
    p = Prop("trolley", 205)
    for s in (-1, 1):
        for z in (-0.2, 0.2):
            swivel_wheel(p, (s * 0.33, 0, z), 0.045)
            p.tube("Steel", [(s * 0.36, 0.11, z), (s * 0.36, 0.88, z)], 0.012, 8)
    for y in (0.13, 0.48, 0.82):
        p.box("Steel", (-0.37, y, -0.23), (0.37, y + 0.012, 0.23), 0.003)
        for lo, hi in (((-0.37, -0.232), (0.37, -0.226)), ((-0.37, 0.226), (0.37, 0.232)), ((-0.372, -0.23), (-0.366, 0.23)), ((0.366, -0.23), (0.372, 0.23))):
            p.box("Steel", (lo[0], y, lo[1]), (hi[0], y + 0.05, hi[1]), 0.002)
    p.tube("DarkPlastic", [(0.36, 0.86, -0.2), (0.44, 0.93, -0.2), (0.44, 0.93, 0.2), (0.36, 0.86, 0.2)], 0.013, 8, bend=0.04)
    bottle(p, (-0.2, 0.832, 0.05), 0.04, 0.2, cap=BLUE)
    bottle(p, (-0.1, 0.832, 0.1), 0.035, 0.16, tint=(0.5, 0.3, 0.12), cap=BLACK)
    carton(p, (0.02, 0.832, -0.1), (0.22, 0.94, 0.08), tape=False, tint=(0.7, 0.9, 1))
    # Towels, folded
    for i in range(4):
        p.box("Bedding", (-0.24 + 0.004 * (i % 2), 0.4935 + 0.027 * i, -0.13), (0.02 + 0.004 * (i % 3), 0.5185 + 0.027 * i, 0.13), 0.011, 3, tint=(0.62, 0.68, 0.72))
    carton(p, (0.1, 0.4925, -0.12), (0.31, 0.6, 0.06), tape=False, tint=(0.95, 0.93, 0.86))
    return p

def mop_bucket():
    p = Prop("mop_bucket", 206)
    p.lathe("Plastic", [(0.0, 0.05), (0.13, 0.05), (0.14, 0.06), (0.17, 0.32), (0.18, 0.325), (0.18, 0.34), (0.165, 0.34), (0.13, 0.07), (0.0, 0.07)], seg=24, oval=(1.25, 0.85), tint=YELLOW)
    for x in (-0.11, 0.11):
        for z in (-0.07, 0.07):
            p.cyl("DarkPlastic", (x, 0.026, z), 0.025, 0.02, axis="x", seg=10)
    p.tube("Wood", [(0.05, 0.12, 0.0), (0.22, 1.35, 0.12)], 0.011, 8)
    for k in range(1, 15):
        a = k * 0.45
        p.tube("Bedding", [(0.055, 0.165 + 0.002 * k, 0.004), (0.05 + 0.05 * math.cos(a), 0.13, 0.05 * math.sin(a)), (0.04 + 0.09 * math.cos(a), 0.074, 0.07 * math.sin(a))], 0.008, 4)
    return p

def gas_bottles():
    p = Prop("gas_bottles", 207)  # two, chained to the wall
    for x, t in ((-0.14, (0.3, 0.32, 0.34)), (0.14, GREEN)):
        p.lathe("Plastic", [(0.0, 0.0), (0.105, 0.0), (0.115, 0.01), (0.115, 1.2), (0.1, 1.29), (0.06, 1.35), (0.035, 1.37), (0.035, 1.4), (0.0, 1.4)], (x, 0, -0.14), seg=24, tint=t)
        p.sheet("Print", 10, 1, lambda u, v, x=x: (x + math.sin((0.5 - u) * 1.9) * 0.117, 1.14 - v * 0.13, -0.14 - math.cos((0.5 - u) * 1.9) * 0.117), page="gas")
        p.cyl("Steel", (x, 1.43, -0.14), 0.016, 0.07, seg=10)
        p.cyl("Steel", (x, 1.475, -0.14), 0.035, 0.016, seg=12, bevel=0.003)
        p.cyl("Steel", (x, 1.43, -0.17), 0.011, 0.05, axis="z", seg=8)
    p.box("DarkSteel", (-0.3, 0.88, -0.025), (0.3, 0.94, 0.0), 0.004)
    p.tube("Steel", [(-0.29, 0.91, -0.02), (-0.27, 0.9, -0.22), (-0.14, 0.89, -0.262), (0.0, 0.895, -0.245), (0.14, 0.89, -0.262), (0.27, 0.9, -0.22), (0.29, 0.91, -0.02)], 0.007, 6, bend=0.06)
    return p

def cable_reel():
    p = Prop("cable_reel", 208)
    for s in (-1, 1):
        p.cyl("Wood", (s * 0.15, 0.3, 0), 0.3, 0.03, axis="x", seg=28, bevel=0.004)
        p.cyl("DarkSteel", (s * 0.168, 0.3, 0), 0.05, 0.008, axis="x", seg=14)
    prof = [(0.0, -0.137), (0.12, -0.136)]
    for k in range(9):
        prof += [(0.2, -0.135 + k * 0.03), (0.215, -0.12 + k * 0.03)]
    prof += [(0.2, 0.136), (0.0, 0.137)]
    p.lathe("DarkPlastic", prof, (0, 0.3, 0), "x", 26, sharp=70)
    return p

def ladder():
    p = Prop("step_ladder", 209)  # folded, leaning on the wall
    with p.at((0, 0.01, -0.42), pitch=10):
        for z, high in ((0.0, 1.95), (0.07, 1.8)):
            for s in (-1, 1):
                p.box("Steel", (s * 0.21 - 0.012, 0.0, z - 0.028), (s * 0.21 + 0.012, high, z + 0.028), 0.004)
                p.box("DarkPlastic", (s * 0.21 - 0.016, 0.0, z - 0.032), (s * 0.21 + 0.016, 0.05, z + 0.032), 0.004)
            for k in range(6):
                p.box("Steel", (-0.2, 0.28 + k * 0.28, z - 0.03), (0.2, 0.3 + k * 0.28, z + 0.03), 0.003)
        p.box("Paint", (-0.23, 1.93, -0.05), (0.23, 1.97, 0.06), 0.008)
    return p

def cone():
    p = Prop("cone", 210)
    orange = (1.0, 0.25, 0.04)
    p.box("DarkPlastic", (-0.17, 0.0, -0.17), (0.17, 0.025, 0.17), 0.008)
    p.lathe("Plastic", [(0.0, 0.02), (0.125, 0.02), (0.118, 0.06), (0.03, 0.5), (0.02, 0.51), (0.0, 0.51)], seg=20, tint=orange)
    p.lathe("Paper", [(0.0, 0.22), (0.089, 0.22), (0.065, 0.34), (0.0, 0.34)], seg=20)
    return p

def whiteboard():
    p = Prop("whiteboard", 211)
    p.box("Steel", (-0.8, 1.0, -0.02), (0.8, 1.95, 0.0), 0.004)
    p.card("whiteboard", (0, 1.475, -0.0185), 1.55, 0.9)
    p.box("Steel", (-0.5, 0.985, -0.09), (0.5, 0.998, 0.0), 0.003)
    for k, t in enumerate((RED, BLUE, BLACK)):
        p.cyl("Plastic", (-0.3 + k * 0.16, 1.006, -0.06), 0.008, 0.12, axis="x", seg=8, tint=t)
    p.box("DarkPlastic", (0.25, 0.998, -0.08), (0.4, 1.03, -0.03), 0.005)
    return p

def water_cooler():
    p = Prop("water_cooler", 212)
    p.box("Plastic", (-0.15, 0.0, -0.3), (0.15, 1.0, 0.0), 0.015, 2)
    p.box("DarkPlastic", (-0.12, 0.66, -0.305), (0.12, 0.92, -0.2), 0.01)
    for x, t in ((-0.05, BLUE), (0.05, RED)):
        p.box("Plastic", (x - 0.015, 0.84, -0.325), (x + 0.015, 0.87, -0.29), 0.004, tint=t)
    p.box("Steel", (-0.1, 0.655, -0.33), (0.1, 0.67, -0.2), 0.003)
    p.lathe("Plastic", [(0.0, 0.0), (0.05, 0.0), (0.05, 0.04), (0.13, 0.08), (0.135, 0.1), (0.135, 0.2), (0.125, 0.21), (0.135, 0.22), (0.135, 0.36), (0.12, 0.39), (0.0, 0.4)],
            (0, 1.0, -0.15), seg=24, tint=(0.35, 0.55, 0.75))
    return p

def vending():
    """A cabinet, its shelves behind a pane, and what is sold in it: six to a shelf, 90 mm apart."""
    p = Prop("vending", 213)
    x0, x1, y0, y1 = -0.385, 0.165, 0.6, 1.6  # the opening
    inside = (0.78, 0.8, 0.82)
    front, depth = -0.78, 0.5
    case = (0.2, 0.21, 0.23)
    # Round the goods, and what keeps them cold behind and below
    p.box("Plastic", (-0.45, 0.04, front), (x0, 1.63, 0.0), 0.008, 2, tint=case)
    p.box("Plastic", (x1, 0.04, front), (0.45, 1.63, 0.0), 0.008, 2, tint=case)
    p.box("Plastic", (-0.45, 1.6, front), (0.45, 1.85, 0.0), 0.008, 2, tint=case)
    p.box("Plastic", (x0, 0.04, front), (x1, y0, 0.0), 0, tint=case)
    p.box("Plastic", (x0, y0, front + depth), (x1, y1, -0.002), 0, tint=inside)
    for lo, hi in (((x0, y0, front + 0.03), (x0 + 0.004, y1, front + depth)), ((x1 - 0.004, y0, front + 0.03), (x1, y1, front + depth)),
                   ((x0 + 0.004, y0, front + 0.03), (x1 - 0.004, y0 + 0.004, front + depth)), ((x0 + 0.004, y1 - 0.004, front + 0.03), (x1 - 0.004, y1, front + depth))):
        p.box("Plastic", lo, hi, 0, tint=inside)
    # Lit from over its top shelf and up both sides
    p.box("Screen", (x0 + 0.03, y1 - 0.022, front + 0.05), (x1 - 0.03, y1 - 0.004, front + 0.08), 0.003, tint=(4.0, 2.6, 1.9))
    for x in (x0 + 0.006, x1 - 0.012):
        p.box("Screen", (x, y0 + 0.02, front + 0.045), (x + 0.006, y1 - 0.02, front + 0.056), 0.002, tint=(4.0, 2.6, 1.9))
    for x in (-0.38, 0.38):
        for z in (-0.7, -0.08):
            p.cyl("DarkPlastic", (x, 0.02, z), 0.028, 0.04, seg=10)
    for r in range(5):
        y = y0 + 0.03 + r * 0.196
        p.box("Steel", (x0 + 0.004, y - 0.006, front + 0.06), (x1 - 0.004, y, front + depth), 0)
        p.box("DarkPlastic", (x0 + 0.004, y - 0.026, front + 0.046), (x1 - 0.004, y + 0.004, front + 0.06), 0.002)
        p.card("vend_price", ((x0 + x1) / 2, y - 0.011, front + 0.0465), 0.538, 0.025, 0.001)
        # Coils that push them out
        for k in range(6):
            x = x0 + 0.05 + k * 0.09
            p.tube("Steel", [(x + 0.036 * math.cos(j * 0.9), y + 0.04 + 0.036 * math.sin(j * 0.9), front + 0.072 + j * 0.013) for j in range(30)], 0.0012, 3)
    # Its pane in a frame
    p.box("Glass", (x0, y0, front + 0.008), (x1, y1, front + 0.013), 0)
    for lo, hi in (((x0 - 0.02, y0 - 0.02), (x1 + 0.02, y0 + 0.012)), ((x0 - 0.02, y1 - 0.012), (x1 + 0.02, y1 + 0.02)), ((x0 - 0.02, y0 + 0.012), (x0 + 0.012, y1 - 0.012)), ((x1 - 0.012, y0 + 0.012), (x1 + 0.02, y1 - 0.012))):
        p.box("DarkPlastic", (lo[0], lo[1], front - 0.012), (hi[0], hi[1], front + 0.016), 0.004)
    # The sign over it, lit, in a steel frame
    p.box("Steel", (-0.44, 1.645, front - 0.014), (0.44, 1.825, front + 0.004), 0.005, 2)
    p.card("scr_vend", (0, 1.735, front - 0.0135), 0.855, 0.16, 0.002)
    # What is paid at, and where it drops
    p.box("DarkPlastic", (0.205, 0.86, front - 0.012), (0.415, 1.56, front + 0.005), 0.005)
    p.card("scr_ready", (0.31, 1.49, front - 0.0115), 0.16, 0.08)
    p.card("vend_keys", (0.31, 1.31, front - 0.0115), 0.16, 0.21)
    p.box("Steel", (0.24, 1.08, front - 0.018), (0.38, 1.16, front - 0.01), 0.003)
    p.box("DarkPlastic", (0.3, 1.095, front - 0.0192), (0.306, 1.145, front - 0.0175), 0)
    p.box("Steel", (0.245, 0.9, front - 0.016), (0.375, 1.0, front - 0.01), 0.003)
    p.box("DarkPlastic", (0.255, 0.91, front - 0.0175), (0.365, 0.985, front - 0.0155), 0)
    p.box("Steel", (-0.36, 0.19, front - 0.008), (0.14, 0.45, front + 0.005), 0.006, 2)
    p.box("DarkPlastic", (-0.335, 0.215, front - 0.013), (0.115, 0.425, front - 0.006), 0.005)
    p.box("Glazing", (-0.32, 0.23, front - 0.0165), (0.1, 0.41, front - 0.0125), 0.003)
    p.box("Steel", (-0.2, 0.385, front - 0.024), (-0.02, 0.398, front - 0.016), 0.003)
    out = [p]
    for k, letter in enumerate("abcd"):
        c = Prop("vend_can_" + letter, 600 + k)
        r, h = 0.032, 0.116
        c.lathe("Steel", [(0.0, 0.006), (r * 0.72, 0.004), (r * 0.8, 0.0), (r * 0.98, 0.008), (r * 0.98, h - 0.012), (r * 0.8, h - 0.002), (r * 0.8, h), (r * 0.74, h), (r * 0.72, h - 0.004), (0.0, h - 0.004)], seg=16)
        c.sheet("Print", 14, 1, lambda u, v: (math.sin((0.25 - u) * 2 * math.pi) * r, h * 0.885 - v * h * 0.8, -math.cos((0.25 - u) * 2 * math.pi) * r), page="can_" + letter)
        out.append(c)
    for k, letter in enumerate("abcd"):
        # A packet, blown up, flat at its ends
        c = Prop("vend_pack_" + letter, 610 + k)
        deep = (0.02, 0.015, 0.011, 0.009)[k]

        def skin(u, v, side):
            end = min(v, 1 - v) / 0.075
            full = min(1.0, max(0.0, end - 1.0) / 2.6) ** 0.55 * (1 - abs(2 * u - 1) ** 3.2)
            wide = 0.076 * (1 - 0.06 * math.sin(v * math.pi))
            fold = 0.0012 * math.sin(u * 19 + v * 9 + k) * full
            return ((0.5 - u) * wide, 0.128 * (1 - v), side * (0.0006 + deep * full + fold))
        c.sheet("Print", 8, 12, lambda u, v: skin(u, v, -1), page="pack_" + letter)
        c.sheet("Print", 5, 8, lambda u, v: skin(1 - u, v, 1), page="pack_" + letter)
        out.append(c)
    return out

def sofa():
    p = Prop("sofa", 214)
    for k in (-1, 1):
        p.cushion("Fabric", (k * 0.4, 0.36, -0.06), (0.78, 0.2, 0.62), k=5, cuts=6, sag=0.025, wrinkle=0.01, seed=k * 2.0)
        p.cushion("Fabric", (k * 0.4, 0.63, 0.24), (0.76, 0.46, 0.22), k=4.5, cuts=6, wrinkle=0.012, pitch=12, seed=k * 3.0 + 9)
        p.cushion("Fabric", (k * 0.89, 0.42, 0.0), (0.2, 0.5, 0.86), k=5, cuts=5, wrinkle=0.006, seed=k + 20.0)
    p.box("Fabric", (-0.82, 0.1, -0.36), (0.82, 0.27, 0.4), 0.02, 2)
    p.box("Fabric", (-0.82, 0.25, 0.3), (0.82, 0.78, 0.42), 0.04, 3)
    for x in (-0.82, 0.82):
        for z in (-0.32, 0.36):
            p.cyl("Wood", (x, 0.05, z), 0.022, 0.1, seg=10, r2=0.03)
    return p

def sofa_pillow():
    """Leant on a sofa's back, its colour the site's."""
    p = Prop("sofa_pillow", 218)
    p.cushion("Bedding", (0.0, 0.0, 0.0), (0.42, 0.14, 0.36), k=3.2, cuts=5, pinch=0.6, wrinkle=0.02, pitch=-62)
    return p

def papers_floor():
    """Let fall: some face down, their corners lifting, and a clipboard."""
    p = Prop("papers_floor", 215)
    for k in range(11):
        a, d = k * 2.4 + p.rng.random(), 0.1 + 0.5 * p.rng.random()
        curl, corner, down = 0.012 + 0.03 * p.rng.random(), p.rng.randrange(4), k in (2, 6, 9)
        with p.at((math.cos(a) * d * 1.15, 0.001 + k * 0.0007, math.sin(a) * d), yaw=p.rng.random() * 360):
            def leaf(u, v, k=k, curl=curl, corner=corner):
                cu, cv = (u if corner & 1 else 1 - u), (v if corner & 2 else 1 - v)
                lift = curl * max(0.0, cu + cv - 1.25) ** 1.6 * 2.0 + 0.004 * abs(noise.noise(Vector((u * 2.2, v * 2.2, k * 3.0))))
                return ((0.5 - u) * 0.21, 0.002 + lift, (0.5 - v) * 0.297)
            if down:
                p.sheet("Paper", 5, 6, leaf)
            else:
                p.sheet("Print", 5, 6, leaf, page=PAGES[k % len(PAGES)])
    with p.at((-0.2, 0.009, 0.12), yaw=24):
        p.box("Wood", (-0.118, 0.0, -0.165), (0.118, 0.005, 0.165), 0.004, 2, tint=(0.62, 0.42, 0.26))
        p.card("page_check", (0, 0.005, -0.006), 0.205, 0.29, 0.0012, flat=True)
        p.box("Steel", (-0.055, 0.005, 0.13), (0.055, 0.012, 0.158), 0.003)
        p.cyl("Steel", (0, 0.014, 0.145), 0.005, 0.09, axis="x", seg=8)
    out = [p]
    # And one by itself, two ways
    for k, name in enumerate(("paper_a", "paper_b")):
        q = Prop(name, 216 + k)

        def alone(u, v, k=k):
            cu, cv = (u if k else 1 - u), (1 - v if k else v)
            return ((0.5 - u) * 0.21, 0.0015 + (0.022 + 0.02 * k) * max(0.0, cu + cv - 1.2) ** 1.6 * 2.0 + 0.003 * abs(noise.noise(Vector((u * 2.2, v * 2.2, k * 5.0)))), (0.5 - v) * 0.297)
        q.sheet("Print", 5, 6, alone, page=PAGES[k])
        out.append(q)
    return out

def chair_fallen():
    p = Prop("chair_fallen", 216)
    with p.at((0.0, 0.31, 0.0), yaw=30, roll=90):
        chair(p, (0, -0.45, 0), 1)
    return p

def bench():
    p = Prop("bench", 217)  # a changing room's, slatted
    for z in (-0.12, 0.0, 0.12):
        p.box("Wood", (-0.7, 0.42, z - 0.05), (0.7, 0.45, z + 0.05), 0.008, 2)
    for x in (-0.55, 0.55):
        p.tube("DarkSteel", [(x, 0.01, -0.15), (x, 0.41, -0.15), (x, 0.41, 0.15), (x, 0.01, 0.15)], 0.016, 8, bend=0.05)
    return p

def blinds():
    """Over a window inside (FacilityLayout::Window), hung from its rail at y 0 against the wall at z 0: let half down, and down with some
    of its slats gone or hanging."""
    out = []
    w = 2.3
    for name, long, gone in (("blind_a", 0.6, 0), ("blind_b", 1.18, 5)):
        p = Prop(name, 230 + gone)
        p.box("Plastic", (-w / 2, -0.045, -0.045), (w / 2, 0.0, 0.0), 0.004, tint=(0.8, 0.8, 0.77))
        n = int((long - 0.06) / 0.034)
        lost = set(p.rng.sample(range(3, n - 2), gone)) if gone else set()
        for k in range(n):
            if k in lost:
                continue
            y = -0.06 - k * 0.034
            hang = p.rng.uniform(3, 9) * p.rng.choice((-1, 1)) if gone and p.rng.random() < 0.12 else 0.0
            with p.at((0, y, -0.026), pitch=-38, roll=hang * 0.35):
                p.box("Plastic", (-w / 2 + 0.01, -0.0008, -0.016), (w / 2 - 0.01, 0.0008, 0.016), 0, tint=(0.84, 0.83, 0.79))
        for x in (-0.8, 0.0, 0.8):
            p.cyl("Plastic", (x, -0.053 - n * 0.017, -0.026), 0.0012, n * 0.034 + 0.02, seg=4, tint=(0.7, 0.7, 0.68))
        p.box("Plastic", (-w / 2 + 0.01, -0.075 - n * 0.034, -0.038), (w / 2 - 0.01, -0.058 - n * 0.034, -0.014), 0.003, tint=(0.8, 0.8, 0.77))
        p.tube("Plastic", [(-w / 2 + 0.08, -0.04, -0.048), (-w / 2 + 0.085, -0.5, -0.05), (-w / 2 + 0.08, -0.9, -0.047)], 0.0016, 5)
        out.append(p)
    return out

def supplies():
    """Where things are left to be found (FacilityMap: kStands, whose heights these are), each against a wall at its back, z 0.225."""
    paint = (0.62, 0.68, 0.66)
    # A low steel cupboard, one of its doors stood open on its shelf
    a = Prop("supply_cupboard", 240)
    w, h, b, t = 0.88, 0.86, 0.22, 0.016
    a.box("Enamel", (-w / 2, 0.05, b - t), (w / 2, h - 0.02, b), 0.002, tint=paint)
    for s in (-1, 1):
        a.box("Enamel", (s * (w / 2 - t / 2) - t / 2, 0.05, -b + 0.02), (s * (w / 2 - t / 2) + t / 2, h - 0.02, b), 0.003, tint=paint)
        a.box("DarkSteel", (s * 0.38 - 0.03, 0.0, -b + 0.05), (s * 0.38 + 0.03, 0.05, b - 0.03), 0.004)
        for y in (0.2, 0.7):
            a.cyl("Steel", (s * (w / 2 - 0.004), y, -b + 0.014), 0.007, 0.06, seg=8)
    a.box("Enamel", (-w / 2, 0.05, -b + 0.02), (w / 2, 0.068, b), 0.003, tint=paint)
    a.box("Wood", (-w / 2 - 0.006, h - 0.02, -b), (w / 2 + 0.006, h, b + 0.003), 0.005, 2)
    a.box("Steel", (-w / 2 + t, 0.44, -b + 0.05), (w / 2 - t, 0.452, b - t), 0.002)
    a.box("Enamel", (-0.008, 0.068, -b + 0.022), (0.008, h - 0.02, -b + 0.04), 0.002, tint=paint)
    doors = ((-1, 0.0), (1, 108.0))
    for s, turn_ in doors:
        with a.at((s * (w / 2 - 0.004), 0.0, -b + 0.014), yaw=-s * turn_):
            x0, x1 = sorted((0.0, -s * (w / 2 - 0.008)))
            a.box("Enamel", (x0, 0.072, -0.013), (x1, h - 0.026, 0.003), 0.004, tint=paint)
            a.handle("Steel", (-s * 0.39, 0.5, -0.013), (-s * 0.39, 0.62, -0.013), (0, 0, -0.024), 0.005)
            for k in range(4):
                a.box("DarkSteel", (min(-s * 0.12, -s * 0.3), 0.15 + k * 0.022, -0.0142), (max(-s * 0.12, -s * 0.3), 0.158 + k * 0.022, -0.0125), 0)
    carton(a, (-0.36, 0.068, -0.1), (-0.06, 0.26, 0.16))
    binder(a, (0.1, 0.068, -0.08), BLUE)
    binder(a, (0.18, 0.068, -0.08), RED, page="binder_c")
    # A side table
    c = Prop("supply_table", 241)
    w, h = 0.88, 0.74
    c.box("Wood", (-w / 2, h - 0.028, -b), (w / 2, h, b), 0.006, 2)
    for x in (-w / 2 + 0.035, w / 2 - 0.035):
        for z in (-b + 0.03, b - 0.03):
            c.box("DarkSteel", (x - 0.0145, 0.012, z - 0.0145), (x + 0.0145, h - 0.028, z + 0.0145), 0.002)
            c.cyl("DarkPlastic", (x, 0.008, z), 0.018, 0.016, seg=10, bevel=0.002)
        c.box("DarkSteel", (x - 0.01, 0.15, -b + 0.04), (x + 0.01, 0.17, b - 0.04), 0.002)
    c.box("DarkSteel", (-w / 2 + 0.04, 0.15, -0.012), (w / 2 - 0.04, 0.17, 0.012), 0.002)
    c.box("Plastic", (-w / 2 + 0.06, h - 0.14, -b + 0.034), (-0.02, h - 0.028, b - 0.05), 0.003, tint=GREY)
    drawer_front(c, (-w / 2 + 0.06, h - 0.145), (-0.02, h - 0.032), -b + 0.03, "Plastic", GREY, label=False)
    papers(c, (0.3, h + 0.0005, 0.05), 5, 12)
    mug(c, (0.35, h, -0.13), yaw=40)
    # A rolling tool chest
    e = Prop("supply_chest", 242)
    w, h = 0.8, 0.84
    for s in (-1, 1):
        for z in (-0.15, 0.15):
            swivel_wheel(e, (s * 0.33, 0, z), 0.045)
    e.box("Enamel", (-w / 2, 0.11, -b + 0.03), (w / 2, h - 0.03, b), 0.008, 2, tint=RED)
    tall = (0.15, 0.15, 0.13, 0.1, 0.1)
    y = 0.135
    for k, high in enumerate(tall):
        out_ = 0.2 if k == 4 else 0.0
        e.box("Enamel", (-w / 2 + 0.018, y, -b + 0.016 - out_), (w / 2 - 0.018, y + high - 0.008, -b + 0.034 - out_), 0.004, tint=RED)
        e.box("Steel", (-w / 2 + 0.03, y + high - 0.03, -b + 0.004 - out_), (w / 2 - 0.03, y + high - 0.014, -b + 0.018 - out_), 0.004)
        if out_:
            for s in (-1, 1):
                e.box("Steel", (s * (w / 2 - 0.03) - 0.003, y, -b + 0.03 - out_), (s * (w / 2 - 0.03) + 0.003, y + high - 0.02, -b + 0.04), 0)
            e.box("DarkPlastic", (-w / 2 + 0.03, y, -b + 0.03 - out_), (w / 2 - 0.03, y + 0.006, -b + 0.04), 0)
            for i in range(6):
                e.cyl("Steel", (-0.28 + i * 0.07, y + 0.016, -b - 0.07), 0.008, 0.15, axis="z", seg=8)
                e.cyl("Plastic", (-0.28 + i * 0.07, y + 0.02, -b - 0.03), 0.013, 0.07, axis="z", seg=10, bevel=0.003, tint=RED if i % 2 else BLUE)
            e.box("Steel", (0.18, y + 0.006, -b - 0.12), (0.22, y + 0.018, -b + 0.0), 0.004)
        y += high
    for x0, x1, z0, z1 in ((-w / 2, w / 2, b - 0.008, b), (-w / 2, w / 2, -b + 0.03, -b + 0.038), (-w / 2, -w / 2 + 0.008, -b + 0.03, b), (w / 2 - 0.008, w / 2, -b + 0.03, b)):
        e.box("Enamel", (x0, h - 0.03, z0), (x1, h + 0.03, z1), 0.003, tint=RED)
    e.box("DarkPlastic", (-w / 2 + 0.008, h - 0.031, -b + 0.038), (w / 2 - 0.008, h - 0.02, b - 0.008), 0)
    e.tube("Steel", [(w / 2, h - 0.08, -0.14), (w / 2 + 0.05, h - 0.05, -0.14), (w / 2 + 0.05, h - 0.05, 0.16), (w / 2, h - 0.08, 0.16)], 0.011, 8, bend=0.03)
    # An open rack, its shelves part full
    f = Prop("supply_rack", 243)
    w, h = 0.88, 1.62
    for x in (-w / 2 + 0.015, w / 2 - 0.015):
        for z in (-0.2, 0.2):
            f.box("DarkSteel", (x - 0.015, 0.0, z - 0.015), (x + 0.015, h, z + 0.015), 0.002)
        f.tube("DarkSteel", [(x, 0.2, -0.19), (x, 0.75, 0.19)], 0.004, 5)
        f.tube("DarkSteel", [(x, 0.85, 0.19), (x, 1.5, -0.19)], 0.004, 5)
    for y in (0.14, 0.62, 1.06, 1.54):
        f.box("Steel", (-w / 2 + 0.004, y - 0.034, -0.212), (w / 2 - 0.004, y, 0.212), 0.004)
        f.box("Wood", (-w / 2 + 0.02, y - 0.004, -0.2), (w / 2 - 0.02, y + 0.004, 0.2), 0.001)
    carton(f, (-0.38, 0.144, -0.15), (-0.04, 0.4, 0.17))
    carton(f, (0.04, 0.144, -0.12), (0.34, 0.34, 0.15), tint=(0.85, 0.82, 0.78))
    carton(f, (-0.39, 0.624, -0.13), (-0.12, 0.83, 0.16), tint=(0.9, 0.86, 0.8))
    bottle(f, (0.33, 1.064, 0.08), 0.045, 0.24, cap=BLUE)
    bottle(f, (0.23, 1.064, 0.12), 0.04, 0.2, tint=(0.5, 0.3, 0.12), cap=BLACK)
    carton(f, (-0.34, 1.544, -0.14), (0.06, 1.72, 0.16))
    return [a, c, e, f]

def clutter():
    return clock() + [make() for make in (bin_, extinguisher, first_aid, trolley, mop_bucket, gas_bottles, cable_reel, ladder, cone, whiteboard, water_cooler,
                                sofa, sofa_pillow, chair_fallen, bench)] + papers_floor() + vending() + blinds() + supplies()
