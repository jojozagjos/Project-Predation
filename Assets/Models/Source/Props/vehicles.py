"""What drives about an outpost: blender --background --python vehicles.py -- out.glb out.blend"""

import math
import os
import sys

import bmesh
from mathutils import Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from proplib import Prop, export  # noqa: E402

OCHRE = (1.15, 0.78, 0.2)
RED = (0.85, 0.12, 0.1)
AMBER = (1.0, 0.55, 0.1)
SEAT = (0.62, 0.62, 0.66)
WARM = (4.0, 2.6, 2.0)
GREY = (0.42, 0.44, 0.46)

LOW_R, SIDE_R, UP_R, ROOF, UP_L, SIDE_L, LOW_L, BELLY = range(8)

def lerp(a, b, t):
    return tuple(x + (y - x) * t for x, y in zip(a, b))

def ring_of(s):
    """A section's outline: the belly's half width and height, the chine's, the shoulder's and the roof's."""
    half = [(s[0], s[1]), (s[2], s[3]), (s[4], s[5]), (s[6], s[7])]
    return half + [(-x, y) for x, y in reversed(half)]

def grown(ring, d):
    """An outline moved out by d."""
    n = len(ring)
    out = []
    for i in range(n):
        a, b, c = Vector(ring[i - 1]), Vector(ring[i]), Vector(ring[(i + 1) % n])
        u, v = (b - a).normalized(), (c - b).normalized()
        m, k = Vector((u.y, -u.x)), Vector((v.y, -v.x))
        t = (m + k) / max(1.0 + m.dot(k), 0.2)
        out.append(tuple(b + t * d))
    return out

def slab(p, kind, corners, thick, inside, proud=0.0, tint=(1, 1, 1)):
    """A plate under four corners, `thick` towards `inside`, its top `proud` of them."""
    c = [Vector(q) for q in corners]
    n = (c[2] - c[0]).cross(c[3] - c[1])
    if n.length < 1e-7:
        return
    n.normalize()
    if n.dot(sum(c, Vector()) / 4 - Vector(inside)) < 0:
        n = -n
    bm = bmesh.new()
    top = [bm.verts.new(q + n * proud) for q in c]
    low = [bm.verts.new(q + n * (proud - thick)) for q in c]
    bm.faces.new(top)
    bm.faces.new(list(reversed(low)))
    for i in range(4):
        bm.faces.new((top[i], top[(i + 1) % 4], low[(i + 1) % 4], low[i]))
    p.add(kind, bm, tint)

def cut_in(corners, d):
    """Four corners drawn in by d."""
    c = [Vector(q) for q in corners]
    out = []
    for i in range(4):
        a = (c[(i + 1) % 4] - c[i]).normalized()
        b = (c[i - 1] - c[i]).normalized()
        s = max(a.cross(b).length, 0.35)
        out.append(c[i] + (a + b) * (d / s))
    return out

def pane(p, corners, inside, edge=0.07, kind="Enamel"):
    """A window in a plate: its border, a heavy dark rim and the glass."""
    hole = cut_in(corners, edge)
    glass = cut_in(corners, edge + 0.045)
    for i in range(4):
        j = (i + 1) % 4
        slab(p, kind, (corners[i], corners[j], hole[j], hole[i]), 0.065, inside)
        slab(p, "DarkSteel", (hole[i], hole[j], glass[j], glass[i]), 0.1, inside, 0.022)
    slab(p, "Glass", cut_in(corners, edge + 0.038), 0.014, inside, -0.03)

def hoop(p, kind, ring, z0, z1, inner, outer, tint=(1, 1, 1)):
    """A frame round a hull, from `inner` to `outer` of its outline."""
    a, b = grown(ring, inner), grown(ring, outer)
    n = len(ring)
    bm = bmesh.new()
    v = [[bm.verts.new((x, y, z)) for x, y in line] for line in (a, b) for z in (z0, z1)]
    for i in range(n):
        j = (i + 1) % n
        bm.faces.new((v[0][i], v[0][j], v[1][j], v[1][i]))
        bm.faces.new((v[2][i], v[2][j], v[3][j], v[3][i]))
        bm.faces.new((v[0][i], v[0][j], v[2][j], v[2][i]))
        bm.faces.new((v[1][i], v[1][j], v[3][j], v[3][i]))
    p.add(kind, bm, tint, 25.0)

def clip(poly, axis, at, keep):
    """The part of an outline where its coordinate is over `at` (keep 1) or under it (-1)."""
    out = []
    for i in range(len(poly)):
        a, b = poly[i], poly[(i + 1) % len(poly)]
        da, db = (a[axis] - at) * keep, (b[axis] - at) * keep
        if da >= 0:
            out.append(a)
        if da * db < 0:
            out.append(lerp(a, b, da / (da - db)))
    return out

def bulkhead(p, section, z, way=None, kind="Enamel", thick=0.07, inner=-0.012):
    """A wall across a hull, a way through it if given: (half width, bottom, top)."""
    ring = grown(ring_of(section), inner)
    z0, z1 = z - thick / 2, z + thick / 2
    if way is None:
        p.prism(kind, ring, "z", z0, z1, 0.0)
        return
    w, y0, y1 = way
    for part in (clip(ring, 0, w, 1), clip(ring, 0, -w, -1), clip(clip(clip(ring, 0, w, -1), 0, -w, 1), 1, y1, 1), clip(clip(clip(ring, 0, w, -1), 0, -w, 1), 1, y0, -1)):
        if len(part) >= 3:
            p.prism(kind, part, "z", z0, z1, 0.0)
    # Its frame, the corners cut
    c = 0.14
    line = [(w, y0 + c), (w, y1 - c), (w - c, y1), (-w + c, y1), (-w, y1 - c), (-w, y0 + c), (-w + c, y0), (w - c, y0)]
    hoop(p, "Plastic", line, z0 - 0.025, z1 + 0.025, -0.06, 0.035, OCHRE)
    for sx in (-1, 1):
        for y, s in ((y0, 1), (y1, -1)):
            p.prism(kind, [(sx * w, y), (sx * w, y + s * c), (sx * (w - c), y)], "z", z0 + 0.004, z1 - 0.004, 0.0)

class Hull:
    """A pressure hull: stations along it as (z, section), what each face of each length of it is, its frames."""

    def __init__(self, p, stations, faces=None, frames=(), stripe=True, lined=(1, 1, 1)):
        self.p, self.stations = p, stations
        faces = faces or {}
        for k, ((za, sa), (zb, sb)) in enumerate(zip(stations, stations[1:])):
            a, b = ring_of(sa), ring_of(sb)
            inside = (0.0, (sa[1] + sa[7] + sb[1] + sb[7]) / 4, (za + zb) / 2)
            for f in range(8):
                g = (f + 1) % 8
                q = [(*a[f], za), (*a[g], za), (*b[g], zb), (*b[f], zb)]
                what = faces.get((k, f), "plate")
                if what == "open":
                    continue
                if what == "pane":
                    pane(p, q, inside)
                    continue
                slab(p, "Plastic", q, 0.03, inside, -0.03, lined)
                slab(p, "DarkSteel" if f == BELLY else "Enamel", cut_in(q, 0.012), 0.036, inside, 0.0)
                if stripe and f in (SIDE_L, SIDE_R):
                    lo, hi = (0, 1) if f == SIDE_R else (1, 0)
                    c = [Vector(v) for v in cut_in(q, 0.012)]
                    foot, head = (c[0], c[3]), (c[1], c[2])
                    if lo:
                        foot, head = head, foot
                    band = [foot[0].lerp(head[0], 0.62), foot[1].lerp(head[1], 0.62), foot[1].lerp(head[1], 0.76), foot[0].lerp(head[0], 0.76)]
                    slab(p, "Plastic", band, 0.01, inside, 0.004, OCHRE)
        for z in frames:
            hoop(p, "DarkSteel", ring_of(self.at(z)), z - 0.055, z + 0.055, -0.07, 0.055)

    def at(self, z):
        for (za, a), (zb, b) in zip(self.stations, self.stations[1:]):
            if za <= z <= zb:
                return lerp(a, b, (z - za) / (zb - za))
        return self.stations[-1][1]

    def half(self, z, y):
        """How wide it is to one side there, at that height."""
        ring = ring_of(self.at(z))[:4]
        for (x0, y0), (x1, y1) in zip(ring, ring[1:]):
            if y0 <= y <= y1 and y1 > y0:
                return x0 + (x1 - x0) * (y - y0) / (y1 - y0)
        return ring[0][0]

    def floor(self, z0, z1, y, kind="DarkPlastic", half=None):
        w = (half or min(self.half(z0, y), self.half(z1, y))) - 0.05
        self.p.box("DarkSteel", (-w, y - 0.05, z0), (w, y - 0.012, z1), 0.0)
        self.p.box(kind, (-w + 0.02, y - 0.013, z0 + 0.01), (w - 0.02, y, z1 - 0.01), 0.0)
        # Ribs underfoot
        n = int((z1 - z0) / 0.3)
        for k in range(n):
            z = z0 + (k + 0.5) * (z1 - z0) / n
            self.p.box(kind, (-w + 0.08, y - 0.002, z - 0.05), (w - 0.08, y + 0.006, z + 0.05), 0.0)

def wheel(p, x, z, r=0.58, w=0.34, side=1, steer=0.0):
    """Sprung steel, no air in it: a tread band on curved leaves round a hub with its own motor."""
    h = w / 2
    with p.at((x, r + 0.0, z), yaw=steer):
        band = r - 0.012
        p.lathe("DarkPlastic", [(band - 0.05, -h), (band - 0.012, -h), (band, -h * 0.82), (band, h * 0.82), (band - 0.012, h), (band - 0.05, h), (band - 0.05, -h)], axis="x", seg=36)
        n = 20
        for k in range(n):
            a = 2 * math.pi * k / n
            for s in (-1, 1):
                b = a + (math.pi / n if s > 0 else 0)
                with p.at((0, math.cos(b) * band, math.sin(b) * band), pitch=math.degrees(b)):
                    p.prism("DarkPlastic", [(s * 0.012, -0.05), (s * h * 0.96, -0.09), (s * h * 0.96, -0.02), (s * 0.012, 0.03)], "y", -0.012, 0.014, 0.0)
        # Leaves
        rim = r * 0.46
        m = 14
        for k in range(m):
            a = 2 * math.pi * k / m
            pts = []
            for i in range(5):
                t = i / 4
                rr = rim + (band - 0.045 - rim) * t
                b = a + 0.42 * math.sin(t * math.pi * 0.5)
                pts.append((math.cos(b) * rr, math.sin(b) * rr))
            for (y0, z0), (y1, z1) in zip(pts, pts[1:]):
                d = Vector((z1 - z0, y1 - y0)).normalized() * 0.007
                p.prism("Steel", [(z0 - d.y, y0 + d.x), (z1 - d.y, y1 + d.x), (z1 + d.y, y1 - d.x), (z0 + d.y, y0 - d.x)], "x", -h * 0.8, h * 0.8, 0.0)
        o = side * h
        p.lathe("DarkSteel", [(0.0, -o * 1.1), (rim * 0.7, -o * 1.1), (rim, -o * 0.86), (rim, o * 0.8), (rim * 0.86, o * 0.92), (rim * 0.55, o * 0.92), (rim * 0.5, o * 0.78), (0.0, o * 0.78)], axis="x", seg=28)
        p.lathe("Enamel", [(0.0, o * 0.7), (rim * 0.42, o * 0.7), (rim * 0.42, o * 1.0), (rim * 0.34, o * 1.12), (0.0, o * 1.12)], axis="x", seg=20)
        for k in range(8):
            a = 2 * math.pi * k / 8
            p.bolt("Steel", (o * 0.93, math.cos(a) * rim * 0.71, math.sin(a) * rim * 0.71), "x", 0.015, 0.03)

def leg(p, x, z, r, side, pivot, w=0.34):
    """The arm a wheel swings on, and what springs it: `pivot` is where it is held (y, z), at `x0` from the middle."""
    x0, py, pz = pivot
    inner = x - side * (w / 2 + 0.07)
    a, b = Vector((py, pz)), Vector((r, z))
    d = (b - a).normalized()
    n = Vector((-d.y, d.x))
    out = [(q.y, q.x) for q in (a + n * 0.1, b + n * 0.075, b + d * 0.09, b - n * 0.075, a - n * 0.1, a - d * 0.1)]
    p.prism("DarkSteel", out, "x", inner - 0.05, inner + 0.05, 0.012)
    p.cyl("Steel", ((inner + side * x0) / 2, py, pz), 0.065, abs(inner - side * x0) + 0.1, "x", 16)
    p.cyl("Steel", (inner, r, z), 0.055, 0.2, "x", 16)
    # Its damper
    foot = a.lerp(b, 0.72)
    top = Vector((py + 0.36, pz + (z - pz) * 0.3))
    p.tube("Steel", [(inner, foot.x, foot.y), (inner, top.x, top.y)], 0.026, 10)
    mid = foot.lerp(top, 0.52)
    p.tube("DarkSteel", [(inner, mid.x, mid.y), (inner, top.x, top.y)], 0.045, 12)
    p.cyl("DarkSteel", ((inner + side * x0) / 2, top.x, top.y), 0.03, abs(inner - side * x0) + 0.08, "x", 10)

def belt(p, x, w, wheels, pitch=0.17):
    """A track round wheels given in order (z, y, r), turning against the clock seen from +x."""
    pts = []
    n = len(wheels)
    c = [Vector((z, y)) for z, y, _ in wheels]
    for i in range(n):
        (z, y, r) = wheels[i]
        into = c[i] - c[i - 1]
        out = c[(i + 1) % n] - c[i]
        a0 = math.atan2(into.y, into.x) - math.pi / 2 + math.asin(max(-1, min(1, (r - wheels[i - 1][2]) / into.length)))
        a1 = math.atan2(out.y, out.x) - math.pi / 2 + math.asin(max(-1, min(1, (wheels[(i + 1) % n][2] - r) / out.length)))
        while a1 < a0:
            a1 += 2 * math.pi
        if a1 - a0 > 2 * math.pi - 0.02:
            a1 = a0
        for k in range(9):
            a = a0 + (a1 - a0) * k / 8
            pts.append(Vector((z + math.cos(a) * r, y + math.sin(a) * r)))
    m = len(pts)
    length = sum((pts[(i + 1) % m] - pts[i]).length for i in range(m))
    links = round(length / pitch)
    walked, i = 0.0, 0
    for k in range(links):
        want = length * k / links
        while walked + (pts[(i + 1) % m] - pts[i % m]).length < want:
            walked += (pts[(i + 1) % m] - pts[i % m]).length
            i += 1
        a, b = pts[i % m], pts[(i + 1) % m]
        at = a.lerp(b, (want - walked) / max((b - a).length, 1e-6))
        lean = math.degrees(math.atan2(b.y - a.y, b.x - a.x))
        with p.at((x, at.y, at.x), pitch=-lean):
            p.box("DarkSteel", (-w / 2, -0.038, -pitch * 0.495), (w / 2, 0.0, pitch * 0.495), 0.0)
            p.prism("DarkPlastic", [(-pitch * 0.34, -0.036), (-pitch * 0.16, -0.075), (pitch * 0.16, -0.075), (pitch * 0.34, -0.036)], "x", -w * 0.47, w * 0.47, 0.0)

def pod(p, x, z, side, w=0.42, long=0.72, high=0.98):
    """A track to itself where a wheel would be: driven at its top, two wheels on the ground."""
    r, top = 0.2, 0.25
    base = r + 0.075
    belt(p, x, w, [(z - long, base, r), (z + long, base, r), (z, high, top)])
    for zz, y, rr in ((z - long, base, r), (z + long, base, r)):
        p.cyl("DarkSteel", (x, y, zz), rr - 0.002, w * 0.72, "x", 24, 0.02)
        p.cyl("Steel", (x + side * w * 0.37, y, zz), rr * 0.5, 0.05, "x", 16, 0.01)
    for zz in (z - long * 0.36, z + long * 0.36):
        p.cyl("DarkSteel", (x, 0.075 + 0.13, zz), 0.128, w * 0.66, "x", 20, 0.015)
    p.cyl("Steel", (x, high, z), top - 0.002, w * 0.4, "x", 24)
    for k in range(9):
        a = 2 * math.pi * k / 9
        with p.at((x, high + math.cos(a) * (top - 0.035), z + math.sin(a) * (top - 0.035)), pitch=math.degrees(a)):
            p.box("DarkSteel", (-w * 0.32, -0.03, -0.03), (w * 0.32, 0.03, 0.03), 0.0)
    # The frame that holds them
    o = x + side * (w * 0.36)
    p.prism("Enamel", [(z - long * 0.86, base - 0.06), (z + long * 0.86, base - 0.06), (z + long * 0.86, base + 0.08), (z + 0.15, high + 0.05), (z - 0.15, high + 0.05), (z - long * 0.86, base + 0.08)],
            "x", o - 0.03, o + 0.03, 0.012)
    p.cyl("DarkSteel", (o + side * 0.04, high - 0.02, z), 0.11, 0.06, "x", 18, 0.012)
    p.cyl("Steel", (x - side * w * 0.5, high, z), 0.09, w * 0.7, "x", 18)

def seat(p, x, y, z, yaw=0.0, low=0.36, short=False):
    """A bucket on a damped post, a harness over it, facing the front; or a plain one against a side, `short`."""
    if short:
        with p.at((x, y, z), yaw=yaw):
            p.box("DarkSteel", (-0.2, 0.0, -0.1), (0.2, low - 0.05, 0.16), 0.01)
            p.prism("DarkPlastic", [(-0.24, low - 0.05), (0.24, low - 0.05), (0.33, low + 0.62), (0.28, low + 0.64), (0.19, low + 0.03), (-0.23, low + 0.01)], "x", -0.25, 0.25, 0.01)
            p.cushion("Fabric", (0, low + 0.05, -0.02), (0.44, 0.09, 0.42), 9.0, 2, tint=SEAT, sag=0.01)
            p.cushion("Fabric", (0, low + 0.36, 0.205), (0.42, 0.46, 0.07), 9.0, 2, tint=SEAT, pitch=8.0)
            for s in (-1, 1):
                p.tube("Fabric", [(s * 0.11, low + 0.6, 0.245), (s * 0.12, low + 0.34, 0.158), (s * 0.1, low + 0.115, 0.11)], 0.02, 6, 0.05, tint=OCHRE, flat=0.3)
        return
    with p.at((x, y, z), yaw=yaw):
        p.cyl("DarkSteel", (0, low * 0.42, 0.02), 0.06, low * 0.84, seg=14)
        p.box("DarkSteel", (-0.17, 0.0, -0.15), (0.17, 0.03, 0.19), 0.006)
        p.prism("DarkPlastic", [(-0.25, low - 0.06), (0.2, low - 0.09), (0.31, low - 0.02), (0.47, low + 0.86), (0.41, low + 0.9), (0.25, low + 0.06), (-0.24, low + 0.0)], "x", -0.25, 0.25, 0.012)
        for s in (-1, 1):
            p.prism("DarkPlastic", [(-0.18, low - 0.05), (0.3, low - 0.05), (0.42, low + 0.62), (0.34, low + 0.62), (0.2, low + 0.12), (-0.18, low + 0.06)], "x", s * 0.25 - 0.018, s * 0.25 + 0.018, 0.008)
        p.cushion("Fabric", (0, low + 0.045, -0.01), (0.44, 0.1, 0.44), 9.0, 2, tint=SEAT, sag=0.01)
        p.cushion("Fabric", (0, low + 0.42, 0.28), (0.42, 0.58, 0.09), 9.0, 2, tint=SEAT, pitch=10.5)
        p.cushion("Fabric", (0, low + 0.82, 0.37), (0.27, 0.17, 0.08), 8.0, 1, tint=SEAT, pitch=10.5)
        for s in (-1, 1):
            p.tube("Fabric", [(s * 0.1, low + 0.72, 0.31), (s * 0.11, low + 0.4, 0.215), (s * 0.09, low + 0.12, 0.13)], 0.022, 6, 0.06, tint=OCHRE, flat=0.3)
        p.box("Steel", (-0.035, low + 0.09, 0.09), (0.035, low + 0.13, 0.13), 0.006)

def stick(p, x, y, z):
    """A column to steer by, held in one hand, on its console."""
    p.box("DarkPlastic", (x - 0.06, y - 0.14, z - 0.2), (x + 0.06, y, z + 0.12), 0.015, 2)
    p.lathe("DarkPlastic", [(0.0, 0.0), (0.042, 0.0), (0.03, 0.03), (0.014, 0.045), (0.0, 0.045)], (x, y - 0.002, z - 0.09), seg=14)
    p.tube("DarkPlastic", [(x, y + 0.03, z - 0.09), (x, y + 0.12, z - 0.1), (x, y + 0.17, z - 0.115)], 0.018, 10, 0.03)
    p.box("Plastic", (x - 0.012, y + 0.165, z - 0.135), (x + 0.012, y + 0.182, z - 0.11), 0.003, tint=RED)
    for k in range(3):
        p.box("Plastic", (x - 0.035 + k * 0.026, y - 0.002, z + 0.03), (x - 0.017 + k * 0.026, y + 0.008, z + 0.06), 0.002, tint=((0.3, 0.3, 0.3), AMBER, (0.3, 0.3, 0.3))[k])

def console(p, half, y, z, screens=3):
    """What stands before the seats: a bank of screens leant back over switches."""
    p.prism("DarkPlastic", [(z - 0.3, y - 0.5), (z + 0.02, y - 0.5), (z + 0.08, y - 0.16), (z - 0.02, y + 0.02), (z - 0.3, y + 0.05)], "x", -half, half, 0.012, 2)
    n = screens
    for k in range(n):
        x = (k - (n - 1) / 2) * (2 * half - 0.12) / n
        w = (2 * half - 0.12) / n * 0.44
        with p.at((x, y - 0.065, z + 0.037), pitch=-29):
            p.box("DarkSteel", (-w, -0.095, -0.03), (w, 0.1, 0.012), 0.008)
            p.box("Screen", (-w + 0.018, -0.075, 0.011), (w - 0.018, 0.082, 0.015), 0.0, tint=((0.9, 0.8, 0.5), (0.6, 1.0, 0.9), (0.9, 0.8, 0.5))[k % 3])
            for i in range(4):
                a = -w + 0.035
                b = a + (2 * w - 0.09) * (0.35 + 0.6 * abs(math.sin(k * 3.1 + i * 1.7)))
                p.box("Plastic", (a, -0.055 + i * 0.034, 0.0145), (b, -0.043 + i * 0.034, 0.0165), 0.0, tint=AMBER if i == 1 else (0.55, 0.9, 0.85))
    for k in range(int(half * 14)):
        x = -half + 0.1 + k * 0.14
        if x < half - 0.06:
            p.box("Steel", (x - 0.012, y - 0.26, z + 0.048), (x + 0.012, y - 0.22, z + 0.085), 0.003)

def lamps(p, x, y, z, n=3, gap=0.13, r=0.05, out=-1):
    """Round lamps in a dark tray."""
    w = (n - 1) * gap / 2 + r + 0.03
    a, b = sorted((z, z - out * 0.06))
    p.box("DarkSteel", (x - w, y - r - 0.03, a), (x + w, y + r + 0.03, b), 0.014, 2)
    for k in range(n):
        c = x + (k - (n - 1) / 2) * gap
        p.cyl("Porcelain", (c, y, z + out * 0.006), r, 0.02, "z", 20)
        p.lathe("Steel", [(r, -0.012), (r + 0.014, -0.012), (r + 0.014, 0.018), (r, 0.018), (r, -0.012)], (c, y, z + out * 0.006), "z", 20)

def tails(p, x, y, z, out=1):
    a, b = sorted((z - out * 0.03, z + out * 0.012))
    p.box("DarkSteel", (x - 0.06, y - 0.16, a), (x + 0.06, y + 0.16, b), 0.008)
    a, b = sorted((z, z + out * 0.024))
    p.box("Plastic", (x - 0.04, y + 0.01, a), (x + 0.04, y + 0.14, b), 0.006, tint=RED)
    p.box("Plastic", (x - 0.04, y - 0.14, a), (x + 0.04, y - 0.01, b), 0.006, tint=AMBER)

def beacon(p, x, y, z):
    p.cyl("DarkSteel", (x, y + 0.02, z), 0.075, 0.04, seg=18, bevel=0.006)
    p.lathe("Plastic", [(0.0, 0.0), (0.055, 0.0), (0.055, 0.08), (0.04, 0.1), (0.0, 0.1)], (x, y + 0.038, z), seg=18, tint=AMBER)
    for k in range(4):
        a = math.pi / 4 + k * math.pi / 2
        p.tube("DarkSteel", [(x + math.cos(a) * 0.066, y + 0.03, z + math.sin(a) * 0.066), (x + math.cos(a) * 0.066, y + 0.15, z + math.sin(a) * 0.066)], 0.005, 6)
    p.cyl("DarkSteel", (x, y + 0.153, z), 0.074, 0.01, seg=18)

def rungs(p, x, z, y0, y1, wide=0.42):
    """A ladder up a side."""
    for s in (-1, 1):
        p.tube("Steel", [(x, y0, z + s * wide / 2), (x, y1, z + s * wide / 2)], 0.018, 8)
    n = max(2, round((y1 - y0) / 0.29))
    for k in range(n):
        y = y0 + 0.06 + k * (y1 - y0 - 0.1) / max(n - 1, 1)
        p.box("DarkSteel", (x - 0.03, y - 0.012, z - wide / 2), (x + 0.03, y + 0.012, z + wide / 2), 0.0)

def ramp(p, half, z, y, run):
    """Let down behind, from its hinge to the ground."""
    long = math.hypot(run, y)
    lean = math.degrees(math.atan2(y, run))
    with p.at((0, y / 2 - 0.02, z + run / 2), pitch=lean):
        p.box("Enamel", (-half, -0.045, -long / 2), (half, 0.0, long / 2 - 0.05), 0.01)
        n = int(long / 0.17)
        for k in range(n):
            zz = -long / 2 + 0.1 + k * (long - 0.24) / (n - 1)
            p.box("DarkPlastic", (-half + 0.1, -0.002, zz - 0.022), (half - 0.1, 0.014, zz + 0.022), 0.0)
        for s in (-1, 1):
            p.box("Plastic", (s * (half - 0.04) - 0.03, -0.002, -long / 2 + 0.02), (s * (half - 0.04) + 0.03, 0.004, long / 2 - 0.07), 0.0, tint=OCHRE)
    for s in (-1, 1):
        p.cyl("DarkSteel", (s * (half - 0.16), y - 0.05, z), 0.04, 0.2, "x", 12)
        p.tube("Steel", [(s * (half + 0.05), y + 0.85, z - 0.08), (s * (half - 0.02), y * 0.5 + 0.02, z + run * 0.5)], 0.016, 8)

def light(p, z0, z1, y):
    """Along a ceiling."""
    p.box("DarkSteel", (-0.09, y - 0.02, z0 - 0.03), (0.09, y + 0.02, z1 + 0.03), 0.004)
    p.box("Screen", (-0.06, y - 0.028, z0), (0.06, y - 0.016, z1), 0.0, tint=WARM)

def rail(p, pts, r=0.02):
    p.tube("Plastic", pts, r, 8, 0.06, tint=OCHRE)

# How the cabs of the larger ones are shaped
NOSE = (0.55, 1.0, 0.95, 1.3, 0.9, 1.5, 0.74, 1.62)
BROW = (0.7, 0.95, 1.18, 1.42, 1.12, 2.15, 0.78, 2.78)

def cab(p, z0, z1, way=None, door=None):
    """A cab with its glass all round its front, its floor at 1.15: closed behind or with a way through, or a hatch up in one side."""
    mid = z0 + 1.05
    faces = {(0, ROOF): "pane", (0, UP_L): "pane", (0, UP_R): "pane", (1, UP_R): "pane", (1, UP_L): "pane"}
    if door:
        for f in ((SIDE_L, UP_L) if door < 0 else (SIDE_R, UP_R)):
            faces[(1, f)] = "open"
    hull = Hull(p, [(z0, NOSE), (mid, BROW), (z1 - 0.18, BROW), (z1, BROW)], faces, [z1 - 0.09])
    ring = ring_of(BROW)
    # The brow over the glass, and a bar down the middle of it
    p.box("DarkSteel", (-0.8, 2.76, mid - 0.06), (0.8, 2.84, mid + 0.05), 0.012)
    a, b = Vector((0, 1.62, z0)), Vector((0, 2.78, mid))
    n = Vector((0, b.z - a.z, a.y - b.y)).normalized()
    p.prism("DarkSteel", [(q.z, q.y) for q in (a + n * 0.03, b + n * 0.03, b - n * 0.08, a - n * 0.08)], "x", -0.035, 0.035, 0.0)
    bulkhead(p, NOSE, z0 + 0.03, thick=0.06)
    bulkhead(p, BROW, z1 - 0.05, way)
    p.box("DarkSteel", (-0.62, 1.05, z0 - 0.05), (0.62, 1.2, z0 + 0.02), 0.02, 2)
    for s in (-1, 1):
        lamps(p, s * 0.52, 1.4, z0 - 0.01, 2, 0.16, 0.06)
    hull.floor(z0 + 0.1, z1 - 0.1, 1.15, half=0.76)
    console(p, 0.72, 1.62, z0 + 0.52)
    for s in (-1, 1):
        seat(p, s * 0.4, 1.15, z0 + 1.42)
        stick(p, s * 0.72, 1.62, z0 + 1.3)
        p.box("DarkSteel", (s * 0.72 - 0.04, 1.15, z0 + 1.14), (s * 0.72 + 0.04, 1.5, z0 + 1.38), 0.0)
    light(p, mid + 0.25, z1 - 0.4, 2.71)
    beacon(p, 0.45, 2.78, z1 - 0.4)
    lamps(p, 0.0, 2.9, mid - 0.02, 5, 0.15, 0.05)
    if door:
        # The hatch, up on its arms, its frame and a ladder to it
        s = door
        za, zb = mid + 0.02, z1 - 0.2
        with p.at((s * 0.79, 2.8, 0), roll=s * 100.0):
            q = [(0.0, 0.0), (s * 0.36, -0.63), (s * 0.42, -1.34)]
            for (xa, ya), (xb, yb) in zip(q, q[1:]):
                c = [(xa, ya, za + 0.02), (xb, yb, za + 0.02), (xb, yb, zb - 0.02), (xa, ya, zb - 0.02)]
                if ya == 0.0:
                    pane(p, c, (-s * 2.0, -1.0, (za + zb) / 2))
                else:
                    slab(p, "Enamel", c, 0.06, (-s * 2.0, -1.0, (za + zb) / 2))
        for z in (za + 0.1, zb - 0.1):
            p.tube("Steel", [(s * 1.1, 2.17, z), (s * 1.34, 3.2, z)], 0.016, 8)
        for z in (za - 0.012, zb + 0.012):
            pts = [(s * x, y, z) for x, y in ring[1:4]]
            p.tube("Plastic", pts, 0.028, 8, tint=OCHRE)
        p.tube("Plastic", [(s * 1.18, 1.43, za - 0.012), (s * 1.18, 1.43, zb + 0.012)], 0.028, 8, tint=OCHRE)
        rungs(p, s * 1.3, (za + zb) / 2, 0.3, 1.42)
        for y in (0.95, 1.38):
            for zz in (-0.21, 0.21):
                p.tube("Steel", [(s * 1.3, y, (za + zb) / 2 + zz), (s * (0.75 if y < 1.0 else 1.14), y + 0.04, (za + zb) / 2 + zz)], 0.014, 6)
    return hull

def spine(p, z0, z1, y=0.82, half=0.3):
    """The frame all of it hangs on."""
    for s in (-1, 1):
        p.box("DarkSteel", (s * half - 0.05, y - 0.13, z0), (s * half + 0.05, y + 0.13, z1), 0.008)
    n = max(2, round((z1 - z0) / 0.7))
    for k in range(n + 1):
        z = z0 + 0.06 + (z1 - z0 - 0.12) * k / n
        p.box("DarkSteel", (-half, y - 0.08, z - 0.035), (half, y + 0.08, z + 0.035), 0.0)
    p.tube("Steel", [(-0.12, y + 0.02, z0 + 0.1), (-0.12, y + 0.02, z1 - 0.1)], 0.035, 10)
    p.tube("DarkPlastic", [(0.1, y + 0.02, z0 + 0.1), (0.1, y + 0.02, z1 - 0.1)], 0.028, 10)

def packs(p, s, x, y, z, n=3):
    """Cells slid into the side, a handle on each."""
    for at in (z + 0.12, z + n * 0.3 - 0.12):  # Held off the frame
        p.box("DarkSteel", (min(s * 0.28, s * (x + 0.04)), y + 0.28, at - 0.045), (max(s * 0.28, s * (x + 0.04)), y + 0.36, at + 0.045), 0.0)
    p.box("DarkSteel", (min(s * x, s * (x + 0.3)), y - 0.03, z - 0.02), (max(s * x, s * (x + 0.3)), y + 0.4, z + n * 0.3 + 0.0), 0.012)
    for k in range(n):
        a = z + 0.02 + k * 0.3
        p.box("Enamel", (min(s * (x + 0.1), s * (x + 0.33)), y + 0.0, a), (max(s * (x + 0.1), s * (x + 0.33)), y + 0.37, a + 0.25), 0.014, 2)
        p.handle("Steel", (s * (x + 0.33), y + 0.27, a + 0.05), (s * (x + 0.33), y + 0.27, a + 0.2), (s * 0.04, 0, 0), 0.009)
        p.box("Screen", (min(s * (x + 0.328), s * (x + 0.336)), y + 0.08, a + 0.09), (max(s * (x + 0.328), s * (x + 0.336)), y + 0.11, a + 0.16), 0.0, tint=(0.7, 1.4, 0.8))

def hauler():
    """A cab and a hold joined by a collar, walked through from the ramp to the seats."""
    p = Prop("vehicle_hauler", 21)
    cab(p, -4.1, -1.8, (0.42, 1.17, 2.5))
    # The collar between them
    small = (0.62, 1.03, 0.98, 1.5, 0.92, 2.1, 0.62, 2.62)
    for k in range(4):
        hoop(p, "DarkPlastic", ring_of(small), -1.8 + k * 0.1, -1.72 + k * 0.1, -0.05, 0.05 if k % 2 else 0.1)
    hoop(p, "DarkPlastic", ring_of(small), -1.84, -1.36, -0.09, -0.02)
    p.box("DarkSteel", (-0.6, 1.1, -1.95), (0.6, 1.15, -1.3), 0.0)
    hold = (0.72, 0.97, 1.28, 1.5, 1.28, 2.3, 0.86, 2.98)
    z0, z1 = -1.4, 3.4
    stops = [z0, z0 + 1.2, z0 + 2.4, z0 + 3.6, z1]
    hull = Hull(p, [(z, hold) for z in stops], {(1, UP_L): "pane", (1, UP_R): "pane"}, [stops[0] + 0.06, *stops[1:4], z1 - 0.06])
    bulkhead(p, hold, z0 + 0.05, (0.42, 1.17, 2.5))
    bulkhead(p, hold, z1 - 0.06, (0.78, 1.17, 2.72))
    hull.floor(z0 + 0.02, z1 - 0.02, 1.15, half=0.94)
    light(p, z0 + 0.5, z1 - 0.7, 2.9)
    ramp(p, 0.76, z1 + 0.03, 1.13, 2.1)
    spine(p, -3.4, 3.2, 0.78)
    for z in (-2.75, 0.75, 2.2):
        for s in (-1, 1):
            wheel(p, s * 1.2, z, 0.58, 0.34, s)
            leg(p, s * 1.2, z, 0.58, s, (0.33, 0.8, z - 0.55 if z > 0 else z + 0.55))
    packs(p, -1, 0.5, 0.42, -1.15, 3)
    packs(p, 1, 0.5, 0.42, -1.15, 3)
    for s in (-1, 1):
        tails(p, s * 1.08, 1.9, z1 - 0.0)
        # What is lashed in it is held to these
        for z in (-0.6, 0.6, 1.8, 2.8):
            p.box("Steel", (min(s * 1.19, s * 1.22), 1.72, z - 0.35), (max(s * 1.19, s * 1.22), 1.78, z + 0.35), 0.0)
    for k, (x, y, w, h, d, t) in enumerate(((-0.62, 1.15, 0.5, 0.5, 0.7, GREY), (-0.62, 1.65, 0.46, 0.36, 0.5, OCHRE), (0.66, 1.15, 0.46, 0.62, 0.9, GREY))):
        z = -0.85 + 0.1 * k
        p.box("Plastic", (x - w / 2, y, z - d / 2 + 0.2), (x + w / 2, y + h, z + d / 2 + 0.2), 0.03, 2, tint=t)
        for e in (-0.3, 0.3):
            p.box("DarkSteel", (x - w / 2 - 0.012, y + 0.02, z + 0.2 + e * d - 0.03), (x + w / 2 + 0.012, y + h + 0.012, z + 0.2 + e * d + 0.03), 0.004)
    return p

def tanker():
    """A cab before three pressure spheres in their cradles."""
    p = Prop("vehicle_tanker", 22)
    cab(p, -4.3, -2.0, None, door=-1)
    spine(p, -3.6, 4.2, 0.78, 0.34)
    r, y = 0.98, 1.98
    for k, z in enumerate((-0.75, 1.3, 3.35)):
        prof = [(math.sin(a) * r, -math.cos(a) * r) for a in (math.pi * i / 18 for i in range(19))]
        prof[0], prof[-1] = (0.0, -r), (0.0, r)
        p.lathe("Paint", prof, (0, y, z), "y", 36, tint=(1.25, 1.45, 2.8))
        p.lathe("Steel", [(r - 0.02, -0.05), (r + 0.025, -0.05), (r + 0.025, 0.05), (r - 0.02, 0.05), (r - 0.02, -0.05)], (0, y, z), "y", 36)
        # Its cradle
        for s in (-1, 1):
            for t in (-1, 1):
                p.tube("DarkSteel", [(s * 0.34, 0.88, z + t * 0.62), (s * 0.94, 1.5, z + t * 0.6), (s * 0.76, y, z + t * 0.66)], 0.045, 10, 0.1)
            p.tube("DarkSteel", [(s * 0.9, 1.45, z - 0.62), (s * 0.9, 1.45, z + 0.62)], 0.035, 8)
        p.cyl("DarkSteel", (0, y - r + 0.03, z), 0.3, 0.16, seg=20, bevel=0.02)
        p.cyl("DarkSteel", (0, 0.97, z), 0.2, 0.2, seg=18)
        p.cyl("Steel", (0, y + r + 0.03, z), 0.19, 0.12, seg=20, bevel=0.015)
        for i in range(8):
            a = 2 * math.pi * i / 8
            p.bolt("DarkSteel", (math.cos(a) * 0.15, y + r + 0.095, z + math.sin(a) * 0.15), "y", 0.013, 0.02)
        p.tube("DarkSteel", [(0, y + r + 0.08, z), (0, y + r + 0.17, z)], 0.02, 8)
        pts = [(math.cos(2 * math.pi * i / 14) * 0.1, y + r + 0.17, z + math.sin(2 * math.pi * i / 14) * 0.1) for i in range(14)]
        p.tube("Plastic", pts, 0.012, 6, closed=True, tint=RED)
        for dx, dz in ((0.1, 0.0), (0.0, 0.1)):
            p.tube("Plastic", [(-dx, y + r + 0.17, z - dz), (dx, y + r + 0.17, z + dz)], 0.009, 6, tint=RED)
    # The walk past their tops, and the pipe under them
    p.tube("Steel", [(-0.42, 1.12, -1.6), (-0.42, 1.12, 4.0), (-0.42, 0.95, 4.16), (-0.42, 0.95, 4.3)], 0.05, 12, 0.1)
    for s in (-1, 1):
        rail(p, [(s * 1.12, 1.0, -1.7), (s * 1.12, 1.62, -1.7), (s * 1.12, 1.62, 4.2), (s * 1.12, 1.0, 4.2)])
        p.box("DarkSteel", (min(s * 0.98, s * 1.2), 0.96, -1.8), (max(s * 0.98, s * 1.2), 1.0, 4.25), 0.0)
        for k in range(4):
            z = -1.7 + k * 5.9 / 3
            p.box("DarkSteel", (min(s * 0.36, s * 1.1), 0.88, z - 0.04), (max(s * 0.36, s * 1.1), 0.965, z + 0.04), 0.0)
            if 0 < k < 3:
                p.tube("Plastic", [(s * 1.12, 1.0, z), (s * 1.12, 1.62, z)], 0.018, 8, tint=OCHRE)
        tails(p, s * 0.72, 0.84, 4.24)
    p.box("DarkSteel", (-0.85, 0.66, 4.18), (0.85, 1.02, 4.24), 0.01)
    # Where it is filled and drained
    p.box("DarkSteel", (-0.64, 0.7, 4.24), (0.4, 1.0, 4.29), 0.01)
    for x in (-0.42, -0.1, 0.22):
        p.cyl("Steel", (x, 0.86, 4.33), 0.085, 0.12, "z", 20, 0.012)
        p.cyl("DarkSteel", (x, 0.86, 4.4), 0.05, 0.04, "z", 16)
    for z in (-3.0, 0.27, 2.33, 3.75):
        for s in (-1, 1):
            wheel(p, s * 1.14, z, 0.48, 0.32, s)
            leg(p, s * 1.14, z, 0.48, s, (0.37, 0.76, z + (0.5 if z < 0 else -0.5)), 0.32)
    return p

def sled():
    """A long low deck, one seat in a pod at its corner."""
    p = Prop("vehicle_sled", 23)
    y, h, z0, z1 = 0.92, 1.3, -4.0, 4.0
    p.prism("Enamel", [(z0, y - 0.18), (z0 + 0.3, y - 0.36), (z1 - 0.3, y - 0.36), (z1, y - 0.18), (z1, y - 0.03), (z0, y - 0.03)], "x", -h, h, 0.012)
    # A grated deck in its frame
    for s in (-1, 1):
        p.box("DarkSteel", (s * h - 0.06, y - 0.05, z0), (s * h + 0.06, y + 0.05, z1), 0.008)
        p.box("Plastic", (min(s * (h + 0.055), s * (h + 0.066)), y - 0.03, z0 + 0.1), (max(s * (h + 0.055), s * (h + 0.066)), y + 0.03, z1 - 0.1), 0.0, tint=OCHRE)
        for k in range(8):
            z = z0 + 0.5 + k * 1.0
            p.tube("Steel", [(s * (h + 0.05), y + 0.0, z - 0.07), (s * (h + 0.12), y - 0.04, z - 0.07), (s * (h + 0.12), y - 0.04, z + 0.07), (s * (h + 0.05), y + 0.0, z + 0.07)], 0.012, 6, 0.02)
    for z in (z0, z1):
        p.box("DarkSteel", (-h, y - 0.05, z - 0.05), (h, y + 0.049, z + 0.05), 0.006)
    for k in range(26):
        z = z0 + 0.2 + k * (z1 - z0 - 0.4) / 25
        p.box("DarkSteel", (-h + 0.05, y - 0.03, z - 0.09), (h - 0.05, y, z + 0.09), 0.0)
    # The pod
    with p.at((-0.62, 0, z0 + 1.0)):
        low = (0.36, 0.92, 0.6, 1.14, 0.58, 1.75, 0.36, 2.36)
        nose = (0.3, 0.94, 0.48, 1.1, 0.46, 1.26, 0.32, 1.36)
        pod_hull = Hull(p, [(-1.0, nose), (-0.25, low), (0.75, low)], {(0, ROOF): "pane", (0, UP_L): "pane", (0, UP_R): "pane", (1, UP_R): "pane", (1, SIDE_L): "open", (1, UP_L): "open"}, [0.7], stripe=False)
        bulkhead(p, nose, -0.97, thick=0.06)
        bulkhead(p, low, 0.68)
        pod_hull.floor(-0.9, 0.66, 1.0, half=0.42)
        with p.at((0, 0, 0)):
            console(p, 0.36, 1.42, -0.5, 1)
        seat(p, 0.0, 1.0, 0.22, low=0.3)
        stick(p, 0.4, 1.42, 0.08)
        p.box("DarkSteel", (0.37, 1.0, -0.05), (0.43, 1.3, 0.15), 0.0)
        for z in (-0.24, 0.64):
            p.tube("Plastic", [(-0.6, 1.14, z), (-0.58, 1.75, z), (-0.36, 2.36, z)], 0.024, 8, tint=OCHRE)
        beacon(p, 0.0, 2.36, 0.35)
        lamps(p, 0.0, 2.425, -0.23, 3, 0.14, 0.045)
        lamps(p, 0.0, 1.17, -1.01, 2, 0.2, 0.05)
        rungs(p, -0.8, 0.2, 0.25, 0.9, 0.4)
    lamps(p, 0.85, y + 0.0, z0 - 0.06, 3, 0.15, 0.05)
    for s in (-1, 1):
        tails(p, s * 1.1, y - 0.08, z1 + 0.05)
    p.box("DarkSteel", (-0.4, y - 0.3, z1 - 0.1), (0.4, y - 0.1, z1 + 0.02), 0.01)
    # What it carries: two cells for a ship on chocks, and a crate, all of it strapped
    for z in (-0.9, 0.55):
        body = [(0.0, -1.05), (0.3, -1.05), (0.42, -0.95), (0.5, -0.78), (0.5, 0.78), (0.42, 0.95), (0.3, 1.05), (0.0, 1.05)]
        p.lathe("Plastic", body, (0.0, y + 0.58, z), "x", 8, tint=(0.55, 0.62, 0.68), sharp=20.0, pitch=22.5)
        for x in (-0.6, 0.0, 0.6):
            p.lathe("DarkSteel", [(0.47, -0.05), (0.535, -0.05), (0.535, 0.05), (0.47, 0.05), (0.47, -0.05)], (x, y + 0.58, z), "x", 8, sharp=20.0, pitch=22.5)
        for x in (-0.75, 0.75):
            p.prism("DarkPlastic", [(z - 0.5, y), (z + 0.5, y), (z + 0.36, y + 0.2), (z + 0.2, y + 0.1), (z - 0.2, y + 0.1), (z - 0.36, y + 0.2)], "x", x - 0.07, x + 0.07, 0.006)
        for x in (-1.06, 1.06):
            p.cyl("Steel", (x, y + 0.58, z), 0.12, 0.08, "x", 16, 0.01)
    p.box("Plastic", (-0.95, y, 1.75), (0.95, y + 1.1, 3.35), 0.05, 2, tint=GREY)
    for z in (1.95, 2.55, 3.15):
        p.box("DarkSteel", (-0.97, y + 0.01, z - 0.04), (0.97, y + 1.12, z + 0.04), 0.006)
    for x in (-0.6, 0.6):
        p.box("Steel", (x - 0.07, y + 0.5, 3.34), (x + 0.07, y + 0.62, 3.38), 0.006)
    for z in (2.25, 2.85):
        p.tube("Fabric", [(-1.28, y + 0.04, z), (-0.97, y + 1.12, z), (0.97, y + 1.12, z), (1.28, y + 0.04, z)], 0.024, 6, 0.05, tint=OCHRE, flat=0.3)
    for z in (-0.9, 0.55):
        for x in (-0.3, 0.3):
            over = [(x, y + 0.58 + math.sin(math.radians(a)) * 0.503, z + math.cos(math.radians(a)) * 0.503) for a in range(-10, 191, 20)]
            p.tube("Fabric", [(x, y, z + 0.56), *over, (x, y, z - 0.56)], 0.024, 6, tint=OCHRE, flat=0.3)
    for z in (-2.7, -0.9, 0.9, 2.7):
        for s in (-1, 1):
            wheel(p, s * 0.98, z, 0.33, 0.42, s)
            p.prism("DarkSteel", [(z - 0.32, y - 0.32), (z + 0.32, y - 0.32), (z + 0.08, 0.27), (z - 0.08, 0.27)], "x", s * 0.68 - 0.04, s * 0.68 + 0.04, 0.006)
            p.cyl("Steel", (s * 0.74, 0.33, z), 0.05, 0.2, "x", 14)
    return p

def mule():
    """Two seats in an open cage on four sprung wheels: it draws whatever is hitched to it."""
    p = Prop("vehicle_mule", 24)
    # The tub, chined like the rest
    p.prism("Enamel", [(-1.72, 0.62), (-1.4, 0.44), (1.35, 0.44), (1.62, 0.6), (1.62, 0.78), (-0.5, 0.78), (-0.62, 0.98), (-1.3, 0.92), (-1.72, 0.76)], "x", -0.52, 0.52, 0.02, 2)
    for s in (-1, 1):
        p.prism("Enamel", [(-0.66, 0.5), (1.0, 0.5), (1.0, 0.76), (-0.66, 0.76)], "x", min(s * 0.5, s * 0.84), max(s * 0.5, s * 0.84), 0.016, 2)
        p.box("Plastic", (min(s * 0.83, s * 0.845), 0.6, -0.6), (max(s * 0.83, s * 0.845), 0.66, 0.94), 0.0, tint=OCHRE)
        p.box("DarkPlastic", (min(s * 0.12, s * 0.8), 0.755, -0.6), (max(s * 0.12, s * 0.8), 0.772, 0.0), 0.0)
        seat(p, s * 0.44, 0.77, 0.34, low=0.22)
        # The cage
        p.tube("DarkSteel", [(s * 0.5, 0.9, -0.98), (s * 0.78, 1.18, -0.62), (s * 0.72, 2.12, -0.2), (s * 0.72, 2.12, 0.78), (s * 0.78, 0.74, 0.98)], 0.034, 10, 0.12)
        p.tube("DarkSteel", [(s * 0.78, 1.18, -0.62), (s * 0.8, 0.74, -0.62)], 0.028, 10)
        rail(p, [(s * 0.79, 0.76, 0.2), (s * 0.84, 1.16, 0.2), (s * 0.84, 1.16, 0.74), (s * 0.77, 1.16, 0.93)], 0.018)
        for z in (-1.16, 1.16):
            wheel(p, s * 0.98, z, 0.46, 0.3, s)
            leg(p, s * 0.98, z, 0.46, s, (0.4, 0.62, z * 0.5), 0.3)
        lamps(p, s * 0.3, 0.72, -1.73, 2, 0.13, 0.045)
        tails(p, s * 0.42, 0.69, 1.61)
    for z, y in ((-0.2, 2.12), (0.28, 2.12), (0.78, 2.12)):
        p.tube("DarkSteel", [(-0.72, y, z), (0.72, y, z)], 0.028, 10)
    p.tube("DarkSteel", [(-0.78, 1.18, -0.62), (0.78, 1.18, -0.62)], 0.028, 10)
    p.box("Enamel", (-0.66, 2.13, -0.18), (0.66, 2.165, 0.76), 0.01)
    lamps(p, 0.0, 2.2, -0.26, 5, 0.17, 0.05)
    beacon(p, 0.5, 2.165, 0.58)
    slab(p, "Glass", [(-0.74, 1.2, -0.63), (0.74, 1.2, -0.63), (0.69, 2.08, -0.23), (-0.69, 2.08, -0.23)], 0.014, (0, 1, 2))
    console(p, 0.62, 1.12, -0.6, 2)
    stick(p, 0.0, 1.16, 0.1)
    p.box("DarkSteel", (-0.045, 0.77, -0.05), (0.045, 1.03, 0.18), 0.0)
    # Its cells behind the seats, and a bin over them
    p.box("DarkSteel", (-0.6, 0.77, 0.98), (0.6, 0.82, 1.6), 0.006)
    for k in range(4):
        x = -0.44 + k * 0.293
        p.box("Plastic", (x - 0.13, 0.82, 1.04), (x + 0.13, 1.14, 1.54), 0.014, 2, tint=GREY)
        p.handle("Steel", (x, 1.14, 1.2), (x, 1.14, 1.38), (0, 0.04, 0), 0.009)
        p.box("Screen", (x - 0.05, 1.02, 1.537), (x + 0.05, 1.05, 1.544), 0.0, tint=(0.7, 1.4, 0.8))
    # What it draws by, and a winch before it
    for s in (-1, 1):
        p.box("DarkSteel", (-0.12, 0.56 + s * 0.05 - 0.012, 1.58), (0.12, 0.56 + s * 0.05 + 0.012, 1.86), 0.004)
    p.cyl("Steel", (0, 0.57, 1.8), 0.025, 0.24, seg=12, bevel=0.004)
    p.box("DarkSteel", (-0.3, 0.42, -1.76), (0.3, 0.6, -1.6), 0.012)
    p.cyl("Steel", (0, 0.51, -1.78), 0.055, 0.44, "x", 18)
    for s in (-1, 1):
        p.cyl("DarkSteel", (s * 0.23, 0.51, -1.78), 0.09, 0.025, "x", 18)
    return p

def loader():
    """Sat in, two arms before it, on four feet with wheels in them."""
    p = Prop("vehicle_loader", 25)
    for sx in (-1, 1):
        for z, reach in ((-0.95, -1), (1.05, 1)):
            x = sx * 0.92
            a, b = Vector((sx * 0.28, 0.62, 0.22 * reach)), Vector((x, 0.42, z))
            p.tube("Enamel", [tuple(a), (x * 0.86, 0.62, z * 0.72), tuple(b)], 0.1, 10, 0.12)
            p.tube("Steel", [(sx * 0.24, 0.86, 0.12 * reach), (x * 0.78, 0.72, z * 0.66)], 0.028, 10)
            p.cyl("DarkSteel", (x, 0.44, z), 0.13, 0.2, seg=18, bevel=0.02)
            for s in (-1, 1):
                p.box("DarkSteel", (x + s * 0.13 - 0.015, 0.14, z - 0.07), (x + s * 0.13 + 0.015, 0.4, z + 0.07), 0.006)
            p.box("DarkSteel", (x - 0.145, 0.36, z - 0.07), (x + 0.145, 0.4, z + 0.07), 0.004)
            wheel(p, x, z, 0.24, 0.22, sx)
    p.cyl("DarkSteel", (0, 0.66, 0.1), 0.42, 0.24, seg=32, bevel=0.03)
    p.lathe("Steel", [(0.4, -0.03), (0.47, -0.03), (0.47, 0.03), (0.4, 0.03), (0.4, -0.03)], (0, 0.8, 0.1), "y", 32)
    # The cage it is driven from
    p.prism("Enamel", [(-0.5, 0.82), (0.62, 0.82), (0.92, 1.06), (0.92, 1.72), (0.7, 1.86), (0.52, 1.72), (0.46, 0.94), (-0.5, 0.94)], "x", -0.5, 0.5, 0.025, 2)
    p.box("DarkPlastic", (-0.42, 0.935, -0.46), (0.42, 0.95, 0.42), 0.0)
    seat(p, 0.0, 0.94, 0.12, low=0.3)
    for s in (-1, 1):
        stick(p, s * 0.38, 1.42, 0.02)
        p.box("DarkSteel", (s * 0.38 - 0.04, 0.94, -0.06), (s * 0.38 + 0.04, 1.3, 0.1), 0.0)
        p.tube("DarkSteel", [(s * 0.46, 0.94, -0.46), (s * 0.52, 1.5, -0.5), (s * 0.46, 2.26, -0.2), (s * 0.46, 2.26, 0.6), (s * 0.46, 1.74, 0.72)], 0.036, 10, 0.14)
        # Shoulder, upper arm, forearm and what it grips with
        sh, el, wr = (s * 0.74, 1.62, 0.34), (s * 0.86, 1.9, -0.72), (s * 0.7, 1.05, -1.42)
        p.cyl("DarkSteel", (s * 0.62, 1.62, 0.34), 0.15, 0.32, "x", 22, 0.02)
        p.box("DarkSteel", (min(s * 0.4, s * 0.57), 1.5, 0.3), (max(s * 0.4, s * 0.57), 1.74, 0.62), 0.012)
        def limb(a, b, w0, w1, d, kind="Enamel"):
            a, b = Vector(a), Vector(b)
            u = (b - a)
            u2 = Vector((0, u.y, u.z)).normalized()
            n = Vector((0, -u2.z, u2.y))
            bm = bmesh.new()
            v = []
            for c, w in ((a, w0), (a.lerp(b, 0.3), w0 * 1.15), (b, w1)):
                v.append([bm.verts.new(c + n * (e * w) + Vector((f * d, 0, 0))) for e, f in ((1, 1), (1, -1), (-1, -1), (-1, 1))])
            bm.faces.new(v[0])
            bm.faces.new(v[-1])
            for r0, r1 in zip(v, v[1:]):
                for i in range(4):
                    bm.faces.new((r0[i], r0[(i + 1) % 4], r1[(i + 1) % 4], r1[i]))
            p.add(kind, bm)
        limb(sh, el, 0.12, 0.09, 0.075)
        limb(el, wr, 0.1, 0.07, 0.065)
        for c, r in ((sh, 0.15), (el, 0.125), (wr, 0.1)):
            p.cyl("DarkSteel", c, r, 0.21, "x", 20, 0.014)
            p.cyl("Steel", (c[0], c[1], c[2]), r * 0.45, 0.25, "x", 14)
        p.tube("Steel", [(s * 0.74, 1.5, 0.27), (s * 0.84, 1.77, -0.56)], 0.026, 10)
        p.tube("DarkSteel", [(s * 0.74, 1.5, 0.27), (s * 0.79, 1.635, -0.145)], 0.045, 12)
        p.tube("Steel", [(s * 0.83, 1.98, -0.5), (s * 0.78, 1.55, -1.12)], 0.024, 10)
        p.tube("DarkSteel", [(s * 0.83, 1.98, -0.5), (s * 0.805, 1.76, -0.82)], 0.04, 12)
        p.tube("DarkPlastic", [(s * 0.66, 1.72, 0.3), (s * 0.7, 2.1, -0.3), (s * 0.74, 1.95, -0.86), (s * 0.62, 1.2, -1.3)], 0.016, 6, 0.2)
        # A paddle flat to the load
        p.box("DarkSteel", (s * 0.565 - 0.03, 0.62, -1.95), (s * 0.565 + 0.03, 1.2, -1.2), 0.012)
        p.box("DarkPlastic", (min(s * 0.505, s * 0.54), 0.65, -1.92), (max(s * 0.505, s * 0.54), 1.17, -1.23), 0.006)
        p.box("DarkSteel", (min(s * 0.59, s * 0.68), 0.98, -1.56), (max(s * 0.59, s * 0.68), 1.12, -1.28), 0.008)
        p.box("DarkSteel", (min(s * 0.3, s * 0.56), 0.6, -1.9), (max(s * 0.3, s * 0.56), 0.635, -1.26), 0.004)
    for z in (-0.18, 0.6):
        p.tube("DarkSteel", [(-0.46, 2.26, z), (0.46, 2.26, z)], 0.03, 10)
    for k in range(6):
        z = -0.06 + k * 0.115
        p.box("DarkSteel", (-0.46, 2.25, z - 0.012), (0.46, 2.275, z + 0.012), 0.0)
    lamps(p, 0.0, 2.36, -0.24, 4, 0.16, 0.05)
    p.box("DarkSteel", (-0.3, 2.27, -0.22), (0.3, 2.31, -0.16), 0.0)
    beacon(p, 0.0, 2.275, 0.5)
    with p.at((0.0, 1.38, -0.42), pitch=-8):
        p.box("DarkSteel", (-0.15, -0.09, -0.02), (0.15, 0.1, 0.012), 0.008)
        p.box("Screen", (-0.13, -0.07, 0.011), (0.13, 0.08, 0.015), 0.0, tint=(0.6, 1.0, 0.9))
    p.tube("DarkSteel", [(0.0, 0.94, -0.44), (0.0, 1.3, -0.44)], 0.025, 8)
    # What runs it, at its back
    for k in range(5):
        p.box("DarkPlastic", (-0.36, 1.16 + k * 0.1, 0.905), (0.36, 1.2 + k * 0.1, 0.93), 0.003)
    for s in (-1, 1):
        p.cyl("Steel", (s * 0.28, 1.86, 0.76), 0.06, 0.34, seg=16, bevel=0.01)
        tails(p, s * 0.44, 1.42, 0.925)
    # A crate held up in its arms
    p.box("Plastic", (-0.5, 0.64, -1.98), (0.5, 1.3, -1.14), 0.035, 2, tint=GREY)
    for z in (-1.8, -1.32):
        p.box("DarkSteel", (-0.49, 0.65, z - 0.035), (0.49, 1.312, z + 0.035), 0.005)
    return p

def carrier():
    """What fetches a crew: in by its side, seats facing over the way down its middle."""
    p = Prop("vehicle_carrier", 26)
    floor = 0.86
    body = (0.86, 0.66, 1.36, 1.12, 1.34, 1.95, 0.96, 2.74)
    nose = (0.7, 0.78, 1.08, 1.02, 1.04, 1.2, 0.86, 1.32)
    z0, z1 = -4.4, 4.2
    stops = [z0, z0 + 1.15, -2.35, -1.1, 0.35, 1.8, 3.2, z1]
    tail = (0.8, 0.8, 1.24, 1.16, 1.2, 1.85, 0.86, 2.5)
    stations = [(z, nose if k == 0 else tail if k == 7 else body) for k, z in enumerate(stops)]
    faces = {(0, ROOF): "pane", (0, UP_L): "pane", (0, UP_R): "pane", (1, UP_L): "pane", (1, UP_R): "pane"}
    for k in (3, 4, 5):
        faces[(k, UP_L)] = faces[(k, UP_R)] = "pane"
    faces[(2, UP_L)] = "pane"
    for f in (LOW_R, SIDE_R, UP_R):
        faces[(2, f)] = "open"
    hull = Hull(p, stations, faces, [*stops[1:7]])
    bulkhead(p, nose, z0 + 0.03, thick=0.06)
    bulkhead(p, tail, z1 - 0.04, thick=0.06)
    hull.floor(stops[1] - 0.95, z1 - 0.1, floor, half=0.92)
    # Its door, slid back along its side, the frame of it and a step
    za, zb = stops[2] + 0.055, stops[3] - 0.055
    ring = grown(ring_of(body), 0.1)
    for (a, b, what) in ((0, 1, "plate"), (1, 2, "plate"), (2, 3, "pane")):
        q = [(*ring[a], zb + 0.14), (*ring[b], zb + 0.14), (*ring[b], zb + 1.3), (*ring[a], zb + 1.3)]
        if what == "pane":
            pane(p, q, (0, 1.7, zb + 0.7))
        else:
            slab(p, "Enamel", q, 0.05, (0, 1.7, zb + 0.7))
    for y, x in ((2.66, 1.05), (0.98, 1.27)):
        p.tube("Steel", [(x, y, za - 0.02), (x, y, zb + 1.34)], 0.022, 8)
    r8 = ring_of(body)
    for z in (za, zb):
        p.tube("Plastic", [(*grown(r8, 0.03)[k], z) for k in range(4)], 0.03, 8, tint=OCHRE)
    p.box("DarkSteel", (0.8, 0.4, za + 0.08), (1.5, 0.44, zb - 0.08), 0.006)
    p.box("Plastic", (1.44, 0.436, za + 0.1), (1.5, 0.446, zb - 0.1), 0.0, tint=OCHRE)
    for z in (za + 0.14, zb - 0.14):
        p.prism("DarkSteel", [(0.72, 0.66), (0.86, 0.66), (1.42, 0.41), (0.9, 0.41)], "z", z - 0.02, z + 0.02, 0.0)
    rail(p, [(1.2, 0.95, za), (1.2, 0.95, za + 0.09), (1.2, 2.2, za + 0.09), (1.04, 2.6, za + 0.09), (1.04, 2.6, za)], 0.018)
    # Two at the front
    console(p, 0.86, 1.36, z0 + 0.5)
    for s in (-1, 1):
        seat(p, s * 0.46, floor, z0 + 1.45)
        stick(p, s * 0.84, 1.36, z0 + 1.32)
        p.box("DarkSteel", (s * 0.84 - 0.04, floor, z0 + 1.16), (s * 0.84 + 0.04, 1.24, z0 + 1.4), 0.0)
    # The crew's seats against its sides
    for s in (-1, 1):
        for z in ((-1.95, -1.45) if s < 0 else ()) + (-0.72, -0.12, 0.72, 1.36, 2.16, 2.8):
            seat(p, s * 0.86, floor, z, yaw=90.0 * s, low=0.36, short=True)
        rail(p, [(s * 0.32, 2.56, za), (s * 0.32, 2.56, 3.3)], 0.017)
        for z in (za + 0.2, 0.35, 1.8, 3.1):
            p.cyl("Steel", (s * 0.32, 2.62, z), 0.012, 0.13, seg=8)
        lamps(p, s * 0.7, 1.12, z0 - 0.01, 2, 0.16, 0.055)
        tails(p, s * 0.98, 1.5, z1 - 0.0)
    light(p, za + 0.1, 3.1, 2.665)
    lamps(p, 0.0, 2.84, stops[1] + 0.02, 5, 0.16, 0.05)
    beacon(p, 0.5, 2.74, stops[1] + 0.5)
    # On its roof what keeps the air in it fit to breathe
    p.box("Enamel", (-0.6, 2.73, 1.95), (0.6, 2.98, 3.05), 0.04, 2)
    for x in (-0.28, 0.28):
        p.cyl("DarkSteel", (x, 2.985, 2.5), 0.22, 0.03, seg=24)
        for k in range(3):
            p.box("Steel", (x - 0.2, 2.998, 2.4 + k * 0.1 - 0.01), (x + 0.2, 3.008, 2.4 + k * 0.1 + 0.01), 0.0)
    # A hatch in its tail
    c = 0.16
    line = [(0.42, 1.0 + c), (0.42, 2.2 - c), (0.42 - c, 2.2), (-0.42 + c, 2.2), (-0.42, 2.2 - c), (-0.42, 1.0 + c), (-0.42 + c, 1.0), (0.42 - c, 1.0)]
    p.prism("Enamel", line, "z", z1 - 0.02, z1 + 0.03, 0.01)
    hoop(p, "Plastic", line, z1 - 0.02, z1 + 0.018, 0.012, 0.06, OCHRE)
    pts = [(math.cos(2 * math.pi * k / 18) * 0.13, 1.6 + math.sin(2 * math.pi * k / 18) * 0.13, z1 + 0.09) for k in range(18)]
    p.tube("DarkSteel", pts, 0.013, 6, closed=True)
    p.cyl("DarkSteel", (0, 1.6, z1 + 0.06), 0.03, 0.08, "z", 12)
    p.tube("DarkSteel", [(-0.13, 1.6, z1 + 0.09), (0.13, 1.6, z1 + 0.09)], 0.01, 6)
    spine(p, z0 + 0.7, z1 - 0.4, 0.56, 0.3)
    for z in (-3.3, -0.55, 0.95, 3.1):
        for s in (-1, 1):
            wheel(p, s * 1.28, z, 0.44, 0.3, s)
            leg(p, s * 1.28, z, 0.44, s, (0.35, 0.56, z + (0.42 if z < -1 else -0.42)), 0.3)
    return p

def crawler():
    """For bad ground: two hulls hitched together on four track pods, a ramp behind."""
    p = Prop("vehicle_crawler", 27)
    cab(p, -4.2, -1.9, (0.42, 1.17, 2.5))
    small = (0.62, 1.03, 0.98, 1.5, 0.92, 2.1, 0.62, 2.62)
    for k in range(6):
        hoop(p, "DarkPlastic", ring_of(small), -1.9 + k * 0.1, -1.82 + k * 0.1, -0.05, 0.05 if k % 2 else 0.1)
    hoop(p, "DarkPlastic", ring_of(small), -1.94, -1.28, -0.09, -0.02)
    p.box("DarkSteel", (-0.6, 1.1, -2.05), (0.6, 1.15, -1.2), 0.0)
    body = (0.86, 0.97, 1.3, 1.38, 1.24, 2.1, 0.84, 2.78)
    z0, z1 = -1.32, 2.7
    stops = [z0, z0 + 1.35, z0 + 2.7, z1]
    hull = Hull(p, [(z, body) for z in stops], {(0, UP_L): "pane", (0, UP_R): "pane", (1, UP_L): "pane", (1, UP_R): "pane"}, [z0 + 0.06, stops[1], stops[2], z1 - 0.06])
    bulkhead(p, body, z0 + 0.05, (0.42, 1.17, 2.5))
    bulkhead(p, body, z1 - 0.06, (0.7, 1.17, 2.55))
    hull.floor(z0 + 0.02, z1 - 0.02, 1.15, half=0.98)
    light(p, z0 + 0.5, z1 - 0.7, 2.7)
    ramp(p, 0.68, z1 + 0.03, 1.13, 2.0)
    spine(p, -3.5, 2.5, 0.8)
    for s in (-1, 1):
        for z in (-0.7, 0.0, 0.7, 1.4):
            seat(p, s * 0.78, 1.15, z, yaw=90.0 * s, low=0.34, short=True)
        rail(p, [(s * 0.3, 2.58, z0 + 0.3), (s * 0.3, 2.58, z1 - 0.4)], 0.017)
        for z in (z0 + 0.4, 0.7, z1 - 0.5):
            p.cyl("Steel", (s * 0.3, 2.65, z), 0.012, 0.14, seg=8)
        # Lockers by the ramp
        p.box("Plastic", (min(s * 0.78, s * 1.2), 1.4, 1.9), (max(s * 0.78, s * 1.2), 2.0, 2.45), 0.012, tint=GREY)
        p.box("Steel", (min(s * 0.765, s * 0.782), 1.66, 2.12), (max(s * 0.765, s * 0.782), 1.72, 2.24), 0.004)
        tails(p, s * 1.0, 1.85, z1)
        for z in (-3.1, 1.15):
            pod(p, s * 1.32, z, s)
            p.box("DarkSteel", (min(s * 0.3, s * 1.1), 0.88, z - 0.11), (max(s * 0.3, s * 1.1), 1.08, z + 0.11), 0.012)
        packs(p, s, 0.42, 0.44, -1.55, 3)
        # Rails along its roof
        p.tube("DarkSteel", [(s * 0.72, 2.78, z0 + 0.3), (s * 0.72, 2.95, z0 + 0.3), (s * 0.72, 2.95, z1 - 0.3), (s * 0.72, 2.78, z1 - 0.3)], 0.02, 8, 0.06)
    for k in range(4):
        p.cyl("DarkSteel", (0, 2.95, z0 + 0.4 + k * 1.07), 0.015, 1.44, "x", 8)
    p.box("Plastic", (-0.55, 2.965, 0.6), (0.55, 3.28, 1.6), 0.04, 2, tint=GREY)
    for z in (0.8, 1.4):
        p.box("DarkSteel", (-0.56, 2.97, z - 0.03), (0.56, 3.29, z + 0.03), 0.005)
    # What it looks about with
    p.cyl("DarkSteel", (0.0, 2.84, -0.55), 0.16, 0.14, seg=20)
    p.lathe("Enamel", [(0.0, -0.05), (0.26, -0.05), (0.3, 0.0), (0.28, 0.14), (0.2, 0.25), (0.08, 0.3), (0.0, 0.31)], (0.0, 2.95, -0.55), seg=24)
    p.tube("Steel", [(-0.62, 2.76, -0.95), (-0.62, 4.1, -0.95)], 0.009, 6)
    p.cyl("DarkSteel", (-0.62, 2.82, -0.95), 0.03, 0.1, seg=10)
    # A blade before it, up off the ground
    blade = [(-4.62, 0.3), (-4.58, 0.46), (-4.6, 0.68), (-4.72, 0.86), (-4.78, 0.84), (-4.67, 0.66), (-4.65, 0.46), (-4.7, 0.28)]
    p.prism("Enamel", blade, "x", -1.3, 1.3, 0.0)
    p.box("DarkSteel", (-1.3, 0.24, -4.72), (1.3, 0.34, -4.64), 0.004)
    for s in (-1, 1):
        p.tube("DarkSteel", [(s * 0.45, 0.8, -3.4), (s * 0.45, 0.6, -4.62)], 0.05, 10)
        p.tube("Steel", [(s * 0.3, 0.98, -3.9), (s * 0.3, 0.72, -4.62)], 0.026, 8)
    return p

def lifter():
    """Nobody aboard: a pod slung under a frame, four ducted fans out on its corners."""
    p = Prop("vehicle_lifter", 28)
    pod = [(-0.5, 0.4), (0.5, 0.4), (0.76, 0.66), (0.76, 1.08), (0.6, 1.26), (-0.6, 1.26), (-0.76, 1.08), (-0.76, 0.66)]
    p.prism("Enamel", pod, "z", -1.12, 1.12, 0.02, 2)
    for z in (-1.0, -0.36, 0.36, 1.0):
        hoop(p, "DarkSteel", pod, z - 0.05, z + 0.05, 0.012, 0.03)
    for s in (-1, 1):
        a, b = sorted((s * 0.752, s * 0.768))
        p.box("Plastic", (a, 0.78, -0.94), (b, 0.96, -0.42), 0.0, tint=OCHRE)
        p.box("Plastic", (a, 0.78, 0.42), (b, 0.96, 0.94), 0.0, tint=OCHRE)
    # Its door, behind
    p.box("Enamel", (-0.42, 0.52, 1.1), (0.42, 1.14, 1.15), 0.014, 2)
    for s in (-1, 1):
        p.tube("Steel", [(s * 0.3, 0.56, 1.165), (s * 0.3, 1.1, 1.165)], 0.012, 8)
        p.box("DarkSteel", (s * 0.3 - 0.03, 0.8, 1.14), (s * 0.3 + 0.03, 0.88, 1.18), 0.004)
    # The frame, holding the pod by its hoops
    p.box("DarkSteel", (-0.2, 1.36, -1.3), (0.2, 1.5, 1.3), 0.02, 2)
    for z in (-0.36, 0.36):
        for s in (-1, 1):
            p.box("Steel", (min(s * 0.12, s * 0.5), 1.24, z - 0.05), (max(s * 0.12, s * 0.5), 1.4, z + 0.05), 0.01)
    duct = [(0.56, -0.15), (0.6, -0.17), (0.655, -0.11), (0.665, 0.08), (0.62, 0.15), (0.57, 0.13), (0.55, 0.0), (0.56, -0.15)]
    n = 0
    for z in (-0.98, 0.98):
        p.box("DarkSteel", (-0.86, 1.38, z - 0.075), (0.86, 1.49, z + 0.075), 0.016, 2)
        for s in (-1, 1):
            c = (s * 1.44, 1.52, z)
            p.lathe("Enamel", duct, c, seg=40)
            p.box("DarkSteel", (min(s * 0.74, s * 0.88), 1.38, z - 0.14), (max(s * 0.74, s * 0.88), 1.6, z + 0.14), 0.02, 2)
            # What the fan turns on
            for k in range(3):
                a = k * 2 * math.pi / 3 + (0 if s > 0 else math.pi)
                p.tube("DarkSteel", [(c[0] + math.cos(a) * 0.05, 1.43, z + math.sin(a) * 0.05), (c[0] + math.cos(a) * 0.575, 1.43, z + math.sin(a) * 0.575)], 0.02, 8)
            p.cyl("DarkSteel", (c[0], 1.45, z), 0.085, 0.13, seg=20, bevel=0.01)
            with p.part("fan_%d" % n, c):
                p.lathe("Steel", [(0.0, 0.0), (0.075, 0.0), (0.07, 0.05), (0.04, 0.085), (0.0, 0.095)], (c[0], 1.51, z), seg=20)
                for k in range(5):
                    with p.at((c[0], 1.54, z), yaw=k * 72.0):
                        p.box("DarkPlastic", (0.05, -0.006, -0.055), (0.53, 0.006, 0.055), 0.004, pitch=20.0)
            n += 1
            # A leg under it, and its foot
            p.tube("DarkSteel", [(s * 0.82, 1.42, z), (s * 0.98, 0.9, z * 1.08), (s * 1.02, 0.05, z * 1.14)], 0.035, 10, 0.1)
            p.lathe("DarkPlastic", [(0.0, 0.0), (0.13, 0.0), (0.13, 0.03), (0.05, 0.07), (0.0, 0.07)], (s * 1.02, 0.0, z * 1.14), seg=20)
        p.tube("DarkSteel", [(-0.985, 0.72, z * 1.09), (0.985, 0.72, z * 1.09)], 0.018, 8)
    # Its cells, and what it finds its way by
    for k in range(3):
        z = -0.52 + k * 0.52
        p.box("Plastic", (-0.3, 1.49, z - 0.22), (0.3, 1.72, z + 0.22), 0.03, 2, tint=GREY)
        p.handle("Steel", (-0.12, 1.72, z), (0.12, 1.72, z), (0, 0.045, 0), 0.01)
    p.lathe("Glazing", [(0.0, -0.13), (0.07, -0.11), (0.12, -0.05), (0.13, 0.0), (0.0, 0.0)], (0, 1.37, -1.22), seg=24)
    lamps(p, 0.0, 1.43, -1.3, 3, 0.12, 0.04)
    tails(p, 0.0, 1.45, 1.3)
    beacon(p, 0.0, 1.49, 1.05)
    return p

export([lambda: [mule(), loader(), hauler(), sled(), tanker(), carrier(), crawler(), lifter()]], "vehicles")
