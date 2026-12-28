"""The trade counters of an outpost, each round the screen set into it (Game/PredationGameWorkshop.cpp): their fronts towards -z, the
screen's face at z 0, its middle 1.32 up"""

import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from parts import *  # noqa: E402,F403
from proplib import Prop, export  # noqa: E402

AMBER = (1.0, 0.6, 0.16)
STEEL = (0.62, 0.65, 0.66)
L, R = -1.4, 0.65
TOP = 0.98

def housing(p):
    """What the screen and the board over it sit in: a hooded case on two posts through the counter."""
    for x in (-0.36, 0.36):
        p.box("DarkSteel", (x - 0.03, TOP - 0.02, 0.05), (x + 0.03, 1.85, 0.11), 0.004)
        p.box("DarkSteel", (x - 0.07, TOP, 0.02), (x + 0.07, TOP + 0.012, 0.15), 0.003)
        for dx in (-0.05, 0.05):
            p.bolt("Steel", (x + dx, TOP + 0.015, 0.128), axis="y")
    for lo, hi in (((-0.51, 1.0), (-0.462, 1.64)), ((0.462, 1.0), (0.51, 1.64)), ((-0.462, 1.0), (0.462, 1.046)), ((-0.462, 1.594), (0.462, 1.64))):
        p.box("DarkSteel", (lo[0], lo[1], -0.014), (hi[0], hi[1], 0.02), 0.005, 2)
    p.box("DarkPlastic", (-0.5, 1.008, 0.004), (0.5, 1.632, 0.09), 0.012, 2)
    p.box("DarkSteel", (-0.51, 1.642, 0.002), (0.51, 1.864, 0.075), 0.006, 2)
    for i in range(9):
        y = 1.14 + i * 0.045
        p.box("DarkPlastic", (-0.24, y, 0.088), (0.24, y + 0.012, 0.096), 0.002)
    p.tube("DarkPlastic", [(0.2, 1.06, 0.09), (0.2, 1.04, 0.2), (0.2, TOP - 0.03, 0.22)], 0.011, 8, bend=0.05)

def fittings(p, front, tint, bays):
    """What makes a counter's front and its screen's case more than sheets: folded edges, vents, corner guards, wiring, a reader and keys."""
    wide = (R - L - 0.09) / bays
    for i in range(bays):
        x0, x1 = L + 0.045 + i * wide, L + 0.045 + (i + 1) * wide
        # A pressed frame round each panel, screwed at its corners
        for lo, hi in (((x0 + 0.045, 0.155), (x0 + 0.06, TOP - 0.125)), ((x1 - 0.06, 0.155), (x1 - 0.045, TOP - 0.125)),
                       ((x0 + 0.045, 0.155), (x1 - 0.045, 0.17)), ((x0 + 0.045, TOP - 0.14), (x1 - 0.045, TOP - 0.125))):
            p.box("Enamel", (lo[0], lo[1], front + 0.0015), (hi[0], hi[1], front + 0.0135), 0.003, 2, tint=[c * 0.8 for c in tint])
        for x in (x0 + 0.028, x1 - 0.028):
            for y in (0.125, TOP - 0.09):
                p.lathe("Steel", [(0.0, -0.003), (0.004, -0.003), (0.0075, 0.0), (0.0, 0.0)], (x, y, front + 0.012), "z", 14)
                p.box("DarkSteel", (x - 0.005, y - 0.0008, front + 0.0086), (x + 0.005, y + 0.0008, front + 0.0092), 0)
        # The end panels breathe, for what runs behind them
        if i in (0, bays - 1):
            for k in range(6):
                y = 0.27 + k * 0.034
                with p.at(((x0 + x1) / 2, y, front + 0.005), pitch=-30):
                    p.box("DarkSteel", (-wide / 2 + 0.11, -0.012, -0.0015), (wide / 2 - 0.11, 0.012, 0.0015), 0.0008)
    # Angle guards up its corners, and a nosing along its top's front
    for x, s in ((L, 1), (R, -1)):
        p.box("Steel", (min(x, x + s * 0.05), 0.02, front + 0.0005), (max(x, x + s * 0.05), 0.62, front + 0.0095), 0.002)
        p.box("Steel", (min(x - s * 0.003, x + s * 0.005), 0.02, front + 0.0005), (max(x - s * 0.003, x + s * 0.005), 0.62, front + 0.09), 0.002)
        for y in (0.08, 0.32, 0.56):
            p.bolt("DarkSteel", (x + s * 0.026, y, front - 0.002), "z", 0.006, 0.005)
    p.tube("DarkPlastic", [(L - 0.012, TOP - 0.026, front - 0.032), (R + 0.012, TOP - 0.026, front - 0.032)], 0.017, 12)
    for x in (L + 0.3, (L + R) / 2, R - 0.3):
        p.box("Steel", (x - 0.02, TOP - 0.05, front - 0.052), (x + 0.02, TOP - 0.002, front - 0.044), 0.002)
        p.bolt("DarkSteel", (x, TOP - 0.026, front - 0.053), "z", 0.006, 0.004)
    # Brackets under the foot rail
    for x in (L + 0.45, (L + R) / 2, R - 0.45):
        p.prism("DarkSteel", [(front + 0.012, 0.14), (front + 0.012, 0.23), (front - 0.045, 0.215), (front - 0.06, 0.18)], "x", x - 0.005, x + 0.005, 0.001)
    # The screen's case: a hood, its bolts, cheeks, and a strip of keys and a card reader under it
    p.prism("DarkSteel", [(-0.012, 1.632), (-0.075, 1.62), (-0.079, 1.628), (-0.012, 1.655)], "x", -0.512, 0.512, 0.0015, 2)
    for s in (-1, 1):
        p.prism("DarkSteel", [(-0.012, 1.42), (-0.012, 1.634), (-0.075, 1.622)], "x", s * 0.508 - 0.004, s * 0.508 + 0.004, 0.001)
        for y in (1.06, 1.32, 1.58):
            p.bolt("Steel", (s * 0.486, y, -0.016), "z", 0.008, 0.006)
        for y in (1.7, 1.81):
            p.bolt("Steel", (s * 0.495, y, 0.0), "z", 0.006, 0.005)
        p.cyl("DarkSteel", (s * 0.516, 1.32, 0.045), 0.026, 0.02, "x", 18, bevel=0.004)
        p.cyl("Steel", (s * 0.53, 1.32, 0.045), 0.011, 0.014, "x", 6, bevel=0.002)
    for k in range(5):
        x = -0.4 + k * 0.05
        p.box("DarkPlastic", (x - 0.018, 1.012, -0.021), (x + 0.018, 1.034, -0.012), 0.003, 2)
    p.box("DarkPlastic", (0.27, 0.995, -0.05), (0.42, 1.043, -0.012), 0.006, 2)
    p.box("Steel", (0.285, 1.018, -0.0515), (0.405, 1.0215, -0.049), 0)
    p.cyl("Plastic", (0.4, 1.033, -0.05), 0.0045, 0.004, "z", 12, tint=(0.3, 1.0, 0.4))
    # Its cable down in clips and through the top in a grommet
    p.lathe("DarkPlastic", [(0.012, 0.0), (0.028, 0.0), (0.028, 0.006), (0.02, 0.012), (0.012, 0.012), (0.012, 0.0)], (0.2, TOP, 0.21), seg=20)
    for s in (-1, 1):
        p.tube("DarkPlastic", [(s * 0.36, 1.12, 0.112), (s * 0.36, TOP + 0.06, 0.118), (s * 0.3, TOP + 0.012, 0.16)], 0.006, 8, bend=0.04)
        p.box("Steel", (s * 0.36 - 0.013, 1.07, 0.109), (s * 0.36 + 0.013, 1.08, 0.121), 0.002)

def carcase(p, deep, front, tint, bays):
    """A counter of pressed panels on a plinth, open at the back."""
    p.box("DarkPlastic", (L + 0.04, 0.0, front + 0.05), (R - 0.04, 0.09, front + 0.09), 0.003)
    for x in (L, R - 0.045):
        p.box("DarkSteel", (x, 0.0, front + 0.012), (x + 0.045, TOP - 0.05, deep), 0.004)
    wide = (R - L - 0.09) / bays
    for i in range(bays):
        x = L + 0.045 + i * wide
        p.box("Enamel", (x + 0.003, 0.095, front + 0.012), (x + wide - 0.003, TOP - 0.055, front + 0.034), 0.004, tint=tint)
        p.box("Enamel", (x + 0.06, 0.17, front + 0.006), (x + wide - 0.06, TOP - 0.14, front + 0.014), 0.004, tint=[c * 0.88 for c in tint])
    p.box("DarkSteel", (L + 0.045, 0.42, front + 0.036), (R - 0.045, 0.445, deep - 0.02), 0.003)
    p.box("DarkSteel", (L + 0.02, 0.12, front + 0.036), (R - 0.02, 0.14, deep - 0.02), 0.003)
    fittings(p, front, tint, bays)
    # A rail along its foot, knocked by trolleys
    p.tube("Steel", [(L + 0.06, 0.2, front + 0.01), (L + 0.06, 0.2, front - 0.06), (R - 0.06, 0.2, front - 0.06), (R - 0.06, 0.2, front + 0.01)], 0.018, 10, bend=0.05)

def works():
    p = Prop("stand_workshop", 301)
    front, deep = -0.06, 0.72
    carcase(p, deep, front, (0.36, 0.42, 0.44), 4)
    p.box("Steel", (L - 0.02, TOP - 0.05, front - 0.03), (R + 0.02, TOP, deep + 0.02), 0.006, 2)
    housing(p)
    # A vice on its corner
    with p.at((-1.16, TOP, 0.12)):
        p.box("DarkSteel", (-0.09, 0.0, -0.08), (0.09, 0.02, 0.15), 0.004)
        p.cyl("DarkSteel", (0, 0.03, 0.04), 0.07, 0.03, seg=20, bevel=0.005)
        p.box("Paint", (-0.055, 0.04, -0.02), (0.055, 0.11, 0.14), 0.014, 2, tint=(0.3, 0.55, 0.75))
        p.box("Paint", (-0.075, 0.075, 0.0), (0.075, 0.165, 0.045), 0.007, tint=(0.3, 0.55, 0.75))
        p.box("Paint", (-0.075, 0.075, -0.105), (0.075, 0.165, -0.062), 0.007, tint=(0.3, 0.55, 0.75))
        for z in (-0.06, -0.008):
            p.box("Steel", (-0.074, 0.13, z - 0.002), (0.074, 0.17, z + 0.008), 0.001)
        p.box("DarkSteel", (-0.024, 0.045, -0.16), (0.024, 0.09, 0.0), 0.004)
        p.cyl("Steel", (0, 0.068, -0.19), 0.014, 0.07, axis="z", seg=12)
        p.cyl("Steel", (0, 0.068, -0.212), 0.006, 0.22, axis="x", seg=8)
    # A pump stripped down on a mat
    p.box("DarkPlastic", (-0.98, TOP, 0.02), (-0.56, TOP + 0.005, 0.42), 0.002)
    with p.at((-0.8, TOP + 0.005, 0.24), yaw=24):
        p.lathe("Steel", [(0.0, 0.0), (0.085, 0.0), (0.085, 0.018), (0.062, 0.024), (0.062, 0.1), (0.078, 0.106), (0.078, 0.124), (0.03, 0.128), (0.03, 0.16), (0.0, 0.16)], seg=24)
        p.cyl("DarkSteel", (0.09, 0.062, 0), 0.026, 0.07, axis="x", seg=16, bevel=0.004)
        p.cyl("Steel", (0.13, 0.062, 0), 0.036, 0.012, axis="x", seg=16, bevel=0.002)
        for k in range(6):
            a = k * math.pi / 3 + 0.2
            p.bolt("DarkSteel", (0.069 * math.cos(a), 0.128, 0.069 * math.sin(a)), axis="y", r=0.007)
    for k, r in enumerate((0.034, 0.026, 0.02)):
        p.lathe("Steel", [(r * 0.6, 0.0), (r, 0.0), (r, 0.009), (r * 0.6, 0.009), (r * 0.6, 0.0)], (-0.64, TOP + 0.005, 0.1 + k * 0.08), seg=18)
    # A lamp on a sprung arm
    with p.at((0.575, TOP, 0.55)):
        p.cyl("DarkSteel", (0, 0.012, 0), 0.055, 0.024, seg=20, bevel=0.005)
        p.tube("Paint", [(0, 0.02, 0), (0, 0.42, 0.04), (-0.02, 0.72, -0.24)], 0.011, 8, tint=AMBER)
        with p.at((-0.02, 0.71, -0.25), pitch=-14):
            p.lathe("Paint", [(0.0, 0.05), (0.03, 0.045), (0.085, -0.05), (0.08, -0.05), (0.026, 0.035), (0.0, 0.04)], seg=20, tint=AMBER)
            p.cyl("Enamel", (0, 0.0, 0), 0.026, 0.09, seg=12, bevel=0.01)
    # Bins of small parts behind
    for i in range(5):
        x = -1.32 + i * 0.165
        tint = (AMBER, BLUE, BLUE, AMBER, BLUE)[i]
        p.box("Plastic", (x, TOP, 0.52), (x + 0.15, TOP + 0.11, 0.69), 0.006, tint=tint)
        p.box("DarkPlastic", (x + 0.01, TOP + 0.104, 0.53), (x + 0.14, TOP + 0.112, 0.68), 0.001)
        p.box("Paper", (x + 0.035, TOP + 0.04, 0.5165), (x + 0.115, TOP + 0.075, 0.521), 0)
    return [p]

def stores():
    p = Prop("stand_stores", 302)
    front, deep = -0.06, 0.72
    carcase(p, deep, front, (0.62, 0.52, 0.34), 5)
    p.box("Wood", (-0.55, TOP - 0.05, front - 0.03), (R + 0.02, TOP, deep + 0.02), 0.006, 2)
    housing(p)
    # Rollers over the far half, goods pushed across
    for z in (front - 0.02, deep - 0.03):
        p.box("DarkSteel", (L - 0.01, TOP - 0.07, z), (-0.552, TOP + 0.008, z + 0.035), 0.003)
    p.box("DarkSteel", (L + 0.02, TOP - 0.095, front + 0.012), (-0.56, TOP - 0.08, deep - 0.03), 0.002)
    for i in range(11):
        p.cyl("Steel", (L + 0.055 + i * 0.076, TOP - 0.034, (front + deep) / 2), 0.03, deep - front - 0.05, axis="z", seg=16, bevel=0.003)
    # A tote on them, and a carton
    with p.at((-1.12, TOP - 0.004, 0.36), yaw=4):
        w, d, h = 0.2, 0.15, 0.22
        p.box("Plastic", (-w, 0.0, -d), (w, 0.012, d), 0.003, tint=BLUE)
        for s in (-1, 1):
            p.box("Plastic", (-w, 0.0, s * d - 0.006), (w, h, s * d + 0.006), 0.003, tint=BLUE)
            p.box("Plastic", (s * w - 0.006, 0.0, -d), (s * w + 0.006, h, d), 0.003, tint=BLUE)
            p.box("Plastic", (-w - 0.014, h - 0.02, s * d - 0.014), (w + 0.014, h, s * d + 0.014), 0.004, tint=BLUE)
            p.box("Plastic", (s * w - 0.014, h - 0.02, -d), (s * w + 0.014, h, d), 0.004, tint=BLUE)
        carton(p, (-0.17, 0.013, -0.12), (0.01, 0.17, 0.12))
        carton(p, (0.02, 0.013, -0.1), (0.18, 0.13, 0.1), tint=(0.9, 0.86, 0.8))
    carton(p, (-0.86, TOP - 0.004, 0.16), (-0.6, TOP + 0.2, 0.52))
    # A scale by the screen's far side
    with p.at((0.5, TOP, 0.42)):
        p.box("DarkPlastic", (-0.12, 0.0, -0.13), (0.12, 0.045, 0.13), 0.008, 2)
        p.box("Steel", (-0.115, 0.055, -0.125), (0.115, 0.066, 0.125), 0.003)
        p.cyl("DarkSteel", (0, 0.05, 0), 0.03, 0.014, seg=12)
    # What is kept under it
    for i in range(6):
        x = L + 0.1 + i * 0.31
        carton(p, (x, 0.446, 0.2), (x + 0.25, 0.446 + (0.3, 0.22, 0.36, 0.26, 0.32, 0.2)[i], 0.6))
    for i in range(3):
        p.box("Plastic", (L + 0.12 + i * 0.6, 0.141, 0.16), (L + 0.6 + i * 0.6, 0.38, 0.62), 0.012, 2, tint=(GREEN, BLUE, GREY)[i])
    return [p]

def yard():
    p = Prop("stand_shipyard", 303)
    front, deep = -0.06, 0.82
    carcase(p, deep, front, (0.5, 0.53, 0.54), 3)
    p.box("Plastic", (L - 0.02, TOP - 0.05, front - 0.03), (R + 0.02, TOP, deep + 0.02), 0.008, 2, tint=STEEL)
    housing(p)
    # Flat drawers for drawings, faced to whoever is behind it
    p.box("Steel", (L + 0.1, 0.446, 0.12), (-0.5, TOP - 0.052, deep - 0.05), 0.004)
    with p.at((0, 0, deep - 0.05), yaw=180):
        for i in range(5):
            drawer_front(p, (0.52, 0.46 + i * 0.092), (-L - 0.12, 0.545 + i * 0.092), 0.0)
    # A drawing spread out, held flat by a rule and a weight
    p.card("page_plan", (-0.98, TOP + 0.003, 0.3), 0.72, 0.5, 0.002, flat=True, yaw=3)
    p.box("Steel", (-1.3, TOP + 0.004, 0.045), (-0.72, TOP + 0.009, 0.08), 0.001, yaw=3)
    p.lathe("DarkSteel", [(0.0, 0.0), (0.03, 0.0), (0.03, 0.03), (0.024, 0.036), (0.01, 0.038), (0.01, 0.05), (0.0, 0.052)], (-0.68, TOP + 0.004, 0.46), seg=18)
    # Colours on a ring, fanned
    chips = [(0.7, 0.12, 0.08), (0.95, 0.5, 0.1), (0.9, 0.78, 0.2), (0.25, 0.45, 0.28), (0.15, 0.32, 0.55), (0.75, 0.77, 0.78), (0.2, 0.21, 0.23)]
    for i, colour in enumerate(chips):
        with p.at((-0.62, TOP + 0.002 + i * 0.0022, 0.2), yaw=-42 + i * 14):
            p.box("Plastic", (-0.02, 0.0, -0.17), (0.02, 0.002, 0.012), 0, tint=colour)
    p.cyl("Steel", (-0.62, TOP + 0.012, 0.2), 0.005, 0.024, seg=10)
    # Rolled drawings in a rack at the end
    for i, (x, z) in enumerate(((0.52, 0.62), (0.61, 0.69), (0.53, 0.71), (0.59, 0.6))):
        p.lathe("Paper", [(0.022, 0.0), (0.024, 0.0), (0.024, 0.5 + i * 0.05), (0.018, 0.5 + i * 0.05), (0.018, 0.0), (0.022, 0.0)], (x, TOP + 0.004, z), seg=14)
    p.lathe("DarkSteel", [(0.0, 0.0), (0.12, 0.0), (0.125, 0.004), (0.125, 0.24), (0.118, 0.24), (0.118, 0.006), (0.0, 0.006)], (0.55, TOP, 0.65), seg=24)
    # A thruster's nozzle cut away on a plinth, for show
    with p.at((-1.2, TOP, 0.68)):
        p.box("DarkPlastic", (-0.13, 0.0, -0.1), (0.13, 0.03, 0.1), 0.006, 2)
        p.lathe("Steel", [(0.03, 0.03), (0.055, 0.03), (0.055, 0.07), (0.032, 0.1), (0.05, 0.16), (0.085, 0.26), (0.08, 0.26), (0.045, 0.16), (0.026, 0.1), (0.03, 0.03)], seg=28)
        for y in (0.13, 0.18, 0.23):
            r = 0.0395 + (y - 0.13) * 0.35
            p.lathe("DarkSteel", [(r, y - 0.004), (r + 0.006, y - 0.004), (r + 0.008, y + 0.004), (r + 0.002, y + 0.004), (r, y - 0.004)], seg=28)
    return [p]

if __name__ == "__main__":
    export([works, stores, yard], "stands")
