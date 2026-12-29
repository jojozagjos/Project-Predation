"""What lines a space station's halls and rooms: blender --background --python stationhall.py -- out.glb out.blend

A wall piece stands with its back on the wall at z 0, out into the hall along +z, a cell wide about x 0, its foot at y 0."""

import math
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from proplib import Prop, export  # noqa: E402

CELL = 3.0
HIGH = 3.0
# Half of what a panel fills between one rib and the next
HALF = 1.33

CREAM = (0.52, 0.49, 0.42)
SHELL = (0.4, 0.395, 0.375)
DARK = (0.075, 0.078, 0.084)
GREY = (0.2, 0.203, 0.21)
AMBER = (0.7, 0.36, 0.06)
RUST = (0.3, 0.14, 0.07)

def skirting(p):
    """The foot of a wall: a kerb with a lit slot along it."""
    p.prism("Enamel", [(0.0, 0.0), (0.2, 0.0), (0.2, 0.09), (0.13, 0.2), (0.0, 0.2)], "x", -HALF, HALF, 0.006, tint=DARK)
    p.box("Lit", (-HALF + 0.1, 0.115, 0.13), (HALF - 0.1, 0.15, 0.185), 0.0, pitch=0.0)
    for k in range(4):
        x = -HALF + 0.1 + k * (2 * HALF - 0.2) / 3
        p.box("DarkSteel", (x - 0.02, 0.095, 0.1), (x + 0.02, 0.185, 0.198), 0.003)

def tray(p, rng):
    """Along the top of a wall: a bent panel over the run of pipes behind it."""
    p.prism("Enamel", [(0.0, 2.36), (0.1, 2.36), (0.42, 2.72), (0.42, HIGH), (0.0, HIGH)], "x", -HALF, HALF, 0.01, tint=GREY)
    for k in range(3):
        x0 = -HALF + 0.08 + k * (2 * HALF - 0.1) / 3
        x1 = x0 + (2 * HALF - 0.1) / 3 - 0.06
        with p.at((0, 2.54, 0.26), pitch=-48.4):
            p.box("Enamel", (x0, -0.19, -0.01), (x1, 0.19, 0.02), 0.012, tint=SHELL if k != 1 else CREAM)
            for s in (-1, 1):
                p.cyl("DarkSteel", ((x0 + x1) / 2 + s * (x1 - x0) * 0.42, 0.14, 0.022), 0.012, 0.008, "z", 8)

def pipes(p, rng, y0, y1, z=0.05):
    y = y0
    while y < y1 - 0.03:
        r = rng.choice((0.022, 0.03, 0.042))
        kind, tint = rng.choice((("DarkSteel", (1, 1, 1)), ("Steel", (1, 1, 1)), ("Enamel", GREY), ("Enamel", RUST), ("DarkPlastic", (1, 1, 1))))
        p.cyl(kind, (0, y + r, z + r), r, 2 * HALF, "x", 10, tint=tint)
        y += 2 * r + 0.014
    for x in (-0.9, 0.0, 0.9):
        p.box("DarkSteel", (x - 0.025, y0 - 0.02, 0.0), (x + 0.025, y, z + 0.1), 0.004)

def pad(p, x0, y0, x1, y1, tint):
    """A quilted pad on a wall, swollen out of it, pinched in along its seams."""
    stops = (0.0, 0.0, 0.05, 0.16, 0.5, 0.84, 0.95, 1.0, 1.0)
    n = len(stops) - 1

    def at(u, v):
        i, j = round(u * n), round(v * n)
        a, b = stops[i], stops[j]
        edge = i in (0, n) or j in (0, n)
        rise = min(1.0, min(a, 1 - a) / 0.16) ** 0.5 * min(1.0, min(b, 1 - b) / 0.16) ** 0.5
        return (x0 + (x1 - x0) * a, y0 + (y1 - y0) * b, 0.04 if edge else 0.085 + 0.045 * rise)

    p.sheet("Bedding", n, n, at, tint=tint, flip=True)

def padded(name, seed):
    """Quilted, cream, two rows of three."""
    p = Prop(name, seed)
    rng = random.Random(seed)
    p.box("Enamel", (-HALF, 0.2, 0.0), (HALF, 2.36, 0.045), 0.0, tint=DARK)
    wide = (2 * HALF - 0.04) / 3
    for row, (y0, y1) in enumerate(((0.24, 0.92), (1.1, 1.72), (1.75, 2.33))):
        for k in range(3):
            x = -HALF + 0.02 + (k + 0.5) * wide
            shade = rng.uniform(0.9, 1.04)
            pad(p, x - wide / 2 + 0.012, y0, x + wide / 2 - 0.012, y1, tuple(c * shade * 1.35 for c in CREAM))
            for s in (-1, 1):
                p.cyl("DarkSteel", (x + s * wide * 0.31, (y0 + y1) / 2, 0.133), 0.014, 0.012, "z", 10)
    # A rail between
    p.box("Enamel", (-HALF, 0.94, 0.03), (HALF, 1.08, 0.1), 0.012, tint=GREY)
    p.cyl("Steel", (0, 1.01, 0.145), 0.02, 2 * HALF - 0.1, "x", 12)
    for x in (-1.15, 0.0, 1.15):
        p.box("DarkSteel", (x - 0.025, 0.985, 0.09), (x + 0.025, 1.035, 0.15), 0.004)
    return p

def ribbed(name, seed):
    """Moulded shell above, a run of pipes at the waist."""
    p = Prop(name, seed)
    rng = random.Random(seed)
    p.box("Enamel", (-HALF, 0.2, 0.0), (HALF, 2.36, 0.04), 0.0, tint=DARK)
    p.prism("Enamel", [(0.03, 0.24), (0.14, 0.24), (0.14, 0.72), (0.09, 0.8), (0.03, 0.8)], "x", -HALF + 0.02, HALF - 0.02, 0.012, tint=SHELL)
    for k in range(8):
        x = -HALF + 0.17 + k * (2 * HALF - 0.34) / 7
        p.box("Enamel", (x - 0.035, 0.27, 0.13), (x + 0.035, 0.69, 0.165), 0.012, tint=SHELL)
    pipes(p, rng, 0.85, 1.22)
    for k, (x0, x1) in enumerate(((-HALF + 0.02, -0.46), (-0.43, 0.43), (0.46, HALF - 0.02))):
        p.prism("Enamel", [(0.03, 1.28), (0.09, 1.28), (0.13, 1.36), (0.13, 2.26), (0.09, 2.34), (0.03, 2.34)], "x", x0, x1, 0.014, tint=CREAM if k == 1 else SHELL)
        for y in (1.42, 2.2):
            for x in (x0 + 0.07, x1 - 0.07):
                p.cyl("DarkSteel", (x, y, 0.132), 0.012, 0.008, "z", 8)
    p.box("DarkSteel", (-0.3, 1.56, 0.12), (0.3, 2.06, 0.138), 0.006)
    for k in range(7):
        p.box("Enamel", (-0.27, 1.6 + k * 0.063, 0.13), (0.27, 1.635 + k * 0.063, 0.155), 0.004, tint=GREY)
    return p

def works(name, seed):
    """Open: boxes, cable and valves on a dark board."""
    p = Prop(name, seed)
    rng = random.Random(seed)
    p.box("Enamel", (-HALF, 0.2, 0.0), (HALF, 2.36, 0.04), 0.0, tint=DARK)
    pipes(p, rng, 0.24, 0.62)
    pipes(p, rng, 2.02, 2.32)
    x = -HALF + 0.05
    while x < HALF - 0.25:
        wide = min(rng.uniform(0.28, 0.62), HALF - 0.05 - x)
        y0 = rng.uniform(0.72, 0.86)
        y1 = rng.uniform(1.5, 1.94)
        out = rng.uniform(0.09, 0.17)
        p.box("Enamel", (x, y0, 0.03), (x + wide - 0.04, y1, out), 0.012, tint=rng.choice((GREY, SHELL, SHELL, CREAM, GREY)))
        mid = x + (wide - 0.04) / 2
        if wide > 0.4:
            p.box("DarkSteel", (x + 0.05, y0 + 0.08, out - 0.01), (x + wide - 0.09, y0 + 0.4, out + 0.008), 0.003)
            for k in range(5):
                p.box("Enamel", (x + 0.07, y0 + 0.11 + k * 0.058, out), (x + wide - 0.11, y0 + 0.14 + k * 0.058, out + 0.02), 0.003, tint=DARK)
            p.box("Enamel", (mid - 0.1, y1 - 0.24, out - 0.01), (mid + 0.1, y1 - 0.12, out + 0.012), 0.004, tint=AMBER if rng.random() < 0.4 else DARK)
        else:
            p.cyl("Steel", (mid, y1 - 0.16, out + 0.015), 0.05, 0.03, "z", 16)
            p.cyl("DarkSteel", (mid, y0 + 0.2, out + 0.01), 0.035, 0.03, "z", 12)
        for k in range(rng.choice((1, 2, 3))):
            xx = mid + (k - 1) * 0.045
            p.tube("DarkPlastic", [(xx, y0 + 0.02, 0.06), (xx, y0 - 0.04, 0.1), (xx + rng.uniform(-0.03, 0.03), 0.6, 0.09)], 0.011, 6, bend=0.03)
        p.tube("DarkPlastic", [(mid, y1 - 0.02, 0.06), (mid, y1 + 0.05, 0.1), (mid, 2.04, 0.09)], 0.016, 8, bend=0.03)
        x += wide
    return p

def kerb():
    p = Prop("sh_kerb", 609)
    skirting(p)
    return p

def ledge():
    p = Prop("sh_tray", 610)
    tray(p, p.rng)
    return p

def rib():
    """Between one panel and the next: a frame's leg, thick at its foot and head."""
    p = Prop("sh_rib", 611)
    side = [(0.0, 0.0), (0.3, 0.0), (0.3, 0.1), (0.21, 0.32), (0.21, 2.08), (0.62, 2.66), (0.62, HIGH), (0.0, HIGH)]
    p.prism("Enamel", side, "x", -0.13, 0.13, 0.016, tint=GREY)
    for s in (-1, 1):
        x0, x1 = sorted((s * 0.125, s * 0.17))
        p.prism("Enamel", [(0.0, 0.0), (0.24, 0.0), (0.24, 0.09), (0.16, 0.29), (0.16, 2.1), (0.54, 2.66), (0.54, HIGH), (0.0, HIGH)], "x", x0, x1, 0.008, tint=DARK)
    for y in (0.5, 1.95):
        p.box("DarkSteel", (-0.08, y - 0.05, 0.2), (0.08, y + 0.05, 0.225), 0.006)
        for s in (-1, 1):
            p.cyl("Steel", (s * 0.05, y, 0.228), 0.014, 0.012, "z", 8)
    p.box("DarkPlastic", (-0.045, 0.75, 0.2), (0.045, 1.7, 0.222), 0.008)
    return p

def beam():
    """Across a hall a cell wide, rib to rib: along x, its underside at 2.66."""
    p = Prop("sh_beam", 613)
    p.prism("Enamel", [(-0.13, 2.7), (0.13, 2.7), (0.13, HIGH), (-0.13, HIGH)], "x", -0.8, 0.8, 0.012, tint=GREY)
    for s in (-1, 1):
        z0, z1 = sorted((s * 0.125, s * 0.17))
        p.box("Enamel", (-0.86, 2.76, z0), (0.86, HIGH, z1), 0.006, tint=DARK)
    return p

def joist():
    """Across a wide hall: a cell of it along x."""
    p = Prop("sh_joist", 617)
    p.prism("Enamel", [(-0.13, 2.74), (0.13, 2.74), (0.13, HIGH), (-0.13, HIGH)], "x", -1.5, 1.5, 0.0, tint=GREY)
    for s in (-1, 1):
        z0, z1 = sorted((s * 0.125, s * 0.17))
        p.box("Enamel", (-1.5, 2.79, z0), (1.5, HIGH, z1), 0.0, tint=DARK)
    return p

def ceiling():
    """Overhead between two frames: runs of pipe and duct along x, a clear way down the middle for a lamp."""
    p = Prop("sh_ceiling", 619)
    rng = random.Random(619)
    long = 1.33
    for s in (-1, 1):
        with p.at((0, 0, s * 0.7)):
            p.box("Enamel", (-long, 2.8, -0.13), (long, 2.96, 0.13), 0.01, tint=SHELL)
            for x in (-0.66, 0.66):
                p.box("DarkSteel", (x - 0.03, 2.78, -0.15), (x + 0.03, HIGH, 0.15), 0.004)
        for k, r in enumerate((0.035, 0.026)):
            p.cyl("DarkSteel" if k else "Enamel", (0, 2.9, s * (0.48 - k * 0.09)), r, 2 * long, "x", 10, tint=RUST if s > 0 and not k else GREY)
        for x in (-1.0, 0.0, 1.0):
            p.box("DarkSteel", (x - 0.015, 2.86, s * 0.42 - 0.1), (x + 0.015, HIGH, s * 0.42 + 0.1), 0.0)
    return p

def frieze():
    """In a room, along the top of a wall over what stands against it."""
    p = Prop("sh_frieze", 623)
    p.prism("Enamel", [(0.0, 2.46), (0.05, 2.46), (0.2, 2.7), (0.2, HIGH), (0.0, HIGH)], "x", -1.5, 1.5, 0.0, tint=GREY)
    for k in range(2):
        x0 = -1.46 + k * 1.48
        with p.at((0, 2.58, 0.125), pitch=-58):
            p.box("Enamel", (x0, -0.12, -0.005), (x0 + 1.44, 0.12, 0.016), 0.01, tint=SHELL)
    return p

def frame():
    """Round a doorway 1.2 wide and 2.2 high: thick, its corners cut."""
    p = Prop("sh_frame", 629)
    w, h, deep = 0.61, 2.21, 0.3
    outer = [(-0.98, 0.0), (0.98, 0.0), (0.98, 2.22), (0.66, 2.6), (-0.66, 2.6), (-0.98, 2.22)]
    for s in (-1, 1):
        leg = [(s * w, 0.0), (s * 0.98, 0.0), (s * 0.98, 2.22), (s * 0.66, 2.6), (s * w, 2.6)]
        p.prism("Enamel", leg if s > 0 else leg[::-1], "z", 0.0, deep, 0.014, tint=GREY)
        p.box("Enamel", (min(s * 0.68, s * 0.9), 0.35, deep - 0.01), (max(s * 0.68, s * 0.9), 1.35, deep + 0.025), 0.012, tint=SHELL)
        for y in (1.75, 1.95, 2.1):
            p.cyl("Steel", (s * 0.8, y, deep + 0.002), 0.022, 0.014, "z", 12)
        p.box("Enamel", (min(s * w, s * 0.7), 0.0, deep - 0.02), (max(s * w, s * 0.7), 0.05, deep + 0.004), 0.0, tint=AMBER)
    p.box("Enamel", (-w - 0.01, h, 0.0), (w + 0.01, 2.6, deep), 0.0, tint=GREY)
    p.box("DarkSteel", (-0.5, 2.3, deep - 0.01), (0.5, 2.5, deep + 0.02), 0.01)
    p.box("Lit", (-0.42, 2.36, deep), (0.42, 2.44, deep + 0.032), 0.0)
    return p

def corner():
    """In an inward corner of two walls, out along +x and +z."""
    p = Prop("sh_corner", 631)
    p.prism("Enamel", [(0.0, 0.0), (0.34, 0.0), (0.0, 0.34)][::-1], "y", 0.0, HIGH, 0.012, tint=GREY)
    p.prism("Enamel", [(0.0, 0.0), (0.42, 0.0), (0.0, 0.42)][::-1], "y", 0.0, 0.2, 0.01, tint=DARK)
    p.prism("Enamel", [(0.0, 0.0), (0.7, 0.0), (0.0, 0.7)][::-1], "y", 2.62, HIGH, 0.012, tint=DARK)
    return p

if __name__ == "__main__":
    export([lambda: [padded("sh_wall_pad", 601)], lambda: [ribbed("sh_wall_rib", 603), works("sh_wall_works_a", 605), works("sh_wall_works_b", 607)],
            lambda: [kerb(), ledge(), rib(), beam(), joist(), ceiling(), frieze(), frame(), corner()]], "stationhall", apart=0.004)
