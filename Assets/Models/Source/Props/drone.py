"""The support drone, in the pieces it moves in, and the inside of its dock"""

import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from proplib import Prop, export  # noqa: E402
from skin import Skin  # noqa: E402

OCHRE = (0.74, 0.64, 0.4)
OCHRE_DARK = (0.5, 0.44, 0.29)
RUBBER = (0.6, 0.6, 0.6)

def hull():
    """The body, its nose towards -z; a well on its back for the fans."""
    p = Prop("drone_hull", 1)
    # The tray: chined underneath, blunt at the nose
    p.prism("Enamel", [(-0.215, -0.018), (-0.165, -0.056), (0.165, -0.056), (0.205, -0.03), (0.205, 0.018), (-0.215, 0.018)], "x", -0.1, 0.1, 0.007, 2, tint=OCHRE)
    # The nose block, sloped, and the tail block, either side of the well
    p.prism("Enamel", [(-0.2135, 0.016), (-0.035, 0.016), (-0.035, 0.064), (-0.14, 0.064), (-0.198, 0.042)], "x", -0.098, 0.098, 0.006, 2, tint=OCHRE)
    p.prism("Enamel", [(0.172, 0.016), (0.203, 0.016), (0.196, 0.062), (0.172, 0.062)], "x", -0.098, 0.098, 0.005, 2, tint=OCHRE)
    for s in (-1, 1):
        p.box("Enamel", (s * 0.09, 0.016, -0.04), (s * 0.0985, 0.0615, 0.176), 0.002, tint=OCHRE)
        # Hip housings
        for z in (-0.135, 0.135):
            p.cyl("DarkSteel", (s * 0.106, -0.004, z), 0.034, 0.066, "y", 20, 0.004)
            p.cyl("Steel", (s * 0.106, 0.032, z), 0.02, 0.008, "y", 12, 0.002)
        # A grab rail and its feet
        p.tube("DarkSteel", [(s * 0.1, 0.006, -0.075), (s * 0.119, 0.006, -0.07), (s * 0.119, 0.006, 0.07), (s * 0.1, 0.006, 0.075)], 0.0045, 8, bend=0.012)
        # Panel edges and their screws
        p.box("DarkPlastic", (s * 0.0995, -0.036, -0.07), (s * 0.1008, -0.012, 0.07), 0.0005)
        for z in (-0.06, 0.0, 0.06):
            p.bolt("Steel", (s * 0.1012, -0.024, z), "x", 0.0035, 0.002)
        # Bumper
        p.box("DarkPlastic", (s * 0.03, -0.028, -0.228), (s * 0.096, 0.004, -0.212), 0.004)
        # Tail lamps
        p.cyl("Screen", (s * 0.07, 0.03, 0.2), 0.007, 0.006, "z", 12, tint=(1.0, 0.3, 0.25))
    # The well's floor, what runs the fans, and its cables
    p.box("DarkPlastic", (-0.09, 0.0165, -0.036), (0.09, 0.02, 0.173), 0.0005)
    p.box("DarkSteel", (-0.014, 0.02, 0.0), (0.014, 0.05, 0.05), 0.003)
    for s in (-1, 1):
        p.tube("DarkPlastic", [(s * 0.01, 0.03, 0.05), (s * 0.02, 0.026, 0.09), (s * 0.012, 0.024, 0.16)], 0.003, 6, bend=0.02)
    # Underneath: a skid plate
    p.prism("DarkSteel", [(-0.15, -0.0555), (0.15, -0.0555), (0.13, -0.063), (-0.13, -0.063)], "x", -0.07, 0.07, 0.002)
    for x in (-0.055, 0.055):
        for z in (-0.12, 0.12):
            p.bolt("Steel", (x, -0.0635, z), "y", 0.005, 0.003)
    # The collar the neck comes up out of
    p.cyl("DarkSteel", (0, 0.07, -0.1), 0.027, 0.016, "y", 24, 0.003)
    p.cyl("DarkPlastic", (0, 0.079, -0.1), 0.021, 0.006, "y", 24, 0.001)
    # The whip aerial on the tail
    p.cyl("DarkSteel", (0.082, 0.068, 0.186), 0.007, 0.014, "y", 12, 0.002)
    p.cyl("DarkPlastic", (0.082, 0.135, 0.186), 0.0028, 0.13, "y", 8, r2=0.0016)
    return p

def lid(name, s):
    """Half of the cover over the well, hinged along the hull's side."""
    p = Prop(name, 2)
    # From its hinge at 0
    outline = [(0.0, -0.0005), (0.0, 0.0085), (-s * 0.012, 0.012), (-s * 0.089, 0.012), (-s * 0.089, 0.0045), (-s * 0.006, 0.0045)]
    p.prism("Enamel", outline, "z", -0.1025, 0.1025, 0.0015, tint=OCHRE_DARK)
    for z in (-0.07, 0.07):
        p.cyl("DarkSteel", (0, 0.003, z), 0.0045, 0.03, "z", 10)
    for k in range(5):
        z = -0.05 + k * 0.025
        p.box("DarkPlastic", (-s * 0.03, 0.0118, z - 0.004), (-s * 0.075, 0.0126, z + 0.004), 0.0)
    return p

def fan():
    """A ducted fan standing on its hinge, blowing back along +z; the duct's middle 0.047 above the hinge."""
    p = Prop("drone_fan", 3)
    ring = []
    for k in range(13):
        a = math.pi * 2 * k / 12
        ring.append((0.0375 + 0.0035 * math.cos(a), 0.012 * math.sin(a)))
    p.lathe("DarkPlastic", ring, (0, 0.047, 0), "z", 28, sharp=60)
    # Its stator
    p.cyl("DarkSteel", (0, 0.047, 0.004), 0.009, 0.014, "z", 14, 0.002)
    for k in range(3):
        with p.at((0, 0.047, 0.007), roll=90 + k * 120):
            p.box("DarkSteel", (0.006, -0.0015, -0.002), (0.037, 0.0015, 0.002), 0.0005)
    p.box("DarkSteel", (-0.008, -0.004, -0.005), (0.008, 0.008, 0.005), 0.002)
    p.cyl("Steel", (0, 0, 0), 0.0045, 0.03, "x", 10)
    return p

def blades():
    """Its screw, turning about z."""
    p = Prop("drone_screw", 4)
    p.lathe("Steel", [(0.0, -0.010), (0.005, -0.008), (0.0075, -0.003), (0.0075, 0.003), (0.0, 0.003)], (0, 0, 0), "z", 14)
    for k in range(5):
        with p.at((0, 0, 0), roll=k * 72):
            p.box("Steel", (0.005, -0.0065, -0.001), (0.0325, 0.0065, 0.001), 0.0004, pitch=0.0, yaw=0.0)
    return p

def neck():
    """The rod the head stands on, hanging from the head's pivot."""
    p = Prop("drone_neck", 5)
    p.cyl("Steel", (0, -0.1, 0), 0.0125, 0.2, "y", 18, 0.001)
    p.cyl("DarkSteel", (0, -0.012, 0), 0.0185, 0.02, "y", 20, 0.003)
    p.tube("DarkPlastic", [(0.0145, -0.02, 0.006), (0.0165, -0.08, 0.009), (0.0145, -0.19, 0.006)], 0.0032, 6, bend=0.03)
    return p

def head():
    """The camera, looking along -z, about its pivot. The lens's glow and the lamp's are the game's."""
    p = Prop("drone_head", 6)
    outline = [(-0.078, 0.004), (-0.078, 0.058), (-0.06, 0.074), (0.024, 0.074), (0.036, 0.058), (0.036, 0.012), (0.022, 0.0)]
    p.prism("DarkPlastic", outline, "x", -0.056, 0.056, 0.006, 2)
    # Its hood
    p.prism("Enamel", [(-0.1, 0.071), (-0.096, 0.08), (0.03, 0.08), (0.034, 0.071)], "x", -0.06, 0.06, 0.003, 2, tint=OCHRE)
    for s in (-1, 1):
        p.prism("Enamel", [(-0.098, 0.074), (0.012, 0.074), (0.0, 0.05), (-0.086, 0.05)], "x", s * 0.0555, s * 0.06, 0.0015, tint=OCHRE)
        # The yoke it nods in
        p.box("DarkSteel", (s * 0.058, -0.012, -0.014), (s * 0.066, 0.028, 0.014), 0.003)
        p.cyl("Steel", (s * 0.0675, 0.014, 0), 0.008, 0.004, "x", 12, 0.001)
    p.box("DarkSteel", (-0.066, -0.016, -0.014), (0.066, -0.008, 0.014), 0.003)
    # The big lens in its barrel
    p.lathe("DarkSteel", [(0.0, 0.0), (0.0295, 0.0), (0.0295, 0.026), (0.026, 0.029), (0.0235, 0.029), (0.0215, 0.014), (0.0, 0.014)], (0, 0.035, -0.074), "z", 28, pitch=180)
    p.lathe("Glazing", [(0.0, 0.0), (0.0214, 0.0), (0.0214, 0.0), (0.014, 0.005), (0.0, 0.007)], (0, 0.035, -0.087), "z", 24, pitch=180)
    # A second eye, small, and the lamp's housing
    p.lathe("DarkSteel", [(0.0, 0.0), (0.0095, 0.0), (0.0095, 0.012), (0.007, 0.013), (0.0065, 0.006), (0.0, 0.006)], (-0.043, 0.052, -0.077), "z", 16, pitch=180)
    p.cyl("Glazing", (-0.043, 0.052, -0.084), 0.0062, 0.002, "z", 14)
    p.box("Steel", (0.0285, 0.043, -0.088), (0.0555, 0.066, -0.076), 0.0025)
    # What is on its back
    p.box("DarkSteel", (-0.03, 0.02, 0.034), (0.03, 0.055, 0.042), 0.002)
    for k in range(4):
        p.box("DarkPlastic", (-0.024, 0.025 + k * 0.008, 0.0415), (0.024, 0.028 + k * 0.008, 0.0432), 0.0)
    return p

def hip():
    p = Prop("drone_hip", 7)
    p.lathe("DarkSteel", [(0.0, -0.022), (0.013, -0.02), (0.021, -0.011), (0.0235, 0.0), (0.021, 0.011), (0.013, 0.02), (0.0, 0.022)], (0, 0, 0), "x", 20)
    p.cyl("Steel", (0, 0, 0), 0.0085, 0.05, "x", 12, 0.001)
    return p

def thigh(long=0.15):
    """From the hip at 0 down to the knee."""
    p = Prop("drone_thigh", 8)
    for s in (-1, 1):
        p.prism("DarkSteel", [(-0.016, 0.006), (0.016, 0.006), (0.0115, -long), (0.004, -long - 0.012), (-0.004, -long - 0.012), (-0.0115, -long)], "x", s * 0.013, s * 0.018, 0.001)
    # Its cover
    p.prism("Enamel", [(-0.0135, -0.03), (0.0135, -0.03), (0.0105, -long + 0.026), (-0.0105, -long + 0.026)], "x", -0.0215, 0.0215, 0.005, 2, tint=OCHRE)
    # The knee, and the ram that works it
    p.cyl("Steel", (0, -long, 0), 0.0125, 0.044, "x", 16, 0.002)
    p.cyl("DarkPlastic", (0, -long * 0.42, 0.0195), 0.0062, 0.07, "y", 12, 0.001)
    p.cyl("Steel", (0, -long * 0.75, 0.0175), 0.0032, 0.05, "y", 8)
    return p

def shin(long=0.13):
    """From the knee at 0 down to the ankle."""
    p = Prop("drone_shin", 9)
    p.prism("Enamel", [(-0.0115, -0.004), (0.0115, -0.004), (0.0085, -long + 0.02), (-0.0085, -long + 0.02)], "x", -0.0095, 0.0095, 0.003, 2, tint=OCHRE)
    p.box("DarkSteel", (-0.0085, -long - 0.004, -0.0085), (0.0085, -long + 0.026, 0.0085), 0.002)
    p.cyl("DarkSteel", (0, 0, 0), 0.0135, 0.02, "x", 16, 0.002)
    p.cyl("Steel", (0, -long, 0), 0.009, 0.03, "x", 14, 0.001)
    p.tube("DarkPlastic", [(0.011, -0.012, 0.006), (0.0125, -0.06, 0.009), (0.0105, -long + 0.012, 0.004)], 0.0024, 6, bend=0.02)
    return p

def fork(long=0.066):
    """The arm a wheel is on, from the ankle at 0 down to its hub."""
    p = Prop("drone_fork", 10)
    for s in (-1, 1):
        p.prism("DarkSteel", [(-0.0075, 0.006), (0.0075, 0.006), (0.0095, -long), (0.0, -long - 0.011), (-0.0095, -long)], "x", s * 0.0215, s * 0.0255, 0.0008)
        p.cyl("Steel", (s * 0.018, 0, 0), 0.0068, 0.012, "x", 12, 0.0008)
    return p

def wheel():
    """Its axle along x."""
    p = Prop("drone_wheel", 11)
    tyre = [(0.034, -0.0165), (0.045, -0.0175), (0.049, -0.0135), (0.05, 0.0), (0.049, 0.0135), (0.045, 0.0175), (0.034, 0.0165)]
    p.lathe("DarkPlastic", tyre + [tyre[0]], (0, 0, 0), "x", 36, tint=RUBBER, sharp=50)
    for k in range(18):
        with p.at((0, 0, 0), pitch=k * 20):
            for s in (-1, 1):
                p.box("DarkPlastic", (s * 0.002, 0.0485, -0.0028), (s * 0.015, 0.0515, 0.0028), 0.0006, tint=RUBBER, yaw=s * 22)
    p.cyl("DarkSteel", (0, 0, 0), 0.0345, 0.02, "x", 28, 0.002)
    for s in (-1, 1):
        for k in range(6):
            a = k * math.pi / 3
            p.cyl("Steel", (s * 0.0105, math.cos(a) * 0.022, math.sin(a) * 0.022), 0.0038, 0.003, "x", 10)
        p.cyl("Steel", (s * 0.0105, 0, 0), 0.0095, 0.02, "x", 14, 0.002)
    return p

def toe():
    """A gripping toe, from the ankle at 0 out along -z, flat."""
    p = Prop("drone_toe", 12)
    p.prism("DarkSteel", [(0.004, 0.006), (-0.05, 0.002), (-0.056, -0.006), (-0.05, -0.0075), (0.004, -0.005)], "x", -0.0052, 0.0052, 0.0012)
    p.prism("DarkPlastic", [(-0.024, -0.005), (-0.053, -0.0075), (-0.05, -0.0125), (-0.027, -0.0105)], "x", -0.0085, 0.0085, 0.0015, tint=RUBBER)
    p.prism("Steel", [(-0.053, 0.0005), (-0.064, -0.0085), (-0.066, -0.0135), (-0.057, -0.0095), (-0.051, -0.006)], "x", -0.003, 0.003, 0.0006)
    return p

def models():
    return [hull(), lid("drone_lid_l", -1), lid("drone_lid_r", 1), fan(), blades(), neck(), head(), hip(), thigh(), shin(), fork(), wheel(), toe()]

# Its paint
SAND = (0.44, 0.385, 0.27)
CHARCOAL = (0.035, 0.037, 0.04)
ORANGE = (0.62, 0.17, 0.02)
CREAM = (0.62, 0.6, 0.53)

def paint(s):
    s.finish("Enamel", SAND, 0.0, 0.52, worn=(0.3, 0.3, 0.3), wear=0.7, worn_metal=0.8, worn_rough=0.4)
    s.finish("DarkSteel", (0.05, 0.052, 0.055), 0.55, 0.44, worn=(0.3, 0.3, 0.31), wear=0.75, worn_metal=0.9, worn_rough=0.32, grain=("turned", 1100, 0.00002))
    s.finish("Steel", (0.36, 0.36, 0.37), 0.85, 0.3, worn=(0.55, 0.55, 0.56), wear=0.3, worn_metal=0.95, worn_rough=0.24, grain=("turned", 1300, 0.000015))
    s.finish("DarkPlastic", (0.026, 0.027, 0.029), 0.0, 0.7, worn=(0.07, 0.07, 0.072), wear=0.35, worn_metal=0.0, worn_rough=0.6, grain=("stipple", 900, 0.00006))
    s.finish("Glazing", (0.006, 0.007, 0.01), 0.0, 0.06)
    s.finish("Screen", (0.5, 0.03, 0.02), 0.0, 0.2)
    s.bake(2048)
    hull, enamel = s.piece("drone_hull"), s.kind("Enamel")
    # A dark belly, the line it meets the shell on, and the shut lines of its panels
    s.fill(hull & enamel & (s.y < -0.02), CHARCOAL)
    s.line(hull & enamel, s.y + 0.02, 0.0009)
    for z in (-0.095, 0.115):
        s.line(hull & enamel & (s.y > -0.02), s.z - z, 0.0009)
    s.line(hull & enamel & (s.y > 0.05), s.z + 0.15, 0.0009)
    # The nose's band
    s.fill(hull & enamel & (s.z < -0.17) & (s.z > -0.182) & (s.y > -0.02), ORANGE)
    for side in (-1, 1):
        flank = hull & enamel & (s.nx * side > 0.9)
        s.words(flank, "CIRRA", lambda x, y, z, side=side: (-side * (z - 0.045), y - 0.0385), 0.022, CHARCOAL)
        s.words(flank, "SD-4", lambda x, y, z, side=side: (-side * (z + 0.045), y + 0.0005), 0.013, CREAM)
        s.words(flank, "12 KG", lambda x, y, z, side=side: (-side * (z - 0.05), y + 0.0005), 0.009, CREAM)
    # Its covers: striped where they open, and what is under them
    for name, side in (("drone_lid_l", -1), ("drone_lid_r", 1)):
        top = s.piece(name) & enamel & (s.ny > 0.7)
        s.stripes(top & (abs(s.z) > 0.083), s.x + s.z, 0.016, (0.55, 0.36, 0.02), CHARCOAL)
        s.words(top, "KEEP CLEAR", lambda x, y, z, side=side: (-side * z, -side * (x + side * 0.019)), 0.0095, CHARCOAL)
    head = s.piece("drone_head") & enamel
    s.fill(head & (s.z < -0.086), ORANGE)
    s.line(head & (s.ny > 0.7), s.z - 0.005, 0.0009)
    for side in (-1, 1):
        s.words(head & (s.nx * side > 0.9), "CIRRA", lambda x, y, z, side=side: (-side * (z + 0.043), y - 0.0635), 0.0105, CHARCOAL)
    s.words(head & (s.ny > 0.7), "SD-4", lambda x, y, z: (x, -(z + 0.03)), 0.02, CHARCOAL)
    s.fill(s.piece("drone_thigh") & enamel & (s.y < -0.108), CHARCOAL)
    s.fill(s.piece("drone_shin") & enamel & (s.y > -0.034) & (s.y < -0.022), ORANGE)
    # Ground dust, thickest at the foot
    for name, top, bottom in (("drone_wheel", 1.0, 0.5), ("drone_toe", 0.02, -0.02), ("drone_fork", 0.0, -0.08), ("drone_shin", -0.03, -0.15)):
        s.dust(s.piece(name), top, bottom, 0.35)
    s.dust(hull, -0.02, -0.07, 0.3)
    s.save("drone")

if __name__ == "__main__":
    export([models], "drone", lambda made: paint(Skin(made)))
