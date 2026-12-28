"""What an airlock is fitted with (Game/World/WorldObjects.cpp, FacilityMap's Vestibule). Drawn with their backs at z = 0 and fronts towards +z, and turned round when made."""

import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from proplib import Prop, export, turn  # noqa: E402

BODY = (0.5, 0.55, 0.58)
RIM = (0.4, 0.44, 0.465)
RED = (1.1, 0.16, 0.1)
GREEN = (0.2, 0.75, 0.3)
YELLOW = (0.95, 0.62, 0.06)
BLACK = (0.05, 0.05, 0.05)

class Fitting(Prop):
    """A prop turned to front -z, as the others do."""

    def __init__(self, name, seed):
        super().__init__(name, seed)
        self.stack = [turn(yaw=180.0)]

    def part(self, name, pivot=(0, 0, 0)):
        return super().part(name, (-pivot[0], pivot[1], -pivot[2]))

def arc(p, kind, at, r0, r1, a0, a1, z0, z1, tint, steps=10):
    """A flat band of a ring on a face, degrees from straight up, clockwise as it is looked at."""
    pts = []
    for r, order in ((r1, range(steps + 1)), (r0, range(steps, -1, -1))):
        for k in order:
            a = math.radians(a0 + (a1 - a0) * k / steps)
            pts.append((at[0] + math.sin(a) * r, at[1] + math.cos(a) * r))
    p.prism(kind, pts, "z", z0, z1, 0, tint=tint)

def station():
    """The control beside each door: a gauge, a throw lever, and a lamp over them."""
    p = Fitting("airlock_station", 3)
    # Its box, on a back plate bolted to the wall
    p.box("DarkSteel", (-0.17, -0.3, 0.0), (0.17, 0.3, 0.012), 0.004, 2)
    for x in (-0.152, 0.152):
        for y in (-0.28, 0.28):
            p.bolt("Steel", (x, y, 0.015), "z", 0.009, 0.007)
    p.box("Enamel", (-0.135, -0.26, 0.008), (0.135, 0.26, 0.085), 0.012, 3, tint=BODY)
    p.box("Enamel", (-0.12, -0.245, 0.083), (0.12, 0.245, 0.092), 0.005, 2, tint=RIM)
    # The gauge
    g = (0.0, 0.13, 0.092)
    p.lathe("Steel", [(0.082, 0.0), (0.1, 0.0), (0.1, 0.016), (0.094, 0.024), (0.084, 0.024), (0.082, 0.02)], g, "z", 36)
    p.cyl("Enamel", (g[0], g[1], g[2] + 0.003), 0.083, 0.006, "z", 36, tint=(1.15, 1.13, 1.05))
    face = g[2] + 0.006
    arc(p, "Enamel", g, 0.06, 0.07, -125, -65, face, face + 0.0012, RED)
    arc(p, "Enamel", g, 0.06, 0.07, 65, 125, face, face + 0.0012, GREEN)
    for k in range(11):
        a = -125 + 25 * k
        long = k % 5 == 0
        with p.at((g[0], g[1], face), roll=-a):
            p.box("DarkPlastic", (-0.0014 if long else -0.0009, 0.05 if long else 0.056, 0.0002), (0.0014 if long else 0.0009, 0.073, 0.0018), 0)
    with p.part("needle", g):
        p.box("DarkPlastic", (g[0] - 0.0028, g[1] - 0.018, face + 0.003), (g[0] + 0.0028, g[1] + 0.058, face + 0.0055), 0)
        p.cyl("DarkPlastic", (g[0], g[1], face + 0.005), 0.009, 0.007, "z", 16, 0.001)
    # The lever's gate, up for shut and down for open
    p.box("DarkSteel", (-0.05, -0.215, 0.09), (0.05, -0.005, 0.1), 0.004, 2)
    p.box("DarkPlastic", (-0.013, -0.195, 0.0985), (0.013, -0.025, 0.1015), 0.002)
    for s in (-1, 1):
        for y, tint in ((-0.045, RED), (-0.175, GREEN)):
            p.box("Enamel", (s * 0.032 - 0.009, y - 0.012, 0.0995), (s * 0.032 + 0.009, y + 0.012, 0.102), 0.001, tint=tint)
    with p.part("lever", (0.0, -0.11, 0.096)):
        p.cyl("Steel", (0.0, -0.11, 0.099), 0.018, 0.03, "x", 18, 0.002)
        p.tube("Steel", [(0.0, -0.11, 0.1), (0.0, -0.11, 0.195)], 0.0075, 10)
        p.lathe("Paint", [(0.0, -0.05), (0.013, -0.048), (0.0165, -0.03), (0.0165, 0.03), (0.013, 0.048), (0.0, 0.05)], (0.0, -0.11, 0.2), "x", 16, tint=RED)
    # The pipe up to its lamp
    p.tube("Steel", [(0.085, 0.255, 0.04), (0.085, 0.62, 0.04)], 0.012, 10)
    p.cyl("DarkSteel", (0.085, 0.27, 0.04), 0.019, 0.025, "y", 16, 0.003)
    for y in (0.4, 0.55):
        p.box("DarkSteel", (0.062, y - 0.009, 0.0), (0.108, y + 0.009, 0.056), 0.003, 2)
    # The lamp, caged
    top = 0.7
    p.box("DarkSteel", (-0.125, top - 0.075, 0.0), (0.125, top + 0.075, 0.045), 0.01, 3)
    with p.part("lamp", (0.0, top, 0.045)):
        p.lathe("Own", [(0.0, 0.055), (0.03, 0.052), (0.05, 0.038), (0.056, 0.015), (0.056, 0.0), (0.0, 0.0)], (0.0, top, 0.045), "z", 28, oval=(1.7, 0.9))
    for s in (-0.055, 0.0, 0.055):
        p.tube("Steel", [(s, top - 0.064, 0.042), (s, top - 0.06, 0.088), (s, top, 0.112), (s, top + 0.06, 0.088), (s, top + 0.064, 0.042)], 0.0038, 8, bend=0.015)
    p.tube("Steel", [(-0.11, top, 0.042), (-0.1, top, 0.088), (0.0, top, 0.108), (0.1, top, 0.088), (0.11, top, 0.042)], 0.0038, 8, bend=0.02)
    return [p]

def beacon():
    """The turning lamp in the ceiling, hung from y = 0."""
    p = Fitting("airlock_beacon", 4)
    p.cyl("DarkSteel", (0, -0.012, 0), 0.105, 0.024, "y", 32, 0.004)
    p.lathe("Steel", [(0.0, -0.024), (0.085, -0.024), (0.085, -0.05), (0.076, -0.058), (0.0, -0.058)], (0, 0, 0), "y", 32)
    for k in range(4):
        a = math.radians(45 + 90 * k)
        p.bolt("Steel", (math.cos(a) * 0.092, -0.027, math.sin(a) * 0.092), "y", 0.007, 0.006)
    with p.part("lamp", (0, -0.058, 0)):
        p.lathe("Own", [(0.0, -0.158), (0.03, -0.155), (0.055, -0.142), (0.067, -0.118), (0.068, -0.058), (0.0, -0.058)], (0, 0, 0), "y", 32)
    # Its guard
    for k in range(4):
        a = math.radians(90 * k)
        c, s = math.cos(a), math.sin(a)
        p.tube("Steel", [(c * 0.088, -0.024, s * 0.088), (c * 0.088, -0.13, s * 0.088), (c * 0.045, -0.178, s * 0.045), (0, -0.182, 0)], 0.0038, 8, bend=0.02)
    p.tube("Steel", [(math.cos(math.radians(a)) * 0.088, -0.095, math.sin(math.radians(a)) * 0.088) for a in range(0, 360, 15)], 0.0036, 8, closed=True)
    return [p]

def vent():
    """Where the air comes in and goes out, low on a wall, its middle at the origin."""
    p = Fitting("airlock_vent", 5)
    w, h, d = 0.92, 0.44, 0.13
    p.box("DarkSteel", (-w / 2, -h / 2, 0), (w / 2, h / 2, 0.03), 0.004, 2)
    # Frame
    for lo, hi in (((-w / 2, -h / 2), (-w / 2 + 0.05, h / 2)), ((w / 2 - 0.05, -h / 2), (w / 2, h / 2)), ((-w / 2 + 0.05, h / 2 - 0.05), (w / 2 - 0.05, h / 2)),
                   ((-w / 2 + 0.05, -h / 2), (w / 2 - 0.05, -h / 2 + 0.05))):
        p.box("Enamel", (*lo, 0.02), (*hi, d), 0.006, 2, tint=RIM)
    p.box("Enamel", (-0.02, -h / 2 + 0.05, 0.03), (0.02, h / 2 - 0.05, d - 0.012), 0.003, tint=RIM)
    p.box("DarkPlastic", (-w / 2 + 0.05, -h / 2 + 0.05, 0.03), (w / 2 - 0.05, h / 2 - 0.05, 0.034), 0)
    # Its slats, tipped down
    n = 7
    for k in range(n):
        y = -h / 2 + 0.05 + (h - 0.1) * (k + 0.5) / n
        for x0, x1 in ((-w / 2 + 0.048, -0.018), (0.018, w / 2 - 0.048)):
            p.prism("Steel", [(0.045, y + 0.022), (0.05, y + 0.026), (d - 0.012, y - 0.018), (d - 0.017, y - 0.022)], "x", x0, x1, 0)
    for x in (-w / 2 + 0.025, w / 2 - 0.025):
        for y in (-h / 2 + 0.025, 0, h / 2 - 0.025):
            p.bolt("DarkSteel", (x, y, d + 0.002), "z", 0.009, 0.007)
    return [p]

def pipes():
    """A metre of the two pipes along the top of a wall, clamped to it. Drawn as long as it is wanted."""
    p = Fitting("airlock_pipes", 6)
    for y, z, r, tint in ((0.0, 0.075, 0.05, (0.8, 0.82, 0.84)), (-0.13, 0.055, 0.032, (1.1, 0.72, 0.1))):
        p.cyl("Enamel", (0, y, z), r, 1.0, "x", 20, tint=tint)
    return [p]

def clamp():
    """What holds them to the wall."""
    p = Fitting("airlock_clamp", 7)
    p.box("DarkSteel", (-0.022, -0.19, 0.0), (0.022, 0.075, 0.012), 0.003, 2)
    for y, z, r in ((0.0, 0.075, 0.05), (-0.13, 0.055, 0.032)):
        p.lathe("Steel", [(r, -0.016), (r + 0.007, -0.016), (r + 0.007, 0.016), (r, 0.016)], (0, y, z), "x", 24)
        p.box("Steel", (-0.016, y - 0.014, 0.008), (0.016, y + 0.014, z - r + 0.002), 0)
    return [p]

def bottles():
    """Two bottles of air in their rack on a wall, piped together. It stands on y = 0."""
    p = Fitting("airlock_bottles", 8)
    p.box("DarkSteel", (-0.31, 0.06, 0.0), (0.31, 1.62, 0.02), 0.004, 2)
    p.box("DarkSteel", (-0.31, 0.0, 0.0), (0.31, 0.07, 0.3), 0.006, 2)
    for x in (-0.145, 0.145):
        z = 0.155
        p.lathe("Enamel", [(0.0, 0.07), (0.1, 0.07), (0.118, 0.085), (0.118, 1.1), (0.112, 1.16), (0.092, 1.215), (0.06, 1.25), (0.034, 1.262), (0.034, 1.3), (0.0, 1.3)], (x, 0, z), "y", 32,
                tint=(0.72, 0.76, 0.78))
        p.lathe("Enamel", [(0.1186, 0.96), (0.1196, 0.965), (0.1196, 1.055), (0.1186, 1.06)], (x, 0, z), "y", 32, tint=(0.1, 0.32, 0.6))
        # Its valve, a wheel on it
        p.cyl("Steel", (x, 1.325, z), 0.02, 0.05, "y", 16, 0.003)
        p.cyl("Steel", (x, 1.33, z - 0.045), 0.011, 0.07, "z", 12, 0.002)
        p.tube("Paint", [(x + math.cos(math.radians(a)) * 0.036, 1.372, z + math.sin(math.radians(a)) * 0.036) for a in range(0, 360, 20)], 0.006, 8, closed=True, tint=RED)
        p.cyl("Steel", (x, 1.36, z), 0.006, 0.03, "y", 10)
        for a in (0, 90):
            with p.at((x, 1.372, z), yaw=a):
                p.box("Paint", (-0.036, -0.003, -0.004), (0.036, 0.003, 0.004), 0, tint=RED)
        p.tube("Steel", [(x, 1.33, z - 0.08), (x, 1.5, z - 0.08)], 0.009, 10)
    # Straps across them
    for y in (0.36, 0.88):
        pts = [(-0.29, y, 0.02), (-0.275, y, 0.15), (-0.2, y, 0.262), (-0.145, y, 0.276), (-0.05, y, 0.24), (0.05, y, 0.24), (0.145, y, 0.276), (0.2, y, 0.262), (0.275, y, 0.15), (0.29, y, 0.02)]
        for a, b in zip(pts, pts[1:]):
            p.prism("Steel", [(a[0], a[2]), (b[0], b[2]), (b[0], b[2] + 0.006), (a[0], a[2] + 0.006)], "y", y - 0.022, y + 0.022, 0)
        p.box("DarkSteel", (-0.03, y - 0.03, 0.238), (0.03, y + 0.03, 0.262), 0.004, 2)
    # The pipe that joins them, its gauge, and the way up
    p.tube("Steel", [(-0.145, 1.5, 0.075), (0.145, 1.5, 0.075)], 0.013, 10)
    p.tube("Steel", [(0.0, 1.5, 0.075), (0.0, 1.66, 0.075)], 0.011, 10)
    p.cyl("DarkSteel", (0.0, 1.5, 0.095), 0.034, 0.04, "z", 24, 0.003)
    p.cyl("Enamel", (0.0, 1.5, 0.116), 0.029, 0.004, "z", 24, tint=(1.15, 1.13, 1.05))
    with p.at((0.0, 1.5, 0.119), roll=-38):
        p.box("DarkPlastic", (-0.0014, -0.006, 0), (0.0014, 0.023, 0.001), 0)
    return [p]

def grate():
    """A tile of the floor's grating, a metre by a metre, its top at y = 0."""
    p = Fitting("airlock_grate", 9)
    e = 0.5
    p.box("DarkPlastic", (-e + 0.002, -0.012, -e + 0.002), (e - 0.002, -0.011, e - 0.002), 0)
    for lo, hi in (((-e, -e), (e, -e + 0.03)), ((-e, e - 0.03), (e, e)), ((-e, -e + 0.03), (-e + 0.03, e - 0.03)), ((e - 0.03, -e + 0.03), (e, e - 0.03))):
        p.box("Steel", (lo[0], -0.012, lo[1]), (hi[0], 0.0, hi[1]), 0)
    n = 22
    for k in range(n):
        x = -e + 0.03 + (2 * e - 0.06) * (k + 0.5) / n
        p.box("Steel", (x - 0.007, -0.011, -e + 0.028), (x + 0.007, -0.0005, e - 0.028), 0)
    for k in range(1, 5):
        z = -e + 2 * e * k / 5
        p.box("DarkSteel", (-e + 0.028, -0.011, z - 0.006), (e - 0.028, -0.003, z + 0.006), 0)
    return [p]

def rail():
    """A grab rail on a wall, its middle at the origin."""
    p = Fitting("airlock_rail", 10)
    p.tube("Enamel", [(-0.5, 0, 0.004), (-0.5, 0, 0.075), (0.5, 0, 0.075), (0.5, 0, 0.004)], 0.017, 14, bend=0.045, tint=YELLOW)
    for x in (-0.5, 0.5):
        p.cyl("DarkSteel", (x, 0, 0.005), 0.038, 0.01, "z", 22, 0.002)
        for y in (-0.025, 0.025):
            p.bolt("Steel", (x, y, 0.012), "z", 0.005, 0.004)
    return [p]

export([station, beacon, vent, pipes, clamp, bottles, grate, rail], "airlock")
