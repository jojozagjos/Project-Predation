"""Doors, their frames, the lockers and the ammunition crates (Game/World/WorldObjects.cpp)"""

import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from proplib import Prop, export  # noqa: E402

W, H = 1.2, 2.19
YELLOW = (0.95, 0.62, 0.06)
BLACK = (0.05, 0.05, 0.05)

def clip(poly, axis, limit, keep_below):
    out = []
    for i, a in enumerate(poly):
        b = poly[(i + 1) % len(poly)]
        ina = a[axis] <= limit if keep_below else a[axis] >= limit
        inb = b[axis] <= limit if keep_below else b[axis] >= limit
        if ina:
            out.append(a)
        if ina != inb:
            t = (limit - a[axis]) / (b[axis] - a[axis])
            out.append((a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t))
    return out

def hazard(p, x0, x1, y0, y1, z, s, step=0.075):
    """Painted stripes leaning across a band of a face."""
    p.box("Enamel", (x0 - 0.001, y0 - 0.001, s * z), (x1 + 0.001, y1 + 0.001, s * (z + 0.001)), 0, tint=YELLOW)
    high = y1 - y0
    x = x0 - high
    k = 0
    while x < x1:
        if k % 2 == 0:
            poly = clip(clip([(x, y0), (x + step, y0), (x + step + high, y1), (x + high, y1)], 0, x0, False), 0, x1, True)
            if len(poly) >= 3:
                p.prism("Enamel", poly, "z", s * (z + 0.0005), s * (z + 0.0035), 0, tint=BLACK)
        x += step
        k += 1

def leaf(p, kind, w, h, t, tint, hole=None, bevel=0.004):
    """The door itself, in one piece or round an opening (x0, x1, y0, y1)."""
    if hole is None:
        p.box(kind, (-w / 2, 0.004, -t / 2), (w / 2, h, t / 2), bevel, 2, tint=tint)
        return
    x0, x1, y0, y1 = hole
    p.box(kind, (-w / 2, 0.004, -t / 2), (x0, h, t / 2), 0, tint=tint)
    p.box(kind, (x1, 0.004, -t / 2), (w / 2, h, t / 2), 0, tint=tint)
    p.box(kind, (x0, 0.004, -t / 2), (x1, y0, t / 2), 0, tint=tint)
    p.box(kind, (x0, y1, -t / 2), (x1, h, t / 2), 0, tint=tint)

def window(p, hole, t, frame="Steel", wide=0.022, tint=(1, 1, 1)):
    """Glass in an opening, its bead round it both sides."""
    x0, x1, y0, y1 = hole
    p.box("Glass", (x0 + 0.002, y0 + 0.002, -0.003), (x1 - 0.002, y1 - 0.002, 0.003), 0)
    for s in (-1, 1):
        a, b = s * 0.006, s * (t / 2 + 0.006)
        p.box(frame, (x0 - wide, y0 - wide, a), (x0 + 0.004, y1 + wide, b), 0.003, tint=tint)
        p.box(frame, (x1 - 0.004, y0 - wide, a), (x1 + wide, y1 + wide, b), 0.003, tint=tint)
        p.box(frame, (x0 + 0.004, y0 - wide, a), (x1 - 0.004, y0 + 0.004, b), 0.003, tint=tint)
        p.box(frame, (x0 + 0.004, y1 - 0.004, a), (x1 - 0.004, y1 + wide, b), 0.003, tint=tint)

def lever(p, x, y, t, s):
    """A lever handle on its plate, the keyhole under it."""
    z = t / 2
    p.box("Steel", (x - 0.024, y - 0.15, s * z), (x + 0.024, y + 0.06, s * (z + 0.007)), 0.003, 2)
    p.cyl("Steel", (x, y, s * (z + 0.022)), 0.011, 0.034, "z", 14, 0.002)
    p.tube("Steel", [(x, y, s * (z + 0.038)), (x - 0.035, y, s * (z + 0.046)), (x - 0.13, y, s * (z + 0.044))], 0.0095, 12, bend=0.016)
    p.cyl("Steel", (x - 0.13, y, s * (z + 0.044)), 0.0095, 0.004, "x", 12, 0.002)
    p.cyl("DarkSteel", (x, y - 0.1, s * (z + 0.009)), 0.0115, 0.006, "z", 14, 0.001)
    p.box("DarkPlastic", (x - 0.0015, y - 0.106, s * (z + 0.012)), (x + 0.0015, y - 0.094, s * (z + 0.0125)), 0)
    for dy in (-0.138, 0.048):
        p.bolt("DarkSteel", (x, y + dy, s * (z + 0.008)), "z", 0.0045, 0.003)

def edges(p, w, h, t):
    """Its latch and lock on its edge, its hinges' leaves on the other."""
    p.box("Steel", (w / 2 - 0.001, 0.92, -0.012), (w / 2 + 0.0015, 1.12, 0.012), 0)
    p.box("Steel", (w / 2, 1.035, -0.007), (w / 2 + 0.008, 1.06, 0.007), 0.002)
    for y in (0.22, h / 2, h - 0.22):
        p.box("Steel", (-w / 2 - 0.0015, y - 0.05, -0.016), (-w / 2 + 0.001, y + 0.05, 0.016), 0)

def door_room():
    p = Prop("door_room", 1)
    t = 0.052
    paint = (0.74, 0.73, 0.68)
    hole = (0.14, 0.36, 1.02, 1.86)
    leaf(p, "Enamel", W, H, t, paint, hole)
    window(p, hole, t, "Enamel", 0.024, (0.3, 0.31, 0.32))
    edges(p, W, H, t)
    for s in (-1, 1):
        p.box("Steel", (-W / 2 + 0.02, 0.018, s * t / 2), (W / 2 - 0.02, 0.2, s * (t / 2 + 0.0018)), 0.0008)
        for x in (-0.55, -0.18, 0.18, 0.55):
            for y in (0.034, 0.184):
                p.bolt("DarkSteel", (x, y, s * (t / 2 + 0.0025)), "z", 0.005, 0.0025)
        lever(p, W / 2 - 0.075, 1.02, t, s)
    return [p]

def door_security():
    p = Prop("door_security", 2)
    t = 0.07
    paint = (0.36, 0.41, 0.46)
    hole = (-0.1, 0.1, 1.5, 1.66)
    leaf(p, "Enamel", W, H, t, paint, hole)
    window(p, hole, t, "DarkSteel", 0.03)
    edges(p, W, H, t)
    for s in (-1, 1):
        z = t / 2
        # Plates over and under, riveted on round their edges
        for y0, y1 in ((0.1, 0.86), (1.78, 2.1)):
            p.box("Enamel", (-0.5, y0, s * z), (0.5, y1, s * (z + 0.005)), 0.003, tint=(0.31, 0.355, 0.4))
            n = 7
            for k in range(n):
                x = -0.475 + 0.95 * k / (n - 1)
                for y in (y0 + 0.025, y1 - 0.025):
                    p.cyl("DarkSteel", (x, y, s * (z + 0.006)), 0.008, 0.005, "z", 10, 0.002)
            for k in range(1, 4):
                y = y0 + 0.025 + (y1 - y0 - 0.05) * k / 4
                if y1 - y0 > 0.5:
                    for x in (-0.475, 0.475):
                        p.cyl("DarkSteel", (x, y, s * (z + 0.006)), 0.008, 0.005, "z", 10, 0.002)
        # The wire in its glass
        for k in range(6):
            x = -0.08 + k * 0.032
            p.box("DarkSteel", (x - 0.0008, 1.5, s * 0.0034), (x + 0.0008, 1.66, s * 0.0042), 0)
        for k in range(4):
            y = 1.52 + k * 0.04
            p.box("DarkSteel", (-0.1, y - 0.0008, s * 0.0034), (0.1, y + 0.0008, s * 0.0042), 0)
        x = W / 2 - 0.085
        p.box("DarkPlastic", (x - 0.042, 1.2, s * z), (x + 0.042, 1.36, s * (z + 0.022)), 0.008, 3)
        p.box("Plastic", (x - 0.028, 1.222, s * (z + 0.0215)), (x + 0.028, 1.228, s * (z + 0.0235)), 0, tint=(0.35, 0.36, 0.38))
        p.cyl("Screen", (x, 1.335, s * (z + 0.0225)), 0.005, 0.003, "z", 10, tint=(0.4, 1.6, 0.6))
        p.tube("Steel", [(x, 0.8, s * z), (x, 0.8, s * (z + 0.055)), (x, 1.12, s * (z + 0.055)), (x, 1.12, s * z)], 0.012, 12, bend=0.03)
        for y in (0.8, 1.12):
            p.cyl("Steel", (x, y, s * (z + 0.003)), 0.026, 0.006, "z", 16, 0.002)
        p.cyl("DarkSteel", (x, 0.7, s * (z + 0.004)), 0.016, 0.008, "z", 16, 0.002)
    return [p]

def door_heavy():
    p = Prop("door_heavy", 3)
    t = 0.1
    paint = (0.4, 0.43, 0.4)
    leaf(p, "Enamel", W, H, t * 0.6, paint, bevel=0.006)
    for s in (-1, 1):
        a, b = s * t * 0.3, s * t * 0.5
        rim = (0.34, 0.37, 0.345)
        for lo, hi in (((-W / 2, 0.004), (-W / 2 + 0.08, H)), ((W / 2 - 0.08, 0.004), (W / 2, H)), ((-W / 2 + 0.08, 0.004), (W / 2 - 0.08, 0.09)),
                       ((-W / 2 + 0.08, H - 0.08), (W / 2 - 0.08, H)), ((-W / 2 + 0.08, 0.72), (W / 2 - 0.08, 0.79)), ((-W / 2 + 0.08, 1.46), (W / 2 - 0.08, 1.53))):
            p.box("Enamel", (*lo, a), (*hi, b), 0.005, tint=rim)
        for x in (-0.17, 0.17):
            for y0, y1 in ((0.79, 1.46), (1.53, H - 0.08)):
                p.box("Enamel", (x - 0.02, y0, a), (x + 0.02, y1, s * t * 0.44), 0.004, tint=rim)
        for k in range(9):
            y = 0.14 + k * (H - 0.28) / 8
            for x in (-W / 2 + 0.04, W / 2 - 0.04):
                if abs(y - 1.05) > 0.18 or x < 0:
                    p.bolt("DarkSteel", (x, y, s * (t / 2 + 0.004)), "z", 0.011, 0.009)
        hazard(p, -W / 2 + 0.085, W / 2 - 0.085, 0.1, 0.3, t * 0.3 + 0.0002, s, 0.09)
        # A long handle that turns its bolts, on its boss
        x, z = W / 2 - 0.12, t / 2
        p.cyl("DarkSteel", (x, 1.08, s * (z + 0.012)), 0.05, 0.03, "z", 24, 0.005)
        p.cyl("Steel", (x, 1.08, s * (z + 0.036)), 0.022, 0.026, "z", 18, 0.004)
        p.tube("Steel", [(x, 1.08, s * (z + 0.042)), (x - 0.04, 1.03, s * (z + 0.058)), (x - 0.04, 0.8, s * (z + 0.06))], 0.013, 12, bend=0.03)
        p.lathe("DarkPlastic", [(0.0, -0.075), (0.015, -0.072), (0.0175, -0.05), (0.0175, 0.05), (0.015, 0.07), (0.0, 0.074)], (x - 0.04, 0.82, s * (z + 0.06)), "y", 16)
    edges(p, W, H, t * 0.6)
    return [p]

def door_exit():
    p = Prop("door_exit", 4)
    t = 0.056
    paint = (0.3, 0.42, 0.37)
    hole = (-0.15, 0.15, 1.42, 1.74)
    leaf(p, "Enamel", W, H, t, paint, hole)
    window(p, hole, t, "DarkSteel", 0.026)
    edges(p, W, H, t)
    for s in (-1, 1):
        z = t / 2
        p.box("Steel", (-W / 2 + 0.02, 0.018, s * z), (W / 2 - 0.02, 0.26, s * (z + 0.002)), 0.0008)
        for x in (-0.55, 0.0, 0.55):
            for y in (0.034, 0.244):
                p.bolt("DarkSteel", (x, y, s * (z + 0.003)), "z", 0.005, 0.003)
        # Its push bar
        for x0, x1 in ((-0.53, -0.4), (0.38, 0.55)):
            p.prism("Steel", [(s * z, 0.985), (s * (z + 0.05), 0.995), (s * (z + 0.062), 1.02), (s * (z + 0.062), 1.05), (s * (z + 0.05), 1.075), (s * z, 1.085)], "x", x0, x1, 0.004, 2)
        p.prism("DarkPlastic", [(s * z, 1.0), (s * (z + 0.035), 1.006), (s * (z + 0.046), 1.02), (s * (z + 0.046), 1.05), (s * (z + 0.035), 1.064), (s * z, 1.07)], "x", -0.4, 0.38, 0.003, 2)
        # The rods up and down out of it to its bolts
        p.cyl("Steel", (0.49, 1.62, s * (z + 0.018)), 0.007, 1.07, "y", 10)
        p.cyl("Steel", (0.49, 0.62, s * (z + 0.018)), 0.007, 0.73, "y", 10)
        for y in (1.4, 1.85, 0.5):
            p.box("DarkSteel", (0.472, y - 0.012, s * z), (0.508, y + 0.012, s * (z + 0.028)), 0.003)
        p.box("Steel", (0.46, H - 0.075, s * z), (0.52, H - 0.012, s * (z + 0.034)), 0.004)
    return [p]

def port(p, at, r, t, n=10):
    """A round window right through, its ring bolted on either side."""
    x, y = at
    p.cyl("Glass", (x, y, 0), r, 0.02, "z", 32)
    for s in (-1, 1):
        z = t / 2
        p.lathe("Steel", [(r - 0.004, 0.0), (r - 0.004, z + 0.012), (r + 0.006, z + 0.02), (r + 0.05, z + 0.02), (r + 0.058, z + 0.012), (r + 0.058, 0.0), (r - 0.004, 0.0)], (x, y, 0), "z", 40, pitch=0 if s > 0 else 180)
        for k in range(n):
            a = 2 * math.pi * (k + 0.5) / n
            p.bolt("DarkSteel", (x + math.cos(a) * (r + 0.03), y + math.sin(a) * (r + 0.03), s * (z + 0.023)), "z", 0.009, 0.008)

def round_hole_leaf(p, kind, w, h, t, at, r, tint, seg=32):
    """A leaf with a round hole through it: its two faces and the hole's edge closed by the port's ring."""
    x, y = at
    half = r + 0.03
    leaf(p, kind, w, h, t, tint, (x - half, x + half, y - half, y + half))
    for k in range(seg):
        a0, a1 = 2 * math.pi * k / seg, 2 * math.pi * (k + 1) / seg

        def square(a):
            c, s = math.cos(a), math.sin(a)
            m = half / max(abs(c), abs(s))
            return x + c * m, y + s * m
        outer0, outer1 = square(a0), square(a1)
        inner0, inner1 = (x + math.cos(a0) * r, y + math.sin(a0) * r), (x + math.cos(a1) * r, y + math.sin(a1) * r)
        p.prism(kind, [inner0, outer0, outer1, inner1], "z", -t / 2, t / 2, 0, tint=tint)

def door_airlock():
    p = Prop("door_airlock", 5)
    t = 0.074
    paint = (0.66, 0.68, 0.69)
    at, r = (0.0, 1.5), 0.15
    round_hole_leaf(p, "Enamel", W, H, t, at, r, paint)
    port(p, at, r, t)
    for s in (-1, 1):
        z = t / 2
        # Pressed panels, and the rubber round its edge
        p.box("Enamel", (-0.42, 0.16, s * z), (0.42, 1.12, s * (z + 0.006)), 0.005, 2, tint=(0.6, 0.62, 0.63))
        for y in (0.4, 0.64, 0.88):
            p.box("Enamel", (-0.38, y - 0.018, s * (z + 0.005)), (0.38, y + 0.018, s * (z + 0.016)), 0.006, 2, tint=(0.55, 0.57, 0.58))
        for lo, hi in (((-W / 2 - 0.0015, 0.002), (-W / 2 + 0.016, H + 0.0015)), ((W / 2 - 0.016, 0.002), (W / 2 + 0.0015, H + 0.0015)), ((-W / 2 + 0.016, H - 0.016), (W / 2 - 0.016, H + 0.0015)), ((-W / 2 + 0.016, 0.002), (W / 2 - 0.016, 0.02))):
            p.box("DarkPlastic", (*lo, s * (z - 0.004)), (*hi, s * (z + 0.005)), 0.002)
        for x0, x1 in ((-W / 2 + 0.03, -W / 2 + 0.1), (W / 2 - 0.1, W / 2 - 0.03)):
            hazard(p, x0, x1, 0.16, 0.9, z, s, 0.05)
            hazard(p, x0, x1, 1.3, H - 0.1, z, s, 0.05)
        x = W / 2 - 0.13
        p.cyl("DarkSteel", (x, 1.16, s * (z + 0.012)), 0.042, 0.026, "z", 24, 0.004)
        p.tube("Steel", [(x, 1.16, s * (z + 0.02)), (x, 1.16, s * (z + 0.052)), (x - 0.24, 1.16, s * (z + 0.056))], 0.012, 12, bend=0.02)
        p.lathe("Paint", [(0.0, -0.06), (0.015, -0.058), (0.0175, -0.04), (0.0175, 0.04), (0.015, 0.058), (0.0, 0.06)], (x - 0.2, 1.16, s * (z + 0.056)), "x", 16, tint=(1.1, 0.2, 0.12))
    edges(p, W, H, t)
    return [p]

def door_pressure():
    """Slides along the wall: thick, ribbed, a tall narrow port by its leading edge."""
    p = Prop("door_pressure", 6)
    t = 0.09
    paint = (0.5, 0.55, 0.58)
    rim = (0.4, 0.44, 0.465)
    hole = (-0.17, -0.02, 1.22, 1.78)
    leaf(p, "Enamel", W, H, t, paint, hole)
    window(p, hole, t, "DarkSteel", 0.036)
    p.box("DarkPlastic", (W / 2 - 0.004, 0.01, -0.028), (W / 2 + 0.012, H - 0.005, 0.028), 0.008, 3)
    for s in (-1, 1):
        z = t / 2
        for lo, hi in (((-W / 2, 0.004), (-W / 2 + 0.07, H)), ((W / 2 - 0.07, 0.004), (W / 2, H)), ((-W / 2 + 0.07, 0.004), (W / 2 - 0.07, 0.07)), ((-W / 2 + 0.07, H - 0.07), (W / 2 - 0.07, H))):
            p.box("Enamel", (*lo, s * (z - 0.002)), (*hi, s * (z + 0.013)), 0.004, 2, tint=rim)
        for k in range(8):
            y = 0.13 + k * (H - 0.26) / 7
            for x in (-W / 2 + 0.035, W / 2 - 0.035):
                p.bolt("DarkSteel", (x, y, s * (z + 0.017)), "z", 0.011, 0.009)
        for x in (-0.36, -0.12, 0.12, 0.36):
            p.bolt("DarkSteel", (x, H - 0.035, s * (z + 0.017)), "z", 0.011, 0.009)
            p.bolt("DarkSteel", (x, 0.035, s * (z + 0.017)), "z", 0.011, 0.009)
        for y in (0.4, 0.62, 0.84, 1.06):
            p.prism("Enamel", [(s * z, y - 0.045), (s * (z + 0.02), y - 0.025), (s * (z + 0.02), y + 0.025), (s * z, y + 0.045)], "x", -W / 2 + 0.1, W / 2 - 0.1, 0.004, 2, tint=rim)
        hazard(p, -W / 2 + 0.075, W / 2 - 0.075, 0.1, 0.28, z, s, 0.09)
        hazard(p, -W / 2 + 0.075, W / 2 - 0.075, 1.94, 2.08, z, s, 0.09)
        x = W / 2 - 0.16
        p.tube("Steel", [(x, 1.16, s * z), (x, 1.16, s * (z + 0.055)), (x, 1.62, s * (z + 0.055)), (x, 1.62, s * z)], 0.014, 12, bend=0.035)
        for y in (1.16, 1.62):
            p.cyl("DarkSteel", (x, y, s * (z + 0.004)), 0.03, 0.008, "z", 16, 0.002)
    return [p]

def door_shutter():
    """A vehicle bay's: a curtain of steel slats, its weighted bar along its foot."""
    p = Prop("door_shutter", 7)
    w, h = 2.56, 2.68
    n = 30
    pitch = (h - 0.1) / n
    outline = []
    for k in range(n):
        y = 0.1 + k * pitch
        outline += [(-0.018, y), (-0.027, y + pitch * 0.09), (-0.028, y + pitch * 0.5), (-0.027, y + pitch * 0.91)]
    outline.append((-0.018, h))
    back = [(-z - 0.0, y) for z, y in reversed(outline)]
    p.prism("Enamel", outline + back, "x", -w / 2, w / 2, 0, tint=(0.52, 0.56, 0.54))
    p.box("DarkSteel", (-w / 2, 0.0, -0.04), (w / 2, 0.11, 0.04), 0.008, 2)
    p.box("DarkPlastic", (-w / 2, -0.012, -0.02), (w / 2, 0.004, 0.02), 0.006, 2)
    for s in (-1, 1):
        p.tube("Steel", [(-0.16, 0.06, s * 0.04), (-0.16, 0.06, s * 0.085), (0.16, 0.06, s * 0.085), (0.16, 0.06, s * 0.04)], 0.011, 10, bend=0.02)
        hazard(p, -w / 2 + 0.01, -0.24, 0.02, 0.095, 0.04, s, 0.07)
        hazard(p, 0.24, w / 2 - 0.01, 0.02, 0.095, 0.04, s, 0.07)
    return [p]

def door_frames():
    """Round a doorway through an inside wall (20 cm thick, its hole 1.2 by 2.2): lining, the faces either side, and the stop the door
    shuts against, on the -z side of it: its latch met at +x, or at -x."""
    return [frame("door_frame", 1), frame("door_frame_left", -1)]

def frame(name, latch):
    p = Prop(name, 8)
    paint = (0.3, 0.32, 0.34)
    half, high, wall = 0.6, 2.2, 0.1
    for s in (-1, 1):
        x0, x1 = s * (half - 0.004), s * (half + 0.01)
        p.box("Enamel", (x0, 0.0, -wall - 0.008), (x1, high + 0.004, wall + 0.008), 0, tint=paint)
        for z in (-1, 1):
            p.box("Enamel", (s * (half - 0.004), 0.0, z * (wall + 0.001)), (s * (half + 0.065), high + 0.065, z * (wall + 0.016)), 0.004, 2, tint=paint)
        p.box("Enamel", (s * (half - 0.026), 0.0, -0.092), (s * (half - 0.002), high - 0.004, -0.056), 0.003, tint=paint)
        p.box("DarkPlastic", (s * (half - 0.022), 0.0, -0.057), (s * (half - 0.004), high - 0.006, -0.05), 0.002)
    p.box("Enamel", (-half, high - 0.004, -wall - 0.008), (half, high + 0.01, wall + 0.008), 0, tint=paint)
    for z in (-1, 1):
        p.box("Enamel", (-half + 0.004, high - 0.004, z * (wall + 0.001)), (half - 0.004, high + 0.065, z * (wall + 0.016)), 0.004, 2, tint=paint)
    p.box("Enamel", (-half + 0.02, high - 0.026, -0.092), (half - 0.02, high - 0.002, -0.056), 0.003, tint=paint)
    # The strike its latch goes into, on the handle's side
    p.box("Steel", (latch * (half - 0.0055), 0.95, -0.02), (latch * (half - 0.0035), 1.14, 0.02), 0)
    # A plate across the floor under it
    p.box("Steel", (-half + 0.004, 0.0, -0.06), (half - 0.004, 0.006, 0.06), 0.002)
    return p

def locker():
    """A tall steel cupboard somebody can stand in: its shell, and its door with its louvres at the eye."""
    w, h, d = 1.06, 2.05, 0.88
    paint = (0.35, 0.42, 0.46)
    inner = (0.31, 0.37, 0.41)
    p = Prop("locker", 9)
    t = 0.016
    x, z = w / 2, d / 2
    p.box("DarkSteel", (-x + 0.02, 0.0, -z + 0.03), (x - 0.02, 0.06, z - 0.01), 0.004)
    p.box("Enamel", (-x, 0.06, -z), (x, 0.085, z), 0.004, tint=paint)
    p.box("Enamel", (-x, h - 0.06, -z), (x, h, z), 0.008, 2, tint=paint)
    for s in (-1, 1):
        p.box("Enamel", (s * (x - t), 0.085, -z), (s * x, h - 0.06, z), 0, tint=paint)
        # The front's uprights, either side of its door
        p.box("Enamel", (s * 0.411, 0.085, -z), (s * (x - t), h - 0.06, -z + 0.06), 0.003, tint=paint)
        # Vents pressed in its sides, high and low
        for y0 in (0.3, 1.62):
            for k in range(5):
                with p.at((s * (x + 0.001), y0 + k * 0.034, 0.05), roll=s * -28):
                    p.box("Enamel", (-0.006, -0.009, -0.16), (0.006, 0.009, 0.16), 0.003, tint=inner)
    p.box("Enamel", (-x + t, 0.085, z - t), (x - t, h - 0.06, z), 0, tint=inner)
    # A rail to hang things on, its hooks, and what hangs from one
    p.box("DarkSteel", (-0.45, 1.72, z - t - 0.012), (0.45, 1.75, z - t), 0.003)
    for k in range(4):
        hx = -0.33 + k * 0.22
        p.tube("DarkSteel", [(hx, 1.735, z - 0.028), (hx, 1.735, z - 0.06), (hx, 1.7, z - 0.07), (hx, 1.69, z - 0.05)], 0.005, 8, bend=0.015)
    for sx in (-1, 1):
        p.box("DarkSteel", (sx * 0.46 - 0.012, 0.086, -z + 0.07), (sx * 0.46 + 0.012, h - 0.06, -z + 0.085), 0.002)
    with p.at((0.0, h - 0.03, -z)):
        p.box("Steel", (-0.05, -0.016, -0.003), (0.05, 0.016, 0.001), 0.001)
        p.box("Paper", (-0.044, -0.011, -0.0036), (0.044, 0.011, -0.0028), 0)
    # Its door, 0.82 by 2.05, standing on y 0 with its middle at x 0
    q = Prop("locker_door", 10)
    dw, y0, y1 = 0.82, 0.088, h - 0.062
    low, up, band = 1.46, 1.84, 0.28
    a, b = -0.012, 0.012
    for lo, hi in (((-dw / 2 + 0.003, y0), (dw / 2 - 0.003, low)), ((-dw / 2 + 0.003, up), (dw / 2 - 0.003, y1)), ((-dw / 2 + 0.003, low), (-band, up)), ((band, low), (dw / 2 - 0.003, up))):
        q.box("Enamel", (*lo, a), (*hi, b), 0, tint=paint)
    for k in range(9):
        y = low + 0.012 + k * (up - low - 0.024) / 8
        q.box("Enamel", (-band - 0.004, y - 0.011, -0.0035), (band + 0.004, y + 0.011, 0.0035), 0, pitch=-38, tint=inner)
    for sx in (-1, 1):
        q.box("Enamel", (sx * (dw / 2 - 0.003), y0, b), (sx * (dw / 2 - 0.02), y1, b + 0.016), 0.002, tint=inner)
    for k in range(4):
        with q.at((0.0, 0.3 + k * 0.034, a)):
            q.box("Enamel", (-0.16, -0.009, -0.006), (0.16, 0.009, 0.002), 0.003, pitch=28, tint=inner)
    q.box("DarkPlastic", (0.27, 1.0, a - 0.003), (0.35, 1.16, a + 0.001), 0.003)
    q.tube("Steel", [(0.31, 1.03, a), (0.31, 1.03, a - 0.032), (0.31, 1.13, a - 0.032), (0.31, 1.13, a)], 0.007, 10, bend=0.015)
    q.cyl("Steel", (0.31, 0.95, a - 0.003), 0.011, 0.008, "z", 14, 0.001)
    for y in (0.3, 1.0, 1.75):
        q.cyl("DarkSteel", (-dw / 2, y, a - 0.002), 0.007, 0.07, "y", 10, 0.001)
    return [p, q]

def ammo_crate():
    """A moulded ammunition case: its body, and its lid (hinged along its back, +z)."""
    w, h, d = 0.72, 0.39, 0.46
    olive = (0.2, 0.235, 0.13)
    dark = (0.15, 0.18, 0.1)
    p = Prop("ammo_crate", 11)
    x, z = w / 2, d / 2
    t = 0.02
    p.box("Plastic", (-x, 0.02, -z), (x, 0.05, z), 0.008, 2, tint=olive)
    for s in (-1, 1):
        p.box("Plastic", (s * (x - t), 0.04, -z), (s * x, h, z), 0.006, 2, tint=olive)
        p.box("Plastic", (-x + t, 0.04, s * (z - t)), (x - t, h, s * z), 0.004, 2, tint=olive)
        for k in (-0.3, -0.16, 0.16, 0.3):
            p.box("Plastic", (k - 0.018, 0.03, s * z), (k + 0.018, h - 0.07, s * (z + 0.009)), 0.005, 2, tint=dark)
        p.box("Plastic", (-x - 0.006, h - 0.045, s * (z - 0.002)), (x + 0.006, h - 0.004, s * (z + 0.012)), 0.005, 2, tint=dark)
        p.box("Plastic", (s * (x - 0.002), h - 0.045, -z - 0.012), (s * (x + 0.012), h - 0.004, z + 0.012), 0.005, 2, tint=dark)
        # Rope handles at its ends
        p.tube("Fabric", [(s * x, 0.26, -0.09), (s * (x + 0.035), 0.25, -0.085), (s * (x + 0.045), 0.2, -0.05), (s * (x + 0.045), 0.2, 0.05), (s * (x + 0.035), 0.25, 0.085), (s * x, 0.26, 0.09)], 0.011, 10, bend=0.03)
        for k in (-0.09, 0.09):
            p.cyl("DarkSteel", (s * (x + 0.004), 0.26, k), 0.018, 0.01, "x", 14, 0.002)
        # Feet, and the halves of its catches
        for k in (-1, 1):
            p.box("DarkPlastic", (s * 0.28 - 0.05, 0.0, k * 0.17 - 0.035), (s * 0.28 + 0.05, 0.024, k * 0.17 + 0.035), 0.005)
        p.box("Steel", (s * 0.2 - 0.022, h - 0.075, -z - 0.02), (s * 0.2 + 0.022, h - 0.02, -z - 0.008), 0.003)
        p.cyl("DarkSteel", (s * 0.2, h - 0.03, -z - 0.022), 0.005, 0.05, "x", 10)
    p.card("ammo", (0, 0.19, -z - 0.0005), 0.26, 0.13)
    # Boxes of rounds in it, two deep, one of them open
    p.box("DarkPlastic", (-x + t, 0.05, -z + t), (x - t, 0.056, z - t), 0)
    looks = {"ammo_rifle": (0.5, 0.53, 0.36), "ammo_pistol": (0.62, 0.55, 0.4), "ammo_shell": (0.5, 0.16, 0.12)}
    for i, name in enumerate(("ammo_rifle", "ammo_pistol", "ammo_shell")):
        tint = looks[name]
        for j in range(3):
            for layer in range(2):
                if layer == 1 and (i, j) in ((1, 0), (2, 2)):
                    continue
                bx, bz, y = (1 - i) * 0.222, (j - 1) * 0.138, 0.057 + layer * 0.108
                opened = layer == 1 and (i, j) == (0, 1)
                wide, deep = 0.106, 0.065
                if opened:
                    for lo, hi in (((-wide, -deep), (wide, -deep + 0.003)), ((-wide, deep - 0.003), (wide, deep)), ((-wide, -deep), (-wide + 0.003, deep)), ((wide - 0.003, -deep), (wide, deep))):
                        p.box("Cardboard", (bx + lo[0], y, bz + lo[1]), (bx + hi[0], y + 0.1, bz + hi[1]), 0, tint=tint)
                    p.box("Cardboard", (bx - wide, y, bz - deep), (bx + wide, y + 0.05, bz + deep), 0, tint=tint)
                    for a in range(10):
                        for b in range(6):
                            if (a * 7 + b * 5) % 11 == 0:
                                continue
                            at = (bx - 0.0925 + a * 0.0205, y, bz - 0.051 + b * 0.0205)
                            p.lathe("Steel", [(0.0, 0.05), (0.0085, 0.05), (0.0085, 0.074), (0.0, 0.0745)], at, "y", 10, tint=(1.35, 0.95, 0.42))
                            p.cyl("DarkSteel", (at[0], y + 0.0745, at[2]), 0.0028, 0.0012, "y", 8)
                else:
                    p.box("Cardboard", (bx - wide, y, bz - deep), (bx + wide, y + 0.106, bz + deep), 0.002, tint=tint)
                    p.card(name, (bx, y + 0.106, bz), 0.186, 0.11, 0.001, flat=True)
    q = Prop("ammo_crate_lid", 12)
    q.box("Plastic", (-x - 0.006, 0.0, -z - 0.012), (x + 0.006, 0.028, z + 0.012), 0.008, 2, tint=olive)
    q.box("Plastic", (-x + 0.04, 0.024, -z + 0.04), (x - 0.04, 0.045, z - 0.04), 0.01, 2, tint=olive)
    q.card("ammo_lid", (0, 0.045, 0), 0.3, 0.15, 0.001, flat=True)
    for k in (-0.26, -0.19, 0.19, 0.26):
        q.box("Plastic", (k - 0.016, 0.04, -z + 0.06), (k + 0.016, 0.05, z - 0.06), 0.004, 2, tint=dark)
    for s in (-1, 1):
        q.box("Steel", (s * 0.2 - 0.018, -0.03, -z - 0.026), (s * 0.2 + 0.018, 0.018, -z - 0.012), 0.003)
        q.cyl("DarkSteel", (s * 0.24, 0.002, z + 0.016), 0.007, 0.07, "x", 10)
    return [p, q]

export([door_room, door_security, door_heavy, door_exit, door_airlock, door_pressure, door_shutter, door_frames, locker, ammo_crate], "doors")
