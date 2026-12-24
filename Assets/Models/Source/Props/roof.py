"""What stands on a building's roof (Game/World/FacilityOutside.cpp): each on y 0, the roof"""

import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from proplib import Prop, export  # noqa: E402

PALE = (0.86, 0.88, 0.88)
RED = (1.2, 0.2, 0.14)

def fan(p, x, z, top, r):
    """A fan in its collar, under a wire guard."""
    p.lathe("Enamel", [(r + 0.02, top - 0.02), (r + 0.045, top - 0.02), (r + 0.045, top + 0.16), (r + 0.06, top + 0.18), (r + 0.03, top + 0.2), (r, top + 0.17), (r, top - 0.3), (r + 0.02, top - 0.3), (r + 0.02, top - 0.02)], (x, 0, z), "y", 36, tint=PALE)
    p.cyl("DarkPlastic", (x, top - 0.28, z), r + 0.01, 0.02, "y", 36)
    p.cyl("DarkSteel", (x, top - 0.02, z), 0.09, 0.2, "y", 20, bevel=0.02)
    for k in range(5):
        a = 360.0 * k / 5
        with p.at((x, top - 0.02, z), yaw=a):
            p.box("DarkSteel", (0.07, -0.004, -0.11), (r - 0.03, 0.004, 0.11), 0.003, pitch=24)
    for ring in (0.18, 0.36, 0.54, 0.72, 0.9):
        n = 32
        p.tube("Steel", [(x + r * ring * math.cos(2 * math.pi * k / n), top + 0.19 + 0.035 * (1 - ring), z + r * ring * math.sin(2 * math.pi * k / n)) for k in range(n)], 0.0045, 5, closed=True)
    for k in range(8):
        a = math.pi * 2 * k / 8
        p.tube("Steel", [(x + r * 0.16 * math.cos(a), top + 0.222, z + r * 0.16 * math.sin(a)), (x + (r + 0.04) * math.cos(a), top + 0.19, z + (r + 0.04) * math.sin(a))], 0.006, 5)

def unit(name, wide, high, deep, fans, seed):
    p = Prop(name, seed)
    h, d = wide / 2, deep / 2
    base = 0.24
    # Sleepers with rubber feet, and the frame on them
    for z in (-d + 0.18, d - 0.18):
        p.box("DarkSteel", (-h - 0.1, 0.06, z - 0.05), (h + 0.1, base - 0.02, z + 0.05), 0.006)
        for x in [-h + 0.1 + (wide - 0.2) * k / max(1, round(wide / 1.2)) for k in range(max(1, round(wide / 1.2)) + 1)]:
            p.box("DarkPlastic", (x - 0.12, 0.0, z - 0.09), (x + 0.12, 0.062, z + 0.09), 0.01)
    p.box("DarkSteel", (-h, base - 0.03, -d), (h, base + 0.05, d), 0.006)
    # The coil behind its fins, set in from the skin
    p.box("DarkSteel", (-h + 0.05, base + 0.05, -d + 0.05), (h - 0.05, high - 0.05, d - 0.05), 0.0)
    # Corner posts, top and sill
    for x in (-1, 1):
        for z in (-1, 1):
            p.box("Enamel", (x * h - x * 0.07, base + 0.05, z * d - z * 0.07), (x * h, high - 0.04, z * d), 0.008, 2, tint=PALE)
    p.box("Enamel", (-h - 0.012, high - 0.06, -d - 0.012), (h + 0.012, high, d + 0.012), 0.012, 2, tint=PALE)
    # Front: doors one side, coil fins the other
    doors = 0.42 if fans == 1 else 0.3
    split = -h + 0.07 + (wide - 0.14) * doors
    def door(x0, x1, z, s):
        p.box("Enamel", (x0 + 0.006, base + 0.06, min(z, z - s * 0.03)), (x1 - 0.006, high - 0.066, max(z, z - s * 0.03)), 0.006, 2, tint=PALE)
        p.box("DarkPlastic", (x1 - 0.1, (base + high) / 2 - 0.06, z), (x1 - 0.05, (base + high) / 2 + 0.06, z + s * 0.012), 0.004)
        for y in (base + 0.2, high - 0.2):
            p.cyl("Steel", (x0 + 0.018, y, z + s * 0.004), 0.011, 0.1, "y", 10)
        for y in (base + 0.12, high - 0.12):
            p.cyl("Steel", (x1 - 0.05, y, z + s * 0.004), 0.014, 0.01, "z", 12)
    def fins(x0, x1, z, s):
        n = int((x1 - x0) / 0.035)
        for k in range(n):
            x = x0 + (x1 - x0) * (k + 0.5) / n
            p.box("Steel", (x - 0.002, base + 0.07, min(z, z - s * 0.04)), (x + 0.002, high - 0.07, max(z, z - s * 0.04)), 0.0)
        for y in (base + 0.07 + (high - base - 0.14) * k / 3 for k in range(4)):
            p.box("Enamel", (x0, y - 0.012, min(z + s * 0.004, z - s * 0.01)), (x1, y + 0.012, max(z + s * 0.004, z - s * 0.01)), 0.002, tint=PALE)
    door(-h + 0.07, split, -d + 0.005, -1)
    p.box("Enamel", (split - 0.012, base + 0.05, -d), (split + 0.012, high - 0.05, -d + 0.04), 0.004, tint=PALE)
    fins(split + 0.02, h - 0.08, -d + 0.008, -1)
    fins(-h + 0.08, h - 0.08, d - 0.008, 1)
    # Louvres on its ends
    for s in (-1, 1):
        n = int((high - base - 0.2) / 0.07)
        for k in range(n):
            y = base + 0.12 + 0.07 * k
            with p.at((s * (h - 0.02), y, 0), roll=-s * 34):
                p.box("Enamel", (-0.034, -0.004, -d + 0.08), (0.034, 0.004, d - 0.08), 0.0, tint=PALE)
    r = min(d - 0.12, wide / fans / 2 - 0.14)
    for k in range(fans):
        fan(p, -h + wide * (k + 0.5) / fans, 0.0, high, r)
    # Its isolator and the pipes down through the roof
    with p.at((-h - 0.002, 0.85, -d * 0.3), yaw=0):
        p.box("Plastic", (-0.09, -0.12, -0.08), (0.0, 0.12, 0.08), 0.008, 2, tint=(0.7, 0.72, 0.72))
        p.cyl("Paint", (-0.1, 0.0, 0.0), 0.035, 0.03, "x", 14, bevel=0.005, tint=RED)
        p.tube("DarkPlastic", [(-0.045, -0.12, 0.0), (-0.045, -0.7, 0.0), (-0.24, -0.79, 0.0), (-0.24, -1.0, 0.0)], 0.014, 8, bend=0.08)
    for k, rad in enumerate((0.035, 0.022)):
        z = d * 0.35 + 0.1 * k
        p.tube("DarkPlastic" if k == 0 else "Steel", [(-h + 0.05, 0.45, z), (-h - 0.24, 0.45, z), (-h - 0.24, -0.1, z)], rad, 10, bend=0.1)
        p.cyl("DarkSteel", (-h - 0.24, 0.03, z), rad + 0.045, 0.06, "y", 14, r2=rad + 0.012)
    return p

def flashing(p, r, high=0.16):
    """What keeps the rain out where a pipe goes through."""
    p.box("DarkSteel", (-r - 0.16, 0.0, -r - 0.16), (r + 0.16, 0.012, r + 0.16), 0.004)
    p.lathe("DarkSteel", [(r + 0.1, 0.01), (r + 0.07, 0.03), (r + 0.012, high), (r + 0.002, high + 0.005)], (0, 0, 0), "y", 28)
    p.lathe("Steel", [(r, high - 0.03), (r + 0.016, high - 0.03), (r + 0.016, high - 0.005), (r, high - 0.005), (r, high - 0.03)], (0, 0, 0), "y", 28)

def vent():
    """A flue with a rain cap on three straps."""
    p = Prop("roof_vent", 411)
    r, high = 0.16, 1.15
    flashing(p, r)
    p.lathe("Steel", [(r, 0.0), (r, 0.56), (r + 0.012, 0.565), (r + 0.012, 0.6), (r, 0.605), (r, high), (r - 0.01, high), (r - 0.01, high - 0.3)], (0, 0, 0), "y", 28)
    p.cyl("DarkPlastic", (0, high - 0.28, 0), r - 0.008, 0.02, "y", 28)
    p.lathe("Steel", [(0.0, high + 0.27), (0.03, high + 0.262), (r * 2.0, high + 0.12), (r * 2.0, high + 0.1), (r * 1.94, high + 0.112), (0.0, high + 0.245)], (0, 0, 0), "y", 32)
    for k in range(3):
        with p.at(yaw=120 * k):
            p.tube("Steel", [(r + 0.006, high - 0.1, 0), (r + 0.006, high + 0.04, 0), (r * 1.5, high + 0.15, 0)], 0.007, 6)
            p.bolt("DarkSteel", (r + 0.012, high - 0.08, 0), "x", 0.01, 0.01)
    return p

def turbine():
    """A wind-turned ventilator, its vanes round a ball."""
    p = Prop("roof_turbine", 412)
    r = 0.2
    flashing(p, r, 0.2)
    p.lathe("Steel", [(r, 0.0), (r, 0.42), (r + 0.03, 0.44), (r + 0.03, 0.47), (r, 0.48), (r - 0.01, 0.4)], (0, 0, 0), "y", 28)
    p.cyl("DarkPlastic", (0, 0.44, 0), r - 0.005, 0.02, "y", 24)
    n = 24
    for k in range(n):
        with p.at((0, 0.73, 0), yaw=360 * k / n):
            def vane(u, v):
                a = (v - 0.5) * 2.2
                q = (u - 0.5) * 0.3 + 0.18 * math.cos(a)
                rad = 0.31 * math.cos(a) + 0.02 * (u - 0.5)
                return (rad * math.cos(q), 0.26 * math.sin(a), rad * math.sin(q))
            p.sheet("Steel", 2, 9, vane, thick=0.004)
    p.lathe("Steel", [(0.0, 1.0), (0.08, 0.995), (0.17, 0.965), (0.19, 0.94), (0.17, 0.945), (0.0, 0.97)], (0, 0, 0), "y", 28)
    p.lathe("Steel", [(0.2, 0.5), (0.22, 0.5), (0.22, 0.53), (0.19, 0.535), (0.19, 0.5), (0.2, 0.5)], (0, 0, 0), "y", 28)
    p.cyl("Steel", (0, 0.71, 0), 0.012, 0.56, "y", 8)
    return p

def gooseneck():
    """A duct out of the roof turned over on itself, a mesh across its mouth."""
    p = Prop("roof_gooseneck", 413)
    w = 0.26
    p.box("DarkSteel", (-w - 0.12, 0.0, -w - 0.12), (w + 0.12, 0.14, w + 0.12), 0.01)
    def section(k, n=10):
        a = math.pi * k / n
        return 0.62 - 0.0, a
    centre_z, centre_y, bend = -0.42, 0.78, 0.42
    outer, inner = [], []
    for k in range(13):
        a = math.pi * k / 12
        for ring, rad in ((outer, bend + w), (inner, bend - w)):
            ring.append((centre_z + rad * math.cos(a), centre_y + rad * math.sin(a)))
    outline = [(w, 0.1)] + outer + [(centre_z - bend - w, centre_y - 0.12), (centre_z - bend + w, centre_y - 0.12)] + list(reversed(inner)) + [(-w, 0.1)]
    p.prism("Steel", outline, "x", -w, w, 0.0)
    # Its seams, stood up a little
    for a in (0.0, 45.0, 90.0, 135.0, 180.0):
        with p.at((0, centre_y, centre_z), pitch=-a):
            p.box("Steel", (-w - 0.014, -0.01, bend - w - 0.014), (w + 0.014, 0.01, bend + w + 0.014), 0.002)
    y = centre_y - 0.121
    p.box("DarkPlastic", (-w + 0.02, y - 0.002, centre_z - bend - w + 0.02), (w - 0.02, y + 0.004, centre_z - bend + w - 0.02), 0.0)
    for k in range(9):
        t = -w + 2 * w * k / 8
        p.box("DarkSteel", (t - 0.004, y - 0.01, centre_z - bend - w), (t + 0.004, y - 0.002, centre_z - bend + w), 0.0)
        p.box("DarkSteel", (-w, y - 0.012, centre_z - bend + t - 0.004), (w, y - 0.004, centre_z - bend + t + 0.004), 0.0)
    return p

def stack():
    """An exhaust stack in three flanged lengths, stayed by three wires, a ladder up it."""
    p = Prop("roof_stack", 414)
    r, high = 0.42, 8.0
    p.box("Rubble", (-0.85, -0.05, -0.85), (0.85, 0.22, 0.85), 0.03, 2)
    p.box("DarkSteel", (-0.62, 0.22, -0.62), (0.62, 0.25, 0.62), 0.004)
    for k in range(8):
        with p.at((0, 0.25, 0), yaw=45 * k):
            p.prism("DarkSteel", [(0.41, 0.0), (0.58, 0.0), (0.44, 0.3), (0.41, 0.3)], "z", -0.008, 0.008, 0.0)
            p.cyl("Steel", (0.56, 0.02, 0.09), 0.02, 0.04, "y", 6)
    skin = [(r, 0.24)]
    for y in (2.8, 5.5):
        skin += [(r, y - 0.03), (r + 0.07, y - 0.028), (r + 0.07, y + 0.028), (r, y + 0.03)]
        for k in range(12):
            a = 2 * math.pi * k / 12
            p.cyl("DarkSteel", ((r + 0.045) * math.cos(a), y, (r + 0.045) * math.sin(a)), 0.013, 0.09, "y", 6)
    p.lathe("Steel", skin + [(r, high), (r + 0.03, high), (r + 0.03, high + 0.05), (r - 0.02, high + 0.05), (r - 0.03, high - 0.8)], (0, 0, 0), "y", 40)
    p.cyl("DarkPlastic", (0, high - 0.7, 0), r - 0.005, 0.02, "y", 36)
    for y in (6.5, 7.3):
        p.lathe("Paint", [(r, y), (r + 0.004, y), (r + 0.004, y + 0.4), (r, y + 0.4)], (0, 0, 0), "y", 40, tint=RED)
    # Its wires, down to eyes in the roof
    p.lathe("DarkSteel", [(r, 5.86), (r + 0.02, 5.86), (r + 0.02, 5.96), (r, 5.96)], (0, 0, 0), "y", 40)
    for k in range(3):
        with p.at(yaw=60 + 120 * k):
            p.tube("DarkSteel", [(r + 0.02, 5.91, 0), (1.95, 0.1, 0)], 0.008, 6)
            p.tube("Steel", [(1.76, 0.86, 0), (1.87, 0.41, 0)], 0.018, 8)
            p.box("DarkSteel", (1.84, 0.0, -0.1), (2.06, 0.016, 0.1), 0.004)
            p.tube("Steel", [(1.92, 0.01, 0), (1.92, 0.1, 0), (1.98, 0.1, 0), (1.98, 0.01, 0)], 0.012, 8, bend=0.03)
    # The sampling port's ladder
    for s in (-1, 1):
        p.box("Steel", (s * 0.2 - 0.02, 0.25, -r - 0.21), (s * 0.2 + 0.02, 5.4, -r - 0.17), 0.004)
        for y in (0.9, 2.4, 3.9, 5.2):
            p.box("Steel", (s * 0.2 - 0.02, y - 0.02, -r - 0.18), (s * 0.2 + 0.02, y + 0.02, -r * 0.86), 0.002)
    for k in range(17):
        p.cyl("Steel", (0, 0.5 + 0.29 * k, -r - 0.19), 0.013, 0.4, "x", 8)
    p.cyl("Steel", (0.0, 5.05, -r - 0.05), 0.07, 0.18, "z", 18)
    p.cyl("DarkSteel", (0.0, 5.05, -r - 0.15), 0.11, 0.03, "z", 18, bevel=0.004)
    return p

def mast():
    """A lattice mast with its aerials, stayed by three wires."""
    p = Prop("roof_mast", 415)
    high, r = 7.5, 0.17
    p.box("Rubble", (-0.5, -0.05, -0.5), (0.5, 0.2, 0.5), 0.03, 2)
    p.cyl("DarkSteel", (0, 0.215, 0), 0.32, 0.03, "y", 24, bevel=0.004)
    legs = [(r * math.cos(math.radians(90 + 120 * k)), r * math.sin(math.radians(90 + 120 * k))) for k in range(3)]
    for x, z in legs:
        p.tube("Steel", [(x, 0.22, z), (x, high - 1.2, z)], 0.019, 8)
    bays = 16
    step = (high - 1.45) / bays
    for b in range(bays):
        y = 0.24 + step * b
        for k in range(3):
            a, c = legs[k], legs[(k + 1) % 3]
            if b % 2:
                a, c = c, a
            p.tube("Steel", [(a[0], y, a[1]), (c[0], y + step, c[1])], 0.0075, 5)
            p.tube("Steel", [(a[0], y, a[1]), (c[0], y, c[1])], 0.0075, 5)
    p.cyl("Steel", (0, high - 1.2, 0), 0.21, 0.02, "y", 18)
    p.tube("Steel", [(0, high - 1.6, 0), (0, high, 0)], 0.028, 12)
    # A whip on top, a beam aerial, a panel aerial and a small covered dish
    p.lathe("Plastic", [(0.0, high), (0.024, high), (0.024, high + 0.12), (0.013, high + 0.16), (0.009, high + 1.7), (0.0, high + 1.71)], (0, 0, 0), "y", 12)
    with p.at((0, high - 0.35, 0), yaw=25):
        p.tube("Steel", [(-0.35, 0, 0.0), (1.15, 0, 0)], 0.014, 8)
        for k in range(7):
            half = 0.36 - 0.025 * k
            p.tube("Steel", [(-0.3 + 0.23 * k, 0.012, -half), (-0.3 + 0.23 * k, 0.012, half)], 0.006, 6)
        p.box("DarkPlastic", (-0.12, -0.04, -0.035), (0.02, 0.02, 0.035), 0.006)
        p.box("DarkSteel", (-0.045, -0.05, -0.045), (0.045, 0.03, 0.045), 0.006)
    with p.at((0, high - 1.75, 0), yaw=150):
        p.box("DarkSteel", (0.1, -0.2, -0.03), (0.3, -0.16, 0.03), 0.004)
        p.box("DarkSteel", (0.1, 0.16, -0.03), (0.3, 0.2, 0.03), 0.004)
        p.box("Plastic", (0.29, -0.42, -0.13), (0.37, 0.42, 0.13), 0.025, 3)
    with p.at((0, high - 2.7, 0), yaw=-80):
        p.tube("DarkSteel", [(0.08, 0, 0), (0.34, 0, 0)], 0.03, 10)
        p.lathe("Plastic", [(0.0, 0.3), (0.12, 0.31), (0.27, 0.38), (0.31, 0.44), (0.31, 0.5), (0.27, 0.53), (0.0, 0.56)], (0, 0, 0), "x", 32)
    # Leads down a leg into the box at its foot
    for k in range(3):
        p.tube("DarkPlastic", [(legs[0][0] + 0.02 * k - 0.02, high - 1.4, legs[0][1] - 0.03), (legs[0][0] + 0.02 * k - 0.02, 1.15, legs[0][1] - 0.03)], 0.009, 6)
    p.box("Enamel", (-0.17, 0.62, 0.19), (0.17, 1.16, 0.4), 0.014, 2, tint=PALE)
    p.box("DarkPlastic", (0.1, 0.84, 0.4), (0.13, 0.94, 0.415), 0.003)
    for k in range(3):
        with p.at(yaw=30 + 120 * k):
            p.tube("DarkSteel", [(0.16, 4.9, 0), (2.1, 0.1, 0)], 0.006, 6)
            p.tube("Steel", [(1.9, 0.6, 0), (2.02, 0.3, 0)], 0.015, 8)
            p.box("DarkSteel", (2.0, 0.0, -0.09), (2.2, 0.014, 0.09), 0.004)
            p.tube("Steel", [(2.07, 0.01, 0), (2.07, 0.1, 0), (2.13, 0.1, 0), (2.13, 0.01, 0)], 0.01, 8, bend=0.025)
    return p

def dish():
    """A dish aerial on its turntable, looking up along -z."""
    p = Prop("roof_dish", 416)
    r, deep, up = 1.6, 0.46, 42.0
    p.box("DarkSteel", (-0.75, 0.0, -0.75), (0.75, 0.09, 0.75), 0.008)
    for x in (-0.6, 0.6):
        for z in (-0.6, 0.6):
            p.box("Rubble", (x - 0.24, 0.05, z - 0.24), (x + 0.24, 0.3, z + 0.24), 0.02, 2)
    p.lathe("Enamel", [(0.32, 0.09), (0.32, 0.12), (0.2, 0.16), (0.18, 0.2), (0.18, 1.0), (0.26, 1.04), (0.26, 1.16), (0.0, 1.16)], (0, 0, 0), "y", 28, tint=PALE)
    for k in range(8):
        a = 2 * math.pi * k / 8
        p.cyl("Steel", (0.27 * math.cos(a), 0.125, 0.27 * math.sin(a)), 0.016, 0.03, "y", 6)
    # The yoke that tips it
    pivot = 1.62
    for s in (-1, 1):
        p.prism("Enamel", [(-0.17, 1.14), (0.17, 1.14), (0.1, pivot + 0.09), (0.0, pivot + 0.13), (-0.1, pivot + 0.09)], "x", s * 0.24 - 0.02, s * 0.24 + 0.02, 0.006, 2, tint=PALE)
        p.cyl("DarkSteel", (s * 0.275, pivot, 0), 0.06, 0.04, "x", 18, bevel=0.006)
    p.box("Enamel", (-0.26, 1.14, -0.18), (0.26, 1.18, 0.18), 0.006, tint=PALE)
    with p.at((0, pivot, 0), pitch=up):
        # Forward is -z
        p.box("DarkSteel", (-0.2, -0.13, -0.34), (0.2, 0.13, 0.12), 0.012, 2)
        back = -0.34
        bowl = [(0.0, back - 0.03)] + [(r * k / 14, back - 0.03 - deep * (k / 14) ** 2) for k in range(1, 15)]
        shell = bowl + [(r + 0.02, back - 0.03 - deep), (r + 0.02, back - deep + 0.02)] + [(r * k / 14, back - deep * (k / 14) ** 2) for k in range(13, 0, -1)] + [(0.0, back)]
        p.lathe("Enamel", shell, (0, 0, 0), "z", 48, tint=PALE)
        for k in range(8):
            a = 2 * math.pi * k / 8
            pts = [(r * q * math.cos(a), r * q * math.sin(a), back + 0.03 - deep * q * q + 0.1 * (1 - q)) for q in (0.1, 0.35, 0.6, 0.85)]
            p.tube("DarkSteel", pts, 0.022, 6)
        n = 32
        p.tube("DarkSteel", [(r * 0.6 * math.cos(2 * math.pi * k / n), r * 0.6 * math.sin(2 * math.pi * k / n), back + 0.03 - deep * 0.36) for k in range(n)], 0.018, 6, closed=True)
        focus = back - 0.03 - r * r / (4 * deep)
        for k in range(3):
            a = math.radians(90 + 120 * k)
            p.tube("Steel", [(r * 0.86 * math.cos(a), r * 0.86 * math.sin(a), back - 0.03 - deep * 0.74), (0.07 * math.cos(a), 0.07 * math.sin(a), focus - 0.08)], 0.014, 8)
        p.cyl("Enamel", (0, 0, focus - 0.12), 0.1, 0.26, "z", 20, bevel=0.012, tint=PALE)
        p.cyl("DarkSteel", (0, 0, focus + 0.06), 0.055, 0.12, "z", 18, r2=0.085)
    # The jack that tips it, and its cable
    p.tube("DarkSteel", [(0.0, 0.95, 0.2), (0.0, 1.32, 0.42)], 0.04, 12)
    p.tube("Steel", [(0.0, 1.3, 0.41), (0.0, 1.72, 0.1)], 0.02, 10)
    p.tube("DarkPlastic", [(0.12, 1.5, 0.1), (0.24, 1.0, 0.3), (0.2, 0.5, 0.24), (0.5, 0.12, 0.3), (0.95, 0.03, 0.35), (0.95, -0.1, 0.35)], 0.018, 8, bend=0.12)
    return p

def dome():
    """An observatory's dome 6 m across its middle, on its rail, a shutter up its front (-z)."""
    p = Prop("roof_dome", 417)
    r = 6.0
    p.lathe("Enamel", [(r - 0.1, 0.0), (r - 0.1, 1.42), (r + 0.06, 1.42), (r + 0.06, 1.5), (r - 0.4, 1.5)], (0, 0, 0), "y", 72, tint=PALE)
    p.lathe("DarkSteel", [(r - 0.1, 0.0), (r + 0.02, 0.0), (r + 0.02, 0.25), (r - 0.1, 0.27)], (0, 0, 0), "y", 72)
    for k in range(24):
        with p.at(yaw=15 * k):
            p.box("Enamel", (r - 0.13, 0.25, -0.05), (r - 0.06, 1.43, 0.05), 0.004, tint=PALE)
            p.cyl("DarkSteel", (r + 0.02, 1.36, 0.4), 0.06, 0.05, "x", 12)
    p.lathe("DarkSteel", [(r - 0.1, 1.495), (r + 0.1, 1.495), (r + 0.1, 1.62), (r - 0.05, 1.64)], (0, 0, 0), "y", 72)
    n = 18
    skin = [(r * math.cos(0.5 * math.pi * k / n), 1.62 + r * 0.95 * math.sin(0.5 * math.pi * k / n)) for k in range(n)] + [(0.0, 1.62 + r * 0.95)]
    p.lathe("Enamel", skin, (0, 0, 0), "y", 72, tint=(1.05, 1.06, 1.06))
    # Its seams
    for k in range(24):
        if k in (17, 18, 19):
            continue
        with p.at(yaw=15 * k):
            p.tube("Enamel", [((r + 0.012) * math.cos(a), 1.62 + (r * 0.95 + 0.012) * math.sin(a), 0) for a in [1.42 * q / 14 for q in range(15)]], 0.025, 6, tint=PALE)
    # The shutter, two leaves over a slot from the rail past the top
    for s in (-1, 1):
        def leaf(u, v, s=s):
            a = 0.06 + 1.78 * v
            x = s * (0.02 + 0.92 * u)
            k = r + 0.16 - x * x / (2 * r)
            return (x, 1.62 + (k * 0.95 + 0.01) * math.sin(a), -k * math.cos(a))
        p.sheet("Enamel", 4, 22, leaf, thick=0.06, tint=PALE)
        for q in (0.18, 0.5, 0.82):
            a = 0.06 + 1.78 * q
            with p.at((s * 0.98, 1.62 + (r + 0.12) * 0.95 * math.sin(a), -(r + 0.12) * math.cos(a)), pitch=math.degrees(a)):
                p.box("DarkSteel", (-0.12, -0.08, -0.08), (0.12, 0.08, 0.08), 0.01)
    for a in (0.06, 1.84):
        with p.at((0, 1.62 + (r + 0.15) * 0.95 * math.sin(a), -(r + 0.15) * math.cos(a)), pitch=math.degrees(a)):
            p.box("DarkSteel", (-1.1, -0.06, -0.05), (1.1, 0.06, 0.2), 0.01)
    return p

export([lambda: [unit("roof_unit_a", 2.2, 1.35, 1.5, 1, 401), unit("roof_unit_b", 4.4, 1.45, 1.7, 2, 402)], lambda: [vent(), turbine(), gooseneck(), stack(), mast(), dish(), dome()]], "roof")
