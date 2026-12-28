"""The things worked on a job (Game/Mission/MissionProps.cpp)"""

import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from mathutils import Vector  # noqa: E402

from parts import *  # noqa: E402,F403
from proplib import Prop, export  # noqa: E402

PANEL = (0.62, 0.66, 0.64)
OLIVE = (0.3, 0.33, 0.22)
ORANGE = (1.0, 0.5, 0.14)
COPPER = (0.85, 0.5, 0.3)
BRASS = (0.95, 0.78, 0.42)

def screws(p, pts, axis="z", r=0.006, high=0.004):
    """Screw heads, each with its slot."""
    for x, y, z in pts:
        p.cyl("Steel", (x, y, z), r, high, axis, 10)
        if axis == "z":
            p.box("DarkPlastic", (x - r * 0.75, y - 0.0007, z - high / 2 - 0.0012), (x + r * 0.75, y + 0.0007, z), 0, roll=(x * 7000) % 180)

def vents(p, kind, x0, x1, y0, step, n, z, tint=WHITE):
    """Slots pressed out of a sheet facing -z: each a little hood over the dark."""
    for i in range(n):
        y = y0 + i * step
        p.box("DarkPlastic", (x0, y - step * 0.28, z - 0.0014), (x1, y + step * 0.1, z + 0.001), 0)
        p.prism(kind, [(z, y + step * 0.32), (z - step * 0.4, y - step * 0.12), (z - step * 0.4 + 0.001, y - step * 0.14), (z, y + step * 0.12)], "x", x0 - 0.002, x1 + 0.002, 0, tint=tint)

def open_box(p, kind, w, h, d, wall, tint=WHITE, bevel=0.003, lip=0.012):
    """A sheet-steel box open at its front (-z), about its middle, its front edges folded in."""
    x, y, z = w / 2, h / 2, d / 2
    p.box(kind, (-x, -y, z - wall), (x, y, z), bevel, tint=tint)
    for s in (-1, 1):
        p.box(kind, (s * x - (wall if s > 0 else 0), -y, -z), (s * x + (wall if s < 0 else 0), y, z - wall * 0.5), bevel * 0.6, tint=tint)
        p.box(kind, (-x, s * y - (wall if s > 0 else 0), -z), (x, s * y + (wall if s < 0 else 0), z - wall * 0.5), bevel * 0.6, tint=tint)
        if lip:
            a, b = (x - lip, x) if s > 0 else (-x, -x + lip)
            p.box(kind, (a, -y, -z - 0.0005), (b, y, -z + 0.002), 0, tint=tint)
            a, b = (y - lip, y) if s > 0 else (-y, -y + lip)
            p.box(kind, (-x, a, -z - 0.0005), (x, b, -z + 0.002), 0, tint=tint)

def gland(p, at, r=0.014, tail=0.05, up=True):
    """A cable gland in a top or a foot, and the conduit into it."""
    x, y, z = at
    s = 1 if up else -1
    p.cyl("DarkPlastic", (x, y + s * 0.006, z), r * 1.35, 0.012, seg=6)
    p.cyl("DarkPlastic", (x, y + s * 0.017, z), r * 1.1, 0.014, seg=14, bevel=0.003)
    p.cyl("DarkSteel", (x, y + s * (0.024 + tail / 2), z), r * 0.8, tail, seg=12)

def lens(name, r, axis="z", high=0.01, square=False, seed=1):
    """A lamp's lens in its ring; the lens is the game's to light."""
    p = Prop(name, seed)
    if axis == "z":
        p.lathe("Own", [(0.0, -high), (r * 0.5, -high * 0.9), (r * 0.82, -high * 0.45), (r * 0.86, high * 0.3), (0.0, high * 0.3)], axis="z", seg=16)
        p.lathe("Steel", [(r * 0.84, -high * 0.35), (r, -high * 0.5), (r * 1.14, -high * 0.2), (r * 1.18, high * 0.45), (r * 0.84, high * 0.45)], axis="z", seg=18)
    else:
        p.lathe("Own", [(0.0, -high * 0.3), (r * 0.86, -high * 0.3), (r * 0.82, high * 0.45), (r * 0.5, high * 0.9), (0.0, high)], seg=16)
        p.lathe("Steel", [(r * 0.84, -high * 0.45), (r * 1.18, -high * 0.45), (r * 1.14, high * 0.2), (r, high * 0.5), (r * 0.84, high * 0.35)], seg=18)
    return p

# The breaker board
def board():
    w, h, d = 0.6, 0.8, 0.14
    a = Prop("mission_board", 1)
    open_box(a, "Steel", w, h, d, 0.01, PANEL, lip=0.014)
    for x in (-0.18, -0.06, 0.16):
        gland(a, (x, h / 2, 0.01), 0.016, 0.1)
    for x in (-0.24, 0.24):
        for y in (-0.36, 0.36):
            a.bolt("Steel", (x, y, d / 2 - 0.013), "z", 0.009, 0.006)
    # Slotted trunking down each side, a rail its switches clip to, and the wires between
    zb = d / 2 - 0.013
    for s in (-1, 1):
        x0, x1 = (0.252, 0.288) if s > 0 else (-0.288, -0.252)
        a.box("Plastic", (x0, -0.37, zb - 0.034), (x1, 0.34, zb), 0.002, tint=GREY)
        a.box("Plastic", (x0 - 0.002, -0.37, zb - 0.038), (x1 + 0.002, 0.34, zb - 0.033), 0.0015, tint=GREY)
        inner = x0 if s > 0 else x1
        for k in range(23):
            y = -0.355 + k * 0.03
            a.box("DarkPlastic", (inner - 0.0008, y, zb - 0.029), (inner + 0.0008, y + 0.013, zb - 0.004), 0)
    a.box("Steel", (-0.252, -0.0375, zb - 0.004), (0.252, -0.0025, zb - 0.001), 0.0008)
    a.box("Steel", (-0.24, 0.063, zb - 0.02), (0.24, 0.075, zb - 0.016), 0.001, tint=COPPER)
    for x in (-0.228, 0.228):  # Held off the back on its insulators
        a.cyl("DarkPlastic", (x, 0.069, zb - 0.0085), 0.008, 0.018, "z", 12, bevel=0.0015)
    for k in range(6):
        x = (2.5 - k) * 0.085
        a.cyl("Steel", (x, 0.069, zb - 0.021), 0.0045, 0.004, "z", 6)
        side = 1 if x > 0 else -1
        a.tube("Plastic", [(x, -0.082, zb - 0.012), (x + side * 0.024, -0.094, zb - 0.012), (x + side * 0.024, -0.15 - abs(x) * 0.12, zb - 0.01), (side * 0.262, -0.15 - abs(x) * 0.12, zb - 0.01)], 0.0032, 6, bend=0.012,
               tint=(RED, BLACK, YELLOW)[k % 3])
    for k, t in enumerate((RED, BLACK, YELLOW)):
        x = (k - 1) * 0.032
        a.tube("Plastic", [(x, 0.178, zb - 0.01), (x, 0.15 - abs(k - 1) * 0.012, zb - 0.01), (x + 0.05, 0.1, zb - 0.01), (x + 0.05, 0.068, zb - 0.0135)], 0.005, 8, bend=0.02, tint=t)
        a.tube("Plastic", [(x - 0.09, 0.392, zb - 0.02), (x - 0.09, 0.355, zb - 0.02), (x, 0.345, zb - 0.02), (x, 0.312, zb - 0.014)], 0.005, 8, bend=0.02, tint=t)
    a.box("Steel", (-0.12, -0.366, zb - 0.012), (0.12, -0.352, zb - 0.002), 0.001, tint=BRASS)
    for k in range(9):
        a.cyl("Steel", (-0.104 + k * 0.026, -0.359, zb - 0.013), 0.0045, 0.004, "z", 8)
    for s in (-1, 1):  # Its hinges' fixed halves
        a.cyl("Steel", (w / 2 + 0.002, s * 0.28, -d / 2 - 0.004), 0.008, 0.07, seg=10, bevel=0.002)
    b = Prop("mission_board_main", 2)
    b.box("DarkPlastic", (-0.06, -0.075, -0.012), (0.06, 0.075, 0.02), 0.005, 2)
    b.box("DarkPlastic", (-0.05, -0.05, -0.02), (0.05, 0.05, -0.01), 0.004, 2)
    for s in (-1, 1):
        b.prism("DarkPlastic", [(-0.012, -0.052), (-0.02, -0.048), (-0.034, 0.0), (-0.02, 0.048), (-0.012, 0.052)], "x", s * 0.026 - 0.006, s * 0.026 + 0.006, 0.001)
        for x in (-0.032, 0.0, 0.032):
            b.cyl("Steel", (x, s * 0.063, -0.0125), 0.0065, 0.004, "z", 10)
    b.box("Paper", (-0.047, -0.044, -0.0206), (-0.036, 0.044, -0.0198), 0, tint=(1, 0.9, 0.4))
    c = Prop("mission_board_main_lever", 3)
    c.box("Plastic", (-0.013, -0.004, -0.01), (0.013, 0.07, 0.009), 0.004, 2, tint=RED)
    c.box("Plastic", (-0.036, 0.06, -0.015), (0.036, 0.087, 0.013), 0.007, 3, tint=RED)
    e = Prop("mission_board_breaker", 4)
    e.box("Plastic", (-0.0285, -0.065, -0.008), (0.0285, 0.065, 0.0225), 0.002)
    e.box("Plastic", (-0.0285, -0.034, -0.0225), (0.0285, 0.034, -0.007), 0.003, 2)
    e.box("DarkPlastic", (-0.013, -0.024, -0.0236), (0.013, 0.024, -0.02), 0.001)
    e.box("Paper", (0.0155, -0.018, -0.0235), (0.026, 0.018, -0.0222), 0, tint=(0.55, 0.75, 1))
    for s in (-1, 1):
        e.cyl("Steel", (0, s * 0.051, -0.0085), 0.0085, 0.004, "z", 10)
        e.box("DarkPlastic", (-0.006, s * 0.051 - 0.0008, -0.0111), (0.006, s * 0.051 + 0.0008, -0.0103), 0)
    f = Prop("mission_board_breaker_lever", 5)
    f.prism("DarkPlastic", [(-0.009, -0.006), (-0.006, 0.037), (0.005, 0.039), (0.009, -0.006)], "x", -0.0105, 0.0105, 0.002, 2)
    # The door: its edge folded, a warning plate, a swing handle with its lock
    g = Prop("mission_board_door", 6)
    g.box("Enamel", (-w, -h / 2, -0.008), (0, h / 2, 0.0), 0.003, tint=PANEL)
    for lo, hi in (((-w, -h / 2), (-w + 0.012, h / 2)), ((-0.012, -h / 2), (0, h / 2)), ((-w, -h / 2), (0, -h / 2 + 0.012)), ((-w, h / 2 - 0.012), (0, h / 2))):
        g.box("Enamel", (lo[0], lo[1], -0.004), (hi[0], hi[1], 0.008), 0.002, tint=PANEL)
    with g.at((-w + 0.06, 0, -0.008)):
        g.box("DarkSteel", (-0.016, -0.07, -0.006), (0.016, 0.07, 0.001), 0.005, 2)
        g.prism("DarkPlastic", [(-0.004, 0.045), (-0.024, 0.04), (-0.028, 0.02), (-0.02, -0.055), (-0.01, -0.058), (-0.004, 0.02)], "x", -0.01, 0.01, 0.004, 2)
        g.cyl("Steel", (0, 0.058, -0.007), 0.007, 0.004, "z", 12)
    vents(g, "Steel", -0.47, -0.17, -0.34, 0.02, 6, -0.008, PANEL)
    g.prism("Paint", [(-0.36, 0.17), (-0.24, 0.17), (-0.3, 0.275)], "z", -0.0095, -0.0075, 0.001, tint=(1.0, 1.1, 0.5))
    g.prism("DarkPlastic", [(-0.302, 0.262), (-0.316, 0.222), (-0.302, 0.226), (-0.306, 0.184), (-0.285, 0.234), (-0.299, 0.23), (-0.291, 0.262)], "z", -0.0102, -0.009, 0)
    g.box("Plastic", (-0.45, -0.18, 0.001), (-0.15, 0.1, 0.018), 0.004, tint=GREY)
    papers(g, (-0.3, -0.02, 0.008), 0)
    for s in (-1, 1):
        g.cyl("Steel", (0.002, s * 0.28 + 0.06, 0.0), 0.0075, 0.05, seg=10, bevel=0.002)
    return [a, b, c, lens("mission_board_lamp", 0.013), e, f, lens("mission_board_led", 0.0065, high=0.006), g]

# The terminal
def terminal():
    w, h, d = 0.56, 0.42, 0.36
    f = -d / 2
    p = Prop("mission_terminal", 20)
    shell = (0.34, 0.36, 0.36)
    dark = (0.5, 0.52, 0.52)
    # Its case: deep behind the screen, narrowing to the back
    p.prism("Plastic", [(f + 0.012, -h / 2 + 0.012), (f + 0.012, h / 2 - 0.004), (0.02, h / 2), (d / 2, h / 2 - 0.06), (d / 2, -h / 2 + 0.03), (0.1, -h / 2 + 0.012)], "x", -w / 2 + 0.006, w / 2 - 0.006,
            0.012, 3, tint=shell)
    sw, sh, sy = 0.22, 0.13, 0.045
    for lo, hi in (((-w / 2, sy + sh), (w / 2, h / 2)), ((-w / 2, -h / 2 + 0.008), (w / 2, sy - sh)), ((-w / 2, -h / 2 + 0.008), (-sw, h / 2)), ((sw, -h / 2 + 0.008), (w / 2, h / 2))):
        p.box("Plastic", (lo[0], lo[1], f), (hi[0], hi[1], f + 0.03), 0.006, 2, tint=dark)
    # The bezel's slope down to the glass
    for s in (-1, 1):
        p.prism("DarkPlastic", [(f - 0.014, sy + s * (sh + 0.014)), (f + 0.004, sy + s * (sh + 0.022)), (f + 0.004, sy + s * sh), (f - 0.0025, sy + s * sh)], "x", -sw - 0.02, sw + 0.02, 0.002, 2)
        p.prism("DarkPlastic", [(s * (sw + 0.016), f - 0.014), (s * (sw + 0.024), f + 0.004), (s * sw, f + 0.004), (s * sw, f - 0.0025)], "y", sy - sh - 0.018, sy + sh + 0.018, 0.002, 2)
    # The strip under it
    p.box("Enamel", (-0.255, -0.2, f - 0.0015), (0.255, -0.108, f + 0.002), 0.001, tint=(0.75, 0.77, 0.78))
    screws(p, [(sx * 0.245, y, f - 0.003) for sx in (-1, 1) for y in (-0.192, -0.116)], r=0.0045, high=0.003)
    p.box("DarkPlastic", (-0.235, -0.16, f - 0.003), (-0.205, -0.146, f), 0.001)
    p.cyl("DarkPlastic", (0.222, -0.153, f - 0.003), 0.011, 0.006, "z", 14, bevel=0.002)
    p.cyl("Steel", (0.222, -0.153, f - 0.006), 0.005, 0.003, "z", 10)
    for s in (-1, 1):
        for k in range(7):
            p.box("DarkPlastic", (s * (w / 2 - 0.004) - 0.003, -0.07 + k * 0.026, -0.1), (s * (w / 2 - 0.004) + 0.003, -0.058 + k * 0.026, 0.06), 0.001)
        p.handle("DarkSteel", (s * 0.13, h / 2 - 0.004, -0.08), (s * 0.13, h / 2 - 0.004, 0.04), (0, 0.03, 0), 0.006)
        for z in (f + 0.05, 0.1):
            p.cyl("DarkPlastic", (s * 0.22, -h / 2 + 0.007, z), 0.02, 0.014, seg=12, bevel=0.003)
    for k in range(9):
        p.box("DarkPlastic", (-0.2 + k * 0.05 - 0.016, 0.02, d / 2 - 0.003), (-0.2 + k * 0.05 + 0.016, 0.1, d / 2 + 0.0015), 0)
    p.tube("DarkPlastic", [(0.12, -0.1, d / 2 - 0.01), (0.12, -0.1, d / 2 + 0.025), (0.12, -h / 2 + 0.008, d / 2 + 0.03), (0.2, -h / 2 + 0.008, d / 2 + 0.03)], 0.006, 8, bend=0.02)
    # A station's switches
    q = Prop("mission_console_plate", 21)
    q.box("Steel", (-0.035, -0.025, -0.002), (0.035, 0.025, 0.004), 0.0015)
    q.lathe("DarkSteel", [(0.006, -0.0095), (0.009, -0.0095), (0.012, -0.004), (0.012, -0.001), (0.0, -0.001)], axis="z", seg=14)
    screws(q, [(x, y, -0.0035) for x in (-0.028, 0.028) for y in (-0.018, 0.018)], r=0.003, high=0.003)
    r = Prop("mission_console_lever", 22)
    r.lathe("Steel", [(0.0, -0.004), (0.0045, -0.004), (0.0045, 0.02), (0.008, 0.032), (0.0085, 0.037), (0.006, 0.041), (0.0, 0.042)], seg=12)
    return [p, q, r]

def station():
    w, h, d = 1.1, 0.9, 0.7
    p = Prop("mission_station", 23)
    # A rugged steel case stood on end
    p.box("Enamel", (-w / 2 + 0.01, -h / 2 + 0.03, -d / 2 + 0.01), (w / 2 - 0.01, h / 2 - 0.004, d / 2 - 0.01), 0.015, 2, tint=OLIVE)
    for k in range(6):
        x = -0.4 + k * 0.16
        for s in (-1, 1):
            p.box("Enamel", (x - 0.03, -h / 2 + 0.1, s * (d / 2 - 0.006) - 0.006), (x + 0.03, h / 2 - 0.2, s * (d / 2 - 0.006) + 0.006), 0.005, tint=OLIVE)
    for sx in (-1, 1):
        for sz in (-1, 1):
            for y in (-h / 2 + 0.035, h / 2 - 0.035):
                p.box("DarkSteel", (sx * w / 2 - 0.045 * (sx > 0) - 0.0, y - 0.035, sz * d / 2 - 0.045 * (sz > 0)), (sx * w / 2 + 0.045 * (sx < 0), y + 0.035, sz * d / 2 + 0.045 * (sz < 0)), 0.01, 2)
        p.handle("DarkSteel", (sx * (w / 2 - 0.01), 0.1, -0.1), (sx * (w / 2 - 0.01), 0.1, 0.1), (sx * 0.035, 0, 0), 0.01)
    for x in (-0.32, 0.32):
        p.box("DarkSteel", (x - 0.03, h / 2 - 0.17, -d / 2 - 0.012), (x + 0.03, h / 2 - 0.07, -d / 2 + 0.008), 0.005, 2)
        p.tube("Steel", [(x - 0.02, h / 2 - 0.155, -d / 2 - 0.015), (x - 0.02, h / 2 - 0.09, -d / 2 - 0.018), (x + 0.02, h / 2 - 0.09, -d / 2 - 0.018), (x + 0.02, h / 2 - 0.155, -d / 2 - 0.015)], 0.004, 6, bend=0.012)
    q = Prop("mission_station_seam", 24)
    q.box("DarkPlastic", (-w / 2 - 0.002, -0.008, -d / 2 - 0.002), (w / 2 + 0.002, 0.008, d / 2 + 0.002), 0.003)
    return [p, q]

def keypad():
    p = Prop("mission_keypad", 30)
    p.prism("Plastic", [(-0.1, -0.02), (-0.1, 0.014), (-0.094, 0.02), (0.094, 0.02), (0.1, 0.014), (0.1, -0.02)], "x", -0.08, 0.08, 0.004, 2, tint=(0.3, 0.32, 0.33))
    p.box("Enamel", (-0.07, 0.0192, -0.09), (0.07, 0.0206, 0.074), 0.0005, tint=(0.55, 0.57, 0.58))
    for x in (-0.064, 0.064):
        for z in (-0.084, 0.068):
            p.cyl("Steel", (x, 0.0212, z), 0.0032, 0.002, seg=8)
    p.tube("DarkPlastic", [(0.05, 0.0, 0.097), (0.05, 0.0, 0.13), (0.09, -0.012, 0.15)], 0.004, 8, bend=0.012)
    p.lathe("DarkPlastic", [(0.0045, 0.0), (0.0095, 0.0), (0.0095, 0.008), (0.006, 0.02), (0.0045, 0.022), (0.0045, 0.0)], (0.05, 0.0, 0.098), "z", 12)
    # A raised surround the keys sit down in, a hood over its lamp end
    for s in (-1, 1):
        p.prism("Plastic", [(s * 0.079, 0.016), (s * 0.077, 0.027), (s * 0.071, 0.0275), (s * 0.0685, 0.0204), (s * 0.0685, 0.016)], "z", -0.096, 0.094, 0.001, 2, tint=(0.3, 0.32, 0.33))
        for k in range(5):
            p.box("DarkPlastic", (s * 0.08 - 0.0012, -0.012, -0.066 + k * 0.012), (s * 0.08 + 0.0012, 0.008, -0.06 + k * 0.012), 0.0004)
    p.prism("Plastic", [(-0.0975, 0.016), (-0.0955, 0.025), (-0.0905, 0.0255), (-0.0885, 0.0204), (-0.0885, 0.016)], "x", -0.078, 0.078, 0.001, 2, tint=(0.3, 0.32, 0.33))
    p.prism("Plastic", [(0.098, 0.014), (0.098, 0.034), (0.092, 0.038), (0.077, 0.036), (0.075, 0.032), (0.09, 0.029), (0.0925, 0.0204), (0.0925, 0.014)], "x", -0.078, 0.078, 0.0015, 2, tint=(0.3, 0.32, 0.33))
    p.box("DarkPlastic", (-0.0806, -0.0145, -0.1006), (0.0806, -0.0115, 0.0986), 0.001)  # The seam round its two halves
    p.box("DarkSteel", (-0.045, -0.034, -0.05), (0.045, -0.019, 0.06), 0.004, 2)
    for x in (-0.034, 0.034):
        p.cyl("Steel", (x, -0.03, -0.0515), 0.0045, 0.004, "z", 6)
    q = Prop("mission_keypad_key", 31)
    # Its colour the game's
    q.prism("Own", [(-0.015, -0.006), (-0.0125, 0.006), (0.0125, 0.006), (0.015, -0.006)], "x", -0.0155, 0.0155, 0.0028, 2)
    return [p, q, lens("mission_keypad_lamp", 0.008, "y", 0.007)]

def note_lamp():
    p = Prop("mission_note_lamp", 32)
    p.lathe("DarkSteel", [(0.0, 0.0), (0.07, 0.0), (0.072, 0.006), (0.066, 0.016), (0.02, 0.022), (0.0, 0.022)], seg=26)
    p.tube("DarkSteel", [(0, 0.02, 0), (0, 0.2, 0.05), (0, 0.36, -0.06), (0, 0.375, -0.19)], 0.006, 8, bend=0.02)
    p.cyl("Steel", (0, 0.2, 0.05), 0.012, 0.03, "x", 12, bevel=0.002)
    p.cyl("Steel", (0, 0.36, -0.06), 0.011, 0.026, "x", 12, bevel=0.002)
    p.lathe("DarkSteel", [(0.0, 0.085), (0.02, 0.083), (0.026, 0.06), (0.068, 0.004), (0.07, 0.0), (0.066, 0.0), (0.022, 0.056), (0.0, 0.07)], (0, 0.295, -0.196), seg=24)
    p.cyl("Steel", (0.0, 0.022, 0.04), 0.008, 0.01, seg=10, bevel=0.002)
    q = Prop("mission_note_bulb", 33)
    q.lathe("Own", [(0.0, -0.012), (0.02, -0.008), (0.03, 0.006), (0.0305, 0.012), (0.029, 0.02), (0.024, 0.0285), (0.016, 0.0345), (0.008, 0.0372), (0.0, 0.038)], seg=24)
    return [p, q]

# A faulted terminal's supply box
def fusebox():
    w, h, d = 0.36, 0.52, 0.1
    blue = (0.5, 0.58, 0.68)
    cover_h, cover_mid = 0.37, 0.07
    strip = cover_mid - cover_h / 2 + h / 2
    a = Prop("mission_fusebox", 40)
    open_box(a, "Steel", w, h, d, 0.008, blue, lip=0)
    a.box("Enamel", (-w / 2 - 0.0015, -h / 2 - 0.0015, -d / 2 - 0.0015), (w / 2 + 0.0015, -h / 2 + strip, -d / 2 + 0.008), 0.002, tint=blue)
    a.box("Enamel", (-0.03, -h / 2 + 0.02, -d / 2 - 0.003), (0.155, -h / 2 + strip - 0.02, -d / 2 + 0.001), 0, tint=(0.25, 0.27, 0.3))
    for x in (-0.11, 0.0, 0.11):
        gland(a, (x, h / 2, 0.005), 0.012, 0.07)
    for x in (-0.15, 0.15):
        a.bolt("Steel", (x, 0.2, d / 2 - 0.011), "z", 0.007, 0.005)
    # Its wiring, in looms from the holders' feet to the isolator
    for k, t in enumerate((RED, BLUE, BLACK, YELLOW)):
        x = (1.5 - k) * 0.066
        a.tube("Plastic", [(x, -0.02, 0.03), (x, -0.06, 0.034), (x * 0.5 - 0.06, -0.09, 0.036), (x * 0.3 - 0.09, -0.13, 0.034)], 0.0032, 6, bend=0.02, tint=t)
        a.tube("Plastic", [(x, 0.1, 0.03), (x, 0.17, 0.034), (x * 0.9, 0.25, 0.02)], 0.0032, 6, bend=0.02, tint=t)
    b = Prop("mission_fusebox_rail", 41)
    b.prism("Steel", [(-0.0175, 0.004), (-0.0175, -0.004), (-0.012, -0.004), (-0.012, 0.002), (0.012, 0.002), (0.012, -0.004), (0.0175, -0.004), (0.0175, 0.004)][::-1], "x", -0.15, 0.15, 0)
    b.box("Steel", (-0.15, -0.0175, -0.001), (0.15, 0.0175, 0.004), 0.001)
    c = Prop("mission_fusebox_holder", 42)
    c.box("Plastic", (-0.025, -0.055, 0.0), (0.025, 0.055, 0.015), 0.003, 2, tint=CREAM)
    for s in (-1, 1):
        c.box("Plastic", (-0.025, s * 0.044 - 0.011, -0.013), (0.025, s * 0.044 + 0.011, 0.004), 0.003, 2, tint=CREAM)
        c.box("Steel", (-0.008, s * 0.03 - 0.006, -0.01), (0.008, s * 0.03 + 0.006, 0.002), 0.001, tint=COPPER)
        c.cyl("Steel", (0, s * 0.047, -0.014), 0.006, 0.003, "z", 10)
    # The carrier
    e = Prop("mission_fusebox_carrier", 43)
    e.box("DarkPlastic", (-0.021, 0.0, -0.012), (0.021, 0.09, -0.005), 0.003, 2)
    for s in (0.014, 0.076):
        e.box("DarkPlastic", (-0.019, s - 0.007, -0.008), (0.019, s + 0.007, 0.004), 0.002)
    e.cyl("Porcelain", (0, 0.045, 0.0005), 0.0075, 0.034, seg=14)
    for s in (-1, 1):
        e.cyl("Steel", (0, 0.045 + s * 0.022, 0.0005), 0.0082, 0.012, seg=14, bevel=0.001, tint=BRASS)
    e.prism("DarkPlastic", [(-0.011, 0.07), (-0.026, 0.084), (-0.026, 0.09), (-0.011, 0.089)], "x", -0.011, 0.011, 0.002, 2)
    e.box("Paper", (-0.014, 0.035, -0.0125), (0.014, 0.06, -0.0118), 0)
    f = Prop("mission_fusebox_isolator_plate", 44)
    f.box("Paint", (-0.0375, -0.0375, -0.002), (0.0375, 0.0375, 0.004), 0.002, tint=YELLOW)
    f.cyl("DarkPlastic", (0, 0, -0.003), 0.024, 0.004, "z", 22, bevel=0.001)
    screws(f, [(x, y, -0.0035) for x in (-0.031, 0.031) for y in (-0.031, 0.031)], r=0.003, high=0.003)
    g = Prop("mission_fusebox_isolator", 45)
    g.lathe("Plastic", [(0.0, -0.016), (0.017, -0.016), (0.02, -0.012), (0.021, 0.0), (0.0, 0.0)], axis="z", seg=20, tint=RED)
    g.prism("Plastic", [(-0.008, -0.033), (0.008, -0.033), (0.0095, -0.01), (0.008, 0.028), (0.0, 0.036), (-0.008, 0.028), (-0.0095, -0.01)], "z", -0.032, -0.01, 0.004, 2, tint=RED)
    g.box("Plastic", (-0.0015, 0.012, -0.0325), (0.0015, 0.032, -0.0315), 0)
    # The cover, about its hinge
    i = Prop("mission_fusebox_cover", 46)
    cw = 0.35
    i.box("Enamel", (-cw, -cover_h / 2, -0.006), (0, cover_h / 2, -0.001), 0.003, tint=blue)
    for lo, hi in (((-cw, -cover_h / 2), (-cw + 0.008, cover_h / 2)), ((-0.008, -cover_h / 2), (0, cover_h / 2)), ((-cw, -cover_h / 2), (0, -cover_h / 2 + 0.008)), ((-cw, cover_h / 2 - 0.008), (0, cover_h / 2))):
        i.box("Enamel", (lo[0], lo[1], -0.004), (hi[0], hi[1], 0.006), 0.0015, tint=blue)
    vents(i, "Steel", -0.28, -0.07, 0.09, 0.014, 4, -0.006, blue)
    i.prism("Paint", [(-0.22, -0.05), (-0.13, -0.05), (-0.175, 0.028)], "z", -0.0072, -0.0055, 0.0008, tint=(1.0, 1.1, 0.5))
    i.prism("DarkPlastic", [(-0.177, 0.018), (-0.188, -0.012), (-0.177, -0.009), (-0.18, -0.04), (-0.164, -0.003), (-0.175, -0.006), (-0.169, 0.018)], "z", -0.0078, -0.0068, 0)
    for y in (-0.12, 0.12):
        i.cyl("Steel", (0.001, y, 0.0), 0.006, 0.05, seg=10, bevel=0.0015)
    j = Prop("mission_fusebox_spare", 47)
    with j.at((-cw * 0.72, -0.12, 0.014)):
        j.cyl("Porcelain", (0, 0, 0), 0.0072, 0.03, "x", 14)
        for s in (-1, 1):
            j.cyl("Steel", (s * 0.016, 0, 0), 0.0078, 0.01, "x", 14, bevel=0.001, tint=BRASS)
            j.prism("Steel", [(-0.008, 0.006), (-0.0095, -0.004), (-0.008, -0.009), (0.008, -0.009), (0.0095, -0.004), (0.008, 0.006), (0.0085, -0.005), (0.007, -0.0078), (-0.007, -0.0078), (-0.0085, -0.005)], "x", s * 0.016 - 0.003, s * 0.016 + 0.003, 0)
    k = Prop("mission_fusebox_screw", 48)
    k.lathe("Steel", [(0.0, -0.003), (0.0055, -0.003), (0.0072, -0.001), (0.0072, 0.003), (0.0, 0.003)], axis="z", seg=12)
    k.box("DarkPlastic", (-0.0055, -0.0008, -0.0042), (0.0055, 0.0008, -0.002), 0, roll=35)
    return [a, b, c, e, f, g, i, j, k]

# A feeder pillar
def cabinet():
    w, h, d, plinth = 0.8, 1.25, 0.38, 0.15
    green = (0.36, 0.52, 0.42)
    mid = plinth + h / 2
    a = Prop("mission_cabinet_plinth", 50)
    a.box("Rubble", (-w / 2 - 0.05, -(plinth + 0.2) / 2, -d / 2 - 0.05), (w / 2 + 0.05, (plinth + 0.2) / 2, d / 2 + 0.05), 0.016, 2, tint=(1.25, 1.25, 1.2))
    b = Prop("mission_cabinet", 51)
    with b.at((0, mid, 0)):
        open_box(b, "Steel", w, h, d, 0.012, green, lip=0.02)
    # Its roof: folded, falling a little to the front
    top = plinth + h
    b.prism("Enamel", [(-d / 2 - 0.045, top - 0.012), (-d / 2 - 0.045, top + 0.012), (0.0, top + 0.05), (d / 2 + 0.02, top + 0.04), (d / 2 + 0.02, top - 0.012)], "x", -w / 2 - 0.025, w / 2 + 0.025, 0.006, 2, tint=green)
    for s in (-1, 1):
        with b.at((s * (w / 2 - 0.002), mid + 0.2, 0), yaw=-90 * s):
            vents(b, "Steel", -0.12, 0.12, 0.0, 0.028, 8, -0.004, green)
        b.tube("Steel", [(s * 0.25, top + 0.045, 0), (s * 0.25, top + 0.085, 0), (s * 0.25 + 0.03, top + 0.085, 0), (s * 0.25 + 0.03, top + 0.045, 0)], 0.007, 8, bend=0.015)
    # Busbars and the cables up out of the ground, behind its panel's foot
    for k, t in enumerate((RED, BLACK, YELLOW)):
        b.tube("Plastic", [(-0.2 + k * 0.2, plinth, 0.02), (-0.2 + k * 0.2, plinth + 0.16, 0.04), (-0.2 + k * 0.2, plinth + 0.3, 0.12)], 0.016, 8, bend=0.06, tint=t)
    c = Prop("mission_cabinet_panel", 52)
    pw, ph = w - 0.06, h - 0.1
    c.box("Enamel", (-pw / 2, -ph / 2 + 0.22, -0.005), (pw / 2, ph / 2, 0.005), 0.002, tint=(0.8, 0.82, 0.8))
    for x in (-pw / 2 + 0.02, pw / 2 - 0.02):
        for y in (-ph / 2 + 0.25, 0.0, ph / 2 - 0.03):
            screws(c, [(x, y, -0.007)], r=0.007, high=0.004)
    # Its edges folded out, and how it is all joined painted on it
    for lo, hi in (((-pw / 2, -ph / 2 + 0.22), (-pw / 2 + 0.008, ph / 2)), ((pw / 2 - 0.008, -ph / 2 + 0.22), (pw / 2, ph / 2)), ((-pw / 2, ph / 2 - 0.008), (pw / 2, ph / 2)), ((-pw / 2, -ph / 2 + 0.22), (pw / 2, -ph / 2 + 0.228))):
        c.box("Enamel", (lo[0], lo[1], -0.02), (hi[0], hi[1], -0.004), 0.002, tint=(0.8, 0.82, 0.8))
    ink = (0.13, 0.15, 0.16)
    for lo, hi in (((-0.19, 0.117), (-0.08, 0.123)), ((0.08, 0.117), (0.19, 0.123)), ((-0.003, -0.073), (0.003, -0.03)), ((-0.253, -0.079), (0.253, -0.073)), ((-0.253, 0.253), (-0.247, 0.3)), ((0.247, 0.253), (0.253, 0.3))):
        c.box("Plastic", (lo[0], lo[1], -0.0062), (hi[0], hi[1], -0.0045), 0, tint=ink)
    for k in range(6):
        x = -0.25 + k * 0.1
        c.box("Plastic", (x - 0.003, -0.1, -0.0062), (x + 0.003, -0.076, -0.0045), 0, tint=ink)
    c.box("DarkSteel", (-0.31, -0.18, -0.012), (0.31, -0.16, -0.004), 0.002)
    for s in (-1, 1):
        c.box("DarkPlastic", (s * 0.302 - 0.008, -0.2, -0.026), (s * 0.302 + 0.008, -0.14, -0.004), 0.003, 2)
        c.handle("DarkSteel", (s * 0.325, 0.02, -0.005), (s * 0.325, 0.14, -0.005), (0, 0, -0.028), 0.006)
    c.box("Steel", (-0.074, 0.316, -0.0068), (0.074, 0.424, -0.0045), 0.001)
    c.card("plate", (0, 0.37, -0.0068), 0.128, 0.09, 0.0012)
    screws(c, [(x, y, -0.0078) for x in (-0.068, 0.068) for y in (0.322, 0.418)], r=0.0035, high=0.002)
    # Meters over the switches, a row of fuses under them
    for x in (-0.25, 0.25):
        c.lathe("DarkPlastic", [(0.0, -0.004), (0.048, -0.004), (0.052, -0.014), (0.06, -0.014), (0.062, -0.004)], (x, 0.36, 0), "z", 24)
        c.card("meter", (x, 0.36, -0.005), 0.098, 0.098, 0.003, round_=24)
        with c.at((x, 0.35, -0.0095), roll=28):
            c.box("DarkPlastic", (-0.0012, 0, -0.001), (0.0012, 0.034, 0.0005), 0)
            c.cyl("DarkPlastic", (0, 0, 0), 0.005, 0.004, "z", 12)
    for k in range(6):
        x = -0.25 + k * 0.1
        c.box("DarkPlastic", (x - 0.03, -0.24, -0.04), (x + 0.03, -0.1, -0.004), 0.006, 2)
        c.box("Porcelain", (x - 0.02, -0.21, -0.054), (x + 0.02, -0.13, -0.036), 0.008, 2)
        c.card("tag_fuse", (x, -0.258, -0.0045), 0.044, 0.018, 0.0015)
    out = [a, b, c]
    for name, half, n in (("mission_cabinet_plate", 0.06, 53), ("mission_cabinet_change_plate", 0.08, 54)):
        e = Prop(name, n)
        change = half > 0.07
        e.box("Plastic" if change else "Paint", (-half, -half, -0.003), (half, half, 0.005), 0.003, 2, tint=WHITE if change else YELLOW)
        e.cyl("DarkPlastic", (0, 0, -0.004), half * (0.5 if change else 0.6), 0.004, "z", 26, bevel=0.001)
        screws(e, [(x, y, -0.0045) for x in (-half + 0.011, half - 0.011) for y in (-half + 0.011, half - 0.011)], r=0.005, high=0.003)
        out.append(e)
    for n, name in enumerate(("mission_cabinet_main", "mission_cabinet_standby")):
        g = Prop(name, 55 + n)
        g.lathe("Plastic", [(0.0, -0.024), (0.026, -0.024), (0.031, -0.018), (0.033, 0.0), (0.0, 0.0)], axis="z", seg=24, tint=RED)
        g.prism("Plastic", [(-0.012, -0.05), (0.012, -0.05), (0.014, 0.0), (0.011, 0.045), (0.0, 0.054), (-0.011, 0.045), (-0.014, 0.0)], "z", -0.045, -0.014, 0.006, 2, tint=RED)
        g.cyl("Steel", (0, 0, -0.0455), 0.005, 0.003, "z", 6)
        out.append(g)
    g = Prop("mission_cabinet_changeover", 57)
    g.lathe("DarkPlastic", [(0.0, -0.026), (0.03, -0.026), (0.035, -0.02), (0.037, 0.0), (0.0, 0.0)], axis="z", seg=26)
    g.prism("DarkPlastic", [(-0.014, -0.02), (0.014, -0.02), (0.015, 0.02), (0.01, 0.062), (0.0, 0.072), (-0.01, 0.062), (-0.015, 0.02)], "z", -0.05, -0.016, 0.006, 2)
    g.box("Paper", (-0.0025, 0.03, -0.0506), (0.0025, 0.064, -0.0495), 0)
    out.append(g)
    out.append(lens("mission_cabinet_lamp", 0.016, high=0.016))
    i = Prop("mission_cabinet_door", 58)
    dw, dh = w - 0.01, h - 0.02
    i.box("Enamel", (-dw, -dh / 2, -0.01), (0, dh / 2, 0.0), 0.004, 2, tint=green)
    for lo, hi in (((-dw, -dh / 2), (-dw + 0.016, dh / 2)), ((-0.016, -dh / 2), (0, dh / 2)), ((-dw, -dh / 2), (0, -dh / 2 + 0.016)), ((-dw, dh / 2 - 0.016), (0, dh / 2))):
        i.box("Enamel", (lo[0], lo[1], -0.006), (hi[0], hi[1], 0.01), 0.002, tint=green)
    i.box("Enamel", (-dw + 0.09, -0.4, -0.016), (-0.09, 0.16, -0.008), 0.005, 2, tint=green)
    with i.at((-dw + 0.055, 0, -0.01)):
        i.box("DarkSteel", (-0.02, -0.11, -0.008), (0.02, 0.11, 0.001), 0.006, 2)
        i.prism("DarkSteel", [(-0.006, 0.08), (-0.03, 0.075), (-0.036, 0.05), (-0.026, -0.085), (-0.014, -0.09), (-0.006, 0.03)], "x", -0.012, 0.012, 0.005, 2)
        i.cyl("Steel", (0, 0.094, -0.009), 0.008, 0.005, "z", 12)
    for y in (-0.45, 0.0, 0.45):
        i.cyl("DarkSteel", (0.004, y, -0.002), 0.011, 0.09, seg=12, bevel=0.003)
    out.append(i)
    j = Prop("mission_cabinet_door_plate", 59)
    j.box("Paint", (-dw / 2 - 0.16, 0.25, -0.0135), (-dw / 2 + 0.16, 0.39, -0.0095), 0.0015, tint=(1.0, 1.1, 0.5))
    for x in (-0.148, 0.148):
        j.cyl("Steel", (-dw / 2 + x, 0.32, -0.0142), 0.004, 0.002, "z", 8)
    out.append(j)
    return out

# A signal's transmitter, in its field case
def transmitter():
    w, d = 0.7, 0.5
    top, bottom = 0.115, -0.225
    h = top - bottom
    a = Prop("mission_transmitter", 60)
    a.box("Plastic", (-w / 2, -h / 2, -d / 2), (w / 2, h / 2 - 0.004, d / 2), 0.024, 3, tint=OLIVE)
    a.box("Plastic", (-w / 2 - 0.008, h / 2 - 0.035, -d / 2 - 0.008), (w / 2 + 0.008, h / 2, d / 2 + 0.008), 0.008, 2, tint=OLIVE)
    a.box("DarkPlastic", (-w / 2 + 0.02, h / 2 - 0.003, -d / 2 + 0.02), (w / 2 - 0.02, h / 2 + 0.0015, d / 2 - 0.02), 0)
    for x in (-0.22, -0.11, 0.11, 0.22):
        a.box("Plastic", (x - 0.017, -h / 2 + 0.02, -d / 2 - 0.008), (x + 0.017, h / 2 - 0.05, -d / 2 + 0.01), 0.007, 2, tint=OLIVE)
    for s in (-1, 1):
        for z in (-0.17, 0.17):
            a.box("DarkPlastic", (s * 0.29 - 0.04, -h / 2 - 0.01, z - 0.04), (s * 0.29 + 0.04, -h / 2 + 0.01, z + 0.04), 0.006, 2)
        a.handle("DarkPlastic", (s * (w / 2 - 0.002), 0.06, -0.09), (s * (w / 2 - 0.002), 0.06, 0.09), (s * 0.035, 0, 0), 0.011)
        a.box("DarkSteel", (s * w / 2 - 0.006, 0.03, -0.11), (s * w / 2 + 0.006, 0.09, -0.07), 0.003)
        a.box("DarkSteel", (s * w / 2 - 0.006, 0.03, 0.07), (s * w / 2 + 0.006, 0.09, 0.11), 0.003)
        a.box("DarkSteel", (s * w * 0.31 - 0.028, h / 2 - 0.06, -d / 2 - 0.014), (s * w * 0.31 + 0.028, h / 2 - 0.008, -d / 2 - 0.004), 0.003)
    b = Prop("mission_transmitter_switch", 61)
    b.box("Enamel", (-0.04, -0.006, -0.04), (0.04, 0.002, 0.04), 0.0025, tint=(0.6, 0.62, 0.62))
    b.lathe("DarkPlastic", [(0.0, 0.0), (0.028, 0.0), (0.028, 0.005), (0.018, 0.012), (0.0, 0.012)], seg=20)
    for x in (-0.032, 0.032):
        for z in (-0.032, 0.032):
            b.cyl("Steel", (x, 0.003, z), 0.004, 0.003, seg=8)
    c = Prop("mission_transmitter_lever", 62)
    c.lathe("Steel", [(0.0, -0.006), (0.008, -0.006), (0.0065, 0.045), (0.0, 0.045)], seg=12)
    c.lathe("Own", [(0.0, 0.036), (0.01, 0.036), (0.015, 0.05), (0.016, 0.064), (0.012, 0.075), (0.0, 0.078)], seg=16)
    e = lens("mission_transmitter_led", 0.01, "y", 0.008)
    # The lid, about its back edge
    f = Prop("mission_transmitter_lid", 63)
    lh = 0.11
    f.box("Plastic", (-w / 2, 0.004, -d), (w / 2, lh, 0), 0.024, 3, tint=OLIVE)
    f.box("Plastic", (-w / 2 - 0.008, 0.001, -d - 0.008), (w / 2 + 0.008, 0.032, 0.008), 0.008, 2, tint=OLIVE)
    f.box("DarkPlastic", (-w / 2 + 0.03, -0.0005, -d + 0.03), (w / 2 - 0.03, 0.003, -0.03), 0)
    for x in (-0.2, 0.0, 0.2):
        f.box("Plastic", (x - 0.025, lh - 0.006, -d + 0.05), (x + 0.025, lh + 0.006, -0.05), 0.005, 2, tint=OLIVE)
    for s in (-1, 1):
        x = s * w * 0.31
        f.box("DarkSteel", (x - 0.026, -0.02, -d - 0.018), (x + 0.026, 0.034, -d - 0.004), 0.004, 2)
        f.tube("Steel", [(x - 0.017, 0.0, -d - 0.02), (x - 0.017, -0.034, -d - 0.018), (x + 0.017, -0.034, -d - 0.018), (x + 0.017, 0.0, -d - 0.02)], 0.003, 6, bend=0.008)
        f.cyl("DarkSteel", (s * 0.24, 0.0, 0.008), 0.009, 0.09, "x", 12, bevel=0.002)
    g = Prop("mission_transmitter_mount", 64)
    g.box("DarkSteel", (0.012, -0.05, -0.03), (0.03, 0.05, 0.03), 0.004)
    g.box("DarkSteel", (-0.02, -0.04, -0.018), (0.02, -0.02, 0.018), 0.004)
    g.lathe("DarkSteel", [(0.0, -0.025), (0.02, -0.025), (0.022, 0.0), (0.016, 0.03), (0.011, 0.05), (0.0, 0.05)], seg=16)
    for k in range(5):
        g.cyl("Steel", (0, -0.005 + k * 0.011, 0), 0.0195 - k * 0.0018, 0.005, seg=16, bevel=0.0015)
    i = Prop("mission_transmitter_aerial", 65)
    hh = 1.1
    i.lathe("DarkPlastic", [(0.0, -hh), (0.0075, -hh), (0.0055, -0.2), (0.0035, 0.6), (0.0022, hh - 0.02), (0.0, hh - 0.02)], seg=10)
    for y, r in ((-hh + 0.35, 0.0095), (-0.1, 0.0085), (0.55, 0.0065)):
        i.cyl("Steel", (0, y, 0), r, 0.04, seg=12, bevel=0.002)
    i.lathe("Plastic", [(0.0, hh - 0.03), (0.005, hh - 0.025), (0.006, hh - 0.012), (0.0, hh)], seg=10, tint=RED)
    j = Prop("mission_transmitter_lamp", 66)
    j.lathe("Own", [(0.018, -0.022), (0.03, -0.022), (0.033, -0.012), (0.033, 0.014), (0.026, 0.026), (0.014, 0.03)], seg=20)
    j.cyl("DarkSteel", (0, -0.026, 0), 0.035, 0.01, seg=20, bevel=0.002)
    j.cyl("DarkSteel", (0, 0.03, 0), 0.017, 0.008, seg=16, bevel=0.002)
    return [a, b, c, e, f, g, i, j]

# A survey's markers
def survey():
    out = []
    p = Prop("survey_pin", 70)
    p.lathe("Steel", [(0.0, -0.31), (0.0035, -0.28), (0.0035, 0.31), (0.0, 0.31)], seg=8)
    p.tube("Steel", [(0.0, 0.3, 0), (0.0, 0.318, 0), (-0.012, 0.318, 0), (-0.012, 0.306, 0)], 0.0035, 6, bend=0.006)
    q = Prop("survey_flag", 71)

    def cloth(u, v):
        x = -0.1 + 0.2 * u
        return (x, -0.06 + 0.12 * v - 0.008 * u * u, 0.012 * math.sin(u * 7.0 + v * 0.8) * u)
    q.sheet("Own", 12, 5, cloth, thick=0.0012)
    out += [p, q]
    lo, hi = -0.25, 1.05
    a = Prop("survey_stake", 72)
    mid = (lo + hi) / 2
    a.box("Paint", (-0.0165, -0.4, -0.0165), (0.0165, hi - mid, 0.0165), 0.004, 2, tint=ORANGE)
    a.lathe("Steel", [(0.0, lo - mid), (0.004, lo - mid + 0.02), (0.02, lo - mid + 0.21), (0.02, lo - mid + 0.25), (0.0, lo - mid + 0.25)], seg=10)
    for k in range(5):  # White bands up it, a staff's
        y = -0.15 + k * 0.16
        a.box("Paint", (-0.0177, y, -0.0177), (0.0177, y + 0.05, 0.0177), 0.004, 2, tint=(1.25, 2.2, 8.0))
    # A tread to push it in by, its number, a cap at its top
    a.box("DarkSteel", (-0.075, -0.39, -0.02), (0.075, -0.378, 0.02), 0.003, 2)
    for s in (-1, 1):
        a.prism("DarkSteel", [(s * 0.016, -0.38), (s * 0.062, -0.38), (s * 0.016, -0.34)], "z", -0.004, 0.004, 0.0015)
        for k in range(4):
            a.box("Steel", (s * (0.028 + k * 0.012) - 0.002, -0.3785, -0.017), (s * (0.028 + k * 0.012) + 0.002, -0.3765, 0.017), 0)
    a.box("DarkSteel", (-0.021, -0.21, -0.021), (0.021, -0.185, 0.021), 0.004, 2)
    a.cyl("Steel", (0.022, -0.1975, 0.0), 0.006, 0.006, "x", 6)
    a.box("Steel", (-0.013, 0.355, -0.0186), (0.013, 0.392, -0.0168), 0.0008)
    for k in range(9):
        a.box("DarkPlastic", (0.0166, -0.33 + k * 0.05, -0.012), (0.0172, -0.3285 + k * 0.05, 0.001 if k % 2 else 0.009), 0)
    b = Prop("survey_collar", 73)
    b.box("Steel", (-0.03, -0.0275, -0.03), (0.03, 0.0275, 0.03), 0.006, 2)
    for k in range(3):
        an = math.radians(k * 120)
        with b.at((0, 0, 0), yaw=k * 120):
            b.box("DarkSteel", (-0.013, -0.022, -0.046), (0.013, 0.012, -0.026), 0.003)
            b.cyl("Steel", (0, -0.006, -0.038), 0.006, 0.036, "x", 10)
            b.box("Steel", (-0.017, -0.024, -0.05), (-0.0135, 0.014, -0.024), 0.0015)
            b.box("Steel", (0.0135, -0.024, -0.05), (0.017, 0.014, -0.024), 0.0015)
    b.cyl("DarkPlastic", (0.045, 0.0, 0.0), 0.013, 0.02, "x", 10, bevel=0.003)
    b.cyl("Steel", (0.032, 0.0, 0.0), 0.005, 0.012, "x", 10)
    c = Prop("survey_head", 74)
    c.box("Plastic", (-0.1, -0.06, -0.07), (0.1, 0.052, 0.07), 0.014, 3, tint=ORANGE)
    c.box("DarkPlastic", (-0.104, -0.022, -0.074), (0.104, -0.01, 0.074), 0.004, 2)
    c.box("DarkPlastic", (-0.085, -0.05, -0.0725), (0.085, 0.04, -0.068), 0.006, 2)
    c.box("Steel", (-0.04, -0.068, -0.04), (0.04, -0.055, 0.04), 0.004)
    c.cyl("DarkPlastic", (0.075, 0.07, 0.045), 0.008, 0.04, seg=12, bevel=0.002)
    # Rubber over its corners, ribs down its sides, a plate and a socket on its face
    for x in (-1, 1):
        for z in (-1, 1):
            c.box("DarkPlastic", (x * 0.092 - 0.0115, -0.062, z * 0.062 - 0.0115), (x * 0.092 + 0.0115, 0.044, z * 0.062 + 0.0115), 0.008, 3)
        for k in range(5):
            c.box("Plastic", (x * 0.101 - 0.0025, 0.0, -0.034 + k * 0.015), (x * 0.101 + 0.0025, 0.038, -0.027 + k * 0.015), 0.0012, tint=ORANGE)
        c.cyl("Steel", (x * 0.076, 0.032, -0.0728), 0.0036, 0.002, "z", 6)
        c.cyl("Steel", (x * 0.076, -0.042, -0.0728), 0.0036, 0.002, "z", 6)
    for k in range(4):
        c.box("DarkPlastic", (-0.02, -0.04 + k * 0.005, -0.0742), (0.02, -0.0375 + k * 0.005, -0.0722), 0)
    c.box("Steel", (-0.024, 0.014, -0.0738), (0.024, 0.034, -0.0722), 0.0006)
    c.cyl("DarkPlastic", (-0.03, -0.004, 0.073), 0.012, 0.012, "z", 14, bevel=0.002)
    c.lathe("Steel", [(0.0445, 0.05), (0.052, 0.05), (0.052, 0.055), (0.0475, 0.0585), (0.0445, 0.0585), (0.0445, 0.05)], seg=26)
    for x in (-0.09, 0.09):
        for z in (-0.06, 0.06):
            c.cyl("Steel", (x, 0.0525, z), 0.004, 0.003, seg=8)
    e = Prop("survey_switch", 75)
    e.cyl("DarkPlastic", (0, 0, 0), 0.019, 0.01, "z", 18, bevel=0.002)
    e.cyl("Steel", (0, 0, -0.006), 0.0085, 0.006, "z", 6)
    f = Prop("survey_lever", 76)
    f.lathe("Steel", [(0.0, -0.05), (0.005, -0.048), (0.006, -0.042), (0.0035, -0.02), (0.0035, 0.0), (0.0, 0.0)], axis="z", seg=12)
    g = Prop("survey_vial", 77)
    g.lathe("Own", [(0.0, -0.005), (0.038, -0.005), (0.038, 0.003), (0.03, 0.005), (0.0, 0.006)], seg=26)
    g.lathe("DarkSteel", [(0.037, -0.006), (0.044, -0.006), (0.044, 0.005), (0.04, 0.007), (0.037, 0.005), (0.037, -0.006)], seg=26)
    i = Prop("survey_ring", 78)
    i.tube("Own", [(0.0135 * math.cos(2 * math.pi * k / 24), 0, 0.0135 * math.sin(2 * math.pi * k / 24)) for k in range(24)], 0.0009, 5, closed=True)
    sl = 0.45
    j = Prop("survey_sleeve", 79)
    j.cyl("Paint", (0, 0, 0), 0.0135, sl, seg=14, bevel=0.002, tint=ORANGE)
    j.cyl("DarkPlastic", (0, sl / 2 - 0.019, 0), 0.0155, 0.04, seg=14, bevel=0.003)
    j.cyl("DarkPlastic", (0, 0.02, 0), 0.0165, 0.14, seg=14, bevel=0.004)
    k = Prop("survey_clamp", 80)
    k.cyl("DarkPlastic", (0, 0, 0), 0.02, 0.05, seg=16, bevel=0.004)
    k.prism("Plastic", [(-0.017, 0.02), (-0.03, 0.014), (-0.026, -0.03), (-0.017, -0.024)], "x", -0.011, 0.011, 0.003, 2, tint=RED)
    k.cyl("Steel", (0, 0.014, -0.02), 0.0035, 0.028, "x", 10)
    sd = 0.75
    m = Prop("survey_slide", 81)
    m.cyl("Steel", (0, 0.03, 0), 0.0085, sd - 0.06, seg=12)
    m.lathe("DarkPlastic", [(0.0, -sd / 2), (0.006, -sd / 2 + 0.004), (0.015, -sd / 2 + 0.03), (0.013, -sd / 2 + 0.06), (0.0, -sd / 2 + 0.06)], seg=12)
    for n in range(8):
        m.cyl("DarkPlastic", (0, -0.2 + n * 0.06, 0), 0.0096, 0.0025, seg=12)
    out += [a, b, c, lens("survey_lamp", 0.015), e, f, g, i, j, k, m]
    return out

def crate():
    p = Prop("survey_crate", 90)
    w, h, d, t = 0.64, 0.3, 1.38, 0.025
    ply = (0.75, 0.72, 0.62)
    # A transport crate
    p.box("Wood", (-w / 2 + 0.004, -h / 2, -d / 2 + 0.004), (w / 2 - 0.004, -h / 2 + t, d / 2 - 0.004), 0.002, tint=ply)
    for s in (-1, 1):
        p.box("Wood", (s * (w / 2 - t / 2 - 0.002) - t / 2 + 0.004, -h / 2 + 0.01, -d / 2 + 0.01), (s * (w / 2 - t / 2 - 0.002) + t / 2 - 0.002, h / 2 - 0.008, d / 2 - 0.01), 0.002, tint=ply)
        p.box("Wood", (-w / 2 + 0.01, -h / 2 + 0.01, s * (d / 2 - t / 2 - 0.002) - t / 2 + 0.004), (w / 2 - 0.01, h / 2 - 0.008, s * (d / 2 - t / 2 - 0.002) + t / 2 - 0.002), 0.002, tint=ply)
        p.box("DarkPlastic", (s * (w / 2 - t - 0.006) - 0.005, -h / 2 + t, -d / 2 + t), (s * (w / 2 - t - 0.006) + 0.005, h / 2 - 0.05, d / 2 - t), 0.002)
        for y in (-h / 2 + 0.008, h / 2 - 0.008):
            p.box("Steel", (s * (w / 2 - 0.012), y - 0.012, -d / 2), (s * (w / 2 + 0.002), y + 0.012, d / 2), 0.003)
            p.box("Steel", (-w / 2, y - 0.012, s * (d / 2 - 0.012)), (w / 2, y + 0.012, s * (d / 2 + 0.002)), 0.003)
        for z in (-1, 1):
            p.box("Steel", (s * (w / 2 - 0.016), -h / 2, z * (d / 2 - 0.016)), (s * (w / 2 + 0.004), h / 2, z * (d / 2 + 0.004)), 0.004)
            p.box("DarkSteel", (s * (w / 2 + 0.001) - 0.004, -h / 2, z * 0.414 - 0.025), (s * (w / 2 + 0.001) + 0.004, h / 2 - 0.01, z * 0.414 + 0.025), 0.001)
    p.box("DarkPlastic", (-w / 2 + t, -h / 2 + t, -d / 2 + t), (w / 2 - t, -h / 2 + t + 0.012, d / 2 - t), 0)
    # Its two straps let go, hanging down its front
    for z in (-0.414, 0.414):
        p.tube("Fabric", [(-w / 2 + 0.03, h / 2 - 0.02, z), (-w / 2 - 0.004, h / 2 + 0.008, z), (-w / 2 - 0.012, h / 2 - 0.03, z), (-w / 2 - 0.013, -0.07, z + 0.006)], 0.008, 6, tint=(2.0, 1.2, 0.3), bend=0.01)
        p.box("Steel", (-w / 2 - 0.024, -0.1, z - 0.018), (-w / 2 - 0.006, -0.055, z + 0.03), 0.003)
    # What long things lie in
    bed = -h / 2 + t + 0.012
    out = [p]
    for name, rows in (("survey_battens", 1), ("survey_battens_both", 2)):
        q = Prop(name, 91 + rows)
        for row in range(rows):
            y = bed + row * 0.15
            for z in (-0.3, 0.22):
                if row:
                    q.box("Wood", (-w / 2 + t + 0.012, y - 0.026, z - 0.02), (w / 2 - t - 0.012, y - 0.006, z + 0.02), 0.002, tint=ply)
                for k in range(4):  # Between them what lies there rests
                    x0, x1 = -w / 2 + t + 0.012 if k == 0 else -0.285 + k * 0.19 - 0.03, w / 2 - t - 0.012 if k == 3 else -0.285 + k * 0.19 + 0.03
                    q.box("DarkPlastic", (x0, y - (0.008 if row else 0.002), z - 0.03), (x1, y + 0.06, z + 0.03), 0.006, 2)
                q.box("DarkPlastic", (-w / 2 + t + 0.012, y - (0.007 if row else 0.002), z - 0.029), (w / 2 - t - 0.012, y + 0.025, z + 0.0295), 0.001)
            if row:
                for s in (-1, 1):
                    q.box("Wood", (s * (w / 2 - t - 0.027) - 0.012, bed, z - 0.02), (s * (w / 2 - t - 0.027) + 0.012, y - 0.024, z + 0.02), 0.002, tint=ply)
        out.append(q)
    return out

# A server rack's drive bay
def rack():
    w, h, d = 0.48, 0.18, 0.16
    a = Prop("rack_bay", 100)
    open_box(a, "DarkSteel", w, h, d, 0.006, lip=0)
    for s in (-1, 1):  # Its ears, its thumbscrews, the sled's runners
        a.box("DarkSteel", (s * w / 2 - (0.0 if s > 0 else 0.016), -h / 2, -d / 2 - 0.002), (s * w / 2 + (0.016 if s > 0 else 0.0), h / 2, -d / 2 + 0.002), 0.001)
        a.cyl("Steel", (s * (w / 2 + 0.008), 0.06, -d / 2 - 0.007), 0.006, 0.01, "z", 12, bevel=0.001)
        a.cyl("Steel", (s * (w / 2 + 0.008), -0.06, -d / 2 - 0.007), 0.006, 0.01, "z", 12, bevel=0.001)
    for x in (-0.206, 0.006):
        a.box("Steel", (x - 0.003, -h / 2 + 0.006, -d / 2 + 0.006), (x + 0.003, 0.03, d / 2 - 0.01), 0.001)
    # Right of the sled
    a.box("DarkPlastic", (0.016, -h / 2 + 0.008, -0.07), (w / 2 - 0.01, h / 2 - 0.008, 0.06), 0.002)
    a.box("Enamel", (0.03, -h / 2 + 0.02, -0.0725), (w / 2 - 0.02, h / 2 - 0.02, -0.0695), 0.001, tint=(0.5, 0.52, 0.54))
    for k in range(9):
        a.box("DarkPlastic", (0.035 + k * 0.011, 0.02, -0.0732), (0.041 + k * 0.011, 0.062, -0.0722), 0)
    b = Prop("rack_bay_cover", 101)
    ch = h - 0.01
    b.box("Enamel", (-w / 2 + 0.01, 0.0, -0.005), (w / 2 - 0.01, ch, 0.0), 0.002, tint=(0.45, 0.48, 0.5))
    for k in range(2):
        for i in range(18):
            b.box("DarkPlastic", (-0.2 + i * 0.023 - 0.008, 0.03 + k * 0.05, -0.0056), (-0.2 + i * 0.023 + 0.008, 0.062 + k * 0.05, -0.0048), 0)
    b.handle("Steel", (-0.045, ch - 0.02, -0.005), (0.045, ch - 0.02, -0.005), (0, 0, -0.018), 0.004)
    for s in (-1, 1):
        b.cyl("Steel", (s * 0.16, 0.0, 0.0), 0.005, 0.04, "x", 10)
        b.cyl("Plastic", (s * 0.2, ch - 0.02, -0.0075), 0.007, 0.005, "z", 12, tint=BLUE)
    c = Prop("rack_sled", 102)
    sw, sh, sd = 0.2, 0.09, 0.13
    c.box("Enamel", (-sw / 2, -sh / 2, -sd / 2 + 0.006), (sw / 2, sh / 2 - 0.004, sd / 2), 0.003, tint=(0.7, 0.72, 0.74))
    c.box("DarkPlastic", (-sw / 2 - 0.001, -sh / 2 - 0.001, -sd / 2 - 0.003), (sw / 2 + 0.001, sh / 2 + 0.001, -sd / 2 + 0.008), 0.004, 2)
    c.prism("DarkPlastic", [(-sd / 2 - 0.002, -0.014), (-sd / 2 - 0.022, -0.01), (-sd / 2 - 0.024, 0.008), (-sd / 2 - 0.002, 0.014)], "x", -0.06, 0.06, 0.004, 2)
    c.box("Plastic", (0.066, -0.012, -sd / 2 - 0.007), (0.086, 0.012, -sd / 2), 0.002, tint=BLUE)
    c.card("tag_fuse", (-0.066, 0.028, -sd / 2 - 0.0025), 0.044, 0.018, 0.0015)
    for s in (-1, 1):
        c.box("Steel", (s * sw / 2 - 0.002, -0.006, -sd / 2 + 0.01), (s * sw / 2 + 0.002, 0.006, sd / 2 - 0.005), 0.001)
    e = Prop("rack_board", 103)
    e.box("Own", (-0.085, -0.003, -0.055), (0.085, -0.001, 0.055), 0)
    for x, z, sx, sz, hh in ((-0.04, 0.01, 0.034, 0.034, 0.005), (0.02, 0.015, 0.026, 0.02, 0.004), (0.02, -0.018, 0.026, 0.02, 0.004), (0.058, 0.0, 0.016, 0.03, 0.004), (-0.04, -0.034, 0.04, 0.012, 0.004)):
        e.box("DarkPlastic", (x - sx / 2, -0.001, z - sz / 2), (x + sx / 2, -0.001 + hh, z + sz / 2), 0.0008)
    for k in range(6):
        e.cyl("Enamel", (-0.072 + k * 0.011, 0.003, 0.045), 0.0042, 0.008, seg=10, tint=(0.8, 0.82, 0.85) if k % 2 else (0.4, 0.5, 0.75))
    for k in range(16):
        e.box("Steel", (-0.06 + k * 0.008 - 0.0025, -0.0022, -0.0555), (-0.06 + k * 0.008 + 0.0025, 0.0, -0.046), 0, tint=BRASS)
    f = Prop("rack_port", 104)
    f.box("Own", (-0.03, -0.0175, -0.004), (0.03, 0.0175, 0.006), 0.003, 2)
    f.box("DarkPlastic", (-0.021, -0.0095, -0.0048), (0.021, 0.0095, 0.0), 0.002)
    f.box("Steel", (-0.016, -0.002, -0.0062), (0.016, 0.002, -0.002), 0, tint=BRASS)
    # The copy unit
    g = Prop("rack_unit", 105)
    uw, uh, ud = 0.45, 0.3, 0.32
    g.box("Plastic", (-uw / 2, -uh / 2 + 0.012, -ud / 2), (uw / 2, uh / 2 - 0.006, ud / 2), 0.02, 3, tint=OLIVE)
    g.box("DarkPlastic", (-uw / 2 + 0.03, uh / 2 - 0.009, -ud / 2 + 0.03), (uw / 2 - 0.03, uh / 2, ud / 2 - 0.03), 0.004, 2)
    g.box("Enamel", (-0.16, uh / 2 - 0.002, -0.1), (0.06, uh / 2 + 0.003, 0.02), 0.002, tint=(0.6, 0.62, 0.64))
    g.box("DarkPlastic", (-0.14, uh / 2 + 0.002, -0.05), (0.04, uh / 2 + 0.004, -0.04), 0)
    for s in (-1, 1):
        for z in (-1, 1):
            g.box("DarkPlastic", (s * (uw / 2 - 0.03), -uh / 2, z * (ud / 2 - 0.03)), (s * (uw / 2 + 0.006), uh / 2 - 0.05, z * (ud / 2 + 0.006)), 0.012, 2)
        g.handle("DarkPlastic", (s * (uw / 2 - 0.004), 0.05, -0.07), (s * (uw / 2 - 0.004), 0.05, 0.07), (s * 0.03, 0, 0), 0.009)
    vents(g, "Plastic", -0.13, 0.13, -0.08, 0.018, 6, -ud / 2, OLIVE)
    return [a, b, c, e, lens("rack_led", 0.008, high=0.006), f, g, lens("rack_unit_led", 0.011, "y", 0.008)]

# A plant's chain
def plant():
    w, h, d = 0.5, 0.36, 0.22
    out = []
    # The filler's tank
    a = Prop("plant_tank", 110)
    red = (0.75, 0.2, 0.12)
    a.box("Plastic", (-w / 2, -h / 2, -d / 2), (w / 2, h / 2, d / 2 - 0.012), 0.035, 4, tint=red)
    a.box("DarkSteel", (-w / 2 - 0.01, -h / 2 - 0.004, d / 2 - 0.012), (w / 2 + 0.01, h / 2 + 0.004, d / 2), 0.004)
    for x in (-0.205, 0.205):
        a.box("DarkSteel", (x - 0.018, -h / 2 - 0.005, -d / 2 - 0.005), (x + 0.018, h / 2 + 0.005, d / 2), 0.014, 3)
        a.bolt("Steel", (x, -h / 2 + 0.04, -d / 2 - 0.007), "z", 0.009, 0.008)
    a.cyl("Glass", (0.02, -0.02, -d / 2 - 0.016), 0.009, 0.2, seg=14)
    for y in (-0.13, 0.09):
        a.box("Steel", (0.006, y - 0.012, -d / 2 - 0.028), (0.034, y + 0.012, -d / 2 + 0.002), 0.003, tint=BRASS)
    a.card("level", (0.056, -0.02, -d / 2 + 0.0005), 0.036, 0.19)
    a.prism("Paint", [(-0.185, -0.1), (-0.105, -0.1), (-0.145, -0.03)], "z", -d / 2 - 0.0015, -d / 2 + 0.001, 0.0006, tint=(1.0, 1.1, 0.5))
    a.prism("DarkPlastic", [(-0.145, -0.048), (-0.153, -0.072), (-0.15, -0.09), (-0.14, -0.09), (-0.136, -0.074)], "z", -d / 2 - 0.0022, -d / 2, 0)
    a.tube("Steel", [(0.12, -h / 2 + 0.02, 0.0), (0.12, -h / 2 - 0.05, 0.0), (0.2, -h / 2 - 0.05, 0.0), (0.2, -h / 2 - 0.05, d / 2)], 0.012, 10, bend=0.03)
    a.cyl("Steel", (0.12, -h / 2 - 0.006, 0), 0.02, 0.014, seg=6, tint=BRASS)
    b = Prop("plant_filler_neck", 111)
    b.lathe("Steel", [(0.062, -0.03), (0.062, -0.022), (0.05, -0.02), (0.046, 0.0), (0.048, 0.022), (0.052, 0.026), (0.052, 0.03), (0.042, 0.03), (0.04, 0.0), (0.04, -0.028), (0.0, -0.028)], seg=24)
    b.cyl("DarkSteel", (0, 0.004, 0), 0.04, 0.003, seg=20)
    c = Prop("plant_filler_cap", 112)
    c.lathe("DarkPlastic", [(0.0, 0.026), (0.03, 0.026), (0.05, 0.022), (0.057, 0.014), (0.058, 0.0), (0.0, 0.0)], (0, 0, -0.06), seg=24, ripple=lambda a_, y: 1.0 + 0.03 * math.cos(a_ * 12) * (1 if y < 0.02 else 0))
    c.box("DarkPlastic", (-0.034, 0.022, -0.068), (0.034, 0.038, -0.052), 0.005, 2)
    c.box("Steel", (-0.012, 0.002, -0.016), (0.012, 0.012, 0.006), 0.003)
    c.cyl("Steel", (0, 0.004, 0.0), 0.006, 0.034, "x", 10)
    out += [a, b, c]
    pw, ph, pd = 0.22, 0.42, 0.16
    e = Prop("plant_pump", 113)
    cast = (0.35, 0.5, 0.62)
    e.box("DarkSteel", (-pw / 2, -ph / 2, pd / 2 - 0.014), (pw / 2, ph / 2, pd / 2), 0.004)
    e.lathe("Plastic", [(0.0, -0.17), (0.07, -0.17), (0.075, -0.16), (0.075, -0.14), (0.062, -0.13), (0.06, 0.1), (0.072, 0.11), (0.072, 0.14), (0.05, 0.152), (0.026, 0.158), (0.022, 0.2), (0.0, 0.2)], (0, 0, 0.005), seg=26, tint=cast)
    for k in range(6):
        an = 2 * math.pi * k / 6 + 0.3
        e.bolt("Steel", (0.062 * math.cos(an), 0.144, 0.005 + 0.062 * math.sin(an)), "y", 0.007, 0.008)
    e.cyl("Plastic", (0, -0.08, -0.052), 0.074, 0.05, "z", 26, bevel=0.006, tint=cast)  # The face its gauge is on
    for s, y in ((-1, -0.14), (1, 0.06)):
        e.tube("Steel", [(0.0, y, 0.005), (s * 0.12, y, 0.005), (s * 0.12, y + s * 0.2, 0.02)], 0.015, 12, bend=0.04)
        e.cyl("Steel", (s * 0.082, y, 0.005), 0.024, 0.024, "x", 6, tint=BRASS)
    for x in (-0.09, 0.09):
        for y in (-0.19, 0.19):
            e.bolt("Steel", (x, y, pd / 2 - 0.016), "z", 0.008, 0.006)
    # As it was cast: the seam between its two moulds, webs to its back plate, bosses, a drain plug and its plate
    for s in (-1, 1):
        e.box("Plastic", (s * 0.061 - 0.0045, -0.128, 0.0015), (s * 0.061 + 0.0045, 0.108, 0.0085), 0.002, tint=cast)
        for y in (-0.1, 0.02):
            e.prism("Plastic", [(0.0, y - 0.006), (pd / 2 - 0.013, y - 0.006), (pd / 2 - 0.013, y + 0.006), (0.0, y + 0.006)], "x", s * 0.05 - 0.004, s * 0.05 + 0.004, 0.002, tint=cast)
        e.lathe("Steel", [(0.0155, -0.006), (0.019, -0.006), (0.019, 0.006), (0.0155, 0.006), (0.0155, -0.006)], (s * 0.12, -0.14 - 0.14 if s < 0 else 0.06 + 0.14, 0.018), "y", 14)
    e.lathe("Plastic", [(0.058, 0.0), (0.082, 0.0), (0.082, 0.009), (0.058, 0.009), (0.058, 0.0)], (0, -0.08, -0.066), "z", 28, tint=cast)
    for k in range(8):
        an = 2 * math.pi * (k + 0.5) / 8
        e.bolt("Steel", (0.0755 * math.cos(an), -0.08 + 0.0755 * math.sin(an), -0.068), "z", 0.0052, 0.006)
    for y in (-0.005, 0.085):
        e.lathe("Plastic", [(0.058, -0.005), (0.0645, -0.003), (0.0645, 0.003), (0.058, 0.005)], (0, y, 0.005), seg=28, tint=cast)
    e.box("Plastic", (-0.03, 0.018, -0.0575), (0.03, 0.062, -0.045), 0.003, 2, tint=cast)
    e.card("plate", (0, 0.04, -0.0575), 0.052, 0.036, 0.001)
    for x in (-0.026, 0.026):
        e.cyl("Steel", (x, 0.022, -0.0585), 0.0018, 0.0016, "z", 8)
    e.cyl("Steel", (0.0, -0.176, 0.005), 0.012, 0.014, seg=6, tint=BRASS)
    e.lathe("Steel", [(0.0, 0.0), (0.0035, 0.0), (0.0035, 0.01), (0.0022, 0.012), (0.003, 0.015), (0.0, 0.017)], (0.05, 0.138, -0.03), seg=10, tint=BRASS)
    e.box("DarkSteel", (-0.026, 0.15, -pd / 2 - 0.006), (-0.018, 0.205, 0.03), 0.003)
    e.box("DarkSteel", (0.018, 0.15, -pd / 2 - 0.006), (0.026, 0.205, 0.03), 0.003)
    f = Prop("plant_gauge", 114)
    f.lathe("Steel", [(0.056, -0.002), (0.058, -0.012), (0.066, -0.012), (0.068, 0.0), (0.066, 0.018), (0.0, 0.018)], axis="z", seg=28)
    f.cyl("Paper", (0, 0, -0.001), 0.058, 0.006, "z", 26)
    for k in range(11):
        an = 1.2 - k * 0.24
        r = 0.048
        with f.at((-math.sin(an) * r, -0.02 + math.cos(an) * r, -0.0045), roll=math.degrees(an)):
            f.box("DarkPlastic", (-0.0011, -0.006 if k % 5 == 0 else -0.0035, -0.0013), (0.0011, 0.004, 0.0004), 0)
    with f.at((0, -0.02, -0.0045)):
        for k in range(5):
            an = -1.2 + k * 0.11
            with f.at((-math.sin(an) * 0.04, math.cos(an) * 0.04, 0), roll=math.degrees(an)):
                f.box("Plastic", (-0.0026, -0.002, -0.0004), (0.0026, 0.002, 0.0003), 0, tint=GREEN)
    g = Prop("plant_needle", 115)
    g.prism("Plastic", [(-0.003, -0.01), (0.003, -0.01), (0.0009, 0.046), (-0.0009, 0.046)], "z", -0.001, 0.001, 0, tint=RED)
    g.cyl("DarkSteel", (0, 0, -0.001), 0.006, 0.005, "z", 14, bevel=0.001)
    i = Prop("plant_lever", 116)
    i.box("DarkSteel", (-0.015, -0.015, -0.05), (0.015, 0.015, 0.02), 0.005, 2)
    i.cyl("Steel", (0, 0, 0), 0.01, 0.056, "x", 12, bevel=0.002)
    i.cyl("DarkSteel", (0, 0, -0.2), 0.0105, 0.36, "z", 14)
    i.lathe("Plastic", [(0.0, -0.47), (0.016, -0.468), (0.0195, -0.455), (0.017, -0.43), (0.0185, -0.405), (0.017, -0.38), (0.019, -0.362), (0.015, -0.355), (0.0, -0.355)], axis="z", seg=16, tint=RED)
    out += [e, f, g, i]
    # The manifold
    j = Prop("plant_manifold", 117)
    mw = 0.9
    j.cyl("Steel", (0, -0.05, 0.02), 0.034, mw - 0.08, "x", 22)
    for s in (-1, 1):
        j.cyl("Steel", (s * (mw / 2 - 0.05), -0.05, 0.02), 0.052, 0.018, "x", 22, bevel=0.002)
        j.cyl("Steel", (s * (mw / 2 - 0.028), -0.05, 0.02), 0.052, 0.018, "x", 22, bevel=0.002)
        for k in range(6):
            an = 2 * math.pi * k / 6
            j.cyl("DarkSteel", (s * (mw / 2 - 0.039), -0.05 + 0.041 * math.sin(an), 0.02 + 0.041 * math.cos(an)), 0.006, 0.056, "x", 6)
        j.tube("Steel", [(s * (mw / 2 - 0.02), -0.05, 0.02), (s * (mw / 2 + 0.045), -0.05, 0.02), (s * (mw / 2 + 0.045), -0.3, 0.02)], 0.026, 14, bend=0.05)
        j.box("DarkSteel", (s * 0.3 - 0.02 + (0 if s > 0 else 0), -0.092, 0.02), (s * 0.3 + 0.02, -0.008, 0.06), 0.004)
    for v in range(4):
        x = (1.5 - v) * 0.2
        j.cyl("Plastic", (x, -0.05, 0.005), 0.044, 0.085, "z", 22, bevel=0.008, tint=cast)
        j.cyl("Steel", (x, -0.12, 0.02), 0.018, 0.12, seg=14)
        j.cyl("Steel", (x, -0.185, 0.02), 0.028, 0.018, seg=6, tint=BRASS)
        j.tube("Steel", [(x, -0.19, 0.02), (x, -0.27, 0.02), (x, -0.27, 0.06)], 0.015, 12, bend=0.03)
    k = Prop("plant_valve_stem", 118)
    k.cyl("Steel", (0, 0, 0.026), 0.026, 0.02, "z", 6, tint=BRASS)
    k.cyl("Steel", (0, 0, 0.004), 0.016, 0.03, "z", 16, bevel=0.002, tint=BRASS)
    k.cyl("Steel", (0, 0, -0.02), 0.0075, 0.05, "z", 12)
    m = Prop("plant_valve_wheel", 119)
    n = 48
    m.tube("Plastic", [(0.058 * math.cos(2 * math.pi * q / n), 0.058 * math.sin(2 * math.pi * q / n), 0) for q in range(n)], 0.0085, 12, closed=True, tint=RED)
    for q in range(4):
        an = math.pi / 2 * q
        m.tube("Plastic", [(0, 0, 0.004), (0.056 * math.cos(an), 0.056 * math.sin(an), 0.0)], 0.006, 8, tint=RED)
    m.cyl("Plastic", (0, 0, 0.0), 0.015, 0.02, "z", 18, bevel=0.003, tint=RED)
    m.cyl("Steel", (0, 0, -0.012), 0.007, 0.006, "z", 6)
    m.box("Paper", (-0.002, 0.044, -0.0095), (0.002, 0.066, -0.0082), 0)
    out += [j, k, m]
    # A station's scrubber
    s_ = Prop("plant_scrubber", 120)
    open_box(s_, "Steel", w, h, d, 0.01, PANEL, lip=0.012)
    s_.cyl("DarkSteel", (-0.17, 0.04, 0.05), 0.035, 0.22, seg=18, bevel=0.005)
    for y in (-0.03, 0.11):
        s_.cyl("Steel", (-0.17, y, 0.05), 0.037, 0.014, seg=18)
    s_.tube("Steel", [(-0.17, 0.14, 0.05), (-0.17, 0.16, 0.05), (0.06, 0.16, 0.05), (0.06, 0.14, 0.02)], 0.012, 10, bend=0.02)
    for x in (-0.12, 0.12):
        s_.tube("Steel", [(x, h / 2 - 0.004, 0.02), (x, h / 2 + 0.16, 0.02), (x, h / 2 + 0.16, d / 2)], 0.034, 16, bend=0.06)
        s_.cyl("Steel", (x, h / 2 + 0.01, 0.02), 0.046, 0.014, seg=20, bevel=0.002)
    # Insulation pressed into ribs at its back, a grille along its floor, a seal round its mouth
    zf = d / 2 - 0.01
    s_.box("DarkPlastic", (-w / 2 + 0.012, -h / 2 + 0.012, zf - 0.008), (w / 2 - 0.012, h / 2 - 0.012, zf), 0.002)
    for k in range(17):
        x = -w / 2 + 0.03 + k * 0.0275
        s_.box("Plastic", (x - 0.0095, -h / 2 + 0.02, zf - 0.013), (x + 0.0095, h / 2 - 0.02, zf - 0.007), 0.003, tint=GREY)
    s_.box("DarkSteel", (-w / 2 + 0.012, -h / 2 + 0.022, -d / 2 + 0.02), (w / 2 - 0.012, -h / 2 + 0.026, zf - 0.014), 0.001)
    for k in range(21):
        x = -0.22 + k * 0.022
        s_.box("DarkPlastic", (x - 0.006, -h / 2 + 0.0255, -d / 2 + 0.03), (x + 0.006, -h / 2 + 0.0268, zf - 0.03), 0)
    for s in (-1, 1):
        s_.box("DarkPlastic", (s * (w / 2 - 0.006) - 0.004, -h / 2 + 0.004, -d / 2 - 0.003), (s * (w / 2 - 0.006) + 0.004, h / 2 - 0.004, -d / 2 + 0.001), 0.0015, 2)
        s_.box("DarkPlastic", (-w / 2 + 0.004, s * (h / 2 - 0.006) - 0.004, -d / 2 - 0.0028), (w / 2 - 0.004, s * (h / 2 - 0.006) + 0.004, -d / 2 + 0.001), 0.0015, 2)
        s_.cyl("Steel", (w / 2 + 0.002, s * 0.11, -d / 2 - 0.003), 0.0075, 0.05, seg=10, bevel=0.002)
    # Its blower: a drum with a grille, the duct up from it
    with s_.at((0.19, -0.07, 0.03)):
        s_.lathe("Steel", [(0.0, 0.045), (0.05, 0.045), (0.05, -0.025), (0.046, -0.029), (0.041, -0.025), (0.041, 0.0), (0.0, 0.0)], axis="z", seg=26)
        for k in range(7):
            with s_.at((0, 0, -0.012), roll=k * 360 / 7):
                s_.box("DarkSteel", (-0.007, 0.008, -0.002), (0.007, 0.039, 0.001), 0.001, yaw=28)
        s_.cyl("DarkSteel", (0, 0, -0.013), 0.011, 0.016, "z", 14, bevel=0.002)
        for r in (0.017, 0.029, 0.041):
            s_.tube("Steel", [(r * math.cos(2 * math.pi * q / 24), r * math.sin(2 * math.pi * q / 24), -0.029) for q in range(24)], 0.0013, 5, closed=True)
        for k in range(2):
            with s_.at((0, 0, -0.029), roll=45 + k * 90):
                s_.box("Steel", (-0.044, -0.0014, -0.0014), (0.044, 0.0014, 0.0014), 0)
    s_.tube("DarkPlastic", [(0.205, -0.03, 0.055), (0.205, 0.1, 0.055), (0.12, 0.13, 0.045), (0.12, h / 2 - 0.008, 0.025)], 0.024, 14, bend=0.05)
    # A gauge on a standpipe, a valve with its coil, the wiring clipped down the back
    s_.tube("Steel", [(0.204, 0.052, 0.045), (0.2, 0.06, 0.02), (0.2, 0.085, -0.01), (0.2, 0.1, -0.04)], 0.006, 8, bend=0.012, tint=BRASS)
    s_.lathe("DarkPlastic", [(0.0, 0.016), (0.03, 0.016), (0.033, 0.01), (0.033, -0.008), (0.028, -0.008), (0.027, -0.002), (0.0, -0.002)], (0.2, 0.108, -0.05), "z", 24)
    s_.card("gauge", (0.2, 0.108, -0.0525), 0.052, 0.052, 0.0012, round_=24)
    s_.box("Steel", (-0.075, 0.07, 0.03), (-0.045, 0.1, 0.07), 0.003, 2, tint=BRASS)
    s_.cyl("DarkPlastic", (-0.06, 0.118, 0.05), 0.016, 0.034, seg=16, bevel=0.003)
    s_.tube("Steel", [(-0.135, 0.085, 0.05), (-0.046, 0.085, 0.05)], 0.0075, 10)
    for k, t in enumerate((RED, BLACK, YELLOW)):
        y = -0.115 + k * 0.007
        s_.tube("Plastic", [(-0.215, 0.13 - k * 0.01, zf - 0.018), (-0.215 + k * 0.007, y, zf - 0.018), (0.145, y, zf - 0.018)], 0.0026, 6, bend=0.02, tint=t)
    for x in (-0.14, -0.02, 0.09):
        s_.box("Steel", (x - 0.005, -0.121, zf - 0.0225), (x + 0.005, -0.094, zf - 0.012), 0.001)
    s_.card("inverter", (-0.205, -0.075, -0.0205 + 0.04), 0.045, 0.045, 0.001)
    s_.box("Steel", (-0.232, -0.102, 0.0195), (-0.178, -0.048, 0.06), 0.003, tint=PANEL)
    t = Prop("plant_scrubber_slot", 121)
    t.lathe("DarkSteel", [(0.068, 0.02), (0.08, 0.02), (0.085, 0.012), (0.085, -0.03), (0.0, -0.03), (0.0, -0.018), (0.068, -0.014), (0.068, 0.02)], seg=26)
    for q in range(3):
        with t.at((0, 0, 0), yaw=q * 120 + 30):
            t.box("Steel", (-0.01, -0.01, -0.094), (0.01, 0.028, -0.08), 0.003)
    for name, seed, own in (("plant_scrubber_spent", 122, 1), ("plant_scrubber_fresh", 123, 1)):
        u = Prop(name, seed)
        u.cyl("Own", (0, 0, 0), 0.059, 0.216, seg=26)
        for y in (-0.119, 0.119):
            u.cyl("DarkPlastic", (0, y, 0), 0.065, 0.024, seg=26, bevel=0.004)
        for q in range(16):
            an = 2 * math.pi * q / 16
            u.cyl("Steel", (0.0605 * math.cos(an), 0, 0.0605 * math.sin(an)), 0.0018, 0.216, seg=5)
        u.tube("DarkPlastic", [(-0.035, 0.128, 0), (-0.035, 0.158, 0), (0.035, 0.158, 0), (0.035, 0.128, 0)], 0.006, 8, bend=0.014)
        out.append(u)
    v_ = Prop("plant_scrubber_door", 124)
    v_.box("Enamel", (-w, -h / 2, -0.007), (0, h / 2, 0.0), 0.003, tint=PANEL)
    for lo, hi in (((-w, -h / 2), (-w + 0.012, h / 2)), ((-0.012, -h / 2), (0, h / 2)), ((-w, -h / 2), (0, -h / 2 + 0.012)), ((-w, h / 2 - 0.012), (0, h / 2))):
        v_.box("Enamel", (lo[0], lo[1], -0.003), (hi[0], hi[1], 0.007), 0.002, tint=PANEL)
    vents(v_, "Steel", -0.4, -0.12, -0.12, 0.022, 10, -0.007, PANEL)
    with v_.at((-w + 0.05, 0, -0.007)):
        v_.box("DarkSteel", (-0.014, -0.055, -0.006), (0.014, 0.055, 0.001), 0.005, 2)
        v_.handle("Steel", (0, -0.04, -0.005), (0, 0.04, -0.005), (0, 0, -0.018), 0.005)
    out += [s_, t, v_, lens("plant_fuel_lamp", 0.019, high=0.014)]
    return out

# A beacon
def beacon():
    high = 3.2
    a = Prop("beacon_mast", 130)
    # A lattice mast, three-legged, on a foot plate pegged down
    r0 = 0.05
    legs = [(r0 * math.cos(math.radians(90 + k * 120)), r0 * math.sin(math.radians(90 + k * 120))) for k in range(3)]
    for x, z in legs:
        a.tube("Steel", [(x, -high / 2, z), (x, high / 2, z)], 0.009, 8)
    n = 16
    for k in range(3):
        (x0, z0), (x1, z1) = legs[k], legs[(k + 1) % 3]
        pts = []
        for i in range(n + 1):
            y = -high / 2 + 0.04 + (high - 0.08) * i / n
            pts.append((x0, y, z0) if i % 2 == 0 else (x1, y, z1))
        a.tube("Steel", pts, 0.0045, 5)
    a.cyl("Steel", (0, -high / 2 + 0.01, 0), 0.16, 0.02, seg=6, bevel=0.003)
    for k in range(3):
        an = math.radians(30 + k * 120)
        a.cyl("DarkSteel", (0.12 * math.cos(an), -high / 2 + 0.03, 0.12 * math.sin(an)), 0.012, 0.04, seg=10, bevel=0.003)
    for y in (-0.4, high / 2 - 0.4):
        a.cyl("Steel", (0, y, 0), 0.068, 0.016, seg=18, bevel=0.002)
    a.cyl("DarkSteel", (0, high / 2 + 0.03, 0), 0.046, 0.1, seg=16, bevel=0.005)
    b = Prop("beacon_dish", 131)
    R, deep = 0.5, 0.13
    prof = [(R * k / 9, 0.03 - deep * (k / 9) ** 2) for k in range(10)]
    b.lathe("Plastic", [(0.0, 0.03)] + prof[1:] + [(R + 0.008, prof[-1][1] - 0.004), (R + 0.008, prof[-1][1] + 0.012)] + [(r, z + 0.012) for r, z in reversed(prof[1:])] + [(0.0, 0.042)], axis="z", seg=40, tint=(1.1, 1.1, 1.08))
    for k in range(8):
        with b.at((0, 0, 0), roll=k * 45):
            b.prism("Steel", [(0.066, 0.06), (0.066, 0.2), (0.03, 0.36), (0.044, 0.1)][::-1], "x", -0.006, 0.006, 0.001)
    b.cyl("DarkSteel", (0, 0, 0.065), 0.07, 0.05, "z", 20, bevel=0.005)
    b.box("DarkSteel", (-0.035, -0.12, 0.03), (0.035, 0.02, 0.1), 0.008, 2)
    for k in range(3):
        an = math.radians(90 + k * 120)
        b.tube("Steel", [(0.4 * math.cos(an), 0.4 * math.sin(an), -0.045), (0.03 * math.cos(an), 0.03 * math.sin(an), -0.46)], 0.006, 6)
    b.lathe("DarkPlastic", [(0.0, -0.53), (0.026, -0.53), (0.034, -0.51), (0.034, -0.46), (0.02, -0.44), (0.0, -0.44)], axis="z", seg=18)
    b.tube("DarkPlastic", [(0.4 * math.cos(math.radians(90)) + 0.01, 0.4, -0.04), (0.01, 0.03, -0.45)], 0.004, 6)
    # What holds the mast up while it leans: from its hinge down to the ground
    pr = Prop("beacon_prop", 138)
    down = 2.4 * math.cos(1.1)
    pr.box("DarkSteel", (-0.02, -0.03, -0.016), (0.02, 0.022, 0.016), 0.005, 2)
    pr.cyl("Steel", (0, 0, 0), 0.007, 0.05, "z", 10)
    pr.cyl("Steel", (0, -0.3, 0), 0.0125, 0.56, seg=12, bevel=0.002)
    pr.cyl("DarkSteel", (0, -(0.5 + down) / 2 - 0.01, 0), 0.0095, down - 0.5, seg=12)
    pr.cyl("DarkPlastic", (0, -0.57, 0), 0.017, 0.05, seg=14, bevel=0.004)
    pr.cyl("DarkPlastic", (0.02, -0.57, 0), 0.008, 0.02, "x", 10, bevel=0.002)
    pr.lathe("DarkPlastic", [(0.0, -down), (0.032, -down), (0.034, -down + 0.012), (0.014, -down + 0.035), (0.0, -down + 0.035)], seg=18)
    c = Prop("beacon_cell", 132)
    c.box("Plastic", (-0.15, -0.17, -0.12), (0.15, 0.13, 0.12), 0.018, 3, tint=(0.3, 0.36, 0.46))
    c.box("DarkPlastic", (-0.156, 0.06, -0.126), (0.156, 0.085, 0.126), 0.005, 2)
    c.tube("DarkPlastic", [(-0.09, 0.125, 0), (-0.09, 0.165, 0), (0.09, 0.165, 0), (0.09, 0.125, 0)], 0.011, 10, bend=0.025)
    for x, t in ((-0.06, RED), (0.06, BLACK)):
        c.cyl("Plastic", (x, 0.0, -0.126), 0.018, 0.024, "z", 16, bevel=0.003, tint=t)
        c.tube("DarkPlastic", [(x, 0.0, -0.135), (x, 0.0, -0.17), (x - 0.12, -0.12, -0.19), (-0.34, -0.15, -0.15)], 0.007, 8, bend=0.04)
    c.box("Paper", (-0.1, -0.12, -0.1215), (0.1, -0.05, -0.1195), 0, tint=(1.0, 0.85, 0.3))
    e = Prop("beacon_box", 133)
    e.box("Plastic", (-0.17, -0.15, -0.054), (0.17, 0.15, 0.06), 0.012, 3, tint=OLIVE)
    e.box("DarkSteel", (-0.155, -0.135, -0.06), (0.155, 0.135, -0.05), 0.004, 2)
    e.box("DarkPlastic", (-0.158, 0.018, -0.0625), (0.038, 0.122, -0.058), 0.003)
    e.box("Steel", (-0.05, -0.17, 0.05), (0.05, 0.17, 0.066), 0.004)
    screws(e, [(x, y, -0.0615) for x in (-0.146, 0.146) for y in (-0.126, 0.126)], r=0.0055, high=0.004)
    gland(e, (0.1, -0.15, 0.0), 0.011, 0.06, up=False)
    gland(e, (-0.05, 0.15, 0.02), 0.011, 0.05)
    # A hood over its face, a seal round it, a scale round each knob, a guard round its switch
    e.prism("Plastic", [(-0.05, 0.146), (-0.092, 0.143), (-0.096, 0.15), (-0.05, 0.163)], "x", -0.172, 0.172, 0.002, 2, tint=OLIVE)
    for s in (-1, 1):
        e.prism("Plastic", [(-0.05, 0.146), (-0.092, 0.146), (-0.05, 0.09)], "x", s * 0.169 - 0.003, s * 0.169 + 0.003, 0.001, tint=OLIVE)
        e.box("DarkPlastic", (s * 0.1555 - 0.0025, -0.137, -0.0615), (s * 0.1555 + 0.0025, 0.137, -0.052), 0.001)
        e.box("DarkPlastic", (-0.157, s * 0.1355 - 0.0025, -0.0615), (0.157, s * 0.1355 + 0.0025, -0.052), 0.001)
        for y in (-0.07, 0.06):
            e.box("DarkSteel", (s * 0.173 - 0.006, y - 0.022, -0.03), (s * 0.173 + 0.006, y + 0.022, 0.012), 0.003, 2)
            e.tube("Steel", [(s * 0.18, y - 0.014, -0.028), (s * 0.182, y - 0.014, -0.05), (s * 0.182, y + 0.014, -0.05), (s * 0.18, y + 0.014, -0.028)], 0.0022, 6, bend=0.006)
    for ky, steps in ((0.07, 24), (-0.06, 19)):
        for k in range(steps):
            an = 360 * k / steps if steps == 24 else -135 + 270 * k / (steps - 1)
            with e.at((0.1, ky, -0.0605), roll=an):
                e.box("Paper", (-0.0009, 0.0385, -0.0007), (0.0009, 0.0475 if k % 6 == 0 else 0.0435, 0.0004), 0)
    e.lathe("Steel", [(0.0275, 0.002), (0.0275, -0.02), (0.0305, -0.022), (0.0335, -0.018), (0.0335, 0.002), (0.0275, 0.002)], (-0.1, -0.08, -0.06), "z", 24, tint=YELLOW)
    e.box("Steel", (-0.045, -0.128, -0.0618), (0.055, -0.119, -0.0595), 0.0005)
    f = Prop("beacon_plate_back", 134)
    f.box("DarkSteel", (-0.14, -0.075, -0.004), (0.14, 0.075, 0.005), 0.003)
    for s in (-1, 1):
        f.box("DarkSteel", (s * 0.06 - 0.008, -0.12, 0.004), (s * 0.06 + 0.008, 0.06, 0.012), 0.002)
        f.box("Steel", (s * 0.136 - 0.006, -0.075, -0.0075), (s * 0.136 + 0.006, 0.075, -0.0035), 0.001)
    # About its own axis, its face the -y end
    g = Prop("beacon_knob", 135)
    g.lathe("DarkPlastic", [(0.0, -0.016), (0.022, -0.016), (0.026, -0.012), (0.028, 0.008), (0.033, 0.012), (0.033, 0.015), (0.0, 0.015)], seg=32, ripple=lambda a_, y: 1.0 + (0.035 * math.cos(a_ * 16) if y < 0.01 else 0.0))
    g.box("Paper", (-0.0016, -0.0168, -0.024), (0.0016, -0.0155, -0.006), 0)
    i = Prop("beacon_switch", 136)
    i.box("Steel", (-0.025, -0.025, -0.003), (0.025, 0.025, 0.006), 0.002)
    i.lathe("DarkSteel", [(0.0, -0.012), (0.009, -0.012), (0.012, -0.004), (0.0, -0.002)], axis="z", seg=14)
    j = Prop("beacon_lever", 137)
    j.lathe("Plastic", [(0.0, -0.052), (0.007, -0.05), (0.009, -0.042), (0.005, -0.02), (0.0045, 0.0), (0.0, 0.0)], axis="z", seg=14, tint=RED)
    return [a, b, pr, c, e, f, g, i, j, lens("beacon_lamp", 0.014)]

# The core drill
def drill():
    yellow = (1.0, 0.62, 0.16)
    a = Prop("drill_base", 140)
    a.box("DarkSteel", (-0.25, -0.02, -0.21), (0.25, -0.004, 0.21), 0.006, 2)
    a.lathe("Steel", [(0.056, 0.02), (0.07, 0.02), (0.076, 0.012), (0.078, -0.005), (0.056, -0.005), (0.056, 0.02)], seg=26)
    a.box("DarkSteel", (-0.06, -0.006, 0.06), (0.06, 0.05, 0.19), 0.008, 2)
    for x in (-0.22, 0.22):
        for z in (-0.18, 0.18):
            a.cyl("Steel", (x, 0.004, z), 0.014, 0.03, seg=6)
            a.cyl("Steel", (x, 0.024, z), 0.007, 0.03, seg=10)
    # Webs from its collar to its corners, its edges turned up, a knob on each foot's screw
    for sx in (-1, 1):
        for sz in (-1, 1):
            with a.at((0, 0, 0), yaw=math.degrees(math.atan2(-sz * 0.18, sx * 0.22))):
                a.prism("DarkSteel", [(0.074, -0.006), (0.258, -0.006), (0.258, 0.004), (0.12, 0.022), (0.074, 0.03)], "z", -0.005, 0.005, 0.002)
            a.lathe("DarkPlastic", [(0.0, 0.052), (0.02, 0.052), (0.0235, 0.047), (0.0235, 0.038), (0.012, 0.034), (0.0, 0.034)], (sx * 0.22, 0, sz * 0.18), seg=24, ripple=lambda a_, y: 1.0 + 0.05 * math.cos(a_ * 8))
            a.lathe("DarkSteel", [(0.0, -0.034), (0.02, -0.034), (0.022, -0.028), (0.009, -0.018), (0.0, -0.018)], (sx * 0.22, 0, sz * 0.18), seg=16)
    for s in (-1, 1):
        a.box("DarkSteel", (s * 0.247 - 0.003, -0.02, -0.15), (s * 0.247 + 0.003, 0.012, 0.15), 0.002)
    a.box("DarkSteel", (-0.16, -0.02, -0.21), (0.16, 0.012, -0.204), 0.002)
    for k in range(8):
        an = 2 * math.pi * (k + 0.5) / 8
        a.bolt("Steel", (0.0675 * math.cos(an), 0.022, 0.0675 * math.sin(an)), "y", 0.0052, 0.005)
    # The cores' rack on its left
    a.box("DarkPlastic", (-0.245, -0.004, -0.14), (-0.175, 0.04, 0.14), 0.005, 2)
    a.tube("Steel", [(-0.232, 0.03, -0.13), (-0.232, 0.17, -0.13), (-0.232, 0.17, 0.13), (-0.232, 0.03, 0.13)], 0.005, 8, bend=0.02)
    b = Prop("drill_leg", 141)
    b.cyl("Steel", (0, 0.08, 0), 0.016, 0.69, seg=14)
    b.cyl("DarkSteel", (0, -0.2, 0), 0.013, 0.4, seg=14)
    b.cyl("DarkPlastic", (0, -0.12, 0), 0.023, 0.05, seg=14, bevel=0.004)
    b.lathe("DarkPlastic", [(0.0, -0.425), (0.03, -0.425), (0.032, -0.41), (0.014, -0.385), (0.0, -0.385)], seg=16)
    c = Prop("drill_column", 142)
    hh = 0.55
    c.prism("Steel", [(-0.034, -0.034), (-0.012, -0.034), (-0.012, -0.026), (0.012, -0.026), (0.012, -0.034), (0.034, -0.034), (0.034, 0.034), (-0.034, 0.034)], "y", -hh, hh, 0.002)
    for k in range(44):  # The rack its carriage climbs
        y = -hh + 0.03 + k * 0.0235
        c.box("DarkSteel", (-0.011, y, -0.034), (0.011, y + 0.012, -0.024), 0)
    c.box("DarkPlastic", (-0.038, hh - 0.006, -0.038), (0.038, hh + 0.012, 0.038), 0.005, 2)
    for k in range(13):
        y = -hh + 0.1 + k * 0.07
        c.box("DarkPlastic", (0.0335, y, -0.03), (0.0346, y + 0.003, -0.006 if k % 3 == 0 else -0.016), 0)
    e = Prop("drill_mark", 143)
    e.box("Own", (-0.0385, -0.01, -0.0385), (0.0385, 0.01, 0.0385), 0.003, 2)
    f = Prop("drill_handle", 144)
    f.tube("DarkSteel", [(-0.13, -0.004, 0), (-0.13, 0.09, 0), (0.13, 0.09, 0), (0.13, -0.004, 0)], 0.011, 10, bend=0.035)
    f.cyl("DarkPlastic", (0, 0.09, 0), 0.0165, 0.17, "x", 16, bevel=0.004)
    f.box("DarkSteel", (-0.15, -0.012, -0.02), (0.15, 0.004, 0.02), 0.004)
    g = Prop("drill_carriage", 145)
    g.box("Plastic", (-0.105, -0.115, -0.098), (0.105, 0.12, 0.08), 0.018, 3, tint=yellow)
    g.box("DarkSteel", (-0.06, -0.1, 0.07), (0.06, 0.1, 0.165), 0.006, 2)
    g.box("DarkPlastic", (-0.088, 0.02, -0.1005), (0.088, 0.1, -0.094), 0.004, 2)
    g.cyl("DarkSteel", (0, -0.125, 0), 0.058, 0.03, seg=22, bevel=0.004)
    g.cyl("DarkSteel", (0.112, 0, 0), 0.028, 0.03, "x", 18, bevel=0.004)
    for x in (-0.09, 0.09):
        for y in (-0.1, 0.105):
            g.cyl("Steel", (x, y, -0.099), 0.0055, 0.004, "z", 6)
    for k in range(5):
        for s in (-1, 1):
            g.box("DarkPlastic", (s * 0.105 - 0.0015, -0.08 + k * 0.022, -0.05), (s * 0.105 + 0.0015, -0.07 + k * 0.022, 0.02 if s < 0 else -0.032), 0)
    i = Prop("drill_motor", 146)
    i.lathe("DarkSteel", [(0.0, -0.08), (0.078, -0.08), (0.08, -0.07), (0.074, -0.06), (0.074, 0.04), (0.08, 0.05), (0.08, 0.062), (0.06, 0.08), (0.0, 0.082)], seg=28, ripple=lambda a_, y: 1.0 + (0.035 * math.cos(a_ * 14) if -0.061 < y < 0.041 else 0.0))
    i.tube("DarkPlastic", [(0.0, 0.07, 0.05), (0.0, 0.11, 0.07), (0.0, 0.08, 0.13), (0.0, -0.16, 0.14)], 0.008, 8, bend=0.04)
    # Its terminal box, its fan's cowl and the bolts through it
    i.box("DarkSteel", (0.066, -0.045, -0.035), (0.106, 0.025, 0.035), 0.005, 2)
    i.box("DarkPlastic", (0.105, -0.041, -0.031), (0.11, 0.021, 0.031), 0.002, 2)
    for y in (-0.034, 0.014):
        for z in (-0.024, 0.024):
            i.cyl("Steel", (0.111, y, z), 0.0036, 0.003, "x", 6)
    i.cyl("DarkPlastic", (0.086, 0.032, 0.0), 0.0095, 0.016, seg=12, bevel=0.002)
    i.tube("DarkPlastic", [(0.086, 0.036, 0.0), (0.086, 0.066, 0.02), (0.05, 0.075, 0.07), (0.0, 0.05, 0.12)], 0.0055, 8, bend=0.025)
    for k in range(4):
        an = math.pi / 2 * k + math.pi / 4
        i.cyl("Steel", (0.0785 * math.cos(an), -0.01, 0.0785 * math.sin(an)), 0.0034, 0.15, seg=8)
        i.bolt("Steel", (0.0785 * math.cos(an), 0.069, 0.0785 * math.sin(an)), "y", 0.0062, 0.007)
    for k in range(12):
        with i.at((0, 0.0775, 0), yaw=k * 30):
            i.box("DarkPlastic", (-0.0025, -0.001, -0.052), (0.0025, 0.0026, -0.026), 0)
    i.box("DarkSteel", (-0.033, -0.026, -0.079), (0.033, 0.026, -0.072), 0.002)
    i.card("plate", (0, 0, -0.079), 0.058, 0.044, 0.001)
    j = Prop("drill_barrel", 147)
    j.lathe("Steel", [(0.0, 0.3), (0.03, 0.3), (0.03, 0.26), (0.04, 0.25), (0.04, -0.27), (0.043, -0.272), (0.043, -0.296), (0.036, -0.3), (0.034, -0.27), (0.0, -0.268)], seg=24)
    for k in range(8):  # Its cutting teeth
        an = 2 * math.pi * k / 8
        j.box("DarkSteel", (0.0385 * math.cos(an) - 0.005, -0.31, 0.0385 * math.sin(an) - 0.005), (0.0385 * math.cos(an) + 0.005, -0.28, 0.0385 * math.sin(an) + 0.005), 0.001, yaw=-math.degrees(an))

    def flute(k):
        pts = []
        for q in range(25):
            an = k * math.pi + q * 0.42
            pts.append((0.0405 * math.cos(an), -0.26 + q * 0.02, 0.0405 * math.sin(an)))
        return pts
    for k in range(2):
        j.tube("DarkSteel", flute(k), 0.0035, 5)
    k_ = Prop("drill_switch", 148)
    k_.box("Steel", (-0.025, -0.025, -0.003), (0.025, 0.025, 0.006), 0.002)
    k_.lathe("DarkSteel", [(0.0, -0.012), (0.009, -0.012), (0.012, -0.004), (0.0, -0.002)], axis="z", seg=14)
    m = Prop("drill_switch_lever", 149)
    m.lathe("Plastic", [(0.0, -0.052), (0.007, -0.05), (0.009, -0.042), (0.005, -0.02), (0.0045, 0.0), (0.0, 0.0)], axis="z", seg=14, tint=RED)
    n = Prop("drill_latch", 150)
    n.box("DarkSteel", (-0.035, -0.018, -0.004), (0.035, 0.018, 0.02), 0.004, 2)
    n.prism("Plastic", [(-0.004, -0.016), (-0.018, -0.012), (-0.022, 0.01), (-0.016, 0.018), (-0.004, 0.018)], "x", -0.028, 0.028, 0.004, 2, tint=RED)
    o = Prop("drill_feed", 151)
    o.cyl("DarkSteel", (0, 0, 0), 0.022, 0.03, "x", 18, bevel=0.004)
    o.cyl("Steel", (0, 0, -0.17), 0.0095, 0.33, "z", 12)
    o.lathe("DarkPlastic", [(0.0, -0.43), (0.014, -0.428), (0.0175, -0.415), (0.0155, -0.39), (0.017, -0.365), (0.015, -0.34), (0.0165, -0.326), (0.0, -0.32)], axis="z", seg=16)
    return [a, b, c, e, f, g, i, j, lens("drill_lamp", 0.013), k_, m, n, o]

def cold_case():
    w, h, d = 0.4, 0.26, 0.5
    shell = (1.15, 1.18, 1.2)
    top, wall = h / 2 - 0.014, 0.03
    p = Prop("cold_case", 160)
    # Its walls and floor, open at the top
    p.box("Plastic", (-w / 2, -h / 2 + 0.008, -d / 2), (w / 2, -h / 2 + 0.034, d / 2), 0.014, 3, tint=shell)
    for s in (-1, 1):
        p.box("Plastic", (s * (w / 2 - wall / 2) - wall / 2, -h / 2 + 0.012, -d / 2), (s * (w / 2 - wall / 2) + wall / 2, top, d / 2), 0.01, 3, tint=shell)
        p.box("Plastic", (-w / 2 + 0.004, -h / 2 + 0.012, s * (d / 2 - wall / 2) - wall / 2), (w / 2 - 0.004, top, s * (d / 2 - wall / 2) + wall / 2), 0.01, 3, tint=shell)
        # A seal round its rim
        p.box("DarkPlastic", (s * (w / 2 - 0.018) - 0.005, top - 0.004, -d / 2 + 0.014), (s * (w / 2 - 0.018) + 0.005, top + 0.003, d / 2 - 0.014), 0.002, 2)
        p.box("DarkPlastic", (-w / 2 + 0.014, top - 0.004, s * (d / 2 - 0.018) - 0.005), (w / 2 - 0.014, top + 0.003, s * (d / 2 - 0.018) + 0.005), 0.002, 2)
        # Ribs, corners, feet and a handle at each end
        for z in (-1, 1):
            p.box("DarkPlastic", (s * (w / 2 - 0.014) - 0.02, -h / 2 + 0.004, z * (d / 2 - 0.014) - 0.02), (s * (w / 2 - 0.014) + 0.02, top - 0.012, z * (d / 2 - 0.014) + 0.02), 0.012, 3)
            p.box("DarkPlastic", (s * 0.15 - 0.03, -h / 2, z * 0.19 - 0.03), (s * 0.15 + 0.03, -h / 2 + 0.014, z * 0.19 + 0.03), 0.004)
            p.box("Plastic", (s * 0.09 - 0.012, -h / 2 + 0.03, z * d / 2 - 0.006), (s * 0.09 + 0.012, top - 0.03, z * d / 2 + 0.006), 0.004, 2, tint=shell)
        p.box("DarkPlastic", (-0.06, 0.0, s * d / 2 - 0.006), (0.06, 0.05, s * d / 2 + 0.006), 0.005, 2)
        p.handle("DarkPlastic", (-0.05, 0.025, s * d / 2), (0.05, 0.025, s * d / 2), (0, 0, s * 0.03), 0.008)
        # Its catches, let go
        p.box("Steel", (-w / 2 - 0.005, 0.052, s * 0.17 - 0.02), (-w / 2 + 0.004, 0.104, s * 0.17 + 0.02), 0.003, 2)
        p.box("DarkSteel", (-w / 2 - 0.013, 0.03, s * 0.17 - 0.014), (-w / 2 - 0.004, 0.074, s * 0.17 + 0.014), 0.003, 2)
        p.cyl("Steel", (-w / 2 - 0.007, 0.078, s * 0.17), 0.004, 0.044, "z", 10)
        p.box("DarkPlastic", (w / 2 - 0.004, top - 0.03, s * 0.15 - 0.04), (w / 2 + 0.008, top - 0.004, s * 0.15 + 0.04), 0.003, 2)
    # Foam with a groove for each core, and a block at each end of them
    lies, r, lo = -0.045, 0.0345, -h / 2 + 0.03
    x0, x1 = -w / 2 + wall - 0.002, w / 2 - wall + 0.002
    outline = [(x0, lo), (x0, lies)]
    for k in range(3):
        cx = (k - 1) * 0.11
        outline += [(cx - r * math.cos(math.pi * q / 12), lies - r * math.sin(math.pi * q / 12)) for q in range(13)]
    outline += [(x1, lies), (x1, lo)]
    p.prism("DarkPlastic", outline, "z", -0.17, 0.17, 0)
    for s in (-1, 1):
        a, b = sorted((s * 0.169, s * (d / 2 - wall + 0.002)))
        p.box("DarkPlastic", (x0, lo, a), (x1, -0.012, b), 0.004, 2)
    p.box("DarkPlastic", (-w / 2 - 0.003, 0.02, -0.12), (-w / 2 + 0.004, 0.08, 0.12), 0.003, 2)
    p.box("DarkPlastic", (-w / 2 - 0.003, -0.054, -0.06), (-w / 2 + 0.004, -0.001, 0.06), 0.003, 2)
    p.card("scr_temp", (-w / 2 - 0.003, -0.0275, 0.0), 0.096, 0.042, 0.0008, yaw=90)
    p.card("tag_sample", (-w / 2 - 0.0002, -0.083, 0.0), 0.05, 0.036, 0.0008, yaw=90)
    # Hinged at its back, so about there
    q = Prop("cold_case_lid", 161)
    q.box("Plastic", (-w - 0.008, 0.004, -d / 2 - 0.004), (0.0, 0.034, d / 2 + 0.004), 0.012, 3, tint=BLUE)
    q.box("Plastic", (-w + 0.046, 0.03, -d / 2 + 0.05), (-0.054, 0.039, d / 2 - 0.05), 0.006, 2, tint=BLUE)
    q.box("Plastic", (-w + 0.032, -0.01, -d / 2 + 0.034), (-0.04, 0.008, d / 2 - 0.034), 0.006, 2, tint=shell)
    for k in range(3):
        x = -0.204 + (k - 1) * 0.11
        q.box("DarkPlastic", (x - 0.02, -0.02, -0.12), (x + 0.02, -0.008, 0.12), 0.005, 2)
    for s in (-1, 1):
        q.cyl("DarkPlastic", (0.0, 0.002, s * 0.15), 0.008, 0.08, "z", 12, bevel=0.002)
        q.box("Steel", (-w - 0.012, 0.006, s * 0.17 - 0.016), (-w - 0.002, 0.03, s * 0.17 + 0.016), 0.002)
        q.box("Plastic", (-w + 0.02, 0.031, s * 0.21 - 0.006), (-0.03, 0.038, s * 0.21 + 0.006), 0.003, tint=BLUE)
    r = Prop("cold_case_lamp", 162)
    r.lathe("Own", [(0.0, -0.007), (0.006, -0.006), (0.0105, -0.002), (0.011, 0.004), (0.0, 0.004)], axis="x", seg=16)
    r.lathe("Steel", [(0.0105, -0.002), (0.0125, -0.004), (0.0145, 0.0), (0.0145, 0.005), (0.0105, 0.005)], axis="x", seg=18)
    return [p, q, r]

if __name__ == "__main__":
    export([board, terminal, station, keypad, note_lamp, fusebox, cabinet, transmitter, survey, crate, rack, plant, beacon, drill, cold_case], "mission")
