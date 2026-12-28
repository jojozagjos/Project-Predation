"""What stands about on a site's landing pad (Game/World/SitePads.cpp)"""

import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from parts import *  # noqa: E402,F403
from proplib import Prop, export  # noqa: E402

YELLOW = (1.5, 1.05, 0.25)
RED = (1.2, 0.2, 0.14)  # On Paint, whose own colour is a yellow
GREEN = (0.4, 0.46, 0.32)
GREY = (0.75, 0.78, 0.8)
BLUEGREY = (0.5, 0.62, 0.72)

def road_wheel(p, at, r=0.22, wide=0.14):
    """A tyre on its hub, its axle along x."""
    p.lathe("DarkPlastic", [(r * 0.55, -wide / 2), (r * 0.9, -wide / 2), (r, -wide * 0.32), (r, wide * 0.32), (r * 0.9, wide / 2), (r * 0.55, wide / 2)], at, "x", 24)
    p.cyl("Steel", at, r * 0.57, wide * 0.7, "x", 18, bevel=0.006)
    for k in range(5):
        a = 2 * math.pi * k / 5
        for s in (-1, 1):
            p.bolt("DarkSteel", (at[0] + s * wide * 0.35, at[1] + math.cos(a) * r * 0.3, at[2] + math.sin(a) * r * 0.3), "x", 0.012, 0.014)

def towbar(p, z, y=0.3, reach=0.75):
    for s in (-1, 1):
        p.tube("DarkSteel", [(s * 0.3, y, z), (0.0, y, z - reach)], 0.02, 8)
    p.box("DarkSteel", (-0.035, y - 0.03, z - reach - 0.09), (0.035, y + 0.03, z - reach + 0.04), 0.006)
    p.tube("DarkSteel", [(0.0, 0.015, z - reach * 0.75), (0.0, y, z - reach * 0.75)], 0.018, 8)
    p.box("DarkSteel", (-0.06, 0.0, z - reach * 0.75 - 0.06), (0.06, 0.016, z - reach * 0.75 + 0.06), 0.003)

def power_cart():
    p = Prop("pad_power_cart", 1)
    w, d = 0.95, 1.6
    p.box("DarkSteel", (-w / 2, 0.27, -d / 2), (w / 2, 0.35, d / 2), 0.008)
    for s in (-1, 1):
        road_wheel(p, (s * (w / 2 + 0.09), 0.24, 0.2), 0.24)
    p.cyl("DarkSteel", (0, 0.24, 0.2), 0.025, w + 0.2, "x", 10)
    p.prism("Paint", [(-d / 2 + 0.03, 0.35), (-d / 2 + 0.03, 1.0), (-d / 2 + 0.2, 1.15), (d / 2 - 0.1, 1.15), (d / 2 - 0.03, 1.08), (d / 2 - 0.03, 0.35)], "x", -w / 2 + 0.02, w / 2 - 0.02, 0.02, 2, tint=YELLOW)
    for s in (-1, 1):
        x = s * (w / 2 - 0.02)
        for k in range(9):
            with p.at((x, 0.55 + k * 0.045, 0.35), roll=s * 30):
                p.box("DarkSteel", (-0.012, -0.003, -0.28), (0.012, 0.003, 0.28), 0)
        p.box("DarkSteel", (x - 0.004, 0.45, -0.5), (x + 0.004, 1.0, -0.494), 0)
        p.handle("DarkSteel", (x, 0.74, -0.44), (x, 0.74, -0.3), (s * 0.035, 0, 0), 0.007)
    # Its panel, and the lead it gives its power by, coiled on its hook
    z = -d / 2 + 0.028
    p.box("DarkPlastic", (-0.34, 0.62, z - 0.012), (0.34, 0.95, z + 0.004), 0.004)
    with p.at((-0.2, 0.83, z - 0.012)):
        dial(p, (0, 0, 0), 0.05)
    with p.at((0.0, 0.83, z - 0.012)):
        dial(p, (0, 0, 0), 0.05)
    for k in range(3):
        p.cyl("Plastic", (0.15 + k * 0.06, 0.85, z - 0.018), 0.014, 0.014, "z", 12, tint=((1.1, 0.2, 0.15), (0.3, 1.0, 0.4), (1.1, 0.8, 0.2))[k])
        p.cyl("Steel", (0.15 + k * 0.06, 0.72, z - 0.018), 0.017, 0.016, "z", 12)
    for k in range(4):
        p.tube("DarkPlastic", [(0.15 * math.cos(a), 0.47 + 0.11 * math.sin(a), z - 0.03 - 0.028 * k) for a in [2 * math.pi * q / 18 for q in range(18)]], 0.014, 8, closed=True)
    p.tube("Steel", [(0, 0.585, z + 0.01), (0, 0.585, z - 0.15), (0, 0.62, z - 0.16)], 0.01, 8, bend=0.015)
    p.cyl("DarkSteel", (0.25, 1.22, 0.45), 0.04, 0.18, "y", 14)
    p.cyl("DarkSteel", (0.25, 1.318, 0.45), 0.06, 0.02, "y", 14, bevel=0.003)
    p.tube("Steel", [(-0.06, 1.14, 0.0), (-0.06, 1.2, 0.0), (0.06, 1.2, 0.0), (0.06, 1.14, 0.0)], 0.012, 8, bend=0.02)
    towbar(p, -d / 2)
    return [p]

def bowser():
    p = Prop("pad_bowser", 2)
    w, d = 1.15, 2.3
    for s in (-1, 1):
        p.box("DarkSteel", (s * 0.34 - 0.04, 0.34, -d / 2), (s * 0.34 + 0.04, 0.44, d / 2), 0.006)
        for z in (0.1, 0.62):
            road_wheel(p, (s * (w / 2 + 0.02), 0.27, z), 0.27, 0.16)
            # Its axle held under the frame
            p.box("DarkSteel", (s * 0.34 - 0.035, 0.23, z - 0.05), (s * 0.34 + 0.035, 0.35, z + 0.05), 0.006)
        p.sheet("DarkSteel", 8, 1, lambda u, v, s=s: (s * (w / 2 - 0.08) + s * 0.2 * v, 0.34 + 0.25 * math.sin(math.pi * u) ** 0.4, -0.24 + 1.2 * u), 0.006, both=True)
        for z in (-0.03, 0.36, 0.75):
            p.tube("DarkSteel", [(s * 0.36, 0.42, z), (s * 0.5, 0.5, z), (s * 0.5, 0.578 if z == 0.36 else 0.555, z)], 0.012, 6)
    for z in (0.1, 0.62):
        p.cyl("DarkSteel", (0, 0.27, z), 0.03, w, "x", 10)
    p.lathe("Plastic", [(0.0, -1.02), (0.3, -1.0), (0.44, -0.93), (0.49, -0.82), (0.49, 0.82), (0.44, 0.93), (0.3, 1.0), (0.0, 1.02)], (0, 0.96, 0.02), "z", 32, (1.12, 1.0), tint=GREY)
    for z in (-0.6, 0.0, 0.62):
        p.lathe("Steel", [(0.49, -0.025), (0.498, -0.02), (0.498, 0.02), (0.49, 0.025)], (0, 0.96, z), "z", 32, (1.12, 1.0))
        p.box("DarkSteel", (-0.42, 0.42, z - 0.04), (0.42, 0.6, z + 0.04), 0.004)
    p.lathe("Paint", [(0.489, -0.12), (0.495, -0.12), (0.495, 0.12), (0.489, 0.12)], (0, 0.96, 0.3), "z", 32, (1.12, 1.0), tint=RED)
    p.cyl("Steel", (0, 1.47, 0.0), 0.2, 0.07, "y", 24, bevel=0.008)
    p.cyl("DarkSteel", (0, 1.52, 0.0), 0.17, 0.03, "y", 24, bevel=0.006)
    p.tube("Steel", [(-0.07, 1.53, 0), (-0.07, 1.58, 0), (0.07, 1.58, 0), (0.07, 1.53, 0)], 0.01, 8, bend=0.02)
    for s in (-1, 1):
        p.sheet("Print", 4, 10, lambda u, v, s=s: (s * 0.493 * math.cos(0.25 - v * 0.4), 0.96 + 0.493 * 1.12 * math.sin(0.25 - v * 0.4), -0.3 - s * (u - 0.5) * 0.5), page="fuel")
    # Its pump and its hose on their shelf at the front
    z = -d / 2 + 0.08
    p.box("Steel", (-0.5, 0.44, z - 0.27), (0.5, 0.48, z + 0.06), 0.004)
    p.box("DarkSteel", (-0.42, 0.48, z - 0.17), (-0.04, 0.5, z - 0.03), 0.004)
    p.cyl("Plastic", (-0.32, 0.6, z - 0.1), 0.105, 0.17, "x", 20, bevel=0.01, tint=BLUEGREY)
    p.cyl("DarkSteel", (-0.145, 0.6, z - 0.1), 0.075, 0.18, "x", 16, bevel=0.006)
    for x in (-0.36, -0.28, -0.1):
        p.box("DarkSteel", (x - 0.015, 0.495, z - 0.15), (x + 0.015, 0.56, z - 0.05), 0.003)
    p.tube("Steel", [(-0.32, 0.69, z - 0.1), (-0.32, 1.0, z - 0.1), (-0.32, 1.0, z + 0.17)], 0.02, 10, bend=0.06)
    p.cyl("DarkSteel", (-0.32, 0.72, z - 0.1), 0.032, 0.03, "y", 14, bevel=0.004)
    p.cyl("Steel", (-0.32, 0.85, z - 0.128), 0.012, 0.04, "z", 10)
    with p.at((-0.32, 0.85, z - 0.146)):
        dial(p, (0, 0, 0), 0.05)
    x, y = 0.235, 0.74
    for k in range(4):
        p.tube("DarkPlastic", [(x + 0.185 * math.cos(a), y + 0.185 * math.sin(a), z - 0.205 + 0.044 * k) for a in [2 * math.pi * q / 24 for q in range(24)]], 0.022, 8, closed=True)
    p.cyl("Steel", (x, y, z - 0.139), 0.166, 0.185, "z", 24)
    for e in (-0.236, -0.042):
        p.cyl("Paint", (x, y, z + e), 0.235, 0.01, "z", 28, tint=RED)
    p.cyl("Steel", (x, y, z - 0.11), 0.022, 0.32, "z", 12)
    p.box("DarkSteel", (x - 0.07, 0.48, z + 0.022), (x + 0.07, y + 0.05, z + 0.036), 0.004)
    towbar(p, -d / 2, 0.39, 0.85)
    return [p]

def pallet(p, w=1.2, d=1.0):
    for z in (-d / 2 + 0.05, 0.0, d / 2 - 0.05):
        p.box("Wood", (-w / 2, 0.0, z - 0.05), (w / 2, 0.022, z + 0.05), 0.002)
        for x in (-w / 2 + 0.06, 0.0, w / 2 - 0.06):
            p.box("Wood", (x - 0.055, 0.022, z - 0.048), (x + 0.055, 0.1, z + 0.048), 0.003)
        p.box("Wood", (-w / 2, 0.1, z - 0.05), (w / 2, 0.122, z + 0.05), 0.002)
    for k in range(7):
        x = -w / 2 + 0.05 + k * (w - 0.1) / 6
        p.box("Wood", (x - 0.048, 0.122, -d / 2), (x + 0.048, 0.144, d / 2), 0.003, tint=(0.9 + 0.04 * (k % 3),) * 3)
    return 0.144

def strap(p, x, y0, y1, z0, z1, axis="z"):
    """A cargo strap over a load, its buckle on its front."""
    e = 0.003
    if axis == "z":
        p.box("Fabric", (x - 0.02, y1, z0 - e), (x + 0.02, y1 + e, z1 + e), 0, tint=(1.2, 0.5, 0.2))
        for z in (z0, z1):
            s = -1 if z == z0 else 1
            p.box("Fabric", (x - 0.02, y0, min(z, z + s * e)), (x + 0.02, y1 + e, max(z, z + s * e)), 0, tint=(1.2, 0.5, 0.2))
        p.box("Steel", (x - 0.03, (y0 + y1) / 2 - 0.05, z0 - 0.02), (x + 0.03, (y0 + y1) / 2 + 0.05, z0 - 0.002), 0.004)

def loads():
    a = Prop("pad_pallet_cartons", 3)
    y = pallet(a)
    for row in range(3):
        for i in range(3):
            for k in range(2):
                if row == 2 and i == 2:
                    continue
                x, z = -0.39 + i * 0.385, -0.24 + k * 0.47
                h = 0.3
                carton(a, (x - 0.188, y + row * h + 0.001, z - 0.23), (x + 0.188, y + (row + 1) * h - 0.002, z + 0.23), tint=(0.94 + 0.05 * ((row + i + k) % 2),) * 3)
    strap(a, -0.2, 0.1, y + 0.9, -0.475, 0.465)

    b = Prop("pad_pallet_drums", 4)
    y = pallet(b)
    for x, z, c in ((-0.3, -0.24, BLUEGREY), (0.3, -0.24, BLUEGREY), (-0.3, 0.26, BLUEGREY), (0.3, 0.26, RED)):
        drum(b, (x, y, z), c, 0.24, 0.78)

    c = Prop("pad_drum", 5)
    drum(c, (0, 0, 0), RED, 0.29, 0.88)

    # A cargo case, ribbed, its lid clamped, feet to stack it on another
    e = Prop("pad_case", 6)
    w, h, d = 1.2, 0.72, 0.8
    e.box("Plastic", (-w / 2, 0.05, -d / 2), (w / 2, h - 0.15, d / 2), 0.02, 2, tint=GREEN)
    e.box("Plastic", (-w / 2, h - 0.145, -d / 2), (w / 2, h, d / 2), 0.02, 2, tint=GREEN)
    e.box("DarkSteel", (-w / 2 + 0.01, h - 0.155, -d / 2 + 0.01), (w / 2 - 0.01, h - 0.14, d / 2 - 0.01), 0)
    for s in (-1, 1):
        for q in (-1, 1):
            e.box("DarkPlastic", (s * (w / 2 - 0.12), 0.0, q * (d / 2 - 0.12)), (s * (w / 2 - 0.02), 0.052, q * (d / 2 - 0.02)), 0.006)
            for lo, hi in ((0.05, 0.13), (h - 0.08, h + 0.004)):
                e.box("Steel", (s * (w / 2 - 0.08), lo, q * (d / 2 - 0.08)), (s * (w / 2 + 0.004), hi, q * (d / 2 + 0.004)), 0.01, 2)
        for x in (-0.36, 0.0, 0.36):
            e.box("Plastic", (x - 0.05, 0.1, s * (d / 2 - 0.004)), (x + 0.05, h - 0.2, s * (d / 2 + 0.014)), 0.008, 2, tint=GREEN)
        for x in (-0.18, 0.18):
            e.box("Steel", (x - 0.03, h - 0.21, s * (d / 2 - 0.004)), (x + 0.03, h - 0.09, s * (d / 2 + 0.018)), 0.005)
        e.tube("Steel", [(s * w / 2, 0.4, -0.12), (s * (w / 2 + 0.035), 0.4, -0.12), (s * (w / 2 + 0.035), 0.4, 0.12), (s * w / 2, 0.4, 0.12)], 0.009, 8, bend=0.015)
        # Its strap hinges at the back, its catches at the front, a seal between lid and case
        for x in (-0.18, 0.18):
            if s > 0:
                e.cyl("Steel", (x, h - 0.148, d / 2 + 0.02), 0.011, 0.075, "x", 14, bevel=0.002)
            else:
                e.box("DarkSteel", (x - 0.018, h - 0.2, -d / 2 - 0.03), (x + 0.018, h - 0.115, -d / 2 - 0.016), 0.004, 2)
                e.tube("Steel", [(x - 0.014, h - 0.15, -d / 2 - 0.024), (x - 0.014, h - 0.096, -d / 2 - 0.028), (x + 0.014, h - 0.096, -d / 2 - 0.028), (x + 0.014, h - 0.15, -d / 2 - 0.024)], 0.003, 6, bend=0.006)
            for y in (h - 0.195, h - 0.105):
                e.bolt("DarkSteel", (x, y, s * (d / 2 + 0.018)), "z", 0.006, 0.006)
        e.box("DarkPlastic", (-w / 2 + 0.03, h - 0.152, s * (d / 2 - 0.002) - 0.004), (w / 2 - 0.03, h - 0.143, s * (d / 2 - 0.002) + 0.004), 0.002)
        e.box("DarkSteel", (s * (w / 2 - 0.002) - 0.006, 0.34, -0.17), (s * (w / 2 - 0.002) + 0.006, 0.46, 0.17), 0.005, 2)
        for z in (-0.145, 0.145):
            e.bolt("Steel", (s * (w / 2 + 0.005), 0.4, z), "x", 0.008, 0.006)
        # Its label in a holder riveted on
        z = s * (d / 2 + 0.001)
        for lo, hi in (((0.05, 0.262), (0.31, 0.274)), ((0.05, 0.386), (0.31, 0.398)), ((0.05, 0.262), (0.062, 0.398)), ((0.298, 0.262), (0.31, 0.398))):
            a_, b_ = sorted((s * lo[0], s * hi[0]))
            e.box("Steel", (a_, lo[1], min(z, z + s * 0.006)), (b_, hi[1], max(z, z + s * 0.006)), 0.001)
        for x in (0.056, 0.304):
            for y in (0.268, 0.392):
                e.bolt("DarkSteel", (s * x, y, z + s * 0.0065), "z", 0.004, 0.003)
        e.card("crate", (s * 0.18, 0.33, s * (d / 2 + 0.0012)), 0.22, 0.11, yaw=0 if s < 0 else 180)
    for x in (-0.4, -0.2, 0.0, 0.2, 0.4):
        e.box("Plastic", (x - 0.035, h - 0.004, -d / 2 + 0.09), (x + 0.035, h + 0.008, d / 2 - 0.09), 0.006, 2, tint=GREEN)

    # Gas bottles stood in a cage, chained
    g = Prop("pad_gas_rack", 7)
    w, d = 1.1, 0.62
    g.box("DarkSteel", (-w / 2, 0.04, -d / 2), (w / 2, 0.07, d / 2), 0.004)
    for s in (-1, 1):
        g.box("DarkSteel", (s * 0.4 - 0.05, 0.0, -d / 2), (s * 0.4 + 0.05, 0.04, d / 2), 0.004)
        for z in (-d / 2 + 0.025, d / 2 - 0.025):
            g.box("Paint", (s * (w / 2 - 0.05), 0.07, z - 0.025), (s * w / 2, 1.45, z + 0.025), 0.004, tint=YELLOW)
        g.box("Paint", (s * (w / 2 - 0.05), 1.4, -d / 2), (s * w / 2, 1.45, d / 2), 0.004, tint=YELLOW)
    for y in (0.5, 1.0, 1.4):
        g.box("Paint", (-w / 2, y, d / 2 - 0.05), (w / 2, y + 0.05, d / 2), 0.004, tint=YELLOW)
    for k in range(4):
        for j in range(2):
            if k == 3 and j == 0:
                continue
            x, z = -0.375 + k * 0.25, -0.13 + j * 0.25
            bottle_tint = (0.35, 0.5, 0.75) if k < 2 else (0.85, 0.87, 0.9)
            g.lathe("Plastic", [(0.0, 0.0), (0.1, 0.0), (0.11, 0.02), (0.11, 1.02), (0.095, 1.1), (0.05, 1.16), (0.04, 1.2), (0.0, 1.2)], (x, 0.07, z), "y", 20, tint=bottle_tint)
            g.cyl("Steel", (x, 1.3, z), 0.02, 0.07, "y", 10)
            g.cyl("DarkSteel", (x, 1.34, z), 0.035, 0.018, "y", 12, bevel=0.003)
    g.tube("Steel", [(-w / 2 + 0.03, 0.82, -d / 2 + 0.02), (-0.2, 0.79, -d / 2 + 0.045), (0.2, 0.79, -d / 2 + 0.045), (w / 2 - 0.03, 0.82, -d / 2 + 0.02)], 0.008, 6)
    return [a, b, c, e, g]

def drum(p, at, tint, r, h):
    p.lathe("Paint" if tint is RED else "Plastic", [(0.0, 0.015), (r * 0.94, 0.015), (r * 0.94, 0.0), (r, 0.0), (r, h * 0.32), (r * 1.025, h * 0.335), (r, h * 0.35), (r, h * 0.65), (r * 1.025, h * 0.665), (r, h * 0.68),
                      (r, h), (r * 0.94, h), (r * 0.94, h - 0.015), (0.0, h - 0.015)], at, "y", 28, tint=tint)
    x, y, z = at
    p.sheet("Print", 12, 1, lambda u, v: (x + math.sin((0.5 - u) * 1.5) * r * 1.004, y + h * 0.6 - v * h * 0.2, z - math.cos((0.5 - u) * 1.5) * r * 1.004), page="drum")
    p.cyl("Steel", (x + r * 0.6, y + h - 0.008, z), 0.03, 0.016, "y", 14, bevel=0.002)
    p.cyl("Steel", (x - r * 0.6, y + h - 0.01, z), 0.016, 0.012, "y", 12)

def ground():
    # A flat trolley, its handle up, what it last carried still on it
    p = Prop("pad_trolley", 8)
    w, d = 0.75, 1.25
    for s in (-1, 1):
        for z in (-d / 2 + 0.15, d / 2 - 0.15):
            swivel_wheel(p, (s * (w / 2 - 0.09), 0, z), 0.075)
    p.box("Steel", (-w / 2, 0.168, -d / 2), (w / 2, 0.2, d / 2), 0.008)
    p.box("DarkPlastic", (-w / 2 + 0.03, 0.2, -d / 2 + 0.03), (w / 2 - 0.03, 0.204, d / 2 - 0.03), 0)
    p.tube("Paint", [(-w / 2 + 0.05, 0.18, d / 2 - 0.03), (-w / 2 + 0.05, 1.0, d / 2 + 0.02), (w / 2 - 0.05, 1.0, d / 2 + 0.02), (w / 2 - 0.05, 0.18, d / 2 - 0.03)], 0.016, 10, bend=0.07, tint=YELLOW)
    p.tube("Paint", [(-w / 2 + 0.05, 0.6, d / 2 - 0.004), (w / 2 - 0.05, 0.6, d / 2 - 0.004)], 0.012, 8, tint=YELLOW)
    carton(p, (-0.28, 0.205, 0.1), (0.14, 0.5, 0.5))
    p.box("Plastic", (-0.2, 0.205, -0.5), (0.22, 0.43, -0.1), 0.015, 2, tint=(0.4, 0.5, 0.6))
    p.box("DarkPlastic", (-0.21, 0.4, -0.51), (0.23, 0.44, -0.09), 0.01, 2)
    # A lip round its deck, the tote's ribs and grips, grips on its handle
    for s in (-1, 1):
        p.box("DarkSteel", (s * (w / 2 - 0.004) - 0.004, 0.17, -d / 2 + 0.02), (s * (w / 2 - 0.004) + 0.004, 0.218, d / 2 - 0.05), 0.002)
        p.box("DarkPlastic", (s * (w / 2 + 0.006) - 0.012, 0.172, -d / 2 + 0.05), (s * (w / 2 + 0.006) + 0.012, 0.196, d / 2 - 0.08), 0.006, 2)
        p.tube("DarkPlastic", [(s * 0.1, 1.0, d / 2 + 0.02), (s * 0.24, 1.0, d / 2 + 0.02)], 0.021, 14)
        for q in range(3):
            p.box("Plastic", (0.01 + s * 0.21 - 0.004, 0.23, -0.44 + q * 0.12), (0.01 + s * 0.21 + 0.004, 0.395, -0.4 + q * 0.12), 0.003, tint=(0.4, 0.5, 0.6))
            p.box("Plastic", (-0.12 + q * 0.11, 0.23, -0.3 + s * 0.2 - 0.004), (-0.08 + q * 0.11, 0.395, -0.3 + s * 0.2 + 0.004), 0.003, tint=(0.4, 0.5, 0.6))
        p.handle("DarkSteel", (0.01 + s * 0.209, 0.35, -0.35), (0.01 + s * 0.209, 0.35, -0.25), (s * 0.03, 0, 0), 0.006)
    for x in (-w / 2 + 0.05, w / 2 - 0.05):
        p.box("DarkSteel", (x - 0.035, 0.16, d / 2 - 0.06), (x + 0.035, 0.25, d / 2 - 0.012), 0.004)
        p.bolt("Steel", (x, 0.225, d / 2 - 0.01), "z", 0.009, 0.008)

    # A hose on its reel in a frame on the ground
    r = Prop("pad_hose_reel", 9)
    for s in (-1, 1):
        r.box("DarkSteel", (s * 0.36 - 0.03, 0.0, -0.35), (s * 0.36 + 0.03, 0.05, 0.35), 0.005)
        for q in (-1, 1):
            r.tube("Paint", [(s * 0.36, 0.04, q * 0.3), (s * 0.36, 0.5, 0.0)], 0.022, 10, tint=RED)
        r.cyl("Paint", (s * 0.28, 0.5, 0), 0.4, 0.014, "x", 32, tint=RED)
        r.cyl("Steel", (s * 0.345, 0.5, 0), 0.045, 0.12, "x", 16, bevel=0.005)
    for q in (-1, 1):
        r.box("DarkSteel", (-0.36, 0.005, q * 0.3 - 0.025), (0.36, 0.045, q * 0.3 + 0.025), 0.005)
    r.cyl("Steel", (0, 0.5, 0), 0.16, 0.55, "x", 20)
    for layer, count in ((0, 11), (1, 10), (2, 11)):
        for k in range(count):
            x = -0.235 + 0.047 * (k + (0.5 if layer == 1 else 0))
            rr = 0.185 + layer * 0.043
            r.tube("DarkPlastic", [(x, 0.5 + rr * math.cos(a), rr * math.sin(a)) for a in [2 * math.pi * q / 22 for q in range(22)]], 0.0235, 6, closed=True)
    r.tube("DarkPlastic", [(0.1, 0.5, -0.27), (0.1, 0.2, -0.29), (0.1, 0.025, -0.42), (0.02, 0.025, -0.75), (-0.16, 0.025, -0.95)], 0.0235, 8, bend=0.1)
    r.tube("Steel", [(-0.15, 0.027, -0.935), (-0.215, 0.027, -1.015)], 0.029, 12)
    r.tube("Steel", [(0.4, 0.5, 0), (0.46, 0.5, 0), (0.46, 0.32, 0.12), (0.54, 0.32, 0.12)], 0.013, 8, bend=0.02)

    # Fire bottles on a stand
    f = Prop("pad_fire_point", 10)
    f.box("DarkSteel", (-0.36, 0.0, -0.2), (0.36, 0.03, 0.2), 0.006)
    for s in (-1, 1):
        f.box("Paint", (s * 0.33 - 0.02, 0.03, 0.13), (s * 0.33 + 0.02, 1.4, 0.17), 0.004, tint=RED)
    f.box("Paint", (-0.36, 0.98, 0.14), (0.36, 1.4, 0.16), 0.005, tint=RED)
    f.card("extinguisher", (0, 1.19, 0.1395), 0.33, 0.3)
    f.box("Paint", (-0.36, 0.5, 0.135), (0.36, 0.55, 0.165), 0.004, tint=RED)
    for x in (-0.17, 0.17):
        f.lathe("Paint", [(0.0, 0.0), (0.08, 0.0), (0.085, 0.015), (0.085, 0.5), (0.07, 0.56), (0.025, 0.6), (0.0, 0.6)], (x, 0.03, 0.02), "y", 22, tint=RED)
        f.cyl("Steel", (x, 0.65, 0.02), 0.02, 0.06, "y", 10)
        f.box("DarkSteel", (x - 0.012, 0.67, -0.08), (x + 0.012, 0.685, 0.05), 0.003)
        f.tube("DarkPlastic", [(x + 0.02, 0.65, 0.02), (x + 0.1, 0.62, 0.0), (x + 0.105, 0.3, 0.0)], 0.011, 8, bend=0.05)
        f.lathe("Steel", [(0.086, -0.012), (0.089, -0.012), (0.089, 0.012), (0.086, 0.012)], (x, 0.42, 0.02), "y", 22)

    # A tool chest on wheels, one drawer left out
    t = Prop("pad_tool_chest", 11)
    w, d = 0.8, 0.5
    for s in (-1, 1):
        for z in (-0.17, 0.17):
            swivel_wheel(t, (s * 0.32, 0, z), 0.06)
    t.box("Paint", (-w / 2, 0.135, -d / 2), (w / 2, 0.95, d / 2), 0.008, 2, tint=RED)
    t.box("DarkPlastic", (-w / 2 - 0.01, 0.95, -d / 2 - 0.01), (w / 2 + 0.01, 0.975, d / 2 + 0.01), 0.008, 2)
    y = 0.16
    for k, high in enumerate((0.24, 0.16, 0.12, 0.12, 0.1)):
        out = 0.2 if k == 3 else 0.0
        t.box("Paint", (-w / 2 + 0.02, y, -d / 2 - 0.018 - out), (w / 2 - 0.02, y + high - 0.012, -d / 2 - 0.0 - out), 0.005, 2, tint=RED)
        t.box("Steel", (-w / 2 + 0.06, y + high - 0.045, -d / 2 - 0.032 - out), (w / 2 - 0.06, y + high - 0.022, -d / 2 - 0.016 - out), 0.004)
        if out:
            t.box("DarkSteel", (-w / 2 + 0.03, y + 0.01, -d / 2 - out), (w / 2 - 0.03, y + 0.016, -d / 2), 0)
            for s in (-1, 1):
                t.box("DarkSteel", (s * (w / 2 - 0.036), y + 0.01, -d / 2 - out), (s * (w / 2 - 0.03), y + high - 0.03, -d / 2), 0)
            for i in range(5):
                t.cyl("Steel", (-0.26 + i * 0.12, y + 0.028, -d / 2 - 0.1), 0.01, 0.15, "z", 10)
        y += high
    t.tube("Steel", [(w / 2, 0.8, -0.16), (w / 2 + 0.05, 0.8, -0.16), (w / 2 + 0.05, 0.8, 0.16), (w / 2, 0.8, 0.16)], 0.012, 8, bend=0.02)
    t.cyl("Steel", (-0.15, 0.992, 0.02), 0.014, 0.28, "x", 10)
    t.box("DarkPlastic", (0.08, 0.976, -0.12), (0.26, 1.01, 0.1), 0.008, 2)

    c = Prop("pad_chocks", 12)
    for x, yaw in ((-0.16, 12), (0.2, -20)):
        with c.at((x, 0, 0), yaw=yaw):
            c.prism("Paint", [(-0.13, 0.008), (-0.03, 0.13), (0.03, 0.13), (0.13, 0.008)], "x", -0.07, 0.07, 0.008, 2, tint=YELLOW)
            # Rubber under it, ribs up its two faces, an eye for its rope, its number cut in
            c.box("DarkPlastic", (-0.074, 0.0, -0.134), (0.074, 0.012, 0.134), 0.003)
            for s in (-1, 1):
                for k in range(5):
                    up = 0.12 + 0.17 * k
                    y, z = 0.008 + 0.122 * up, s * (0.13 - 0.1 * up)
                    with c.at((0, y, z), pitch=s * -39):
                        c.box("DarkPlastic", (-0.058, -0.002, -0.006), (0.058, 0.006, 0.006), 0.002)
                c.cyl("DarkSteel", (s * 0.072, 0.065, 0), 0.022, 0.006, "x", 18, bevel=0.002)
                c.tube("Steel", [(s * 0.074, 0.05, 0), (s * 0.095, 0.05, 0), (s * 0.095, 0.08, 0), (s * 0.074, 0.08, 0)], 0.004, 8, bend=0.01)
    c.tube("Fabric", [(-0.1, 0.05, 0.02), (-0.03, 0.009, 0.14), (0.06, 0.009, 0.18), (0.14, 0.05, 0.02)], 0.007, 6, bend=0.04)

    # A lamp low on the deck's edge
    e = Prop("pad_edge_lamp", 13)
    e.cyl("DarkSteel", (0, 0.01, 0), 0.11, 0.02, "y", 18, bevel=0.003)
    for k in range(4):
        a = math.pi * (k + 0.5) / 2
        e.bolt("Steel", (0.085 * math.cos(a), 0.022, 0.085 * math.sin(a)), "y", 0.01, 0.012)
    e.lathe("Paint", [(0.065, 0.02), (0.06, 0.05), (0.05, 0.34), (0.0, 0.34)], seg=18, tint=YELLOW)
    e.cyl("Own", (0, 0.385, 0), 0.043, 0.09, "y", 18)
    e.lathe("DarkSteel", [(0.0, 0.43), (0.075, 0.43), (0.072, 0.45), (0.03, 0.475), (0.0, 0.48)], seg=18)
    for k in range(3):
        a = 2 * math.pi * k / 3
        e.cyl("Steel", (0.056 * math.cos(a), 0.385, 0.056 * math.sin(a)), 0.005, 0.095, "y", 6)

    # A ring buoy on its stand, and its line
    b = Prop("pad_life_ring", 14)
    b.box("DarkSteel", (-0.2, 0.0, -0.12), (0.2, 0.02, 0.2), 0.004)
    b.box("Plastic", (-0.03, 0.02, 0.06), (0.03, 1.45, 0.1), 0.004, tint=(1.2, 1.2, 1.2))
    b.box("Plastic", (-0.3, 0.75, 0.05), (0.3, 1.45, 0.062), 0.01, 2, tint=(1.2, 1.2, 1.2))
    for k in range(8):
        arc = [math.radians(k * 45 + q * 45 / 6) for q in range(7)]
        b.tube("Plastic", [(0.235 * math.cos(a), 1.1 + 0.235 * math.sin(a), 0.0) for a in arc], 0.055, 12, tint=(1.2, 0.35, 0.12) if k % 2 == 0 else (1.2, 1.2, 1.2))
    b.tube("Steel", [(0, 1.29, 0.055), (0, 1.29, -0.07), (0, 1.33, -0.075)], 0.008, 8, bend=0.012)
    # Its grab line round it through straps, the board's frame and bolts, a hood over the lot
    for k in range(4):
        m = math.radians(k * 90 + 45)
        b.tube("Fabric", [((0.235 + 0.056 * math.cos(q)) * math.cos(m), 1.1 + (0.235 + 0.056 * math.cos(q)) * math.sin(m), 0.056 * math.sin(q)) for q in [2 * math.pi * i / 14 for i in range(14)]], 0.007, 6, closed=True, tint=(0.5, 0.5, 0.5))
        line = []
        for q in range(9):
            way = q / 8
            m2 = math.radians(k * 90 + 45 + 90 * way)
            out = 0.296 + 0.035 * math.sin(math.pi * way)
            line.append((out * math.cos(m2), 1.1 + out * math.sin(m2), 0.0))
        b.tube("Fabric", line, 0.006, 6, tint=(1.2, 1.1, 0.9))
    for s in (-1, 1):
        b.box("DarkSteel", (s * 0.3 - 0.008, 0.745, 0.044), (s * 0.3 + 0.008, 1.455, 0.068), 0.003)
        for y in (0.8, 1.4):
            b.bolt("Steel", (s * 0.27, y, 0.048), "z", 0.009, 0.006)
        b.box("DarkSteel", (s * 0.15 - 0.03, 0.02, 0.05), (s * 0.15 + 0.03, 0.026, 0.11), 0.002)
        b.bolt("Steel", (s * 0.15, 0.028, 0.08), "y", 0.01, 0.01)
        b.prism("DarkSteel", [(0.02, 0.02), (0.02, 0.16), (s * 0.0 + 0.1, 0.02)] if s > 0 else [(-0.02, 0.02), (-0.1, 0.02), (-0.02, 0.16)], "z", 0.075, 0.085, 0.001)
    b.prism("Plastic", [(0.075, 1.45), (-0.13, 1.44), (-0.135, 1.452), (0.075, 1.485)], "x", -0.33, 0.33, 0.004, 2, tint=(1.2, 0.35, 0.12))
    b.tube("Steel", [(0, 0.7, 0.065), (0, 0.7, -0.01), (0, 0.73, -0.015)], 0.006, 8, bend=0.01)
    for k in range(3):
        b.tube("Fabric", [(0.1 * math.cos(a), 0.6 + 0.12 * math.sin(a), 0.052 - 0.016 * k) for a in [2 * math.pi * q / 16 for q in range(16)]], 0.008, 6, closed=True, tint=(1.2, 0.8, 0.3))
    return [p, r, f, t, c, e, b]

def sea_ladder_head():
    """The top of a ladder up a deck's side: bolted to the edge (z 0, outwards -z), its stiles opening out and over onto the ends of the rail."""
    p = Prop("sea_ladder_head", 41)
    for s in (-1, 1):
        p.tube("Steel", [(s * 0.27, -0.9, -0.15), (s * 0.27, -0.04, -0.15), (s * 0.48, 0.22, -0.15), (s * 0.48, 1.05, -0.15), (s * 0.48, 1.05, 0.08)], 0.026, 12, bend=0.12)
        p.box("DarkSteel", (s * 0.27 - 0.06, -0.3, -0.012), (s * 0.27 + 0.06, -0.14, 0.004), 0.004)
        p.box("DarkSteel", (s * 0.27 - 0.018, -0.24, -0.15), (s * 0.27 + 0.018, -0.2, 0.0), 0.004)
        for y in (-0.275, -0.165):
            for x in (-0.04, 0.04):
                p.bolt("Steel", (s * 0.27 + x, y, -0.012), "z", 0.01, 0.008)
        p.cyl("DarkSteel", (s * 0.48, 1.05, 0.08), 0.036, 0.06, "x", 12, bevel=0.006)
    # The deck's edge to step off onto
    p.box("DarkSteel", (-0.42, -0.02, -0.11), (0.42, 0.004, 0.02), 0.004)
    return [p]

def site_sign():
    """A building's name board, two-posted; the game writes on it, its face at z -0.03, its middle 1.36 up."""
    p = Prop("site_sign", 40)
    for s in (-1, 1):
        x = s * 0.56
        p.box("Rubble", (x - 0.13, -0.25, -0.11), (x + 0.13, 0.05, 0.15), 0.02, 2)
        p.tube("Steel", [(x, 0.0, 0.02), (x, 1.66, 0.02)], 0.024, 12)
        p.cyl("DarkPlastic", (x, 1.67, 0.02), 0.026, 0.02, seg=12, bevel=0.005)
        for y in (1.2, 1.52):
            p.box("Steel", (x - 0.032, y - 0.015, -0.012), (x + 0.032, y + 0.015, 0.048), 0.004)
            p.bolt("DarkSteel", (x, y, -0.031), "z", 0.009, 0.005)
    p.box("Enamel", (-0.66, 1.14, -0.03), (0.66, 1.58, -0.012), 0.006, 2, tint=(0.07, 0.13, 0.16))
    for y in (1.16, 1.56):
        p.box("Enamel", (-0.63, y - 0.004, -0.0306), (0.63, y + 0.004, -0.0295), 0, tint=(0.95, 0.95, 0.9))
    return [p]

def ring_of(p, kind, at, r, count, size, high, axis="y", first=0.5):
    """Bolts round a flange."""
    for k in range(count):
        a = 2 * math.pi * (k + first) / count
        u, v = r * math.cos(a), r * math.sin(a)
        where = {"y": (at[0] + u, at[1], at[2] + v), "x": (at[0], at[1] + u, at[2] + v), "z": (at[0] + u, at[1] + v, at[2])}[axis]
        p.bolt(kind, where, axis, size, high)

def street():
    """What stands along an outpost's pavements, their fronts towards -z."""
    # A hydrant: cast barrel between two bolted flanges, a hose outlet each side and the big one in front
    h = Prop("street_hydrant", 51)
    red = (1.0, 0.1, 0.09)
    h.lathe("DarkSteel", [(0.0, 0.0), (0.2, 0.0), (0.2, 0.022), (0.193, 0.03), (0.0, 0.03)], seg=24)
    ring_of(h, "Steel", (0, 0.036, 0), 0.167, 8, 0.014, 0.014)
    h.lathe("Paint", [(0.0, 0.03), (0.145, 0.03), (0.13, 0.05), (0.112, 0.085), (0.105, 0.13), (0.105, 0.3), (0.112, 0.33), (0.128, 0.36), (0.13, 0.46), (0.118, 0.5), (0.112, 0.53),
                      (0.16, 0.54), (0.163, 0.547), (0.163, 0.566), (0.158, 0.572), (0.0, 0.572)], seg=28, tint=red)
    for k in range(6):
        a = 2 * math.pi * (k + 0.5) / 6
        with h.at((0, 0, 0), yaw=math.degrees(a)):
            h.prism("Paint", [(0.085, 0.045), (0.138, 0.045), (0.112, 0.13), (0.085, 0.13)], "z", -0.009, 0.009, 0.003, tint=red)
    h.lathe("Paint", [(0.0, 0.574), (0.158, 0.574), (0.163, 0.58), (0.163, 0.598), (0.157, 0.605), (0.128, 0.61), (0.124, 0.64), (0.108, 0.69), (0.08, 0.725), (0.05, 0.742), (0.046, 0.76), (0.0, 0.76)],
            seg=28, tint=red)
    ring_of(h, "Steel", (0, 0.609, 0), 0.146, 8, 0.012, 0.012)
    ring_of(h, "Steel", (0, 0.533, 0), 0.146, 8, 0.012, 0.012)
    h.cyl("Steel", (0, 0.782, 0), 0.026, 0.046, "y", 5, bevel=0.003)
    for s in (-1, 1):
        h.lathe("Paint", [(0.0, 0.09), (0.066, 0.09), (0.06, 0.125), (0.055, 0.155), (0.0, 0.155)] if s > 0 else [(0.0, -0.155), (0.055, -0.155), (0.06, -0.125), (0.066, -0.09), (0.0, -0.09)],
                (0, 0.41, 0), "x", 20, tint=red)
        h.cyl("Steel", (s * 0.176, 0.41, 0), 0.057, 0.045, "x", 20, bevel=0.006)
        for k in range(8):
            a = 2 * math.pi * k / 8
            h.box("Steel", (s * 0.176 - 0.017, 0.41 + 0.057 * math.sin(a) - 0.006, 0.057 * math.cos(a) - 0.006), (s * 0.176 + 0.017, 0.41 + 0.057 * math.sin(a) + 0.006, 0.057 * math.cos(a) + 0.006), 0.002)
        h.cyl("Steel", (s * 0.208, 0.41, 0), 0.02, 0.026, "x", 5, bevel=0.003)
        h.tube("DarkSteel", [(s * 0.198, 0.36, -0.02), (s * 0.185, 0.27, -0.03), (s * 0.15, 0.25, -0.03), (s * 0.112, 0.31, -0.03)], 0.005, 6, bend=0.04)
    h.lathe("Paint", [(0.0, -0.17), (0.075, -0.17), (0.082, -0.14), (0.09, -0.09), (0.0, -0.09)], (0, 0.4, 0), "z", 22, tint=red)
    h.cyl("Steel", (0, 0.4, -0.196), 0.08, 0.05, "z", 24, bevel=0.007)
    for k in range(10):
        a = 2 * math.pi * k / 10
        h.box("Steel", (0.08 * math.cos(a) - 0.007, 0.4 + 0.08 * math.sin(a) - 0.007, -0.214), (0.08 * math.cos(a) + 0.007, 0.4 + 0.08 * math.sin(a) + 0.007, -0.177), 0.002)
    h.cyl("Steel", (0, 0.4, -0.234), 0.024, 0.03, "z", 5, bevel=0.003)

    # A litter bin: a slatted steel case on short feet, its hood open front and back
    b = Prop("street_bin", 52)
    w, high = 0.26, 0.86
    for x in (-1, 1):
        for z in (-1, 1):
            b.box("DarkSteel", (x * 0.235 - 0.022, 0.0, z * 0.235 - 0.022), (x * 0.235 + 0.022, 1.16, z * 0.235 + 0.022), 0.005)
            b.box("DarkSteel", (x * 0.235 - 0.04, 0.0, z * 0.235 - 0.04), (x * 0.235 + 0.04, 0.012, z * 0.235 + 0.04), 0.003)
    b.box("DarkSteel", (-0.225, 0.07, -0.225), (0.225, 0.09, 0.225), 0.004)
    b.box("DarkPlastic", (-0.2, 0.09, -0.2), (0.2, high - 0.03, 0.2), 0.02, 2)
    green = (0.3, 0.4, 0.37)
    for side in range(4):
        with b.at((0, 0, 0), yaw=90 * side):
            for k in range(6):
                x = -0.175 + 0.07 * k
                b.box("Enamel", (x - 0.027, 0.11, -0.248), (x + 0.027, high - 0.05, -0.228), 0.004, tint=green)
            for y in (0.09, high - 0.05):
                b.box("DarkSteel", (-0.213, y, -0.252), (0.213, y + 0.036, -0.222), 0.004)
    for side in range(4):
        with b.at((0, 0, 0), yaw=90 * side):
            b.box("DarkSteel", (-0.24, high - 0.014, -0.25), (0.24, high + 0.012, -0.17), 0.005)
    for s in (-1, 1):
        b.box("Enamel", (s * 0.236 - 0.007, high + 0.012, -0.213), (s * 0.236 + 0.007, 1.13, 0.213), 0.003, tint=green)
    b.prism("Enamel", [(-0.29, 1.13), (0.29, 1.13), (0.29, 1.15), (0.17, 1.21), (-0.17, 1.21), (-0.29, 1.15)], "x", -0.285, 0.285, 0.007, 2, tint=green)
    b.box("Steel", (-0.13, 1.21, -0.07), (0.13, 1.218, 0.07), 0.003)
    for k in range(5):
        b.box("DarkPlastic", (-0.09 + 0.045 * k - 0.006, 1.2175, -0.045), (-0.09 + 0.045 * k + 0.006, 1.2195, 0.045), 0)
    b.cyl("Steel", (0.17, high - 0.1, -0.25), 0.017, 0.012, "z", 16, bevel=0.003)
    for y in (0.25, 0.65):
        b.cyl("Steel", (-0.262, y, -0.225), 0.01, 0.07, "y", 10, bevel=0.002)

    # A bollard: cast foot, tapered post, a band let into it
    q = Prop("street_bollard", 53)
    q.lathe("DarkSteel", [(0.0, 0.0), (0.15, 0.0), (0.15, 0.014), (0.143, 0.022), (0.105, 0.03), (0.088, 0.06), (0.082, 0.1), (0.076, 0.68), (0.082, 0.69), (0.082, 0.7), (0.0, 0.7)], seg=24)
    ring_of(q, "Steel", (0, 0.028, 0), 0.124, 4, 0.013, 0.014)
    q.cyl("Paint", (0, 0.745, 0), 0.074, 0.09, "y", 24, tint=YELLOW)
    q.lathe("DarkSteel", [(0.0, 0.79), (0.082, 0.79), (0.084, 0.797), (0.084, 0.81), (0.078, 0.83), (0.06, 0.86), (0.032, 0.878), (0.0, 0.882)], seg=24)

    # What feeds the street's lamps: two doors, louvred, under a rain lip
    f = Prop("street_box", 54)
    grey = (0.62, 0.66, 0.68)
    f.box("Rubble", (-0.52, -0.05, -0.23), (0.52, 0.1, 0.23), 0.015, 2, tint=(1.3, 1.3, 1.3))
    f.box("DarkSteel", (-0.47, 0.1, -0.18), (0.47, 0.15, 0.18), 0.004)
    f.box("Enamel", (-0.48, 0.15, -0.18), (0.48, 1.22, 0.19), 0.008, 2, tint=grey)
    for s in (-1, 1):
        x0, x1 = (0.006, 0.462) if s > 0 else (-0.462, -0.006)
        f.box("Enamel", (x0, 0.17, -0.198), (x1, 1.2, -0.178), 0.006, 2, tint=grey)
        for y0 in (0.23, 1.0):
            for k in range(5):
                with f.at(((x0 + x1) / 2, y0 + 0.03 * k, -0.2), pitch=-32):
                    f.box("Enamel", (-0.13, -0.011, -0.002), (0.13, 0.011, 0.002), 0.001, tint=grey)
        for y in (0.3, 0.69, 1.08):
            f.cyl("Steel", (s * 0.471, y, -0.19), 0.01, 0.08, "y", 10, bevel=0.002)
    f.box("DarkSteel", (0.03, 0.62, -0.206), (0.075, 0.8, -0.196), 0.004)
    f.handle("Steel", (0.0525, 0.65, -0.206), (0.0525, 0.77, -0.206), (0, 0, -0.035), 0.007)
    f.cyl("Steel", (0.0525, 0.635, -0.207), 0.008, 0.008, "z", 10)
    f.prism("Enamel", [(-0.25, 1.22), (0.21, 1.22), (0.21, 1.245), (-0.02, 1.285), (-0.25, 1.245)], "x", -0.53, 0.53, 0.006, 2, tint=grey)
    f.box("Paint", (-0.31, 0.62, -0.2), (-0.16, 0.77, -0.197), 0.001, tint=YELLOW)
    f.prism("DarkPlastic", [(-0.23, 0.755), (-0.262, 0.69), (-0.238, 0.69), (-0.246, 0.638), (-0.206, 0.706), (-0.23, 0.706), (-0.212, 0.755)], "z", -0.202, -0.1995, 0)
    f.tube("DarkSteel", [(0.38, -0.05, 0.215), (0.38, 0.5, 0.215), (0.38, 0.5, 0.16)], 0.022, 12, bend=0.06)
    f.box("Steel", (0.34, 0.3, 0.188), (0.42, 0.325, 0.241), 0.003)

    # A hoop to tie a load to
    t = Prop("street_hoop", 55)
    t.tube("Steel", [(0, 0.01, -0.32), (0, 0.8, -0.32), (0, 0.8, 0.32), (0, 0.01, 0.32)], 0.025, 14, bend=0.17)
    t.tube("Steel", [(0, 0.42, -0.31), (0, 0.42, 0.31)], 0.014, 10)
    for z in (-0.32, 0.32):
        t.cyl("DarkSteel", (0, 0.006, z), 0.075, 0.012, "y", 20, bevel=0.003)
        t.lathe("Steel", [(0.025, 0.012), (0.036, 0.012), (0.027, 0.034), (0.025, 0.034)], (0, 0, z), seg=16)
        ring_of(t, "Steel", (0, 0.017, z), 0.054, 4, 0.01, 0.01)
    # A guard post at a big door's jamb: a pipe filled and set in the floor, painted, banded, and knocked about its foot
    g = Prop("guard_post", 56)
    g.lathe("DarkSteel", [(0.0, 0.0), (0.21, 0.0), (0.21, 0.016), (0.203, 0.022), (0.0, 0.022)], seg=26)
    ring_of(g, "Steel", (0, 0.03, 0), 0.172, 6, 0.017, 0.018)
    g.lathe("DarkSteel", [(0.0, 0.022), (0.148, 0.022), (0.136, 0.034), (0.132, 0.04), (0.0, 0.04)], seg=26)
    g.cyl("Paint", (0, 0.505, 0), 0.13, 0.93, "y", 26, tint=YELLOW)
    for y in (0.62, 0.8):
        g.cyl("DarkPlastic", (0, y, 0), 0.1312, 0.085, "y", 26)
    g.lathe("Paint", [(0.0, 0.97), (0.13, 0.97), (0.127, 0.995), (0.112, 1.03), (0.08, 1.058), (0.04, 1.071), (0.0, 1.074)], seg=26, tint=YELLOW)
    return [h, b, q, f, t, g]

export([power_cart, bowser, loads, ground, site_sign, sea_ladder_head, street], "outside")
