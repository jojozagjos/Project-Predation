"""What stands round a site's buildings, and the facilities' lifts: blender --background --python structures.py -- out.glb out.blend"""

import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from proplib import Prop, export  # noqa: E402

YELLOW = (1.0, 0.7, 0.1)
GREY = (0.62, 0.66, 0.68)
PALE = (0.95, 0.96, 0.95)
GREEN = (0.4, 0.5, 0.47)
RED = (0.75, 0.3, 0.2)
BLUE = (0.35, 0.45, 0.55)
PLAIN = (1.0, 1.0, 1.0)

def girder(p, a, b, deep, wide, kind="DarkSteel", web=0.02, flange=0.03, tint=PLAIN):
    """An I section level along x or z between two points, its top at their height."""
    (x0, y, z0), (x1, _, z1) = a, b
    along_x = abs(x1 - x0) > abs(z1 - z0)
    w = wide / 2
    def part(lo, hi, across):
        if along_x:
            p.box(kind, (min(x0, x1), lo, z0 - across), (max(x0, x1), hi, z0 + across), 0.0, tint=tint)
        else:
            p.box(kind, (x0 - across, lo, min(z0, z1)), (x0 + across, hi, max(z0, z1)), 0.0, tint=tint)
    part(y - flange, y, w)
    part(y - deep, y - deep + flange, w)
    part(y - deep + flange, y - flange, web / 2)

def post(p, x, z, y0, y1, size, kind="DarkSteel", tint=PLAIN):
    """An H section on end, its flanges across z."""
    h = size / 2
    for s in (-1, 1):
        p.box(kind, (x - h, y0, z + s * (h - 0.01) - 0.01), (x + h, y1, z + s * (h - 0.01) + 0.01), 0.0, tint=tint)
    p.box(kind, (x - 0.008, y0, z - h + 0.02), (x + 0.008, y1, z + h - 0.02), 0.0, tint=tint)

def rails(p, points, y, high=1.05, gap=1.6):
    """A guard rail along points on a deck at `y`."""
    p.tube("Enamel", [(x, y + high, z) for x, z in points], 0.022, 8, tint=YELLOW)
    p.tube("Enamel", [(x, y + high * 0.52, z) for x, z in points], 0.016, 8, tint=YELLOW)
    for (x0, z0), (x1, z1) in zip(points, points[1:]):
        n = max(1, round(math.hypot(x1 - x0, z1 - z0) / gap))
        for k in range(n + 1):
            t = k / n
            p.cyl("Enamel", (x0 + (x1 - x0) * t, y + high / 2, z0 + (z1 - z0) * t), 0.019, high, seg=8, tint=YELLOW)

# The crane over the containers, 18 by 9 and 11 high: its span along x, its trolley over the stack at -x

def gantry():
    p = Prop("gantry", 301)
    hx, hz, high = 9.0, 4.5, 11.0
    for s in (-1, 1):
        x = s * hx
        for t in (-1, 1):
            with p.at((x, 0, t * hz)):
                p.prism("Enamel", [(-0.26, 1.6), (0.26, 1.6), (0.36, high - 0.9), (-0.36, high - 0.9)], "x", -0.26, 0.26, 0.02, 2, tint=YELLOW)
                p.box("Enamel", (-0.34, 1.52, -0.36), (0.34, 1.6, 0.36), 0.01, tint=YELLOW)
                for bx in (-0.3, 0.3):
                    for bz in (-0.3, 0.3):
                        p.bolt("Steel", (bx, 1.615, bz), "y", 0.026, 0.03)
            # A pair of wheels under each leg
            for w in (-0.72, 0.72):
                with p.at((x, 0.62, t * hz + w)):
                    p.lathe("DarkPlastic", [(0.3, -0.2), (0.52, -0.22), (0.6, -0.17), (0.62, 0.0), (0.6, 0.17), (0.52, 0.22), (0.3, 0.2), (0.3, -0.2)], axis="x", seg=36)
                    p.lathe("Steel", [(0.0, -0.1), (0.24, -0.1), (0.302, -0.19), (0.302, 0.19), (0.24, 0.1), (0.0, 0.1)], axis="x", seg=28)
                    for side in (-1, 1):
                        p.cyl("DarkSteel", (side * 0.14, 0, 0), 0.11, 0.12, "x", 16, bevel=0.02)
                        for k in range(8):
                            a = k * math.pi / 4
                            p.bolt("DarkSteel", (side * 0.105, math.cos(a) * 0.18, math.sin(a) * 0.18), "x", 0.018, 0.03)
                        # Its fork
                        p.prism("Enamel", [(-0.12, -0.1), (0.12, -0.1), (0.2, 0.5), (-0.2, 0.5)], "x", side * 0.265 - 0.03, side * 0.265 + 0.03, 0.008, tint=YELLOW)
                        p.cyl("Steel", (side * 0.305, 0, 0), 0.06, 0.04, "x", 12, bevel=0.01)
        # The sill beam between them and the beam over them
        p.box("Enamel", (x - 0.31, 1.12, -hz - 1.1), (x + 0.31, 1.52, hz + 1.1), 0.02, 2, tint=YELLOW)
        p.box("Enamel", (x - 0.36, high - 0.9, -hz - 0.5), (x + 0.36, high, hz + 0.5), 0.02, 2, tint=YELLOW)
        for t in (-1, 1):
            z0, z1 = sorted((t * (hz + 1.1), t * (hz + 1.2)))
            p.box("DarkPlastic", (x - 0.22, 1.18, z0), (x + 0.22, 1.46, z1), 0.02)
            # A brace from the leg up to the beam
            p.tube("Enamel", [(x, high * 0.62, t * (hz - 0.2)), (x, high - 0.86, t * 1.9)], 0.09, 10, tint=YELLOW)
    # Two box girders across the span, the trolley's rails on them
    for t in (-1, 1):
        z = t * 1.7
        p.box("Enamel", (-hx - 0.7, high, z - 0.28), (hx + 0.7, high + 0.95, z + 0.28), 0.02, 2, tint=YELLOW)
        p.box("Steel", (-hx - 0.6, high + 0.95, z - 0.05), (hx + 0.6, high + 1.02, z + 0.05), 0.008)
        for s in (-1, 1):
            p.box("DarkPlastic", (s * (hx + 0.66) - 0.04, high + 0.95, z - 0.16), (s * (hx + 0.66) + 0.04, high + 1.35, z + 0.16), 0.015)
        for k in range(-3, 4):
            z0, z1 = sorted((z - t * 0.28, z - t * 0.3))
            p.box("Enamel", (k * 2.5 - 0.02, high + 0.06, z0), (k * 2.5 + 0.02, high + 0.89, z1), 0.0, tint=YELLOW)
    # A walk down the side of one, its rail
    walk = 1.98
    wide = 1.0
    p.box("DarkSteel", (-hx - 0.6, high + 0.9, walk), (hx + 0.85, high + 0.94, walk + wide), 0.004)
    for k in range(-6, 7):
        p.prism("DarkSteel", [(walk, high + 0.9), (walk + wide - 0.05, high + 0.9), (walk, high + 0.35)], "x", k * 1.5 - 0.02, k * 1.5 + 0.02, 0.0)
    # Open at the +x end, where its ladder comes up (SiteStructures::Gantry)
    rails(p, [(hx + 0.57, walk + 0.04), (-hx - 0.57, walk + 0.04), (-hx - 0.57, walk + wide - 0.03), (hx + 0.57, walk + wide - 0.03)], high + 0.94)
    # The trolley
    tx = -4.5
    for t in (-1, 1):
        p.box("DarkSteel", (tx - 1.3, high + 1.16, t * 1.7 - 0.14), (tx + 1.3, high + 1.42, t * 1.7 + 0.14), 0.012)
        for w in (-1.0, 1.0):
            p.cyl("Steel", (tx + w, high + 1.17, t * 1.7), 0.15, 0.13, "z", 20, bevel=0.015)
    for w in (-1.1, 1.1):
        p.box("DarkSteel", (tx + w - 0.12, high + 1.2, -1.56), (tx + w + 0.12, high + 1.419, 1.56), 0.012)
    p.box("DarkSteel", (tx - 1.3, high + 1.42, -1.84), (tx + 1.3, high + 1.46, 1.84), 0.004)
    p.cyl("Steel", (tx, high + 1.92, 0), 0.34, 2.02, "z", 28, bevel=0.02)
    for k in range(17):
        p.cyl("DarkSteel", (tx, high + 1.92, -0.8 + k * 0.1), 0.352, 0.05, "z", 28, bevel=0.015)
    for t in (-1, 1):
        p.prism("Enamel", [(tx - 0.45, high + 1.46), (tx + 0.45, high + 1.46), (tx + 0.2, high + 2.34), (tx - 0.2, high + 2.34)], "z", t * 1.08 - 0.07, t * 1.08 + 0.07, 0.012, tint=GREY)
    p.box("Enamel", (tx + 0.62, high + 1.46, -0.55), (tx + 1.2, high + 1.98, 0.6), 0.03, 2, tint=GREY)
    p.box("DarkSteel", (tx + 0.72, high + 1.46, 0.75), (tx + 1.08, high + 1.6, 1.3), 0.006)
    p.cyl("DarkSteel", (tx + 0.9, high + 1.74, 1.02), 0.2, 0.84, "z", 24, bevel=0.03)
    p.box("Enamel", (tx - 1.22, high + 1.46, -1.0), (tx - 0.68, high + 2.36, 0.3), 0.02, 2, tint=GREY)
    for k in range(5):
        p.box("DarkPlastic", (tx - 1.224, high + 1.66 + k * 0.1, -0.8), (tx - 1.214, high + 1.7 + k * 0.1, 0.1), 0.0)
    # Its ropes, down to the lifting frame held over the stack
    frame = 8.55
    for x in (-0.5, 0.5):
        for z in (-0.6, 0.6):
            p.tube("DarkSteel", [(tx + x * 0.5, high + 1.43, z), (tx + x, frame + 0.42, z)], 0.014, 6)
    with p.at((tx, frame, 0)):
        p.box("Enamel", (-0.8, 0.12, -0.85), (0.8, 0.34, 0.85), 0.02, 2, tint=YELLOW)
        for x in (-0.5, 0.5):
            for z in (-0.6, 0.6):
                p.cyl("DarkSteel", (x, 0.42, z), 0.07, 0.06, "x", 16, bevel=0.01)
                for e in (-0.041, 0.041):
                    p.box("Steel", (x + e - 0.009, 0.33, z - 0.06), (x + e + 0.009, 0.47, z + 0.06), 0.004)
        for z in (-0.5, 0.5):
            p.box("Enamel", (-2.95, -0.12, z - 0.11), (2.95, 0.121, z + 0.11), 0.012, tint=YELLOW)
        for s in (-1, 1):
            p.box("Enamel", (s * 2.92 - 0.11, -0.13, -1.2), (s * 2.92 + 0.11, 0.13, 1.2), 0.012, tint=YELLOW)
            for z in (-1.1, 1.1):
                p.box("DarkSteel", (s * 2.92 - 0.1, -0.22, z - 0.08), (s * 2.92 + 0.1, -0.13, z + 0.08), 0.01)
                p.cyl("Steel", (s * 2.92, -0.26, z), 0.035, 0.1, seg=12, bevel=0.012)
    # The cab slung under a girder, where the stack can be seen from
    with p.at((-0.4, high - 2.35, 1.7)):
        p.box("Enamel", (-0.75, 0.0, -0.8), (0.75, 0.1, 0.8), 0.01, tint=PALE)
        p.box("Enamel", (-0.8, 2.05, -0.85), (0.8, 2.15, 0.85), 0.01, tint=PALE)
        for x in (-0.71, 0.71):
            for z in (-0.76, 0.76):
                p.box("Enamel", (x - 0.04, 0.1, z - 0.04), (x + 0.04, 2.05, z + 0.04), 0.006, tint=PALE)
            p.box("Enamel", (x - 0.02, 0.1, -0.72), (x + 0.02, 0.75, 0.72), 0.0, tint=PALE)
            p.box("Glass", (x - 0.006, 0.75, -0.72), (x + 0.006, 2.05, 0.72), 0.0)
        for z in (-0.76, 0.76):
            p.box("Enamel", (-0.67, 0.1, z - 0.02), (0.67, 0.45, z + 0.02), 0.0, tint=PALE)
            p.box("Glass", (-0.67, 0.45, z - 0.006), (0.67, 2.05, z + 0.006), 0.0)
        p.box("DarkPlastic", (-0.25, 0.1, 0.0), (0.25, 0.5, 0.45), 0.03, 2)
        p.cushion("Fabric", (0, 0.55, 0.2), (0.5, 0.12, 0.5))
        p.cushion("Fabric", (0, 0.9, 0.43), (0.46, 0.62, 0.1))
        for x in (-0.42, 0.42):
            p.box("DarkPlastic", (x - 0.1, 0.1, -0.15), (x + 0.1, 0.72, 0.3), 0.02)
            p.cyl("Steel", (x, 0.77, -0.02), 0.01, 0.12, seg=8)
            p.cyl("DarkPlastic", (x, 0.85, -0.02), 0.025, 0.05, seg=12, bevel=0.01)
        for x in (-0.6, 0.6):
            p.box("DarkSteel", (x - 0.05, 2.15, -0.22), (x + 0.05, 2.355, 0.22), 0.006)
    # A ladder from the ground up to the end of the walk, in its hoops, climbed facing -x (SiteStructures::Gantry's)
    lx, lz, top = hx + 0.95, walk + wide / 2, high + 0.94
    for s in (-1, 1):
        p.tube("Steel", [(lx, 0.0, lz + s * 0.23), (lx, top + 1.05, lz + s * 0.23)], 0.022, 8)
        p.box("DarkSteel", (lx - 0.06, 0.0, lz + s * 0.23 - 0.06), (lx + 0.06, 0.02, lz + s * 0.23 + 0.06), 0.004)
        # Tied back to the sill, the brace and the beam, and onto the walk's end
        for y, x in ((1.3, hx + 0.31), (9.55, hx + 0.09), (10.55, hx + 0.36), (top - 0.04, hx + 0.85)):
            p.box("Steel", (x, y - 0.03, lz + s * 0.23 - 0.018), (lx, y + 0.03, lz + s * 0.23 + 0.018), 0.0)
    for k in range(1, int(top / 0.3) + 1):
        p.cyl("Steel", (lx, k * 0.3, lz), 0.014, 0.45, "z", 8)
    hoop = [(0.0, -0.23), (0.3, -0.36), (0.62, -0.2), (0.62, 0.2), (0.3, 0.36), (0.0, 0.23)]
    for k in range(int((top + 0.9 - 2.4) / 0.95) + 1):
        y = 2.4 + k * 0.95
        p.tube("Steel", [(lx + a, y, lz + b) for a, b in hoop], 0.012, 6, bend=0.14)
    for b in (-0.15, 0.0, 0.15):
        p.tube("Steel", [(lx + 0.625, 2.38, lz + b), (lx + 0.625, top + 1.0, lz + b)], 0.008, 6)
    # Its generator on the sill
    with p.at((-hx - 0.3, 1.15, 0)):
        p.box("DarkSteel", (-0.95, 0.0, -1.3), (0.01, 0.12, 1.3), 0.01)
        p.box("Enamel", (-0.9, 0.12, -1.2), (-0.06, 1.35, 1.2), 0.03, 2, tint=GREY)
        for z in (-0.6, 0.6):
            for k in range(8):
                p.box("DarkPlastic", (-0.904, 0.45 + k * 0.09, z - 0.4), (-0.894, 0.49 + k * 0.09, z + 0.4), 0.0)
        p.tube("DarkSteel", [(-0.48, 1.34, 0.8), (-0.48, 1.75, 0.8), (-0.7, 1.9, 0.8)], 0.05, 12, bend=0.1)
        with p.at((-0.9, 0.27, 0.0), yaw=90):
            p.card("plate_yellow", (0, 0, 0), 0.36, 0.15)
    for t in (-1, 1):
        with p.at((hx + 0.31, 1.32, t * 2.6), yaw=-90):
            p.card("plate_yellow", (0, 0, 0), 0.6, 0.25)
    return [p]

# A pipe rack: a bent every few metres, and what runs from one to the next (4 m, stretched a little to fit)

RACK = [(-1.05, 3.45, 0.3, "Enamel", GREY), (-0.35, 3.45, 0.18, "Steel", PLAIN), (0.12, 3.45, 0.13, "Enamel", YELLOW), (0.5, 3.45, 0.1, "Steel", PLAIN), (1.02, 3.45, 0.22, "Enamel", GREEN),
        (-1.08, 5.6, 0.22, "Enamel", RED), (-0.5, 5.6, 0.16, "Steel", PLAIN), (-0.1, 5.6, 0.1, "Steel", PLAIN)]

def rack_bent():
    p = Prop("pipe_rack_bent", 302)
    for z in (-1.5, 1.5):
        p.box("Rubble", (-0.35, -0.3, z - 0.35), (0.35, 0.25, z + 0.35), 0.025, 2)
        p.box("DarkSteel", (-0.24, 0.25, z - 0.24), (0.24, 0.28, z + 0.24), 0.004)
        for x in (-0.18, 0.18):
            for bz in (-0.18, 0.18):
                p.bolt("Steel", (x, 0.3, z + bz), "y", 0.022, 0.04)
        post(p, 0, z, 0.28, 6.0, 0.25, "Enamel", GREY)
    for y in (3.3, 5.45):
        girder(p, (0, y, -1.375), (0, y, 1.375), 0.28, 0.2, kind="Enamel", tint=GREY)
        for s in (-1, 1):
            p.prism("Enamel", [(s * 1.375, y - 0.28), (s * 1.0, y - 0.28), (s * 1.375, y - 0.7)], "x", -0.01, 0.01, 0.0, tint=GREY)
    # Shoes under the pipes, clips over them
    for z, y, r, _, _ in RACK:
        p.box("DarkSteel", (-0.07, y - 0.15, z - 0.05), (0.07, y + 0.02, z + 0.05), 0.0)
        p.lathe("DarkSteel", [(r - 0.002, -0.025), (r + 0.016, -0.025), (r + 0.016, 0.025), (r - 0.002, 0.025), (r - 0.002, -0.025)], (0, y + r, z), "x", 24)
    return p

def rack_bay():
    p = Prop("pipe_rack_bay", 303)
    h = 2.0
    for z in (-1.5, 1.5):
        for y in (3.3, 6.0):
            girder(p, (-h + 0.126, y, z), (h - 0.126, y, z), 0.22, 0.14, kind="Enamel", tint=GREY, flange=0.018, web=0.014)
    for z, y, r, kind, tint in RACK:
        p.cyl(kind, (0, y + r, z), r, 2 * h, "x", 14 if r < 0.15 else 24, tint=tint)
        # A flanged joint in some
        if 0.15 < r < 0.29:
            for s in (-1, 1):
                p.cyl("DarkSteel", (0.9 + s * 0.024, y + r, z), r + 0.06, 0.04, "x", 24, bevel=0.005)
            for k in range(10):
                a = k * math.pi / 5
                p.cyl("Steel", (0.9, y + r + math.cos(a) * (r + 0.035), z + math.sin(a) * (r + 0.035)), 0.012, 0.13, "x", 6)
    # A cable tray
    y = 5.452
    for z in (0.35, 1.15):
        p.box("Steel", (-h, y, z - 0.008), (h, y + 0.12, z + 0.008), 0.0)
    for k in range(10):
        p.box("Steel", (-h + 0.2 + k * 0.4 - 0.02, y + 0.005, 0.358), (-h + 0.2 + k * 0.4 + 0.02, y + 0.025, 1.142), 0.0)
    for z, r in ((0.42, 0.028), (0.5, 0.028), (0.57, 0.02), (0.63, 0.02), (0.7, 0.028), (0.8, 0.035), (0.9, 0.02), (0.96, 0.02), (1.03, 0.028)):
        p.cyl("DarkPlastic", (0, y + 0.0245 + r, z), r, 2 * h, "x", 8)
    # A walk beside it, one side
    p.box("DarkSteel", (-h, 3.26, 1.64), (h, 3.3, 2.32), 0.0)
    for k in range(4):
        x = -1.5 + k
        p.prism("DarkSteel", [(1.57, 3.26), (2.3, 3.26), (1.57, 3.09)], "x", x - 0.012, x + 0.012, 0.0)
    p.tube("Enamel", [(-h, 4.35, 2.29), (h, 4.35, 2.29)], 0.022, 8, tint=YELLOW)
    p.tube("Enamel", [(-h, 3.85, 2.29), (h, 3.85, 2.29)], 0.016, 8, tint=YELLOW)
    for x in (-1.0, 1.0):
        p.cyl("Enamel", (x, 3.825, 2.29), 0.02, 1.05, seg=8, tint=YELLOW)
    p.box("Enamel", (-h, 3.3, 2.305), (h, 3.42, 2.315), 0.0, tint=YELLOW)
    # A valve on one
    z, y, r, _, _ = RACK[4]
    with p.at((-0.9, y + r, z)):
        for s in (-1, 1):
            p.cyl("DarkSteel", (s * 0.22, 0, 0), r + 0.06, 0.045, "x", 24, bevel=0.005)
        p.lathe("Enamel", [(0.0, -0.2), (0.24, -0.2), (0.28, -0.06), (0.28, 0.06), (0.24, 0.2), (0.0, 0.2)], axis="x", seg=24, tint=RED)
        p.cyl("Enamel", (0, 0.36, 0), 0.1, 0.22, seg=16, bevel=0.01, tint=RED)
        p.cyl("Steel", (0, 0.56, 0), 0.022, 0.24, seg=10)
        p.lathe("Enamel", [(0.2, -0.018), (0.224, 0.0), (0.2, 0.018), (0.176, 0.0), (0.2, -0.018)], (0, 0.64, 0), "y", 28, tint=YELLOW)
        for k in range(3):
            a = k * 2 * math.pi / 3
            p.tube("Enamel", [(0.01 * math.cos(a), 0.64, 0.01 * math.sin(a)), (0.19 * math.cos(a), 0.64, 0.19 * math.sin(a))], 0.011, 6, tint=YELLOW)
    return p

def rack_end(name, way):
    """Where the run stops, at x 0: every pipe turned down into the ground a little way on, `way` along x."""
    p = Prop(name, 304)
    def box(kind, lo, hi, bevel, seg=1, tint=PLAIN):
        a, b = sorted((way * lo[0], way * hi[0]))
        p.box(kind, (a, lo[1], lo[2]), (b, hi[1], hi[2]), bevel, seg, tint=tint)
    for z, y, r, kind, tint in RACK:
        out = way * (0.75 + (0.7 if y > 5 else 0.0))
        n = 14 if r < 0.15 else 24
        p.tube(kind, [(0.0, y + r, z), (out, y + r, z), (out, -0.3, z)], r, n, bend=max(0.3, r * 1.4), tint=tint)
        p.cyl("DarkSteel", (out, 0.35, z), r + 0.05, 0.05, seg=n, bevel=0.005)
        p.cyl("Rubble", (out, 0.0, z), r + 0.1, 0.12, seg=n, bevel=0.015)
    # The tray turned down into a cabinet
    for z in (0.35, 1.15):
        box("Steel", (0.0, 5.452, z - 0.008), (1.25, 5.572, z + 0.008), 0.0)
    for z in (0.42, 0.5, 0.57, 0.7, 0.8, 0.9, 1.03):
        p.tube("DarkPlastic", [(0.0, 5.505, z), (way * 1.3, 5.505, z), (way * 1.3, 1.9, z)], 0.026, 8, bend=0.2)
    box("Enamel", (1.14, 0.1, 0.35), (1.46, 2.0, 1.15), 0.015, 2, tint=GREY)
    box("Rubble", (1.09, -0.2, 0.3), (1.51, 0.1, 1.2), 0.015)
    with p.at((way * 1.46, 1.6, 0.75), yaw=-90 * way):
        p.card("plate_yellow", (0, 0, 0), 0.36, 0.15)
    box("DarkSteel", (1.455, 0.95, 0.98), (1.48, 1.1, 1.01), 0.004)
    # The walk's end railed off
    for y in (3.85, 4.35):
        p.tube("Enamel", [(0.0, y, 1.66), (0.0, y, 2.29)], 0.02, 8, tint=YELLOW)
    for z in (1.66, 2.29):
        p.cyl("Enamel", (0.0, 3.825, z), 0.021, 1.05, seg=8, tint=YELLOW)
    return p

# Solar panels, one bay of a row: 4 m along x, up at -z

def solar_bay():
    p = Prop("solar_bay", 305)
    lean, top = 28.0, 1.41
    c, s = math.cos(math.radians(lean)), math.sin(math.radians(lean))
    for x in (-1.0, 1.0):
        # A driven post, a rafter over it, a strut out to the rafter
        with p.at((x, 0, 0)):
            post(p, 0, -0.2, -0.3, top + 0.04, 0.12, "Steel")
            p.cyl("Rubble", (0, 0.0, -0.2), 0.2, 0.1, seg=16, bevel=0.02)
            with p.at((0, top, 0), pitch=lean):
                p.box("Steel", (-0.04, -0.07, -1.5), (0.04, 0.0, 1.5), 0.004)
            out = 0.95
            for side in (-1, 1):
                p.tube("Steel", [(side * 0.056, 0.45, -0.2), (side * 0.056, top - 0.04 - out * s, out * c)], 0.018, 8)
            p.cyl("DarkSteel", (0, 0.47, -0.185), 0.016, 0.17, "x", 6)
            p.cyl("DarkSteel", (0, top - 0.045 - out * s * 0.985, out * c * 0.985), 0.014, 0.17, "x", 6)
    with p.at((0, top, 0), pitch=lean):
        for z in (-1.25, -0.4, 0.4, 1.25):
            p.box("Steel", (-2.0, 0.0, z - 0.025), (2.0, 0.05, z + 0.025), 0.0)
        for row in (-1, 1):
            for k in range(4):
                x, z = -1.5 + k, row * 0.835
                p.box("Steel", (x - 0.49, 0.05, z - 0.82), (x - 0.465, 0.09, z + 0.82), 0.002)
                p.box("Steel", (x + 0.465, 0.05, z - 0.82), (x + 0.49, 0.09, z + 0.82), 0.002)
                for e in (-1, 1):
                    p.box("Steel", (x - 0.466, 0.05, z + e * 0.8075 - 0.0125), (x + 0.466, 0.09, z + e * 0.8075 + 0.0125), 0.002)
                p.box("DarkPlastic", (x - 0.466, 0.07, z - 0.796), (x + 0.466, 0.08, z + 0.796), 0.0)
                p.card("solar", (x, 0.0795, z), 0.93, 1.59, 0.005, flat=True)
                p.box("DarkPlastic", (x - 0.06, 0.035, z - 0.6), (x + 0.06, 0.071, z - 0.5), 0.004)
                if k < 3:
                    for e in (-0.43, 0.43):
                        p.box("DarkSteel", (x + 0.48, 0.05, z + e - 0.03), (x + 0.52, 0.094, z + e + 0.03), 0.0)
    # Its cables gathered into a box on a post
    with p.at((1.0, 0, -0.26)):
        p.box("Enamel", (-0.2, 0.5, -0.16), (0.2, 1.0, 0.0), 0.012, 2, tint=PALE)
        p.card("inverter", (0, 0.82, -0.16), 0.2, 0.115)
        p.cyl("DarkSteel", (0.14, 0.62, -0.166), 0.014, 0.02, "z", 12)
        for x in (-0.1, 0.0, 0.1):
            p.tube("DarkPlastic", [(x, 0.52, -0.08), (x, -0.2, -0.08)], 0.016, 8)
    return [p]

# Steel palisade in three heights: a panel between two posts' middles (2.5 m along x), a post, a gate's leaf (hung at x 0, 1 m wide)

COAT = (0.5, 0.57, 0.55)

def pales(p, x0, x1, y0, y1, n, pointed):
    for k in range(n):
        x = x0 + (x1 - x0) * (k + 0.5) / n
        top = [(x + 0.034, y1 - 0.06), (x + 0.012, y1), (x - 0.012, y1), (x - 0.034, y1 - 0.06)] if pointed else [(x + 0.034, y1 - 0.012), (x + 0.022, y1), (x - 0.022, y1), (x - 0.034, y1 - 0.012)]
        p.prism("Enamel", [(x - 0.034, y0), (x + 0.034, y0)] + top, "z", -0.005, 0.0, 0.0, tint=COAT)
        p.box("Enamel", (x - 0.011, y0 + 0.02, -0.013), (x + 0.011, y1 - 0.075, -0.004), 0.0, tint=COAT)

def fence(name, high, pointed):
    levels = [0.3, high - 0.35] if high < 2.6 else [0.3, high * 0.5, high - 0.35]
    if high < 1.7:
        levels = [0.25, high - 0.2]
    a = Prop(f"fence_{name}_panel", 306)
    pales(a, 0.05, 2.45, 0.06, high, 16, pointed)
    for y in levels:
        a.box("Enamel", (0.03, y - 0.022, 0.0), (2.47, y + 0.022, 0.005), 0.0, tint=COAT)
        a.box("Enamel", (0.03, y - 0.022, 0.005), (2.47, y - 0.017, 0.045), 0.0, tint=COAT)
        for k in range(16):
            a.box("Steel", (0.05 + 0.15 * (k + 0.5) - 0.007, y - 0.007, -0.02), (0.05 + 0.15 * (k + 0.5) + 0.007, y + 0.007, -0.012), 0.0)
    b = Prop(f"fence_{name}_post", 307)
    post(b, 0, 0.062, 0.0, high - 0.04, 0.11, "Enamel", COAT)
    b.box("Enamel", (-0.06, high - 0.04, 0.002), (0.06, high - 0.032, 0.122), 0.002, tint=COAT)
    b.box("DarkSteel", (-0.12, 0.0, -0.05), (0.12, 0.012, 0.175), 0.003)
    b.box("Rubble", (-0.2, -0.35, -0.14), (0.2, 0.001, 0.265), 0.02, 2)
    for x in (-0.085, 0.085):
        for z in (-0.02, 0.145):
            b.bolt("Steel", (x, 0.02, z), "y", 0.012, 0.018)
    for y in levels:
        b.box("DarkSteel", (-0.09, y - 0.02, -0.004), (0.09, y + 0.02, 0.0075), 0.0)
        for x in (-0.07, 0.07):
            b.bolt("Steel", (x, y, -0.006), "z", 0.01, 0.008)
    c = Prop(f"fence_{name}_gate", 308)
    for x in (0.05, 0.96):
        c.box("Enamel", (x - 0.028, 0.07, 0.0), (x + 0.028, high - 0.1, 0.05), 0.004, tint=COAT)
    for y in [0.1] + levels[1:]:
        c.box("Enamel", (0.077, y - 0.025, 0.0), (0.933, y + 0.025, 0.05), 0.0, tint=COAT)
    pales(c, 0.1, 0.91, 0.08, high, 6, pointed)
    # A brace across it
    y0, y1 = 0.12, levels[1]
    n = math.hypot(0.83, y1 - y0)
    with c.at((0.505, (y0 + y1) / 2, 0.035), roll=math.degrees(math.atan2(y1 - y0, 0.83))):
        c.box("Enamel", (-n / 2, -0.018, -0.004), (n / 2, 0.018, 0.004), 0.001, tint=COAT)
    for y in (0.3, high - 0.3):
        c.cyl("DarkSteel", (0.012, y, 0.025), 0.018, 0.12, seg=12, bevel=0.004)
    m = high * 0.5 if high < 2.6 else 1.1
    c.box("DarkSteel", (0.88, m - 0.1, -0.018), (0.992, m + 0.1, 0.07), 0.006)
    c.handle("Steel", (0.965, m, -0.018), (0.865, m, -0.018), (0, 0, -0.05), 0.009)
    return [a, b, c]

# The winder house behind a headframe, 9 by 7 about its middle, its doorway at +z; the ropes go up off its drum through its roof

FLOOR = 0.12

def holed(p, tint, axis, at, u0, u1, v0, v1, holes):
    """A wall between `at`'s two planes with openings (u0, u1, v0, v1) in it, in order along it."""
    def slab(a, b, c, d):
        if b - a < 1e-4 or d - c < 1e-4:
            return
        lo, hi = ((a, c, at[0]), (b, d, at[1])) if axis == "z" else ((at[0], c, a), (at[1], d, b))
        p.box("Enamel", lo, hi, 0.0, tint=tint)
    u = u0
    for a, b, c, d in holes:
        slab(u, a, v0, v1)
        slab(a, b, v0, c)
        slab(a, b, d, v1)
        u = b
    slab(u, u1, v0, v1)

def frame(p, axis, at, hole, glass, deep=0.05):
    """Round an opening, standing proud of both faces; a bar up its middle and its glass."""
    a, b, c, d = hole
    def bit(u0, u1, v0, v1, w0=at[0] - 0.02, w1=at[1] + 0.02, kind="Enamel"):
        lo, hi = ((u0, v0, w0), (u1, v1, w1)) if axis == "z" else ((w0, v0, u0), (w1, v1, u1))
        p.box(kind, lo, hi, 0.0 if kind == "Glass" else 0.004, tint=PLAIN if kind == "Glass" else GREY)
    bit(a, a + deep, c, d)
    bit(b - deep, b, c, d)
    bit(a + deep, b - deep, d - deep, d)
    if glass:
        bit(a + deep, b - deep, c, c + deep)
        m, u = (at[0] + at[1]) / 2, (a + b) / 2
        bit(u - 0.02, u + 0.02, c + deep, d - deep, m - 0.03, m + 0.03)
        bit(a + deep, u - 0.02, c + deep, d - deep, m - 0.005, m + 0.005, "Glass")
        bit(u + 0.02, b - deep, c + deep, d - deep, m - 0.005, m + 0.005, "Glass")

def house():
    p = Prop("headframe_house", 309)
    X, Z, TOP, T = 4.5, 3.5, 5.2, 0.14
    wall, skirt = (0.82, 0.84, 0.82), (0.3, 0.36, 0.36)
    p.box("Rubble", (-X - 0.15, -0.4, -Z - 0.15), (X + 0.15, FLOOR, Z + 0.15), 0.02, 2)
    door = (1.1, 2.7, FLOOR, 2.55)
    high, side, vent = (-3.3, -1.5, 2.3, 3.2), (-0.4, 1.6, 2.3, 3.2), (-0.7, 0.7, 3.2, 4.2)
    holed(p, wall, "z", (Z - T, Z), -X, X, FLOOR, TOP, [high, door])
    holed(p, wall, "z", (-Z, -Z + T), -X, X, FLOOR, TOP, [vent])
    holed(p, wall, "x", (-X, -X + T), -Z + T, Z - T, FLOOR, TOP, [side])
    holed(p, wall, "x", (X - T, X), -Z + T, Z - T, FLOOR, TOP, [side])
    frame(p, "z", (Z - T, Z), high, True)
    frame(p, "z", (Z - T, Z), door, False, 0.07)
    frame(p, "x", (-X, -X + T), side, True)
    frame(p, "x", (X - T, X), side, True)
    frame(p, "z", (-Z, -Z + T), vent, False)
    p.box("Enamel", (-0.65, 3.18, -Z - 0.02), (0.65, 3.24, -Z + T + 0.02), 0.004, tint=GREY)
    for k in range(9):
        p.box("DarkSteel", (-0.65, 3.29 + k * 0.1, -Z + 0.02), (0.65, 3.305 + k * 0.1, -Z + 0.12), 0.0, pitch=-35)
    # Corner posts and a skirting band, outside
    for x in (-1, 1):
        for z in (-1, 1):
            p.box("Enamel", (x * X - 0.09, FLOOR, z * Z - 0.09), (x * X + 0.09, TOP, z * Z + 0.09), 0.008, tint=skirt)
        a, b = sorted((x * (X - 0.001), x * (X + 0.012)))
        p.box("Enamel", (a, FLOOR, -Z + 0.09), (b, 0.55, Z - 0.09), 0.0, tint=skirt)
    for z, a, b in ((1, -X + 0.09, 1.1), (1, 2.7, X - 0.09), (-1, -X + 0.09, X - 0.09)):
        c, d = sorted((z * (Z - 0.001), z * (Z + 0.012)))
        p.box("Enamel", (a, FLOOR, c), (b, 0.55, d), 0.0, tint=skirt)
    # Frames inside, and the roof on them, a way through it for the ropes
    for x in (-X + T + 0.1, -1.15, 0.98, X - T - 0.1):
        for z in (-1, 1):
            post(p, x, z * (Z - T - 0.1), FLOOR, TOP - 0.24, 0.2, "Enamel", GREY)
        girder(p, (x, TOP, -Z + T), (x, TOP, Z - T), 0.24, 0.16, kind="Enamel", tint=GREY)
    hx, z0, z1, R1 = 0.85, 1.45, 2.7, TOP + 0.14
    for a, b in (((-X - 0.25, -Z - 0.25), (-hx, Z + 0.25)), ((hx, -Z - 0.25), (X + 0.25, Z + 0.25)), ((-hx, -Z - 0.25), (hx, z0)), ((-hx, z1), (hx, Z + 0.25))):
        p.box("Enamel", (a[0], TOP, a[1]), (b[0], R1, b[1]), 0.0, tint=skirt)
    for a, b in (((-hx - 0.06, z0 - 0.06), (-hx, z1 + 0.06)), ((hx, z0 - 0.06), (hx + 0.06, z1 + 0.06)), ((-hx, z0 - 0.06), (hx, z0)), ((-hx, z1), (hx, z1 + 0.06))):
        p.box("DarkSteel", (a[0], R1 - 0.01, a[1]), (b[0], R1 + 0.3, b[1]), 0.0)
    for a, b in ((-hx - 0.06, -0.54), (-0.36, 0.36), (0.54, hx + 0.06)):
        p.box("DarkSteel", (a, R1 + 0.3, z0 - 0.06), (b, R1 + 0.315, z1 + 0.06), 0.0)
    # The door, run back along its rail outside
    p.box("DarkSteel", (-0.75, 2.66, Z + 0.05), (2.85, 2.74, Z + 0.09), 0.004)
    for x in (-0.6, 0.5, 1.5, 2.7):
        p.box("DarkSteel", (x - 0.03, 2.64, Z), (x + 0.03, 2.76, Z + 0.055), 0.0)
    with p.at((-0.62, 0, Z + 0.045)):
        p.box("Enamel", (0.0, 0.16, 0.0), (1.66, 2.6, 0.045), 0.006, tint=GREEN)
        for y in (0.2, 1.3, 2.4):
            p.box("Enamel", (0.03, y, 0.044), (1.63, y + 0.08, 0.06), 0.0, tint=GREEN)
        p.handle("Steel", (1.52, 0.85, 0.045), (1.52, 1.15, 0.045), (0, 0, 0.06), 0.011)
        for x in (0.25, 1.4):
            p.cyl("Steel", (x, 2.7, 0.052), 0.05, 0.028, "z", 16)
            p.box("DarkSteel", (x - 0.025, 2.42, 0.059), (x + 0.025, 2.72, 0.068), 0.0)
    # Gutter and downpipe at the back
    p.tube("Enamel", [(-X - 0.2, TOP - 0.05, -Z - 0.2), (X - 0.1, TOP - 0.05, -Z - 0.2), (X - 0.1, 0.05, -Z - 0.2)], 0.05, 12, bend=0.12, tint=skirt)
    winder(p)
    return [p]

def winder(p):
    """The drum, its motor and its brake, bolted to the house's floor."""
    F, axis, z = FLOOR, 1.5, -0.9
    base = F + 0.25
    p.box("Rubble", (-1.75, F - 0.05, z - 0.7), (3.55, base, z + 0.7), 0.02, 2)
    # The drum: a flange each end and one in the middle, rope laid on it
    for x in (-1.1, 0.0, 1.1):
        p.cyl("Enamel", (x, axis, z), 1.08, 0.06, "x", 56, bevel=0.01, tint=YELLOW)
    p.cyl("DarkSteel", (0, axis, z), 0.8, 2.18, "x", 48)
    for half in (-1, 1):
        for k in range(22):
            p.cyl("Steel", (half * (0.06 + k * 0.0455), axis, z), 0.845, 0.04, "x", 40, bevel=0.016, tint=(0.5, 0.5, 0.5))
    for s in (-1, 1):
        for k in range(8):
            a = k * math.pi / 4
            with p.at((s * 1.13, axis, z)):
                p.tube("Enamel", [(0, math.cos(a) * 0.2, math.sin(a) * 0.2), (0, math.cos(a) * 1.02, math.sin(a) * 1.02)], 0.035, 8, tint=YELLOW)
        p.cyl("DarkSteel", (s * 1.17, axis, z), 0.24, 0.1, "x", 24, bevel=0.015)
    p.cyl("Steel", (0.2, axis, z), 0.09, 3.2, "x", 20)
    # Bearings on their stands
    for x in (-1.42, 1.42):
        p.prism("Enamel", [(z - 0.5, base), (z + 0.5, base), (z + 0.24, axis - 0.16), (z - 0.24, axis - 0.16)], "x", x - 0.13, x + 0.13, 0.012, tint=GREEN)
        p.box("Enamel", (x - 0.15, axis - 0.165, z - 0.28), (x + 0.15, axis - 0.02, z + 0.28), 0.012, tint=GREEN)
        p.cyl("Enamel", (x, axis, z), 0.2, 0.24, "x", 24, bevel=0.02, tint=GREEN)
        for s in (-1, 1):
            p.bolt("Steel", (x, axis, z + s * 0.24), "y", 0.024, 0.08)
            for b in (-0.09, 0.09):
                p.bolt("Steel", (x + b, base + 0.04, z + s * 0.58), "y", 0.02, 0.03)
            a, b = sorted((z + s * 0.48, z + s * 0.66))
            p.box("Enamel", (x - 0.14, base, a), (x + 0.14, base + 0.03, b), 0.003, tint=GREEN)
    # Gearbox, coupling, motor
    p.box("Enamel", (1.62, base, z - 0.5), (2.2, axis + 0.34, z + 0.5), 0.04, 3, tint=GREEN)
    p.box("Enamel", (1.6, axis - 0.03, z - 0.54), (2.22, axis + 0.03, z + 0.54), 0.006, tint=GREEN)
    p.cyl("DarkSteel", (2.33, axis, z), 0.2, 0.28, "x", 24, bevel=0.015)
    p.box("DarkSteel", (2.5, base, z - 0.36), (3.34, axis - 0.3, z + 0.36), 0.01)
    p.cyl("Enamel", (2.9, axis, z), 0.36, 0.88, "x", 32, bevel=0.03, tint=BLUE)
    for k in range(20):
        with p.at((2.9, axis, z), pitch=k * 18):
            p.box("Enamel", (-0.36, 0.35, -0.008), (0.36, 0.395, 0.008), 0.0, tint=BLUE)
    p.cyl("DarkSteel", (3.4, axis, z), 0.34, 0.14, "x", 32, bevel=0.03)
    p.box("Enamel", (2.7, axis + 0.34, z - 0.14), (3.05, axis + 0.56, z + 0.14), 0.012, tint=BLUE)
    p.tube("DarkPlastic", [(2.88, axis + 0.46, z - 0.13), (2.88, axis + 0.46, z - 0.6), (2.88, base - 0.01, z - 0.6)], 0.03, 10, bend=0.15)
    # The brake on the drum's far flange
    for s in (-1, 1):
        a, b = sorted((z + s * 1.0, z + s * 1.16))
        p.box("DarkSteel", (-1.22, axis - 0.16, a), (-1.14, axis + 0.16, b), 0.006)
        p.box("DarkSteel", (-1.06, axis - 0.16, a), (-0.98, axis + 0.16, b), 0.006)
        a, b = sorted((z + s * 1.1, z + s * 1.24))
        p.box("DarkSteel", (-1.22, axis - 0.2, a), (-0.98, axis + 0.2, b), 0.012)
        a, b = sorted((z + s * 1.12, z + s * 1.22))
        p.box("DarkSteel", (-1.16, F, a), (-1.04, axis - 0.19, b), 0.004)
        p.box("DarkSteel", (-1.25, F, z + s * 1.17 - 0.12), (-0.95, F + 0.02, z + s * 1.17 + 0.12), 0.002)
    # How far down the cage is, where the driver can read it
    with p.at((-2.0, F, -0.5), yaw=150):
        p.box("DarkSteel", (-0.16, 0.0, -0.16), (0.16, 0.02, 0.16), 0.004)
        p.box("Enamel", (-0.06, 0.02, -0.05), (0.06, 1.25, 0.05), 0.006, tint=GREEN)
        p.cyl("Enamel", (0, 1.45, 0), 0.27, 0.12, "z", 36, bevel=0.015, tint=GREEN)
        p.card("gauge", (0, 1.45, -0.0595), 0.46, 0.46, 0.002, round_=36)
        p.tube("Paint", [(0, 1.45, -0.066), (-0.11, 1.56, -0.066)], 0.005, 6)
        p.cyl("DarkSteel", (0, 1.45, -0.068), 0.02, 0.016, "z", 14)
    # A guard rail between the drum and where he stands
    for x in (-1.6, -0.3, 1.0):
        p.cyl("Enamel", (x, F + 0.525, 0.55), 0.022, 1.05, seg=10, tint=YELLOW)
        p.cyl("Enamel", (x, F + 0.006, 0.55), 0.06, 0.012, seg=14, tint=YELLOW)
    p.tube("Enamel", [(-1.62, F + 1.05, 0.55), (1.02, F + 1.05, 0.55)], 0.022, 8, tint=YELLOW)
    p.tube("Enamel", [(-1.6, F + 0.55, 0.55), (1.0, F + 0.55, 0.55)], 0.016, 8, tint=YELLOW)

# A lift: its car about the middle of its floor, its doorway at -z; a leaf of a stop's doors; what stands round a stop's doorway

def lift_car():
    p = Prop("lift_car", 310)
    W, F, B, H, T = 1.2, -1.37, 1.2, 2.5, 0.05
    door, head = 0.6, 2.25
    # Floor: studded rubber behind a grooved sill
    p.box("DarkSteel", (-W, -0.12, F), (W, -0.006, B), 0.0)
    p.box("DarkPlastic", (-W + 0.025, -0.006, F + 0.09), (W - 0.025, 0.0, B - 0.025), 0.0)
    for i in range(19):
        for k in range(20):
            p.cyl("DarkPlastic", (-1.08 + i * 0.12, 0.0005, F + 0.18 + k * 0.12), 0.028, 0.003, seg=8)
    p.box("Steel", (-door, -0.006, F), (door, 0.0, F + 0.09), 0.0)
    for k in range(4):
        p.box("DarkSteel", (-door, -0.0005, F + 0.014 + k * 0.018), (door, 0.0008, F + 0.02 + k * 0.018), 0.0)
    # Its shell
    for s in (-1, 1):
        a, b = sorted((s * W, s * (W - 0.025)))
        p.box("Enamel", (a, 0.0, F), (b, H, B), 0.0, tint=GREY)
        a, b = sorted((s * door, s * (W - 0.025)))
        p.box("Steel", (a, 0.0, F), (b, H, F + T), 0.0)
    p.box("Enamel", (-W + 0.025, 0.0, B - 0.025), (W - 0.025, H, B), 0.0, tint=GREY)
    p.box("Steel", (-door, head, F), (door, H, F + T), 0.0)
    p.box("Enamel", (-W, H, F), (W, H + 0.06, B), 0.0, tint=GREY)
    # Panels on its walls, a dark gap between one and the next
    def panels(put, u0, u1, n):
        w = (u1 - u0) / n
        for k in range(n):
            a, b = u0 + k * w + 0.005, u0 + (k + 1) * w - 0.005
            put(a, b, 0.14, 0.82, "Steel")
            put(a, b, 0.83, H - 0.07, "Steel")
        put(u0, u1, 0.0, 0.13, "DarkSteel")
    for s in (-1, 1):
        x0, x1 = sorted((s * (W - 0.025), s * (W - 0.044)))
        panels(lambda a, b, c, d, kind, x0=x0, x1=x1: p.box(kind, (x0, c, a), (x1, d, b), 0.0015), F + T + 0.002, B - 0.046, 3)
    panels(lambda a, b, c, d, kind: p.box(kind, (a, c, B - 0.044), (b, d, B - 0.025), 0.0015), -W + 0.046, W - 0.046, 3)
    # Handrails, round bar on brackets
    r, y = W - 0.1, 0.95
    for s in (-1, 1):
        p.tube("Steel", [(s * (W - 0.044), y, -0.95), (s * r, y, -0.95), (s * r, y, 0.9), (s * (W - 0.044), y, 0.9)], 0.017, 12, bend=0.05)
        for z in (-0.5, 0.0, 0.45):
            p.tube("Steel", [(s * r, y - 0.012, z), (s * r, y - 0.05, z), (s * (W - 0.044), y - 0.05, z)], 0.008, 8, bend=0.02)
            p.cyl("Steel", (s * (W - 0.046), y - 0.05, z), 0.024, 0.006, "x", 14)
    q = B - 0.1
    p.tube("Steel", [(-0.95, y, B - 0.044), (-0.95, y, q), (0.95, y, q), (0.95, y, B - 0.044)], 0.017, 12, bend=0.05)
    for x in (-0.5, 0.0, 0.5):
        p.tube("Steel", [(x, y - 0.012, q), (x, y - 0.05, q), (x, y - 0.05, B - 0.044)], 0.008, 8, bend=0.02)
        p.cyl("Steel", (x, y - 0.05, B - 0.046), 0.024, 0.006, "z", 14)
    # A ceiling hung under its roof, rings in it for four lamps (the game's)
    p.box("Plastic", (-W + 0.1, H - 0.05, F + T + 0.06), (W - 0.1, H - 0.03, B - 0.1), 0.006, 2, tint=PALE)
    for x in (-0.6, 0.6):
        for z in (-0.72, 0.6):
            p.lathe("Steel", [(0.078, -0.005), (0.1, -0.005), (0.1, 0.005), (0.078, 0.005), (0.078, -0.005)], (x, H - 0.051, z), seg=28)
            p.cyl("DarkSteel", (x, H - 0.015, z * 0.8), 0.02, 0.03, seg=10)
    for k in range(9):
        p.box("DarkPlastic", (-0.2, H - 0.051, -0.14 + k * 0.03), (0.2, H - 0.0495, -0.128 + k * 0.03), 0.0)
    # The panel its buttons are on, by the doorway, looking in
    with p.at((0.88, 0, F + T), yaw=180):
        p.box("Steel", (-0.14, 0.8, -0.014), (0.14, 2.1, 0.0), 0.004)
        p.card("load", (0, 2.0, -0.0135), 0.16, 0.068)
        p.cyl("DarkSteel", (0.0, 0.88, -0.016), 0.016, 0.006, "z", 16)
        for k in range(5):
            for j in range(4):
                p.cyl("DarkPlastic", (-0.03 + k * 0.015, 1.88 + j * 0.012, -0.0138), 0.0035, 0.002, "z", 6)
    # What floor it is at, over the doorway
    p.box("DarkPlastic", (-0.24, 2.295, F + T), (0.24, 2.435, F + T + 0.02), 0.005)
    p.box("Glazing", (-0.22, 2.31, F + T + 0.019), (0.22, 2.42, F + T + 0.0225), 0.0)
    return p

def lift_leaf():
    p = Prop("lift_leaf", 311)
    w, h, t = 0.62, 2.24, 0.02
    p.box("Steel", (0.0, 0.005, -t), (w, h, t), 0.003)
    for s in (-1, 1):
        z0, z1 = sorted((s * (t - 0.001), s * (t + 0.005)))
        p.box("Steel", (0.035, 0.06, z0), (w - 0.05, h - 0.05, z1), 0.002)
    return p

def lift_landing():
    p = Prop("lift_landing", 312)
    door, head, face = 0.6, 2.25, -1.6
    for s in (-1, 1):
        a, b = sorted((s * door, s * (door + 0.11)))
        p.box("Steel", (a, 0.0, face - 0.022), (b, head + 0.11, face + 0.001), 0.005)
        # Its reveal, back to the doors
        a, b = sorted((s * (door - 0.004), s * (door + 0.002)))
        p.box("Steel", (a, 0.0, face - 0.018), (b, head, -1.53), 0.0)
    p.box("Steel", (-door, head, face - 0.022), (door, head + 0.11, face + 0.001), 0.005)
    p.box("Steel", (-door + 0.004, head - 0.004, face - 0.018), (door - 0.004, head + 0.002, -1.53), 0.0)
    # The threshold
    p.box("Steel", (-door + 0.004, -0.004, face - 0.01), (door - 0.004, 0.006, -1.53), 0.002)
    for k in range(3):
        p.box("DarkSteel", (-door + 0.01, 0.0055, face + 0.008 + k * 0.018), (door - 0.01, 0.0066, face + 0.014 + k * 0.018), 0.0)
    # The indicator over it
    y = head + 0.25
    p.box("DarkPlastic", (-0.25, y - 0.085, face - 0.022), (0.25, y + 0.085, face + 0.001), 0.006, 2)
    p.box("Glazing", (-0.22, y - 0.06, face - 0.0245), (0.22, y + 0.06, face - 0.021), 0.0)
    # The call button's plate
    x = door + 0.31
    p.box("Steel", (x - 0.06, 1.02, face - 0.012), (x + 0.06, 1.34, face + 0.001), 0.004)
    for s in (-1, 1):
        p.cyl("DarkSteel", (x, 1.18 + s * 0.14, face - 0.012), 0.006, 0.004, "z", 10)
    p.lathe("DarkSteel", [(0.034, -0.004), (0.043, -0.004), (0.043, 0.004), (0.034, 0.004), (0.034, -0.004)], (x, 1.18, face - 0.014), "z", 28)
    return p

# A storage tank on its slab, whose top is at 0.2: its ladder at +z, everything else round from it

def bolted(p, centre, axis, r, high, n, tint=PLAIN):
    """A ring of bolt heads on a flange's face."""
    for k in range(n):
        a = 2 * math.pi * k / n
        u, w = r * math.cos(a), r * math.sin(a)
        at = {"z": (centre[0] + u, centre[1] + w, centre[2]), "y": (centre[0] + u, centre[1], centre[2] + w), "x": (centre[0], centre[1] + u, centre[2] + w)}[axis]
        p.cyl("Steel", at, 0.013, high, axis, 6, tint=tint)

def handwheel(p, centre, axis, r):
    """A valve's wheel, five spokes in it."""
    ring = []
    for k in range(20):
        a = 2 * math.pi * k / 20
        u, w = r * math.cos(a), r * math.sin(a)
        ring.append({"y": (centre[0] + u, centre[1], centre[2] + w), "z": (centre[0] + u, centre[1] + w, centre[2])}[axis])
    p.tube("Enamel", ring, 0.011, 6, closed=True, tint=RED)
    for k in range(0, 20, 4):
        p.tube("Enamel", [centre, ring[k]], 0.008, 5, tint=RED)
    p.cyl("Steel", centre, 0.022, 0.05, axis, 10)

def tank(name, across, high):
    p = Prop(name, 313)
    r, foot = across / 2, 0.2
    shell = high - 0.2 - r * 0.24
    eave = foot + shell
    peak = r * 0.24
    seg = 48
    big = high > 4.0
    skin = (0.92, 0.92, 0.86)
    # The shell in courses, each lapped a little inside the one under it
    n = max(2, round(shell / 1.45))
    course = shell / n
    profile = []
    for k in range(n):
        inset = 0.007 * (k % 2)
        profile += [(r - inset, foot + course * k + 0.004), (r - inset, foot + course * (k + 1) - 0.004)]
    p.lathe("Enamel", [(0.0, foot)] + profile + [(0.0, eave)], seg=seg, tint=skin, sharp=30.0)
    for k in range(1, n):
        y = foot + course * k
        p.lathe("Enamel", [(r - 0.012, y - 0.012), (r + 0.004, y - 0.007), (r + 0.004, y + 0.007), (r - 0.012, y + 0.012)], seg=seg, tint=skin)
    # Upright welds, staggered course to course
    plates = max(4, round(2 * math.pi * r / 3.0))
    for k in range(n):
        for j in range(plates):
            with p.at((0, 0, 0), yaw=360.0 * (j + 0.5 * (k % 2) + 0.27) / plates):
                p.box("Enamel", (-0.008, foot + course * k + 0.01, r - 0.02), (0.008, foot + course * (k + 1) - 0.01, r + 0.003), 0.0, tint=skin)
    # The bottom plate's edge, held down by chairs
    p.lathe("DarkSteel", [(r - 0.02, foot), (r + 0.07, foot), (r + 0.07, foot + 0.014), (r - 0.02, foot + 0.014)], seg=seg)
    chairs = 10 if big else 6
    for k in range(chairs):
        with p.at((0, 0, 0), yaw=360.0 * (k + 0.5) / chairs):
            for s in (-1, 1):
                p.prism("Enamel", [(r - 0.02, foot + 0.014), (r + 0.13, foot + 0.014), (r + 0.13, foot + 0.05), (r - 0.02, foot + 0.24)], "x", s * 0.06 - 0.007, s * 0.06 + 0.007, 0.0, tint=skin)
            p.box("Enamel", (-0.085, foot + 0.24, r - 0.02), (0.085, foot + 0.256, r + 0.14), 0.002, tint=skin)
            p.cyl("Steel", (0, foot + 0.17, r + 0.08), 0.013, 0.33, seg=8)
            p.cyl("Steel", (0, foot + 0.268, r + 0.08), 0.024, 0.024, seg=6)
    # The kerb round its top, and a stiffener under it
    p.lathe("Enamel", [(r - 0.02, eave - 0.07), (r + 0.012, eave - 0.07), (r + 0.012, eave - 0.008), (r + 0.075, eave - 0.008), (r + 0.075, eave + 0.006), (r - 0.02, eave + 0.006)], seg=seg, tint=skin, sharp=30.0)
    # The roof in plates
    p.lathe("Enamel", [(r + 0.03, eave), (r + 0.03, eave + 0.012), (0.0, eave + peak + 0.012)], seg=seg, tint=skin)
    ribs = 16 if big else 10
    slope = math.degrees(math.atan2(peak, r))
    for k in range(ribs):
        with p.at((0, eave + 0.012, 0), yaw=360.0 * (k + 0.5) / ribs):
            with p.at((0, peak, 0), pitch=slope):
                p.box("Enamel", (-0.012, -0.004, 0.2), (0.012, 0.006, math.hypot(r, peak)), 0.0, tint=skin)
    # The vent at the peak under its hood
    y = eave + peak
    p.lathe("Enamel", [(0.24, y - 0.05), (0.24, y + 0.03), (0.125, y + 0.03), (0.125, y + 0.34), (0.0, y + 0.34)], seg=24, tint=skin, sharp=30.0)
    bolted(p, (0, y + 0.036, 0), "y", 0.185, 0.014, 8)
    for k in range(4):
        a = math.pi * (k + 0.5) / 2
        p.box("Steel", (math.cos(a) * 0.12 - 0.012, y + 0.3, math.sin(a) * 0.12 - 0.012), (math.cos(a) * 0.12 + 0.012, y + 0.452, math.sin(a) * 0.12 + 0.012), 0.0)
    p.lathe("Enamel", [(0.255, y + 0.33), (0.262, y + 0.33), (0.262, y + 0.4), (0.03, y + 0.5), (0.0, y + 0.5)], seg=24, tint=skin, sharp=30.0)
    p.lathe("Enamel", [(0.0, y + 0.485), (0.03, y + 0.485), (0.252, y + 0.392), (0.255, y + 0.33)], seg=24, tint=skin, sharp=30.0)
    # The roof hatch, a step in from the ladder
    with p.at((0, eave + peak + 0.012, 0), yaw=24.0 if big else 0.0):
        with p.at((0, 0, 0), pitch=slope):
            hz = r * 0.62 if big else r * 0.66
            p.lathe("Enamel", [(0.27, -0.02), (0.27, 0.13), (0.31, 0.13), (0.31, 0.145), (0.0, 0.145)], (0, 0, hz), seg=24, tint=skin, sharp=30.0)
            p.lathe("Enamel", [(0.315, 0.148), (0.322, 0.156), (0.322, 0.172), (0.31, 0.18), (0.0, 0.192)], (0, 0, hz), seg=24, tint=GREY, sharp=30.0)
            for s in (-1, 1):
                p.box("Steel", (s * 0.07 - 0.02, 0.1, hz - 0.37), (s * 0.07 + 0.02, 0.196, hz - 0.29), 0.003)
            p.tube("Steel", [(-0.11, 0.166, hz - 0.35), (0.11, 0.166, hz - 0.35)], 0.011, 8)
            p.handle("Steel", (-0.09, 0.183, hz + 0.21), (0.09, 0.183, hz + 0.21), (0, 0.055, 0.0), 0.008)
    # The ladder on its brackets, and the hoops round it
    out = r + 0.22
    top = eave + 0.95
    for s in (-1, 1):
        p.box("Steel", (s * 0.22 - 0.006, foot, out - 0.032), (s * 0.22 + 0.006, eave + 0.02, out + 0.032), 0.002)
        # Over the edge the stiles spread and come back down on the roof
        p.tube("Enamel", [(s * 0.22, eave - 0.02, out), (s * 0.22, eave + 0.1, out), (s * 0.31, eave + 0.32, out), (s * 0.31, top + 0.1, out), (s * 0.31, top + 0.1, r - 0.42), (s * 0.31, eave + 0.1, r - 0.42)],
               0.02, 8, 0.12, tint=YELLOW)
        p.box("Steel", (s * 0.22 - 0.05, foot, out - 0.05), (s * 0.22 + 0.05, foot + 0.012, out + 0.05), 0.002)
        y = 0.95
        while y < eave - 0.2:
            p.box("Steel", (s * 0.22 - 0.005, y - 0.025, r - 0.02), (s * 0.22 + 0.005, y + 0.025, out), 0.0)
            p.box("Enamel", (s * 0.22 - 0.06, y - 0.06, r - 0.02), (s * 0.22 + 0.06, y + 0.06, r + 0.012), 0.002, tint=skin)
            y += 1.5
    y = foot + 0.3
    while y < eave + 0.02:
        p.cyl("Steel", (0, y, out), 0.013, 0.45, "x", 8)
        y += 0.3
    if big:
        def hoop(y):
            return [(-0.22, y, out + 0.01), (-0.37, y, out + 0.16), (-0.39, y, out + 0.42), (-0.24, y, out + 0.68), (0.0, y, out + 0.76), (0.24, y, out + 0.68), (0.39, y, out + 0.42), (0.37, y, out + 0.16), (0.22, y, out + 0.01)]
        low, last = foot + 2.35, eave + 0.95
        rings = max(2, round((last - low) / 0.9)) + 1
        for k in range(rings):
            p.tube("Enamel", hoop(low + (last - low) * k / (rings - 1)), 0.014, 6, 0.1, tint=YELLOW)
        for q in hoop(0.0)[1:-1]:
            p.box("Enamel", (q[0] - 0.014, low, q[2] - 0.014), (q[0] + 0.014, last, q[2] + 0.014), 0.0, tint=YELLOW)
        # A guard rail round the roof but where the ladder comes up, a kick plate at its foot
        away = math.degrees(math.asin(min(0.9, 0.42 / r)))
        rr = r - 0.03
        arc = [math.radians(away + (360.0 - 2 * away) * k / 40) for k in range(41)]
        for up, size in ((1.05, 0.021), (0.55, 0.016)):
            p.tube("Enamel", [(rr * math.sin(a), eave + up, rr * math.cos(a)) for a in arc], size, 8, tint=YELLOW)
        for a, b in zip(arc, arc[1:]):
            m = (a + b) / 2
            with p.at((0, 0, 0), yaw=math.degrees(m)):
                w = rr * math.sin((b - a) / 2) + 0.004
                p.box("Enamel", (-w, eave + 0.02, rr - 0.004), (w, eave + 0.13, rr + 0.004), 0.0, tint=YELLOW)
        posts = max(8, round(2 * math.pi * r / 1.5))
        for k in range(posts + 1):
            a = math.radians(away + (360.0 - 2 * away) * k / posts)
            p.cyl("Enamel", (rr * math.sin(a), eave + 0.535, rr * math.cos(a)), 0.02, 1.05, seg=8, tint=YELLOW)
            p.cyl("Steel", (rr * math.sin(a), eave + 0.02, rr * math.cos(a)), 0.05, 0.02, seg=10)
    # The manway at its foot, its cover on a davit
    with p.at((0, 0, 0), yaw=-42.0):
        y = foot + 0.75 if big else foot + 0.62
        w = 0.3
        p.cyl("Enamel", (0, y, r + 0.02), w + 0.14, 0.05, "z", 28, tint=skin)
        p.cyl("Enamel", (0, y, r + 0.09), w, 0.2, "z", 28, tint=skin)
        p.cyl("Enamel", (0, y, r + 0.18), w + 0.075, 0.028, "z", 28, 0.003, tint=skin)
        p.cyl("Enamel", (0, y, r + 0.212), w + 0.075, 0.028, "z", 28, 0.003, tint=GREY)
        bolted(p, (0, y, r + 0.232), "z", w + 0.04, 0.02, 16)
        p.handle("Steel", (-0.08, y - 0.12, r + 0.226), (0.08, y - 0.12, r + 0.226), (0, 0, 0.055), 0.009)
        p.tube("Steel", [(w + 0.12, y - 0.1, r + 0.02), (w + 0.12, y - 0.1, r + 0.16), (w + 0.12, y + w + 0.2, r + 0.16), (0.0, y + w + 0.2, r + 0.24), (0.0, y + w - 0.02, r + 0.25)], 0.017, 8, 0.06)
    # The outlet: a flanged stub, a gate valve, and the line down into the ground
    with p.at((0, 0, 0), yaw=34.0):
        y, q = 0.62, 0.105
        p.cyl("Enamel", (0, y, r + 0.02), q + 0.1, 0.04, "z", 24, tint=skin)
        p.cyl("Steel", (0, y, r + 0.12), q, 0.24, "z", 20)
        for z in (0.25, 0.28, 0.62, 0.65):
            p.cyl("Steel", (0, y, r + z), q + 0.065, 0.026, "z", 24, 0.003)
        bolted(p, (0, y, r + 0.232), "z", q + 0.036, 0.016, 8)
        bolted(p, (0, y, r + 0.668), "z", q + 0.036, 0.016, 8)
        p.lathe("Enamel", [(q, -0.16), (q + 0.02, -0.1), (q + 0.05, -0.05), (q + 0.05, 0.05), (q + 0.02, 0.1), (q, 0.16)], (0, y, r + 0.45), "z", 20, tint=BLUE)
        p.box("Enamel", (-0.1, y, r + 0.39), (0.1, y + 0.24, r + 0.51), 0.02, 2, tint=BLUE)
        p.box("Enamel", (-0.13, y + 0.24, r + 0.36), (0.13, y + 0.265, r + 0.54), 0.004, tint=BLUE)
        p.box("Enamel", (-0.13, y + 0.268, r + 0.36), (0.13, y + 0.293, r + 0.54), 0.004, tint=BLUE)
        p.cyl("Enamel", (0, y + 0.37, r + 0.45), 0.05, 0.16, seg=14, r2=0.035, tint=BLUE)
        p.cyl("Steel", (0, y + 0.52, r + 0.45), 0.014, 0.2, seg=8)
        handwheel(p, (0, y + 0.57, r + 0.45), "y", 0.15)
        p.tube("Steel", [(0, y, r + 0.66), (0, y, r + 0.95), (0, -0.25, r + 0.95)], q, 18, 0.24)
        p.cyl("Steel", (0, 0.03, r + 0.95), q + 0.05, 0.05, seg=20)
    # What fills it, up its side and over the edge
    with p.at((0, 0, 0), yaw=118.0):
        z = r + 0.19
        p.tube("Steel", [(0, -0.25, z), (0, eave + 0.32, z), (0, eave + 0.32, r - 0.38), (0, eave - 0.05, r - 0.38)], 0.06, 14, 0.2)
        p.cyl("Steel", (0, 0.03, z), 0.1, 0.05, seg=16)
        y = 1.1
        while y < eave - 0.3:
            for s in (-1, 1):
                p.box("Steel", (s * 0.075 - 0.005, y - 0.025, r - 0.02), (s * 0.075 + 0.005, y + 0.025, z + 0.02), 0.0)
            p.lathe("Steel", [(0.061, -0.022), (0.069, -0.022), (0.069, 0.022), (0.061, 0.022), (0.061, -0.022)], (0, y, z), seg=14)
            y += 1.6
        p.cyl("Steel", (0, foot + 1.0, z), 0.1, 0.022, seg=18, bevel=0.003)
        p.cyl("Steel", (0, foot + 1.025, z), 0.1, 0.022, seg=18, bevel=0.003)
    # The level board: a float's wire over its wheels to a pointer on a scale
    with p.at((0, 0, 0), yaw=-14.0 if big else -22.0):
        a, b, z = foot + 0.9, eave - 0.25, r + 0.075
        p.box("Enamel", (-0.09, a, z - 0.012), (0.09, b, z), 0.003, tint=PALE)
        for k in range(int((b - a - 0.1) / 0.1)):
            long = k % 5 == 0
            y = a + 0.08 + k * 0.1
            p.box("DarkPlastic", (-0.08, y - (0.007 if long else 0.004), z - 0.002), (0.0 if long else -0.04, y + (0.007 if long else 0.004), z + 0.0015), 0.0)
        for y in (a + 0.12, (a + b) / 2, b - 0.12):
            for s in (-1, 1):
                p.box("Steel", (s * 0.06 - 0.02, y - 0.02, r - 0.02), (s * 0.06 + 0.02, y + 0.02, z - 0.01), 0.0)
        mark = a + (b - a) * 0.38
        p.prism("Enamel", [(0.012, mark), (0.085, mark - 0.045), (0.085, mark + 0.045)], "z", z + 0.006, z + 0.016, 0.0, tint=RED)
        p.tube("Steel", [(0.055, mark, z + 0.01), (0.055, eave + 0.1, z + 0.01)], 0.004, 5)
        p.box("Steel", (0.03, b, z - 0.03), (0.08, eave + 0.08, z - 0.018), 0.0)
        p.cyl("Steel", (0.055, eave + 0.1, z - 0.02), 0.035, 0.025, "x", 14)
        p.tube("Steel", [(0.055, eave + 0.132, z - 0.02), (0.055, eave + 0.132, r - 0.3)], 0.004, 5)
        p.box("Steel", (0.02, eave + 0.02, r - 0.33), (0.09, eave + 0.16, r - 0.27), 0.004)
    return p

export([gantry, lambda: [tank("tank_a", 2.6, 3.2), tank("tank_b", 3.6, 5.0), tank("tank_c", 5.6, 7.0)], lambda: [rack_bent(), rack_bay(), rack_end("pipe_rack_end_a", -1), rack_end("pipe_rack_end_b", 1)], solar_bay, lambda: fence("low", 1.2, False), lambda: fence("mid", 2.2, True), lambda: fence("tall", 3.0, True),
        house, lambda: [lift_car(), lift_leaf(), lift_landing()]], "structures")
