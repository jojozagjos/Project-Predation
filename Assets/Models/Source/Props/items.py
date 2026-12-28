"""What is carried (Game/Items/ItemAppearance.cpp)"""

import math
import os
import sys
from contextlib import nullcontext

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from parts import *  # noqa: E402,F403
from proplib import Prop, export  # noqa: E402
from stone import crystals, lump  # noqa: E402

OLIVE = (0.3, 0.33, 0.22)
ORANGE = (1.0, 0.5, 0.14)
BRASS = (0.95, 0.78, 0.42)
COPPER = (0.85, 0.5, 0.3)
AMBER = (0.9, 0.58, 0.14)
MACHINE = (0.3, 0.45, 0.5)

def label(p, page, x0, x1, z0, z1, y):
    """A printed label lying on a top."""
    p.card(page, ((x0 + x1) / 2, y - 0.0004, (z0 + z1) / 2), x1 - x0, z1 - z0, 0.0011, flat=True)

def containers():
    a = Prop("item_sample_container", 1)
    # A jar for samples
    a.cyl("Glass", (0, 0, 0), 0.062, 0.17, seg=28)
    for s in (-1, 1):
        with a.part("lid", (0, 0.074, 0)) if s > 0 else nullcontext():
            a.lathe("DarkPlastic", [(0.0, s * 0.072), (0.07, s * 0.072), (0.078, s * 0.08), (0.08, s * 0.1), (0.074, s * 0.112), (0.0, s * 0.112)][::s], seg=28)
        a.cyl("Steel", (0, s * 0.07, 0), 0.0675, 0.008, seg=28)
    for k in range(3):
        an = math.radians(k * 120 + 30)
        a.cyl("Steel", (0.07 * math.cos(an), 0, 0.07 * math.sin(an)), 0.005, 0.15, seg=10)
    with a.part("lid", (0, 0.074, 0)):
        a.tube("DarkPlastic", [(-0.045, 0.108, 0), (-0.045, 0.126, 0), (0.045, 0.126, 0), (0.045, 0.108, 0)], 0.006, 8, bend=0.012)
    a.sheet("Print", 8, 1, lambda u, v: (math.sin((0.5 - u) * 1.0) * 0.0632, 0.02 - v * 0.05, -math.cos((0.5 - u) * 1.0) * 0.0632), page="tag_sample")

    b = Prop("item_scrubber_cartridge", 2)
    b.cyl("Plastic", (0, 0, 0), 0.056, 0.2, seg=26, tint=(0.95, 1.05, 1.15))
    b.cyl("DarkSteel", (0, 0.1, 0), 0.05, 0.006, seg=26)
    for y in (-0.11, 0.11):
        with b.part("cap", (0, 0.1, 0)) if y > 0 else nullcontext():
            b.cyl("DarkPlastic", (0, y * 0.98, 0), 0.0635, 0.022, seg=26, bevel=0.004)
    for q in range(16):
        an = 2 * math.pi * q / 16
        b.cyl("Steel", (0.0575 * math.cos(an), 0, 0.0575 * math.sin(an)), 0.0018, 0.2, seg=5)
    with b.part("cap", (0, 0.1, 0)):
        b.tube("DarkPlastic", [(-0.03, 0.115, 0), (-0.03, 0.128, 0), (0.03, 0.128, 0), (0.03, 0.115, 0)], 0.005, 8, bend=0.008)

    c = Prop("item_fuel_can", 3)
    w, h, d = 0.16, 0.42, 0.32
    red = (0.8, 0.1, 0.06)
    top = 0.15
    c.prism("Plastic", [(-d / 2, -h / 2), (-d / 2, top - 0.04), (-d / 2 + 0.05, top), (d / 2 - 0.02, top), (d / 2, top - 0.02), (d / 2, -h / 2)], "x", -w / 2, w / 2, 0.022, 3, tint=red)
    for s in (-1, 1):  # The cross pressed in its sides
        for an in (-38, 38):
            with c.at((s * (w / 2 - 0.002), -0.035, 0.0), pitch=an):
                c.box("Plastic", (-0.005, -0.012, -0.15), (0.005, 0.012, 0.15), 0.004, 2, tint=red)
        c.tube("Plastic", [(s * 0.045, top - 0.006, 0.1), (s * 0.045, top + 0.045, 0.085), (s * 0.045, top + 0.045, -0.04), (s * 0.045, top - 0.006, -0.055)], 0.01, 8, bend=0.02, tint=red)
    c.lathe("Plastic", [(0.0, 0.0), (0.034, 0.0), (0.03, 0.014), (0.0, 0.014)], (0, top - 0.028, -0.128), seg=18, pitch=-35, tint=red)
    c.tube("Plastic", [(0, top - 0.006, 0.1), (0, top + 0.045, 0.085), (0, top + 0.045, -0.04), (0, top - 0.006, -0.055)], 0.011, 8, bend=0.02, tint=red)
    with c.at((0, top - 0.008, -0.125), pitch=-35):
        c.cyl("DarkSteel", (0, 0.018, 0), 0.026, 0.03, seg=20, bevel=0.003)
        with c.part("cap", (0, top - 0.008 + 0.0246, -0.125 - 0.0172)):
            c.lathe("DarkPlastic", [(0.0, 0.03), (0.032, 0.03), (0.034, 0.05), (0.03, 0.056), (0.0, 0.056)], seg=22, ripple=lambda a_, y: 1 + 0.03 * math.cos(a_ * 11))
    c.prism("Paint", [(-0.03, -0.1), (0.03, -0.1), (0.0, -0.045)], "z", -d / 2 - 0.0012, -d / 2 + 0.001, 0.0006, tint=(1.0, 1.1, 0.5))

    e = Prop("item_battery", 4)
    e.cyl("Plastic", (0, -0.006, 0), 0.0405, 0.135, seg=24, tint=(0.75, 0.62, 0.2))
    e.cyl("DarkPlastic", (0, -0.077, 0), 0.0445, 0.024, seg=24, bevel=0.004)
    e.cyl("DarkPlastic", (0, 0.065, 0), 0.0445, 0.026, seg=24, bevel=0.004)
    e.cyl("Steel", (0, 0.081, 0), 0.018, 0.012, seg=18, bevel=0.002, tint=BRASS)
    e.cyl("DarkPlastic", (0, 0.028, 0), 0.0412, 0.01, seg=24)
    # A cover over its contact until it is wanted
    with e.part("cap", (0, 0.079, 0)):
        e.lathe("DarkPlastic", [(0.0, 0.0785), (0.026, 0.0785), (0.026, 0.086), (0.022, 0.0895), (0.0, 0.0895)], seg=20)
        e.box("Plastic", (-0.006, 0.084, 0.018), (0.006, 0.0875, 0.036), 0.0015, tint=RED)
    e.sheet("Print", 8, 1, lambda u, v: (math.sin((0.5 - u) * 1.0) * 0.0417, 0.016 - v * 0.072, -math.cos((0.5 - u) * 1.0) * 0.0417), page="tag_battery")

    f = Prop("item_flare", 5)
    f.cyl("Plastic", (0, -0.015, 0), 0.0205, 0.15, seg=20, tint=(1.0, 0.36, 0.16))
    f.cyl("DarkPlastic", (0, -0.098, 0), 0.024, 0.024, seg=20, bevel=0.003)
    # Its cap is what it is struck with
    f.lathe("Own", [(0.0, 0.058), (0.0165, 0.058), (0.0165, 0.084), (0.013, 0.09), (0.0, 0.09)], seg=18)
    with f.part("cap", (0, 0.056, 0)):
        f.lathe("DarkPlastic", [(0.0, 0.056), (0.023, 0.056), (0.0245, 0.062), (0.0245, 0.1), (0.021, 0.109), (0.0, 0.109)], seg=24, ripple=lambda a_, y: 1 + (0.03 * math.cos(a_ * 12) if 0.06 < y < 0.102 else 0))
        f.cyl("Rubble", (0, 0.11, 0), 0.016, 0.003, seg=18, tint=(0.55, 0.3, 0.26))
    f.box("Paper", (-0.012, -0.06, -0.0213), (0.012, 0.02, -0.018), 0.001)
    f.tube("Steel", [(0, -0.11, -0.012), (0, -0.11, -0.02), (0, -0.1, -0.0235)], 0.0015, 5)
    return [a, b, c, e, f]

def electronics():
    out = []
    for name, seed, w, h, d, tint in (("item_data_drive", 10, 0.16, 0.05, 0.11, (0.34, 0.38, 0.42)), ("item_records_drive", 11, 0.14, 0.045, 0.1, AMBER)):
        # A drive in its shock case
        p = Prop(name, seed)
        x, y, z = w / 2, h / 2, d / 2
        p.box("Plastic", (-x + 0.005, -y + 0.004, -z + 0.004), (x - 0.005, y - 0.004, z - 0.004), 0.004, 2, tint=tint)
        for s in (-1, 1):
            for t in (-1, 1):
                p.box("DarkPlastic", (s * x - (0.028 if s > 0 else 0), -y, t * z - (0.02 if t > 0 else 0)), (s * x + (0.028 if s < 0 else 0), y, t * z + (0.02 if t < 0 else 0)), 0.006, 2)
            p.box("DarkPlastic", (-x + 0.024, s * (y - 0.005) - 0.0015, -0.0046), (x - 0.024, s * (y - 0.005) + 0.0015, -0.0014), 0)
        p.box("DarkPlastic", (-0.03, -0.01, -z + 0.001), (0.03, 0.01, -z + 0.006), 0.002)
        p.box("Steel", (-0.024, -0.005, -z), (0.024, 0.005, -z + 0.003), 0.001, tint=BRASS)
        with p.part("cover", (0, 0.0125, -z - 0.001)):
            p.box("DarkPlastic", (-0.034, -0.0125, -z - 0.0035), (0.034, 0.0135, -z - 0.0002), 0.0015, 2)
            p.box("Plastic", (-0.008, -0.0155, -z - 0.0045), (0.008, -0.0085, -z - 0.001), 0.001, tint=RED)
        label(p, "tag_drive" if name == "item_data_drive" else "tag_records", -0.04, 0.035, 0.003, 0.0475, y - 0.004)
        p.box("Own", (0.042, y - 0.0045, -0.006), (0.05, y - 0.003, 0.006), 0.0005)
        out.append(p)
    c = Prop("item_drive_coil", 12)
    # A coil wound on a spool, its ends in two flanges
    for s in (-1, 1):
        c.cyl("Steel", (0, 0, s * 0.118), 0.078, 0.014, "z", 8, bevel=0.003)
        c.cyl("DarkSteel", (0, 0, s * 0.127), 0.03, 0.008, "z", 18, bevel=0.002)
        for k in range(8):
            an = 2 * math.pi * (k + 0.5) / 8
            c.cyl("DarkSteel", (0.062 * math.cos(an), 0.062 * math.sin(an), s * 0.126), 0.005, 0.006, "z", 6)
    c.cyl("DarkPlastic", (0, 0, 0), 0.045, 0.23, "z", 20)
    turns = 15
    c.lathe("Steel", [(0.05, -0.108)] + [(0.0625 + (0.0035 if k % 2 else -0.0035), -0.105 + 0.21 * k / (2 * turns)) for k in range(2 * turns + 1)] + [(0.05, 0.108)], axis="z", seg=26, tint=COPPER)
    c.box("DarkPlastic", (-0.02, 0.06, -0.03), (0.02, 0.07, 0.03), 0.003, 2)
    for s in (-1, 1):
        c.cyl("Steel", (s * 0.009, 0.0715, 0), 0.0045, 0.004, "y", 6, tint=BRASS)
    with c.part("cover", (0.022, 0.07, 0)):
        c.box("DarkPlastic", (-0.022, 0.0695, -0.032), (0.022, 0.08, 0.032), 0.004, 2)
    e = Prop("item_sensor_array", 13)
    e.box("DarkPlastic", (-0.12, -0.02, -0.09), (0.12, 0.005, 0.09), 0.006, 2)
    e.box("Steel", (-0.112, 0.004, -0.082), (0.112, 0.008, 0.082), 0.002, tint=(0.5, 0.52, 0.54))
    for i in range(4):
        for j in range(3):
            x, z = -0.081 + i * 0.054, -0.052 + j * 0.052
            e.lathe("DarkSteel", [(0.0, 0.007), (0.021, 0.007), (0.021, 0.013), (0.017, 0.016), (0.015, 0.012), (0.0, 0.012)], (x, 0, z), seg=18)
            e.lathe("Own", [(0.0, 0.012), (0.0145, 0.012), (0.011, 0.018), (0.0, 0.021)], (x, 0, z), seg=14)
    for s in (-1, 1):
        e.box("Steel", (s * 0.1 - 0.012, -0.025, -0.07), (s * 0.1 + 0.012, -0.018, 0.07), 0.002)
    e.cyl("Steel", (0, -0.008, 0.091), 0.008, 0.008, "z", 14, tint=BRASS)
    with e.part("plug", (0, -0.008, 0.092)):
        e.cyl("DarkPlastic", (0, -0.008, 0.097), 0.012, 0.014, "z", 14, bevel=0.002)
    f = Prop("item_servo_pack", 14)
    f.box("DarkSteel", (-0.085, -0.055, -0.06), (0.085, -0.045, 0.065), 0.003)
    f.box("Plastic", (-0.08, -0.046, -0.052), (0.0, 0.05, 0.06), 0.008, 2, tint=AMBER)
    f.cyl("DarkSteel", (0.042, -0.002, 0.005), 0.043, 0.1, "z", 24, bevel=0.005)
    for k in range(5):
        f.cyl("Steel", (0.042, -0.002, -0.03 + k * 0.017), 0.0445, 0.004, "z", 24)
    f.cyl("Steel", (0.042, -0.002, -0.056), 0.009, 0.026, "z", 14)
    with f.part("gear", (0.042, -0.002, -0.064)):
        f.lathe("Steel", [(0.0, -0.068), (0.02, -0.068), (0.02, -0.06), (0.0, -0.06)], (0.042, -0.002, 0), "z", 24, ripple=lambda a_, y: 1 + 0.07 * math.cos(a_ * 12))
        f.box("Paint", (0.055, -0.004, -0.0695), (0.061, 0.0, -0.0675), 0, tint=YELLOW)
    f.box("DarkPlastic", (-0.06, 0.048, -0.03), (-0.02, 0.058, 0.04), 0.003, 2)
    f.tube("DarkPlastic", [(-0.04, 0.04, 0.058), (-0.04, 0.03, 0.067), (0.03, 0.03, 0.067), (0.04, 0.03, 0.055)], 0.0045, 8, bend=0.01)
    f.box("Paper", (-0.07, -0.02, -0.053), (-0.01, 0.02, -0.0515), 0)
    g = Prop("item_controller_board", 15)
    g.box("Plastic", (-0.085, -0.007, -0.055), (0.085, -0.005, 0.055), 0, tint=(0.14, 0.45, 0.2))
    for x, z, sx, sz, hh in ((-0.04, 0.01, 0.034, 0.034, 0.005), (0.02, 0.015, 0.026, 0.02, 0.004), (0.02, -0.018, 0.026, 0.02, 0.004), (0.058, 0.0, 0.016, 0.03, 0.004), (-0.04, -0.034, 0.04, 0.012, 0.004)):
        g.box("DarkPlastic", (x - sx / 2, -0.005, z - sz / 2), (x + sx / 2, -0.005 + hh, z + sz / 2), 0.0008)
    for k in range(6):
        g.cyl("Steel", (-0.072 + k * 0.011, 0.0, 0.045), 0.0042, 0.01, seg=10, tint=(0.8, 0.82, 0.85) if k % 2 else (0.4, 0.5, 0.75))
    for k in range(16):
        g.box("Steel", (-0.06 + k * 0.008 - 0.0025, -0.0062, -0.0555), (-0.06 + k * 0.008 + 0.0025, -0.004, -0.046), 0, tint=BRASS)
    for x, z in ((-0.08, -0.05), (0.08, -0.05), (-0.08, 0.05), (0.08, 0.05)):
        g.cyl("Steel", (x, -0.0045, z), 0.003, 0.002, seg=8)
    out += [c, e, f, g]
    for name, seed, tint in (("item_copy_unit", 16, OLIVE), ("item_archive_unit", 17, AMBER)):
        p = Prop(name, seed)
        w, h, d = 0.45, 0.3, 0.32
        p.box("Plastic", (-w / 2 + 0.01, -h / 2 + 0.012, -d / 2 + 0.004), (w / 2 - 0.01, h / 2 - 0.02, d / 2 - 0.004), 0.02, 3, tint=tint)
        p.box("DarkPlastic", (-w / 2 + 0.03, h / 2 - 0.024, -d / 2 + 0.03), (w / 2 - 0.03, h / 2 - 0.014, d / 2 - 0.03), 0.004, 2)
        p.box("Own", (-0.15, h / 2 - 0.0145, -0.09), (0.05, h / 2 - 0.0135, 0.01), 0)
        for k in range(5):
            p.box("DarkSteel", (-0.14 + k * 0.037, h / 2 - 0.0142, -0.082), (-0.112 + k * 0.037, h / 2 - 0.0122, 0.002), 0.0005)
        with p.part("panel", (0, h / 2 - 0.013, 0.02)):
            p.box("Steel", (-0.16, h / 2 - 0.0118, -0.1), (0.06, h / 2 - 0.0075, 0.02), 0.002, tint=(0.6, 0.62, 0.64))
            p.box("DarkPlastic", (-0.14, h / 2 - 0.0082, -0.09), (0.04, h / 2 - 0.0066, -0.08), 0)
        for s in (-1, 1):
            for z in (-1, 1):
                p.box("DarkPlastic", (s * (w / 2 - 0.036), -h / 2, z * (d / 2 - 0.033)), (s * w / 2, h / 2 - 0.07, z * d / 2), 0.01, 2)
        p.tube("DarkPlastic", [(-0.09, h / 2 - 0.02, 0.06), (-0.09, h / 2 - 0.005, 0.06), (0.09, h / 2 - 0.005, 0.06), (0.09, h / 2 - 0.02, 0.06)], 0.008, 8, bend=0.01)
        for k in range(7):
            p.box("DarkPlastic", (-0.12, -0.09 + k * 0.016, -d / 2 + 0.002), (0.04, -0.083 + k * 0.016, -d / 2 + 0.006), 0.001)
        p.cyl("DarkPlastic", (0.13, -0.05, -d / 2 + 0.002), 0.022, 0.012, "z", 20, bevel=0.003)
        p.box("Own", (0.12, 0.02, -d / 2 + 0.001), (0.14, 0.03, -d / 2 + 0.006), 0.001)
        out.append(p)
    k = Prop("item_keycard", 18)
    k.box("Plastic", (-0.05, -0.0012, -0.035), (0.05, 0.0012, 0.035), 0.001, tint=(0.9, 0.92, 0.95))
    k.box("Plastic", (-0.0495, 0.0005, -0.0345), (0.0495, 0.0021, -0.018), 0, tint=BLUE)
    k.box("DarkPlastic", (-0.0495, -0.0021, 0.014), (0.0495, -0.0005, 0.026), 0)
    k.box("Steel", (-0.04, 0.0005, -0.008), (-0.026, 0.0022, 0.004), 0.0004, tint=BRASS)
    label(k, "tag_card", -0.017, 0.042, -0.0135, 0.0205, 0.0014)
    out.append(k)
    return out

def beacon():
    a = Prop("item_beacon_mast", 20)
    # Folded: its three sections side by side, strapped
    for s, (x, y) in enumerate(((-0.035, -0.03), (0.035, -0.03), (0.0, 0.034))):
        r = 0.026
        # The top one slides out of the straps
        a.moving = ("section", (0, 0, 0)) if s == 2 else None
        legs = [(x + r * math.cos(math.radians(90 + k * 120)), y + r * math.sin(math.radians(90 + k * 120))) for k in range(3)]
        for lx, ly in legs:
            a.tube("Steel", [(lx, ly, -0.6 + s * 0.02), (lx, ly, 0.6 - s * 0.02)], 0.0055, 7)
        for k in range(3):
            (x0, y0), (x1, y1) = legs[k], legs[(k + 1) % 3]
            a.tube("Steel", [(x0 if i % 2 == 0 else x1, y0 if i % 2 == 0 else y1, -0.56 + i * 0.08) for i in range(15)], 0.003, 4)
    a.moving = None
    for z in (-0.4, 0.0, 0.4):
        a.box("Fabric", (-0.07, -0.066, z - 0.02), (0.07, 0.068, z + 0.02), 0.03, 3, tint=(2.0, 1.2, 0.3))
    a.cyl("DarkSteel", (0, 0, 0.625), 0.078, 0.02, "z", 6, bevel=0.003)
    a.cyl("DarkSteel", (0, 0, -0.62), 0.05, 0.03, "z", 14, bevel=0.004)
    b = Prop("item_beacon_dish", 21)
    R, deep = 0.29, 0.085
    prof = [(R * k / 8, -0.05 + deep * (k / 8) ** 2) for k in range(9)]
    b.lathe("Plastic", [(0.0, -0.05)] + prof[1:] + [(R + 0.006, prof[-1][1] + 0.002), (R + 0.006, prof[-1][1] - 0.009)] + [(r, y - 0.009) for r, y in reversed(prof[1:])] + [(0.0, -0.059)], seg=36, tint=(1.1, 1.1, 1.08))
    b.cyl("DarkSteel", (0, -0.062, 0), 0.05, 0.016, seg=18, bevel=0.003)
    for k in range(3):
        an = math.radians(90 + k * 120)
        b.tube("Steel", [(0.23 * math.cos(an), 0.005, 0.23 * math.sin(an)), (0.018 * math.cos(an), 0.056, 0.018 * math.sin(an))], 0.0045, 6)
    with b.part("feed", (0, 0.045, 0)):
        b.lathe("DarkPlastic", [(0.0, 0.045), (0.02, 0.045), (0.022, 0.06), (0.016, 0.069), (0.0, 0.069)], seg=16)
        b.box("Plastic", (-0.003, 0.058, -0.025), (0.003, 0.064, -0.018), 0.001, tint=ORANGE)
    c = Prop("item_beacon_cell", 22)
    c.box("Plastic", (-0.145, -0.17, -0.112), (0.145, 0.12, 0.112), 0.018, 3, tint=(0.3, 0.36, 0.46))
    c.box("DarkPlastic", (-0.15, 0.06, -0.118), (0.15, 0.085, 0.118), 0.005, 2)
    with c.part("handle", (0, 0.122, 0)):
        c.tube("DarkPlastic", [(-0.09, 0.115, 0), (-0.09, 0.158, 0), (0.09, 0.158, 0), (0.09, 0.115, 0)], 0.011, 10, bend=0.025)
    for x, t in ((-0.06, RED), (0.06, BLACK)):
        c.cyl("Plastic", (x, 0.0, -0.114), 0.018, 0.012, "z", 16, bevel=0.003, tint=t)
        c.cyl("Steel", (x, 0.0, -0.12), 0.008, 0.004, "z", 12, tint=BRASS)
    c.box("Paper", (-0.1, -0.12, -0.1135), (0.1, -0.05, -0.1115), 0, tint=(1.0, 0.85, 0.3))
    return [a, b, c]

def core_drill():
    yellow = (1.0, 0.62, 0.16)
    p = Prop("item_core_drill", 25)
    # Packed: the carriage and its motor on the base
    p.box("DarkSteel", (-0.24, -0.18, -0.145), (0.24, -0.164, 0.145), 0.006, 2)
    p.box("Plastic", (-0.2, -0.165, -0.11), (0.04, 0.03, 0.11), 0.018, 3, tint=yellow)
    p.lathe("DarkSteel", [(0.0, 0.02), (0.078, 0.02), (0.08, 0.03), (0.072, 0.04), (0.072, 0.1), (0.08, 0.108), (0.06, 0.12), (0.0, 0.122)], (-0.08, 0, 0), seg=26, ripple=lambda a_, y: 1.0 + (0.035 * math.cos(a_ * 13) if 0.035 < y < 0.105 else 0))
    p.box("DarkPlastic", (-0.18, -0.06, -0.114), (0.02, 0.01, -0.106), 0.004, 2)
    p.box("Steel", (0.07, -0.15, -0.14), (0.12, -0.1, 0.14), 0.003)
    p.box("Steel", (0.07, -0.08, -0.14), (0.12, -0.03, 0.14), 0.003)
    with p.part("bit", (0.175, -0.12, 0)):
        p.cyl("Steel", (0.175, -0.12, 0), 0.036, 0.28, "z", 22)
        p.box("Paint", (0.173, -0.086, -0.12), (0.177, -0.083, 0.12), 0, tint=yellow)
    for k in range(8):
        an = 2 * math.pi * k / 8
        with p.part("bit", (0.175, -0.12, 0)):
            p.box("DarkSteel", (0.175 + 0.034 * math.cos(an) - 0.005, -0.12 + 0.034 * math.sin(an) - 0.005, -0.149), (0.175 + 0.034 * math.cos(an) + 0.005, -0.12 + 0.034 * math.sin(an) + 0.005, -0.135), 0.001)
    for z in (-0.06, 0.06):
        p.box("Fabric", (0.055, -0.165, z - 0.014), (0.22, -0.02, z + 0.014), 0.02, 2, tint=(0.4, 0.4, 0.4))
    for x in (-0.21, 0.21):
        p.box("DarkSteel", (x - 0.012, -0.17, -0.02), (x + 0.012, 0.15, 0.02), 0.004)
    p.cyl("DarkSteel", (0, 0.158, 0), 0.011, 0.44, "x", 14)
    p.cyl("DarkPlastic", (0, 0.158, 0), 0.018, 0.16, "x", 16, bevel=0.004)
    return [p]

def survey_marker():
    p = Prop("item_survey_marker", 26)
    end = 0.62
    p.box("Paint", (-0.0165, -0.0165, -end + 0.2), (0.0165, 0.0165, end - 0.12), 0.004, 2, tint=ORANGE)
    p.lathe("Steel", [(0.0, -end), (0.004, -end + 0.02), (0.02, -end + 0.21), (0.0, -end + 0.21)], axis="z", seg=10)
    p.box("Plastic", (-0.065, -0.06, end - 0.12), (0.065, 0.06, end - 0.006), 0.014, 3, tint=ORANGE)
    p.box("DarkPlastic", (-0.0685, -0.0635, end - 0.06), (0.0685, 0.0635, end - 0.048), 0.004, 2)
    p.box("DarkPlastic", (-0.05, -0.05, end - 0.008), (0.05, 0.05, end - 0.001), 0.006, 2)
    at = end - 0.12 - 0.25
    p.box("Steel", (-0.03, -0.03, at - 0.0275), (0.03, 0.03, at + 0.0275), 0.006, 2)
    for leg in range(3):
        an = leg * 2.0944
        x, y = math.sin(an) * 0.042, math.cos(an) * 0.042
        with p.part(f"leg{leg}", (x, y, at)):
            p.cyl("Paint", (x, y, at - 0.2), 0.0135, 0.4, "z", 12, bevel=0.002, tint=ORANGE)
            p.cyl("DarkPlastic", (x, y, at - 0.4), 0.018, 0.045, "z", 14, bevel=0.004)
            p.cyl("Steel", (x, y, at - 0.555), 0.0085, 0.27, "z", 10)
            p.lathe("DarkPlastic", [(0.0, -0.74), (0.006, -0.738), (0.014, -0.71), (0.012, -0.68), (0.0, -0.68)], (x, y, at), "z", 10)
    return [p]

def kits():
    p = Prop("item_medkit", 30)
    w, h, d = 0.26, 0.14, 0.18
    z0 = -d / 2 + 0.032  # Its top edge, its handle past it
    hinge = (0, 0.002, d / 2 - 0.002)
    for s in (-1, 1):
        with p.part("lid", hinge) if s > 0 else nullcontext():
            p.box("Plastic", (-w / 2, (0.002 if s > 0 else -h / 2), z0), (w / 2, (h / 2 if s > 0 else -0.002), d / 2), 0.016, 3, tint=(1.1, 1.1, 1.08))
            p.box("Plastic", (-0.04, s * (h / 2 - 0.0003) - 0.0012, 0.003), (0.04, s * (h / 2 - 0.0003) + 0.0012, 0.029), 0, tint=RED)
            p.box("Plastic", (-0.013, s * (h / 2 - 0.0003) - 0.0012, -0.024), (0.013, s * (h / 2 - 0.0003) + 0.0012, 0.056), 0, tint=RED)
        with p.part("lid", hinge):
            p.box("DarkPlastic", (s * 0.09 - 0.014, -0.018, z0 - 0.005), (s * 0.09 + 0.014, 0.018, z0 + 0.003), 0.003, 2)
    # What is in it, under the lid
    with p.part("lid", hinge):
        p.box("DarkPlastic", (-w / 2 + 0.012, 0.0008, z0 + 0.012), (w / 2 - 0.012, 0.003, d / 2 - 0.012), 0)
        p.box("Paper", (-0.085, 0.0, z0 + 0.03), (0.02, 0.002, d / 2 - 0.03), 0)
    for x in (-0.095, -0.05):
        p.lathe("Paper", [(0.0, -0.024), (0.02, -0.024), (0.021, -0.02), (0.021, 0.02), (0.02, 0.024), (0.0, 0.024)], (x, 0.014, 0.05), "z", 20, tint=(1.0, 0.99, 0.95))
        p.cyl("Cardboard", (x, 0.014, 0.05), 0.006, 0.0495, "z", 12)
    p.box("Paper", (-0.112, 0.003, -0.045), (-0.03, 0.012, 0.012), 0.002, tint=(1.0, 1.02, 1.0))
    p.box("Plastic", (-0.08, 0.0118, -0.02), (-0.062, 0.0126, -0.014), 0, tint=RED)
    p.box("Plastic", (-0.074, 0.0118, -0.026), (-0.068, 0.0126, -0.008), 0, tint=RED)
    for k in range(4):
        p.cyl("Glass", (0.0 + k * 0.016, 0.01, -0.03), 0.0055, 0.034, "z", 12)
        p.cyl("Steel", (0.0 + k * 0.016, 0.01, -0.01), 0.0045, 0.007, "z", 12)
    p.box("DarkPlastic", (-0.012, 0.002, -0.05), (0.06, 0.008, -0.004), 0.002)
    # A cartridge for the suit's port, its nose to -x
    nose, cy, cz = 0.006, 0.0185, 0.045
    with p.part("cartridge", (nose, cy, cz)):
        p.cyl("Steel", (nose + 0.007, cy, cz), 0.0078, 0.014, "x", 18, bevel=0.0015)
        for s in (-1, 1):
            p.box("Steel", (nose + 0.004, cy - 0.002, cz + s * 0.0078 - 0.002), (nose + 0.008, cy + 0.002, cz + s * 0.0078 + 0.002), 0.0005)
        p.cyl("DarkPlastic", (nose + 0.022, cy, cz), 0.0135, 0.018, "x", 22, bevel=0.002)
        p.cyl("Plastic", (nose + 0.026, cy, cz), 0.0139, 0.004, "x", 22, tint=ORANGE)
        p.cyl("Glass", (nose + 0.055, cy, cz), 0.0112, 0.05, "x", 22)
        for k in range(3):
            an = math.radians(90 + k * 120)
            y, z = cy + 0.0122 * math.cos(an), cz + 0.0122 * math.sin(an)
            p.cyl("Steel", (nose + 0.055, y, z), 0.0013, 0.05, "x", 6)
        p.cyl("DarkPlastic", (nose + 0.09, cy, cz), 0.0135, 0.022, "x", 22, bevel=0.0025)
        for k in range(12):
            an = math.radians(k * 30)
            y, z = cy + 0.0134 * math.cos(an), cz + 0.0134 * math.sin(an)
            p.cyl("DarkPlastic", (nose + 0.09, y, z), 0.0014, 0.015, "x", 5)
    # What is in it, in three lengths that each run down into its collar, and the plunger behind
    for k, name in enumerate(("fluid", "fluid_b", "fluid_c")):
        with p.part(name, (nose, cy, cz)):
            p.cyl("Plastic", (nose + 0.0387 + k * 0.0153, cy, cz), 0.0096, 0.0153, "x", 20, tint=(0.95, 0.42, 0.06))
    with p.part("plunger", (nose, cy, cz)):
        p.cyl("DarkPlastic", (nose + 0.0785, cy, cz), 0.0104, 0.003, "x", 20)
    p.box("DarkPlastic", (-w / 2 + 0.004, -0.004, z0 + 0.004), (w / 2 - 0.004, 0.004, d / 2 - 0.004), 0)
    p.tube("DarkPlastic", [(-0.05, 0, z0 + 0.004), (-0.05, 0, z0 - 0.022), (0.05, 0, z0 - 0.022), (0.05, 0, z0 + 0.004)], 0.008, 10, bend=0.014)

    # A multitool
    q = Prop("item_multitool", 31)
    joint = (0, 0, -0.037)
    for s in (-1, 1):
        # Each handle and the jaw across the joint from it
        q.moving = ("arm_a" if s < 0 else "arm_b", joint)
        q.prism("Plastic", [(s * 0.003, 0.084), (s * 0.018, 0.08), (s * 0.0195, 0.02), (s * 0.016, -0.03), (s * 0.005, -0.034)], "y", -0.0135, 0.0135, 0.004, 2, tint=(0.9, 0.3, 0.12))
        q.box("Steel", (s * 0.006 - 0.0015, -0.0145, -0.028), (s * 0.006 + 0.0015, 0.0145, 0.076), 0.0005)
        q.cyl("Steel", (s * 0.012, 0, 0.07), 0.0035, 0.029, "y", 10)
        q.moving = ("arm_b" if s < 0 else "arm_a", joint)
        q.prism("Steel", [(s * 0.001, -0.03), (s * 0.014, -0.034), (s * 0.011, -0.055), (s * 0.0045, -0.084), (s * 0.0008, -0.0845)], "y", -0.0075, 0.0075, 0.0015)
        for k in range(5):
            q.box("DarkSteel", (s * 0.0012 - 0.0012, -0.0086, -0.08 + k * 0.006), (s * 0.0012 + 0.0012, 0.0086, -0.078 + k * 0.006), 0)
    q.moving = None
    q.cyl("Steel", (0, 0, -0.037), 0.0095, 0.022, "y", 18, bevel=0.002)

    r = Prop("item_circuit_tester", 32)
    r.box("Plastic", (-0.035, -0.0165, -0.028), (0.035, 0.0135, 0.07), 0.007, 3, tint=YELLOW)
    r.box("DarkPlastic", (-0.029, 0.0115, 0.026), (0.029, 0.0155, 0.064), 0.002, 2)
    r.box("Screen", (-0.024, 0.0148, 0.031), (0.024, 0.0162, 0.06), 0)
    with r.part("dial", (0, 0.0145, 0.002)):
        r.cyl("DarkPlastic", (0, 0.0145, 0.002), 0.0145, 0.006, "y", 20, bevel=0.0015)
        r.box("Paper", (-0.0008, 0.0172, -0.01), (0.0008, 0.0187, 0.002), 0)
    for s, t in ((-1, BLACK), (1, RED)):
        r.cyl("Plastic", (s * 0.019, 0, -0.036), 0.0062, 0.026, "z", 12, bevel=0.0015, tint=t)
        r.lathe("Steel", [(0.0, -0.07), (0.001, -0.068), (0.002, -0.048), (0.0, -0.048)], (s * 0.019, 0, 0), "z", 8)
    return [p, q, r]

def devices():
    """The cases of what has a screen: its screen goes on the middle of its top (ItemAppearance), 0.86 by 0.84 of it."""
    out = []
    for name, seed, w, h, d, tint, grip in (
            ("item_motion_tracker", 40, 0.13, 0.05, 0.17, OLIVE, True), ("item_direction_finder", 41, 0.12, 0.05, 0.16, AMBER, True),
            ("item_objective_tracker", 42, 0.12, 0.05, 0.16, (0.34, 0.36, 0.32), True), ("item_wide_tracker", 43, 0.2, 0.05, 0.13, AMBER, True),
            ("item_ore_tracker", 45, 0.13, 0.05, 0.17, (0.62, 0.3, 0.1), True), ("item_site_map", 44, 0.14, 0.02, 0.2, (0.28, 0.31, 0.34), False)):
        p = Prop(name, seed)
        x, y, z = w / 2, h / 2, d / 2
        # Its case: its corners in rubber, a bezel standing round the screen
        p.box("Plastic", (-x + 0.002, -y, -z + 0.002), (x - 0.002, y - 0.001, z - 0.002), min(0.009, h * 0.35), 3, tint=tint)
        for s in (-1, 1):
            p.box("DarkPlastic", (s * x - (0.0085 if s > 0 else -0.0005), -y * 0.7, -z + 0.012), (s * x + (0.0085 if s < 0 else -0.0005), y + 0.004, z - 0.012), 0.003, 2)
            p.box("DarkPlastic", (-x + 0.006, -y * 0.7, s * z - (0.012 if s > 0 else 0)), (x - 0.006, y + 0.004, s * z + (0.012 if s < 0 else 0)), 0.003, 2)
            for t in (-1, 1):
                p.box("DarkPlastic", (s * x - (0.016 if s > 0 else 0.001), -y - 0.001, t * z - (0.016 if t > 0 else 0.001)), (s * x + (0.016 if s < 0 else 0.001), y + 0.005, t * z + (0.016 if t < 0 else 0.001)), min(0.006, h * 0.3), 2)
        for k in range(3):
            with p.part(f"key{k}", (0, 0, 0)):
                p.box("Plastic", (-0.022 + k * 0.016, y + 0.0035, z - 0.0095), (-0.01 + k * 0.016, y + 0.0055, z - 0.003), 0.001, tint=RED if k == 2 else GREY)
        if grip:
            # Rubber ribs under it, where it lies in the hand
            for k in range(6):
                p.box("DarkPlastic", (-x + 0.02, -y - 0.0022, -d * 0.26 + k * d * 0.1), (x - 0.02, -y + 0.002, -d * 0.26 + k * d * 0.1 + d * 0.055), 0.0015, 2)
        if "motion" in name:
            p.cyl("DarkPlastic", (0, -0.004, -z - 0.004), 0.02, 0.012, "z", 22, bevel=0.003)
            p.cyl("Glazing", (0, -0.004, -z - 0.009), 0.015, 0.004, "z", 20)
        if "objective" in name:
            # A flat loop of aerial out past its far edge
            for s in (-1, 1):
                p.box("DarkPlastic", (s * 0.04 - 0.008, -0.006, -z - 0.008), (s * 0.04 + 0.008, 0.01, -z + 0.006), 0.003, 2)
            # It slides out of the case, its ends still in there
            with p.part("loop", (0, 0, 0)):
                p.tube("DarkPlastic", [(-0.04, 0.002, -z + 0.012), (-0.04, 0.002, -z - 0.05), (0.04, 0.002, -z - 0.05), (0.04, 0.002, -z + 0.012)], 0.0045, 10, bend=0.018)
        if "ore" in name:
            # A ribbed drum of a pickup across its far edge, a lead back from it to the case
            p.cyl("DarkSteel", (0, -0.006, -z - 0.026), 0.021, 0.13, "x", 24, bevel=0.002)
            for k in range(7):
                p.cyl("Steel", (-0.048 + k * 0.016, -0.006, -z - 0.026), 0.0245, 0.006, "x", 24, bevel=0.0015)
            for s in (-1, 1):
                p.cyl("DarkPlastic", (s * 0.068, -0.006, -z - 0.026), 0.027, 0.014, "x", 24, bevel=0.003)
                p.box("DarkPlastic", (s * 0.044 - 0.007, -0.016, -z - 0.022), (s * 0.044 + 0.007, 0.004, -z + 0.006), 0.003, 2)
            p.tube("DarkPlastic", [(0.075, -0.006, -z - 0.026), (0.087, -0.006, -z - 0.022), (0.087, -0.004, -z + 0.03), (x - 0.004, -0.004, -z + 0.034)], 0.0035, 8, bend=0.01)
        if "wide" in name:
            # Two flat aerials hinged at the top of its sides, to shut over the screen
            hinge = y + 0.0105
            for s in (-1, 1):
                for t in (-0.03, 0.022):
                    p.cyl("DarkSteel", (s * (x + 0.005), hinge, t), 0.0045, 0.018, "z", 10, bevel=0.001)
                    p.box("DarkPlastic", (s * (x + 0.002) - 0.004, 0.0, t - 0.007), (s * (x + 0.002) + 0.004, hinge, t + 0.007), 0.0015, 2)
                with p.part("wing0" if s < 0 else "wing1", (s * (x + 0.005), hinge, -0.004)), p.at((s * (x + 0.006), hinge, -0.004), roll=s * -16):
                    p.box("DarkPlastic", (min(0, s * 0.062), -0.0035, -0.05), (max(0, s * 0.062), 0.0035, 0.042), 0.003, 2)
                    for k in range(4):
                        p.box("Plastic", (min(s * 0.012, s * 0.054), 0.003, -0.04 + k * 0.022), (max(s * 0.012, s * 0.054), 0.0052, -0.03 + k * 0.022), 0.001, tint=GREY)
            p.box("Plastic", (-x + 0.012, y - 0.001, -z + 0.001), (-x + 0.03, y + 0.0062, -z + 0.009), 0.002, 2, tint=RED)
        if "finder" in name:
            # An aerial hinged at its far edge, to fold back over the case
            hinge = y + 0.014
            p.box("DarkPlastic", (w * 0.32 - 0.009, 0.0, -z - 0.01), (w * 0.32 + 0.009, hinge - 0.002, -z + 0.004), 0.002, 2)
            p.cyl("DarkSteel", (w * 0.32, hinge, -z - 0.004), 0.0065, 0.02, "x", 14, bevel=0.0015)
            with p.part("boom", (w * 0.32, hinge, -z - 0.004)):
                p.cyl("DarkPlastic", (w * 0.32, hinge, -z - 0.106), 0.0032, 0.2, "z", 8)
                for k, half in ((-0.06, 0.05), (-0.11, 0.04), (-0.16, 0.03)):
                    p.cyl("Steel", (w * 0.32, hinge, -z + k), 0.0018, half * 2, "x", 6)
        out.append(p)
    return out

def samples():
    # Its stone a colour of its own here
    a = Prop("item_res_iron", 50)
    lump(a, "Rubble", (-0.012, -0.004, 0.004), (0.078, 0.064, 0.066), 11, tint=(0.75, 0.6, 0.52), detail=4)
    lump(a, "Own", (0.03, 0.018, -0.018), (0.05, 0.042, 0.05), 12, sharp=22, detail=4)
    lump(a, "Own", (0.05, -0.034, 0.04), (0.03, 0.026, 0.028), 13, sharp=22, detail=4)
    lump(a, "Rubble", (-0.062, -0.048, -0.05), (0.03, 0.022, 0.026), 14, tint=(0.6, 0.5, 0.45), detail=4)
    b = Prop("item_res_copper", 51)
    lump(b, "Rubble", (-0.01, -0.004, 0.0), (0.076, 0.062, 0.066), 23, tint=(0.8, 0.78, 0.74), detail=4)
    lump(b, "Own", (0.026, 0.022, 0.012), (0.052, 0.04, 0.048), 24, knobs=True, detail=4)
    lump(b, "Steel", (-0.034, 0.024, -0.034), (0.032, 0.028, 0.03), 25, tint=COPPER, knobs=True, detail=4)
    lump(b, "Own", (0.05, -0.036, -0.028), (0.026, 0.022, 0.026), 26, knobs=True, detail=4)
    c = Prop("item_res_crystal", 52)
    lump(c, "Rubble", (0, -0.048, 0), (0.092, 0.03, 0.082), 5, tint=(0.8, 0.78, 0.74), detail=4)
    crystals(c, "Own", (0, -0.04, 0), 0.05, 13, 0.11, 0.0155, 6)
    out = [a, b, c]
    for name, seed in (("item_res_helium3", 53), ("item_res_biomass", 54)):
        # A jar on its side, capped at both ends, four bars between
        p = Prop(name, seed)
        for s in (-1, 1):
            with p.part("cap", (-0.07, 0, 0)) if s < 0 else nullcontext():
                p.lathe("DarkPlastic", [(0.0, s * 0.068), (0.066, s * 0.068), (0.073, s * 0.074), (0.073, s * 0.094), (0.066, s * 0.1), (0.0, s * 0.1)][::s], axis="x", seg=26)
                if s < 0:
                    p.box("DarkPlastic", (-0.108, -0.045, -0.008), (-0.099, 0.045, 0.008), 0.003, 2)
            p.cyl("Steel", (s * 0.066, 0, 0), 0.0655, 0.006, "x", 26)
        for k in range(4):
            an = math.radians(45 + k * 90)
            p.cyl("Steel", (0, 0.0635 * math.cos(an), 0.0635 * math.sin(an)), 0.004, 0.136, "x", 8)
        if "helium" in name:
            lump(p, "Own", (0, -0.026, 0), (0.07, 0.03, 0.05), 31, detail=4, rough=0.5)
            lump(p, "Own", (0.02, -0.008, 0.008), (0.026, 0.02, 0.022), 32, detail=4)
            lump(p, "Own", (-0.03, -0.01, -0.012), (0.02, 0.016, 0.02), 33, detail=4)
        else:
            lump(p, "Own", (0.004, -0.02, 0.0), (0.056, 0.032, 0.042), 41, knobs=True)
            lump(p, "Own", (-0.02, 0.006, 0.012), (0.034, 0.03, 0.03), 42, knobs=True)
            for k in range(7):
                x = -0.045 + k * 0.015
                w = 0.008 * math.sin(k * 2.1)
                p.tube("Own", [(x, -0.01, w), (x + 0.008, 0.02, w * 2 + 0.006), (x - 0.004, 0.045, w * 2.4 - 0.004)], 0.0032 - 0.0002 * k, 6, bend=0.01)
        p.box("Paper", (-0.03, -0.0665, -0.014), (0.03, -0.0635, 0.014), 0.001)
        out.append(p)
    return out

def salvage():
    a = Prop("item_salvage_motor", 60)
    tint = (0.3, 0.4, 0.46)
    r, y = 0.122, 0.018
    a.lathe("Plastic", [(0.0, -0.15), (r * 0.6, -0.15), (r * 0.96, -0.13), (r, -0.12), (r * 0.94, -0.11), (r * 0.94, 0.155), (r, 0.165), (r, 0.185), (0.0, 0.185)], (0, y, 0.0), "z", 40, tint=tint, ripple=lambda a_, z: 1.0 + (0.045 * (1 if math.cos(a_ * 20) > 0 else -0.35) if -0.112 < z < 0.157 else 0.0))
    a.lathe("DarkSteel", [(0.0, 0.18), (r * 0.98, 0.18), (r * 0.99, 0.235), (r * 0.9, 0.247), (0.0, 0.247)], (0, y, 0), "z", 30)
    for k in range(3):
        for q in range(18):
            an = 2 * math.pi * q / 18
            rr = 0.035 + k * 0.026
            a.box("DarkPlastic", (rr * math.cos(an) - 0.004, y + rr * math.sin(an) - 0.004, 0.2455), (rr * math.cos(an) + 0.004, y + rr * math.sin(an) + 0.004, 0.2485), 0.001)
    a.cyl("DarkSteel", (0, y, -0.158), 0.05, 0.024, "z", 22, bevel=0.004)
    with a.part("shaft", (0, y, -0.21)):
        a.cyl("Steel", (0, y, -0.21), 0.0175, 0.08, "z", 18, bevel=0.002)
        a.box("DarkSteel", (-0.004, y + 0.013, -0.245), (0.004, y + 0.02, -0.2), 0.001)
    for k in range(4):
        an = math.radians(45 + k * 90)
        a.cyl("Steel", (0.1 * math.cos(an), y + 0.1 * math.sin(an), -0.135), 0.008, 0.016, "z", 6)
    a.box("Plastic", (0.108, y - 0.04, -0.05), (0.165, y + 0.05, 0.06), 0.008, 2, tint=tint)
    a.tube("DarkPlastic", [(0.137, y - 0.035, 0.0), (0.137, -0.09, 0.0), (0.15, -0.115, 0.04)], 0.009, 8, bend=0.02)
    for s in (-1, 1):
        a.box("DarkSteel", (s * 0.095 - 0.035, -0.17, -0.1), (s * 0.095 + 0.035, -0.152, 0.13), 0.004)
        a.prism("DarkSteel", [(s * 0.05, -0.155), (s * 0.11, -0.155), (s * 0.1, -0.06), (s * 0.07, -0.085)], "z", -0.085, 0.115, 0.004)
        for z in (-0.075, 0.105):
            a.cyl("Steel", (s * 0.118, -0.15, z), 0.009, 0.006, "y", 6)
    a.tube("Steel", [(0, 0.135, -0.02), (0, 0.168, -0.02), (0, 0.168, 0.02), (0, 0.135, 0.02)], 0.006, 8, bend=0.014)
    a.box("Paper", (-0.1395, 0.0, -0.03), (-0.1, 0.04, 0.05), 0.002, tint=(0.8, 0.82, 0.85))

    b = Prop("item_salvage_pump", 61)
    blue = (0.3, 0.46, 0.6)
    b.box("DarkSteel", (-0.22, -0.17, -0.13), (0.22, -0.15, 0.13), 0.005, 2)
    mx, my, mz = -0.06, -0.02, 0.02
    b.lathe("Plastic", [(0.0, -0.06), (0.095, -0.06), (0.118, -0.045), (0.122, 0.0), (0.118, 0.045), (0.095, 0.06), (0.0, 0.06)], (mx, my, mz), "z", 34, tint=blue)
    b.lathe("Plastic", [(0.0, -0.085), (0.045, -0.085), (0.055, -0.07), (0.09, -0.066), (0.09, -0.056), (0.0, -0.056)], (mx, my, mz), "z", 30, tint=blue)
    for k in range(8):
        an = 2 * math.pi * (k + 0.5) / 8
        b.cyl("Steel", (mx + 0.079 * math.cos(an), my + 0.079 * math.sin(an), mz - 0.068), 0.007, 0.01, "z", 6)
    b.cyl("Steel", (mx, my, mz - 0.1), 0.034, 0.04, "z", 22, bevel=0.003)
    b.lathe("Steel", [(0.034, -0.005), (0.056, -0.005), (0.058, 0.0), (0.058, 0.012), (0.034, 0.012)], (mx, my, mz - 0.125), "z", 26)
    b.cyl("Plastic", (mx - 0.075, 0.07, mz), 0.034, 0.15, "y", 20, tint=blue)
    b.lathe("Steel", [(0.026, 0.145), (0.06, 0.145), (0.062, 0.15), (0.062, 0.165), (0.026, 0.165), (0.026, 0.145)], (mx - 0.075, 0, mz), seg=26)
    for k in range(4):
        an = math.radians(45 + k * 90)
        b.cyl("DarkSteel", (mx - 0.075 + 0.047 * math.cos(an), 0.155, mz + 0.047 * math.sin(an)), 0.006, 0.028, "y", 6)
    b.cyl("DarkSteel", (0.1, my, mz), 0.05, 0.1, "x", 20)
    b.lathe("DarkSteel", [(0.0, 0.1), (0.074, 0.1), (0.076, 0.11), (0.07, 0.12), (0.07, 0.2), (0.076, 0.21), (0.07, 0.228), (0.0, 0.228)], (0, my, mz), "x", 28, ripple=lambda a_, z: 1.0 + (0.04 * math.cos(a_ * 14) if 0.115 < z < 0.205 else 0.0))
    b.box("DarkPlastic", (0.12, my + 0.062, mz - 0.035), (0.19, my + 0.092, mz + 0.035), 0.004, 2)
    for k in range(3):
        b.cyl("Steel", (0.135 + k * 0.02, my + 0.094, mz), 0.005, 0.006, "y", 6, tint=BRASS)
    with b.part("cover", (0.155, my + 0.092, mz + 0.036)):
        b.box("DarkPlastic", (0.118, my + 0.0915, mz - 0.038), (0.192, my + 0.103, mz + 0.038), 0.005, 2)
    for x in (-0.12, 0.0):
        b.box("Plastic", (x - 0.012, -0.152, mz - 0.05), (x + 0.012, my - 0.07, mz + 0.05), 0.004, tint=blue)
    b.box("DarkSteel", (0.11, -0.152, mz - 0.05), (0.2, my - 0.06, mz + 0.05), 0.006)
    for x in (-0.2, 0.2):
        for z in (-0.11, 0.11):
            b.cyl("Steel", (x, -0.147, z), 0.009, 0.008, "y", 6)

    c = Prop("item_salvage_core", 62)
    # A reactor's cell in its cage
    c.lathe("Steel", [(0.0, -0.15), (0.085, -0.15), (0.088, -0.14), (0.088, 0.11), (0.085, 0.12), (0.0, 0.12)], seg=30, tint=(0.75, 0.66, 0.34))
    for y_ in (-0.1, -0.06, 0.04, 0.08):
        c.cyl("DarkSteel", (0, y_, 0), 0.1, 0.01, seg=30, bevel=0.002)
    c.cyl("Own", (0, -0.01, 0), 0.0895, 0.05, seg=30)
    for k in range(10):
        an = 2 * math.pi * k / 10
        c.cyl("DarkSteel", (0.091 * math.cos(an), -0.01, 0.091 * math.sin(an)), 0.005, 0.06, seg=8)
    for s, y_ in ((-1, -0.168), (1, 0.132)):
        c.box("DarkSteel", (-0.12, y_ - 0.012, -0.12), (0.12, y_ + 0.012, 0.12), 0.012, 2)
        for x in (-0.096, 0.096):
            for z in (-0.096, 0.096):
                c.cyl("Steel", (x, y_ + s * 0.014, z), 0.013, 0.008, seg=6)
    for x in (-0.096, 0.096):
        for z in (-0.096, 0.096):
            c.cyl("Steel", (x, -0.018, z), 0.0105, 0.29, seg=12)
    with c.part("handle", (0, 0.148, 0)):
        c.tube("DarkPlastic", [(-0.06, 0.14, 0), (-0.06, 0.186, 0), (0.06, 0.186, 0), (0.06, 0.14, 0)], 0.011, 10, bend=0.02)
    c.prism("Paint", [(-0.03, 0.122), (0.03, 0.122), (0.0, 0.142)], "z", -0.1225, -0.12, 0.0005, tint=(1.0, 1.1, 0.5))
    return [a, b, c]

def crew_gear():
    # A hand radio: its body in rubber at the corners, a stub aerial, the speaker's slots on its face, the talk key on its side
    p = Prop("item_radio", 70)
    x, y0, y1, z = 0.031, -0.078, 0.062, 0.019
    p.box("Plastic", (-x, y0, -z), (x, y1, z), 0.008, 3, tint=OLIVE)
    for s in (-1, 1):
        p.box("DarkPlastic", (s * x - (0.004 if s > 0 else -0.001), y0 + 0.004, -z + 0.003), (s * x + (0.004 if s < 0 else -0.001), y1 - 0.004, z - 0.003), 0.003, 2)
    p.box("DarkPlastic", (-x + 0.004, y0 - 0.004, -z + 0.003), (x - 0.004, y0 + 0.01, z - 0.003), 0.004, 2)
    for k in range(6):
        yk = 0.012 + k * 0.0065
        p.box("DarkPlastic", (-0.02, yk, -z - 0.0012), (0.02, yk + 0.0035, -z + 0.001), 0.001)
    # Its screen's surround, the screen itself laid in it (ItemAppearance)
    p.box("DarkPlastic", (-0.0262, -0.0335, -z - 0.0016), (0.0262, 0.0045, -z + 0.001), 0.0015, 2)
    for k in range(3):
        p.cyl("DarkPlastic", (-0.014 + k * 0.014, -0.046, -z - 0.002), 0.0045, 0.004, "z", 12, bevel=0.001)
    with p.part("key", (0, 0, 0)):
        p.box("DarkPlastic", (-x - 0.006, 0.0, -0.009), (-x + 0.001, 0.036, 0.009), 0.003, 2)
    with p.part("knob", (0.016, y1 + 0.007, 0)):
        p.cyl("DarkPlastic", (0.016, y1 + 0.007, 0), 0.0075, 0.014, "y", 14, bevel=0.002)
        p.box("Paper", (0.0153, y1 + 0.0135, -0.007), (0.0167, y1 + 0.0148, -0.001), 0)
    p.cyl("DarkPlastic", (-0.014, y1 + 0.004, 0), 0.0065, 0.01, "y", 12, bevel=0.0015)
    p.lathe("DarkPlastic", [(0.0, y1), (0.0052, y1), (0.0046, y1 + 0.03), (0.0036, y1 + 0.085), (0.003, y1 + 0.09), (0.0, y1 + 0.091)], (-0.014, 0, 0), seg=12)
    p.box("Steel", (-0.012, -0.03, z - 0.001), (0.012, 0.04, z + 0.004), 0.002)
    p.box("Plastic", (0.026, y1 - 0.004, -0.006), (0.03, y1 + 0.001, 0.006), 0.001, tint=RED)

    # A rock core in its open tube, a cap on each end
    q = Prop("item_rock_core", 71)
    q.lathe("Rubble", [(0.0, -0.125), (0.022, -0.125), (0.0235, -0.12), (0.0235, -0.045), (0.0215, -0.042), (0.0235, -0.038), (0.0235, 0.052), (0.021, 0.056), (0.0235, 0.06), (0.0235, 0.12), (0.022, 0.125), (0.0, 0.125)], seg=24, ripple=lambda a_, y: 1.0 + 0.025 * math.sin(a_ * 3 + y * 60))
    for k in range(3):
        with q.at(yaw=120 * k):
            q.box("Steel", (0.0245, -0.13, -0.007), (0.028, 0.13, 0.007), 0.001)
    for y in (-0.05, 0.05):
        q.lathe("Steel", [(0.0275, y - 0.006), (0.0295, y - 0.006), (0.0295, y + 0.006), (0.0275, y + 0.006), (0.0275, y - 0.006)], seg=28)
    for s in (-1, 1):
        q.cyl("Plastic", (0, s * 0.135, 0), 0.032, 0.03, seg=28, bevel=0.004, tint=(0.25, 0.5, 0.95))
        for k in range(10):
            with q.at((0, s * 0.135, 0), yaw=36 * k):
                q.box("Plastic", (0.031, -0.01, -0.002), (0.0335, 0.01, 0.002), 0, tint=(0.25, 0.5, 0.95))

    # The port on the suit's right sleeve, out of it along +y
    r = Prop("suit_port", 72)
    r.box("DarkPlastic", (-0.0175, -0.02, -0.031), (0.0175, 0.0035, 0.031), 0.005, 3)
    r.lathe("Steel", [(0.0145, 0.0), (0.0145, 0.0065), (0.0135, 0.0075), (0.0095, 0.0075), (0.0085, 0.0065), (0.0085, 0.0)], seg=26)
    r.cyl("DarkPlastic", (0, 0.0042, 0), 0.0088, 0.001, seg=18)
    for x in (-0.0125, 0.0125):
        for z in (-0.023, 0.023):
            r.cyl("Steel", (x, 0.0036, z), 0.0024, 0.0014, seg=8)
    r.box("Paper", (-0.009, 0.0032, 0.0185), (0.009, 0.0039, 0.0255), 0)
    r.box("Plastic", (-0.0022, 0.0037, 0.0195), (0.0022, 0.0042, 0.0245), 0, tint=RED)
    r.box("Plastic", (-0.0055, 0.0037, 0.0208), (0.0055, 0.0042, 0.0232), 0, tint=RED)
    return [p, q, r]

if __name__ == "__main__":
    export([containers, electronics, beacon, core_drill, survey_marker, kits, devices, samples, salvage, crew_gear], "items")
