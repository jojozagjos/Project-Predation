"""What is fixed up about an outpost: its lamps, its hoists, a glass to look out through (Game/World/OutpostKit.cpp)"""

import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import bmesh  # noqa: E402
from mathutils import Vector  # noqa: E402

from proplib import Prop, export  # noqa: E402

YELLOW = (1.5, 1.05, 0.25)
DARK = (0.3, 0.31, 0.33)

def loft(p, kind, sections, sides=5, tint=(1.0, 1.0, 1.0)):
    """Through rounded oblongs, each (z, half its width, bottom, top, its corners' radius)."""
    bm = bmesh.new()
    rings = []
    for z, half, low, high, round_ in sections:
        r = min(round_, half * 0.999, (high - low) * 0.4995)
        ring = []
        for cx, cy, turn in ((half - r, high - r, 0), (-half + r, high - r, 90), (-half + r, low + r, 180), (half - r, low + r, 270)):
            for k in range(sides + 1):
                a = math.radians(turn + 90.0 * k / sides)
                ring.append(bm.verts.new((cx + r * math.cos(a), cy + r * math.sin(a), z)))
        rings.append(ring)
    n = len(rings[0])
    for a, b in zip(rings, rings[1:]):
        for k in range(n):
            bm.faces.new((a[k], a[(k + 1) % n], b[(k + 1) % n], b[k]))
    bm.faces.new(rings[0])
    bm.faces.new(list(reversed(rings[-1])))
    p.add(kind, bm, tint)

def tapered(p, kind, stations, seg=12, tint=(1.0, 1.0, 1.0)):
    """A bar bent in the x y plane, (x, y, its radius) from end to end."""
    bm = bmesh.new()
    rings = []
    n = len(stations)
    for i, (x, y, r) in enumerate(stations):
        a, b = stations[max(i - 1, 0)], stations[min(i + 1, n - 1)]
        along = Vector((b[0] - a[0], b[1] - a[1], 0)).normalized()
        side = Vector((-along.y, along.x, 0))
        rings.append([bm.verts.new(Vector((x, y, 0)) + side * (r * math.cos(2 * math.pi * k / seg)) + Vector((0, 0, r * math.sin(2 * math.pi * k / seg)))) for k in range(seg)])
    for a, b in zip(rings, rings[1:]):
        for k in range(seg):
            bm.faces.new((a[k], a[(k + 1) % seg], b[(k + 1) % seg], b[k]))
    bm.faces.new(rings[0])
    bm.faces.new(list(reversed(rings[-1])))
    p.add(kind, bm, tint, 50.0)

def lamp_street():
    """On the end of an arm along +z, its light from underneath: z 0.24 to 0.64 at y -0.064."""
    p = Prop("lamp_street", 301)
    p.cyl("DarkSteel", (0, 0, 0.0), 0.058, 0.22, "z", 20, bevel=0.008)
    for s in (-1, 1):
        p.bolt("Steel", (s * 0.03, 0.06, 0.04), "y", 0.011, 0.014)
    loft(p, "Enamel", [(0.04, 0.062, -0.05, 0.05, 0.05), (0.13, 0.11, -0.052, 0.052, 0.045), (0.24, 0.15, -0.052, 0.05, 0.035), (0.6, 0.155, -0.052, 0.036, 0.03), (0.7, 0.14, -0.05, 0.022, 0.03), (0.74, 0.11, -0.042, 0.004, 0.02)], tint=DARK)
    for k in range(7):
        x = (k - 3) * 0.034
        p.prism("DarkSteel", [(0.2, 0.03), (0.24, 0.07), (0.52, 0.062), (0.58, 0.03)], "x", x - 0.004, x + 0.004, 0.0)
    # The frame round its glass
    for lo, hi in (((-0.128, 0.212), (0.128, 0.24)), ((-0.128, 0.64), (0.128, 0.668)), ((-0.128, 0.24), (-0.1, 0.64)), ((0.1, 0.24), (0.128, 0.64))):
        p.box("DarkPlastic", (lo[0], -0.07, lo[1]), (hi[0], -0.045, hi[1]), 0.003)
    p.box("DarkPlastic", (-0.101, -0.058, 0.239), (0.101, -0.048, 0.641), 0)
    # What tells it the sun has gone down
    p.cyl("DarkPlastic", (0, 0.055, 0.63), 0.032, 0.05, "y", 16, bevel=0.008)
    return [p]

def lamp_flood():
    """Lighting along +z, about the pins it tips on. Its glass is at z 0.056."""
    p = Prop("lamp_flood", 302)
    loft(p, "DarkSteel", [(-0.075, 0.19, -0.13, 0.13, 0.03), (-0.05, 0.25, -0.185, 0.185, 0.03), (0.035, 0.27, -0.2, 0.2, 0.025), (0.05, 0.27, -0.2, 0.2, 0.025)])
    for k in range(11):
        x = (k - 5) * 0.036
        p.prism("DarkSteel", [(-0.07, -0.15), (-0.13, -0.11), (-0.13, 0.11), (-0.07, 0.15)], "x", x - 0.0045, x + 0.0045, 0.0)
    p.box("DarkPlastic", (-0.07, -0.06, -0.19), (0.07, 0.06, -0.125), 0.01, 2)
    for lo, hi in (((-0.262, -0.192), (0.262, -0.152)), ((-0.262, 0.152), (0.262, 0.192)), ((-0.262, -0.152), (-0.222, 0.152)), ((0.222, -0.152), (0.262, 0.152))):
        p.box("Enamel", (lo[0], lo[1], 0.045), (hi[0], hi[1], 0.066), 0.004, tint=DARK)
    # A brow over it
    p.prism("Enamel", [(0.05, 0.19), (0.05, 0.2), (0.2, 0.165), (0.2, 0.158)], "x", -0.26, 0.26, 0.002, tint=DARK)
    for s in (-1, 1):
        p.cyl("Steel", (s * 0.29, 0, 0), 0.034, 0.05, "x", 16, bevel=0.005)
    # What it hangs in, which does not tip with it: up to y 0.36
    y = Prop("lamp_yoke", 303)
    for s in (-1, 1):
        y.box("DarkSteel", (s * 0.3 - 0.006, -0.05, -0.03), (s * 0.3 + 0.006, 0.36, 0.03), 0.002)
        y.cyl("Steel", (s * 0.316, 0, 0), 0.024, 0.022, "x", 6)
    y.box("DarkSteel", (-0.306, 0.348, -0.03), (0.306, 0.36, 0.03), 0.002)
    y.cyl("Steel", (0, 0.34, 0), 0.022, 0.02, "y", 6)
    return [p, y]

def lamp_bay():
    """A bell over a hall's floor, hung by the eye at y 0.33. Its glass is at y -0.006, 0.4 across."""
    p = Prop("lamp_bay", 304)
    p.lathe("Enamel", [(0.0, 0.0), (0.2, 0.0), (0.234, -0.042), (0.24, -0.047), (0.246, -0.042), (0.244, -0.032), (0.215, 0.03), (0.16, 0.095), (0.1, 0.12), (0.0, 0.12)], seg=48, tint=DARK)
    p.cyl("DarkSteel", (0, 0.18, 0), 0.07, 0.15, seg=24)
    for k in range(18):
        a = 2 * math.pi * k / 18
        with p.at((0, 0, 0), yaw=math.degrees(a)):
            p.box("DarkSteel", (0.065, 0.125, -0.003), (0.105, 0.24, 0.003), 0)
    p.cyl("DarkPlastic", (0, 0.265, 0), 0.055, 0.03, seg=20, bevel=0.006)
    p.tube("Steel", [(0.0, 0.275, 0.0), (0.026, 0.3, 0.0), (0.0, 0.33, 0.0), (-0.026, 0.3, 0.0), (0.0, 0.275, 0.0)], 0.006, 8, bend=0.012)
    return [p]

def lamp_panel():
    """A long one for a low ceiling: its glass underneath at y 0.004, 0.94 by 0.17."""
    p = Prop("lamp_panel", 305)
    p.prism("Enamel", [(-0.105, 0.0), (-0.115, 0.012), (-0.07, 0.07), (0.07, 0.07), (0.115, 0.012), (0.105, 0.0)], "x", -0.48, 0.48, 0.004)
    for s in (-1, 1):
        p.prism("DarkPlastic", [(-0.11, -0.012), (-0.122, 0.01), (-0.074, 0.076), (0.074, 0.076), (0.122, 0.01), (0.11, -0.012)], "x", s * 0.495 - 0.017, s * 0.495 + 0.017, 0.004)
        p.box("DarkPlastic", (-0.48, -0.01, s * 0.097 - 0.01), (0.48, 0.004, s * 0.097 + 0.01), 0.002)
        p.cyl("Steel", (s * 0.3, 0.078, 0), 0.014, 0.016, "y", 10)
    return [p]

def viewer():
    """A pair of glasses on a post, looked through from -z."""
    p = Prop("viewer", 306)
    p.lathe("Enamel", [(0.0, 0.0), (0.19, 0.0), (0.19, 0.022), (0.17, 0.032), (0.1, 0.05), (0.072, 0.11), (0.062, 0.2), (0.055, 1.08), (0.08, 1.12), (0.08, 1.15), (0.0, 1.15)], seg=28, tint=DARK)
    for k in range(6):
        a = 2 * math.pi * k / 6
        p.bolt("Steel", (0.15 * math.cos(a), 0.042, 0.15 * math.sin(a)), "y", 0.013, 0.018)
    p.cyl("DarkSteel", (0, 1.165, 0), 0.07, 0.03, seg=24, bevel=0.004)
    # The fork it tips in
    p.box("DarkSteel", (-0.17, 1.18, -0.045), (0.17, 1.2, 0.045), 0.004)
    for s in (-1, 1):
        p.prism("DarkSteel", [(-0.045, 1.18), (-0.045, 1.3), (-0.02, 1.4), (0.02, 1.4), (0.045, 1.3), (0.045, 1.18)], "x", s * 0.164 - 0.006, s * 0.164 + 0.006, 0.002)
        p.lathe("DarkPlastic", [(0.0, -0.022), (0.034, -0.022), (0.04, -0.012), (0.04, 0.012), (0.034, 0.022), (0.0, 0.022)], (s * 0.192, 1.37, 0), "x", 14, ripple=lambda a, y: 1.0 + 0.05 * math.cos(7 * a))
        p.cyl("DarkSteel", (s * 0.15, 1.37, 0), 0.022, 0.04, "x", 14)
    # Its body, a barrel to each eye
    with p.at((0, 1.37, 0), pitch=3.0):
        loft(p, "Enamel", [(-0.2, 0.1, -0.055, 0.06, 0.03), (-0.17, 0.125, -0.075, 0.085, 0.035), (0.1, 0.145, -0.085, 0.09, 0.035), (0.17, 0.145, -0.08, 0.085, 0.035)], tint=(0.45, 0.55, 0.62))
        for s in (-1, 1):
            p.lathe("DarkSteel", [(0.052, 0.3), (0.066, 0.3), (0.068, 0.29), (0.062, 0.16), (0.0, 0.16), (0.0, 0.262), (0.052, 0.262), (0.052, 0.3)], (s * 0.074, 0.005, 0), "z", 24)
            p.cyl("Glass", (s * 0.074, 0.005, 0.27), 0.0515, 0.006, "z", 24)
            p.lathe("DarkPlastic", [(0.0, -0.19), (0.026, -0.19), (0.027, -0.24), (0.036, -0.262), (0.033, -0.272), (0.02, -0.262), (0.0, -0.262)], (s * 0.034, 0.012, 0), "z", 18)
            p.tube("DarkSteel", [(s * 0.12, -0.03, -0.1), (s * 0.17, -0.05, -0.16), (s * 0.17, -0.06, -0.3)], 0.01, 8, bend=0.03)
            p.cyl("DarkPlastic", (s * 0.17, -0.0595, -0.255), 0.019, 0.11, "z", 14, bevel=0.005)
        # A brow against the rain
        p.prism("Enamel", [(-0.21, 0.082), (-0.21, 0.09), (0.32, 0.112), (0.32, 0.104)], "x", -0.155, 0.155, 0.002, tint=(0.45, 0.55, 0.62))
        p.cyl("DarkSteel", (0, 0.1, -0.03), 0.016, 0.04, "x", 12)
    return [p]

def hoist():
    """What runs along a crane's two girders, its foot on top of them: x along them, its two ropes down at x -0.1 and 0.1."""
    t = Prop("hoist_trolley", 307)
    for s in (-1, 1):
        t.box("Enamel", (-0.5, 0.08, s * 0.29 - 0.035), (0.5, 0.2, s * 0.29 + 0.035), 0.008, tint=YELLOW)
        for x in (-0.34, 0.34):
            t.lathe("DarkSteel", [(0.0, -0.05), (0.1, -0.05), (0.1, -0.035), (0.08, -0.03), (0.08, 0.05), (0.0, 0.05)], (x, 0.08, s * 0.225), "z", 24)
            t.cyl("Steel", (x, 0.08, s * 0.33), 0.03, 0.03, "z", 12, bevel=0.004)
        t.box("DarkSteel", (s * 0.44 - 0.03, 0.1, -0.26), (s * 0.44 + 0.03, 0.18, 0.26), 0.006)
        t.box("DarkSteel", (s * 0.27 - 0.012, 0.1, -0.2), (s * 0.27 + 0.012, 0.46, 0.2), 0.006)
    # The drum with its rope wound on it, the motor that turns it, and its gears
    t.cyl("DarkSteel", (0, 0.32, 0), 0.115, 0.516, "x", 28)
    for k in range(21):
        t.lathe("Steel", [(0.114, -0.009), (0.124, -0.004), (0.124, 0.004), (0.114, 0.009)], (-0.23 + 0.023 * k, 0.32, 0), "x", 24)
    t.cyl("Paint", (0.44, 0.33, 0), 0.115, 0.34, "x", 24, bevel=0.012, tint=(0.3, 0.42, 0.6))
    for k in range(12):
        a = 2 * math.pi * k / 12
        with t.at((0.45, 0.33, 0), pitch=math.degrees(a)):
            t.box("Paint", (-0.12, 0.11, -0.004), (0.12, 0.132, 0.004), 0, tint=(0.3, 0.42, 0.6))
    t.cyl("DarkPlastic", (0.625, 0.33, 0), 0.105, 0.04, "x", 20, bevel=0.008)
    t.box("DarkPlastic", (0.38, 0.43, -0.06), (0.52, 0.5, 0.06), 0.008)
    t.box("Enamel", (-0.46, 0.18, -0.16), (-0.285, 0.47, 0.16), 0.03, 3, tint=(0.6, 0.62, 0.64))
    t.box("Enamel", (-0.44, 0.2, 0.17), (-0.2, 0.48, 0.255), 0.008, tint=(0.8, 0.82, 0.84))
    t.cyl("DarkPlastic", (-0.32, 0.41, 0.258), 0.016, 0.012, "z", 12)
    # What hangs under it, from where its ropes come round its wheel down to its hook
    b = Prop("hoist_block", 308)
    outline = [(0.05, 0.1), (0.125, 0.03), (0.13, -0.05), (0.06, -0.19), (-0.06, -0.19), (-0.13, -0.05), (-0.125, 0.03), (-0.05, 0.1)]
    for s in (-1, 1):
        b.prism("Enamel", outline, "z", s * 0.046 - 0.008, s * 0.046 + 0.008, 0.004, tint=YELLOW)
        b.cyl("Steel", (0, 0, s * 0.062), 0.034, 0.018, "z", 6)
        b.box("DarkSteel", (-0.055, -0.185, s * 0.03 - 0.009), (0.055, -0.12, s * 0.03 + 0.009), 0.002)
    b.lathe("DarkSteel", [(0.0, -0.03), (0.112, -0.03), (0.112, -0.022), (0.094, 0.0), (0.112, 0.022), (0.112, 0.03), (0.0, 0.03)], (0, 0, 0), "z", 32)
    b.cyl("Steel", (0, 0, 0), 0.024, 0.116, "z", 14)
    b.cyl("DarkSteel", (0, -0.2, 0), 0.05, 0.06, "y", 20, bevel=0.008)
    b.cyl("Steel", (0, -0.24, 0), 0.036, 0.03, "y", 6)
    cx, cy, r = 0.0, -0.44, 0.088
    line = [(0.0, -0.24, 0.022), (0.0, -0.3, 0.022), (-0.018, -0.335, 0.023)]
    for k in range(17):
        a = math.radians(128 + 272 * k / 16)
        thick = 0.024 + 0.008 * math.sin(math.pi * min(k / 13.0, 1.0)) - 0.014 * max(0.0, (k - 10) / 6.0)
        line.append((cx + r * math.cos(a), cy + r * math.sin(a), thick))
    line.append((0.081, -0.366, 0.007))
    tapered(b, "DarkSteel", line, 14)
    b.box("Steel", (-0.012, -0.385, -0.01), (0.07, -0.377, 0.01), 0.001, roll=8)
    return [t, b]

export([lamp_street, lamp_flood, lamp_bay, lamp_panel, viewer, hoist], "fixtures")
