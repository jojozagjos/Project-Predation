"""What people live and work with aboard the later ships (you, 2026-12-13: decorated where it is needed -- the bunks, the engine room and
the like): bunks, lockers, a galley, a washroom, the engine room's machinery; and what each module puts in the room of the slot it is
fitted in (ArmouryRules::Module), an unfitted slot left bare with its tie-downs and capped lines.

Each piece is built standing at the origin with its back to a wall at z 0, facing -z, so far out along -z, and put against its wall
by `with at(x, z, yaw):` -- yaw the way it faces (shiplib: 0 to -z, 90 to +x, 180 to +z, -90 to -x).

A module's pieces are named "slotN_key_..." (`with fitted(N, key):`): the game shows the ones for what is in the slot (ShipMap).
"""

import math

import bpy

import hullkit
import kit
import shiplib as s


class at:
    """Everything made inside put at a place and turned: its back against a wall there, facing yaw."""

    def __init__(self, x, z, yaw=0.0, y=0.0):
        self.m = s.G2B @ s.game_matrix((x, y, z), yaw) @ s.G2B.inverted()

    def __enter__(self):
        self.before = set(bpy.context.scene.objects)
        return self

    def __exit__(self, *exc):
        for o in set(bpy.context.scene.objects) - self.before:
            if o.type == "MESH":
                o.data.transform(self.m)
                o.data.update()
            else:
                o.matrix_world = self.m @ o.matrix_world
        return False


class fitted:
    """Everything made inside shown only with a module (its key, or "empty") in a slot."""

    def __init__(self, n, key):
        self.prefix = "slot%d_%s_" % (n, key)

    def __enter__(self):
        self.before = set(bpy.context.scene.objects)

    def __exit__(self, *exc):
        for o in set(bpy.context.scene.objects) - self.before:
            o.name = self.prefix + o.name
        return False


def materials(pal):
    """The palette with what only these use."""
    pal = dict(pal)
    cloth = dict(surface="fabric_cushion", surface_keep=0.25)
    paint = dict(surface="painted_metal")
    pal.update(
        sheet=s.mat("bed_sheet", (0.50, 0.50, 0.47), 0.95, 0.0, surface_scale=0.7, **cloth),
        blanket=s.mat("bed_blanket", (0.20, 0.23, 0.20), 0.95, 0.0, surface_scale=0.6, **cloth),
        enamel=s.mat("enamel", (0.62, 0.63, 0.62), 0.45, 0.1, surface_scale=1.0, surface_wear=0.25, **paint),
        crate=s.mat("crate_green", (0.22, 0.25, 0.18), 0.7, 0.2, surface_scale=0.8, surface_wear=0.5, **paint),
        crate_b=s.mat("crate_sand", (0.42, 0.36, 0.25), 0.7, 0.2, surface_scale=0.8, surface_wear=0.5, **paint),
        pipe=s.mat("pipe", (0.34, 0.35, 0.36), 0.5, 0.7, surface="pipe_steel", surface_scale=0.8, surface_keep=0.4),
        hot=s.mat("pipe_lagged", (0.48, 0.46, 0.40), 0.85, 0.0, surface_scale=0.5, **cloth),
        copper=s.mat("coil_copper", (0.50, 0.27, 0.14), 0.4, 0.9, surface="cut_metal", surface_scale=0.6, surface_keep=0.5),
        red=s.mat("valve_red", (0.45, 0.06, 0.04), 0.55, 0.2, surface_scale=0.6, surface_wear=0.5, **paint),
        green=s.mat("sign_green", (0.06, 0.35, 0.16), 0.6, 0.1),
        glow_w=s.mat("glow_white", (0.95, 0.95, 0.85), 0.4, 0.0, glow=(0.95, 0.95, 0.85), glow_strength=2.0),
        glow_c=s.mat("glow_core", (0.35, 0.7, 1.0), 0.4, 0.0, glow=(0.35, 0.7, 1.0), glow_strength=3.0),
    )
    return pal


# --- Where people sleep, wash and eat ---------------------------------------------------------------------------------------------------

BUNK_LONG, BUNK_DEEP = 2.1, 0.95


def bunks(pal, flip=False):
    """Two bunks one over the other, 2.1 along the wall: drawers under the lower, a reading lamp over each, a ladder at the foot."""
    h, d = BUNK_LONG / 2, BUNK_DEEP
    f = -1.0 if flip else 1.0
    for x in (-h, h - 0.06):
        s.box("bunk_end", (x, 0.0, -d), (x + 0.06, 1.95, 0.0), pal["furniture"], bevel=0.01)
    for y in (0.42, 1.36):
        s.box("bunk_pan", (-h + 0.06, y, -d + 0.005), (h - 0.06, y + 0.07, 0.0), pal["frame"])
        s.box("bunk_lip", (-h + 0.06, y + 0.07, -d + 0.005), (h - 0.06, y + 0.17, -d + 0.03), pal["frame"])
        s.box("mattress", (-h + 0.08, y + 0.07, -d + 0.05), (h - 0.08, y + 0.2, -0.05), pal["sheet"], bevel=0.035, segments=2)
        a, c = sorted((f * (h - 0.14), f * (h - 0.5)))
        s.box("pillow", (a, y + 0.17, -d + 0.2), (c, y + 0.3, -0.18), pal["sheet"], bevel=0.045, segments=2)
        a, c = sorted((-f * (h - 0.075), f * 0.35))
        s.box("blanket", (a, y + 0.1, -d + 0.04), (c, y + 0.225, -0.045), pal["blanket"], bevel=0.03, segments=2)
        x = f * (h - 0.3)
        s.box("reading_lamp", (x - 0.09, y + 0.48, -0.1), (x + 0.09, y + 0.54, 0.0), pal["dark"], bevel=0.01)
        s.box("fx_reading_lamp", (x - 0.07, y + 0.468, -0.09), (x + 0.07, y + 0.479, -0.03), pal["glow_w"])
    s.box("bunk_back", (-h + 0.05, 0.06, -0.035), (h - 0.05, 1.94, 0.0), pal["furniture"])
    for k in range(2):
        a = -h + 0.1 + k * (h - 0.09)
        s.box("bunk_drawer", (a, 0.06, -d + 0.015), (a + h - 0.13, 0.43, -0.1), pal["furniture"], bevel=0.01)
        s.box("drawer_pull", (a + h / 2 - 0.16, 0.3, -d - 0.005), (a + h / 2 + 0.03, 0.33, -d + 0.02), pal["bare"])
    x = -f * (h - 0.24)
    for dx in (-0.16, 0.16):
        s.cyl("bunk_ladder", (x + dx, 0.86, -d - 0.05), 0.016, 1.5, "y", pal["rail"], segments=8)
        for y in (0.45, 1.4):
            s.cyl("bunk_ladder_lug", (x + dx, y, -d - 0.02), 0.012, 0.07, "z", pal["rail"], segments=6)
    for y in (0.35, 0.65, 0.95, 1.25):
        s.cyl("bunk_rung", (x, y, -d - 0.05), 0.013, 0.32, "x", pal["rail"], segments=8)
    kit.solid((-h, 0.0, -d - 0.03), (h, 1.95, 0.0))


def lockers(pal, n=4, w=0.45, d=0.5, h=2.0):
    """Personal lockers side by side."""
    x0 = -n * w / 2
    s.box("locker_plinth", (x0 + 0.02, 0.0, -d + 0.04), (-x0 - 0.02, 0.08, 0.0), pal["dark"])
    s.box("locker_case", (x0, 0.08, -d + 0.02), (-x0, h, 0.0), pal["frame"], bevel=0.01)
    for k in range(n):
        a = x0 + k * w
        s.box("locker_door", (a + 0.015, 0.11, -d), (a + w - 0.015, h - 0.03, -d + 0.03), pal["furniture"], bevel=0.008)
        s.box("locker_handle", (a + w - 0.1, 1.0, -d - 0.02), (a + w - 0.07, 1.16, -d + 0.005), pal["bare"])
        for j in range(3):
            s.box("locker_vent", (a + 0.1, h - 0.16 - j * 0.05, -d - 0.004), (a + w - 0.1, h - 0.145 - j * 0.05, -d + 0.002), pal["dark"])
    kit.solid((x0, 0.0, -d), (-x0, h, 0.0))


def desk(pal, w=1.2, d=0.55):
    """A small desk on brackets, for under a window: a lamp on an arm on it, a slate, a stool at it."""
    s.box("small_desk", (-w / 2, 0.72, -d), (w / 2, 0.76, 0.0), pal["top"], bevel=0.008)
    for x in (-w / 2 + 0.12, w / 2 - 0.15):
        kit.slab("desk_bracket", [(x, 0.73, -d + 0.06), (x, 0.73, 0.0), (x, 0.35, 0.0)],
                 [(x + 0.03, 0.73, -d + 0.06), (x + 0.03, 0.73, 0.0), (x + 0.03, 0.35, 0.0)], pal["frame"])
    x = -w / 2 + 0.14
    s.cyl("desk_lamp_foot", (x, 0.765, -0.14), 0.06, 0.03, "y", pal["dark"], segments=16)
    hullkit.pipe([(x, 0.77, -0.14), (x - 0.04, 0.98, -0.1), (x + 0.1, 1.12, -0.24)], 0.008, pal["bare"], "desk_lamp_arm", 6)
    s.cyl("desk_lamp_shade", (x + 0.12, 1.1, -0.26), 0.07, 0.07, "y", pal["dark"], segments=16, radius2=0.035)
    s.cyl("fx_desk_lamp", (x + 0.12, 1.062, -0.26), 0.055, 0.01, "y", pal["glow_w"], segments=16)
    s.box("slate", (0.05, 0.757, -0.42), (0.33, 0.772, -0.2), pal["dark"], bevel=0.004)
    z = -d - 0.12
    s.cyl("stool_post", (0.0, 0.22, z), 0.035, 0.44, "y", pal["bare"], segments=10)
    s.cyl("stool_foot", (0.0, 0.015, z), 0.17, 0.03, "y", pal["dark"], segments=18)
    s.cyl("stool_seat", (0.0, 0.47, z), 0.17, 0.06, "y", pal["seat"], segments=18, bevel=0.015)
    kit.sit(0.0, z, 0.5, 180.0)
    kit.solid((-w / 2, 0.0, -d), (w / 2, 0.76, 0.0))


def galley(pal, w=2.6, d=0.62):
    """A galley: a counter with a sink and a hot plate, cupboards over it, a water heater at one end."""
    s.box("galley_kick", (-w / 2 + 0.02, 0.0, -d + 0.07), (w / 2 - 0.02, 0.11, 0.0), pal["dark"])
    s.box("galley_units", (-w / 2, 0.1, -d + 0.02), (w / 2, 0.87, 0.0), pal["furniture"])
    s.box("galley_top", (-w / 2 - 0.01, 0.86, -d - 0.02), (w / 2 + 0.01, 0.91, 0.0), pal["top"], bevel=0.008)
    n = max(2, int(round(w / 0.6)))
    for k in range(n):
        a = -w / 2 + w * k / n
        c = a + w / n
        s.box("galley_door", (a + 0.015, 0.13, -d), (c - 0.015, 0.83, -d + 0.03), pal["enamel"], bevel=0.006)
        s.box("galley_pull", (c - 0.2, 0.74, -d - 0.02), (c - 0.06, 0.76, -d + 0.005), pal["bare"])
        s.box("cupboard", (a + 0.006, 1.48, -0.36), (c - 0.006, 2.12, 0.0), pal["enamel"], bevel=0.01)
        s.box("cupboard_pull", (c - 0.2, 1.52, -0.38), (c - 0.06, 1.54, -0.355), pal["bare"])
    s.box("fx_galley_lamp", (-w / 2 + 0.2, 1.465, -0.3), (w / 2 - 0.2, 1.482, -0.24), pal["glow_w"])
    s.box("splash", (-w / 2 + 0.005, 0.905, -0.035), (w / 2 - 0.005, 1.485, 0.0), pal["bare"])
    sx = -w / 2 + 0.55
    s.box("sink", (sx - 0.24, 0.9, -0.52), (sx + 0.24, 0.925, -0.14), pal["bare"], bevel=0.006)
    s.box("sink_bowl", (sx - 0.19, 0.915, -0.47), (sx + 0.19, 0.931, -0.19), pal["dark"])
    s.cyl("tap", (sx, 1.02, -0.1), 0.014, 0.24, "y", pal["bare"], segments=8)
    s.cyl("tap_spout", (sx, 1.13, -0.19), 0.012, 0.19, "z", pal["bare"], segments=8)
    hx = w / 2 - 0.95
    s.box("hot_plate", (hx - 0.28, 0.9, -0.5), (hx + 0.28, 0.935, -0.14), pal["dark"], bevel=0.006)
    for dx in (-0.14, 0.14):
        s.cyl("hob", (hx + dx, 0.935, -0.32), 0.1, 0.022, "y", pal["casing"], segments=18)
    s.cyl("pot", (hx + 0.14, 1.0, -0.32), 0.085, 0.115, "y", pal["bare"], segments=18)
    s.cyl("pot_handle", (hx + 0.14, 1.03, -0.47), 0.011, 0.16, "z", pal["dark"], segments=6)
    s.cyl("heater", (w / 2 - 0.2, 1.15, -0.2), 0.13, 0.5, "y", pal["enamel"], segments=18, bevel=0.02)
    s.cyl("heater_tap", (w / 2 - 0.2, 0.99, -0.35), 0.012, 0.07, "z", pal["bare"], segments=6)
    kit.solid((-w / 2, 0.0, -d), (w / 2, 0.91, 0.0))
    kit.solid((-w / 2, 1.48, -0.36), (w / 2, 2.12, 0.0))


def mess_table(pal, w=1.6):
    """A table bolted down between two benches (its middle at the origin, the benches along x either side of it)."""
    s.box("mess_top", (-w / 2, 0.72, -0.36), (w / 2, 0.77, 0.36), pal["top"], bevel=0.012)
    s.box("mess_rim", (-w / 2 + 0.03, 0.68, -0.33), (w / 2 - 0.03, 0.725, 0.33), pal["frame"])
    for x in (-w / 2 + 0.35, w / 2 - 0.35):
        s.cyl("mess_post", (x, 0.345, 0.0), 0.045, 0.69, "y", pal["frame"], segments=12)
        s.box("mess_foot", (x - 0.12, 0.0, -0.28), (x + 0.12, 0.025, 0.28), pal["dark"], bevel=0.006)
    for sz in (-1.0, 1.0):
        a, c = sorted((sz * 0.58, sz * 0.9))
        s.box("bench_seat", (-w / 2, 0.42, a), (w / 2, 0.48, c), pal["seat"], bevel=0.02)
        s.box("bench_rail", (-w / 2 + 0.05, 0.38, a + 0.05), (w / 2 - 0.05, 0.43, c - 0.05), pal["frame"])
        for x in (-w / 2 + 0.25, w / 2 - 0.25):
            s.box("bench_leg", (x - 0.03, 0.0, a + 0.08), (x + 0.03, 0.39, c - 0.08), pal["frame"])
        for x in ((-w / 4, w / 4) if w < 2.1 else (-w / 3, 0.0, w / 3)):
            kit.sit(x, sz * 0.74, 0.48, 0.0 if sz > 0 else 180.0)
        kit.solid((-w / 2, 0.0, a), (w / 2, 0.48, c))
    for x, z in ((-w / 2 + 0.3, -0.14), (w / 2 - 0.45, 0.12)):
        s.cyl("mug", (x, 0.812, z), 0.037, 0.09, "y", pal["enamel"], segments=12)
    kit.solid((-w / 2, 0.0, -0.36), (w / 2, 0.77, 0.36))


def boot_bench(pal, w=1.5):
    """A bench to pull boots on at, a rail of hooks over it."""
    s.box("boot_seat", (-w / 2, 0.42, -0.4), (w / 2, 0.48, 0.0), pal["seat"], bevel=0.02)
    for x in (-w / 2 + 0.12, 0.0, w / 2 - 0.12):
        s.box("boot_leg", (x - 0.025, 0.0, -0.36), (x + 0.025, 0.43, -0.05), pal["frame"])
    s.box("boot_shelf", (-w / 2 + 0.06, 0.12, -0.35), (w / 2 - 0.06, 0.145, -0.06), pal["rail"])
    s.box("hook_rail", (-w / 2, 1.62, -0.05), (w / 2, 1.72, 0.0), pal["furniture"], bevel=0.005)
    n = max(3, int(w / 0.3))
    for k in range(n):
        x = -w / 2 + w * (k + 0.5) / n
        s.cyl("hook", (x, 1.66, -0.085), 0.01, 0.08, "z", pal["bare"], segments=6)
        s.cyl("hook_tip", (x, 1.685, -0.12), 0.01, 0.06, "y", pal["bare"], segments=6)
    places = max(1, int(w / 0.65))
    for k in range(places):
        kit.sit(-w / 2 + w * (k + 0.5) / places, -0.28, 0.48)
    kit.solid((-w / 2, 0.0, -0.4), (w / 2, 0.48, 0.0))


def extinguisher(pal):
    """A fire extinguisher in its bracket, its sign over it."""
    s.cyl("extinguisher", (0.0, 1.02, -0.11), 0.075, 0.46, "y", pal["red"], segments=16, bevel=0.02)
    s.cyl("extinguisher_neck", (0.0, 1.28, -0.11), 0.025, 0.09, "y", pal["dark"], segments=10)
    s.box("extinguisher_lever", (-0.02, 1.31, -0.19), (0.02, 1.335, -0.07), pal["dark"])
    for y in (0.9, 1.14):
        s.box("extinguisher_strap", (-0.085, y - 0.015, -0.195), (0.085, y + 0.015, 0.0), pal["bare"])
    s.box("extinguisher_sign", (-0.09, 1.5, -0.015), (0.09, 1.68, 0.0), pal["red"])


def grab_rail(pal, w):
    """A rail along a wall at the hand."""
    s.cyl("grab_rail", (0.0, 1.0, -0.085), 0.018, w, "x", pal["rail"], segments=10)
    n = max(2, int(w / 1.4) + 1)
    for k in range(n):
        x = -w / 2 + 0.08 + (w - 0.16) * k / (n - 1)
        s.cyl("grab_lug", (x, 1.0, -0.042), 0.014, 0.085, "z", pal["rail"], segments=8)


def ceiling_run(pal, r, axis, wall, inward, pipes=2):
    """Conduits under a room's ceiling along a wall (a trunk and a pipe or two), clamped up: r as kit.room() gives it, axis the way
    they run ('x' or 'z'), the wall's face there and which way the room is from it (1 or -1)."""
    y = r["y1"]
    a, c = (r["x0"], r["x1"]) if axis == "x" else (r["z0"], r["z1"])

    def span(y0, y1, d0, d1, e0, e1):
        p, q = sorted((wall + inward * d0, wall + inward * d1))
        return ((e0, y0, p), (e1, y1, q)) if axis == "x" else ((p, y0, e0), (q, y1, e1))
    s.box("cable_trunk", *span(y - 0.14, y - 0.005, 0.005, 0.2, a + 0.01, c - 0.01), pal["casing"], bevel=0.008)
    for k in range(pipes):
        off = wall + inward * (0.28 + k * 0.12)
        p = ((a + c) / 2, y - 0.1, off) if axis == "x" else (off, y - 0.1, (a + c) / 2)
        s.cyl("ceiling_pipe", p, 0.035, c - a - 0.01, axis, pal["pipe"] if k % 2 == 0 else pal["copper"], segments=10)
    n = max(2, int((c - a) / 1.6))
    for k in range(n):
        t = a + (c - a) * (k + 0.5) / n
        s.box("pipe_clamp", *span(y - 0.15, y - 0.004, 0.23, 0.26 + 0.12 * pipes, t - 0.02, t + 0.02), pal["dark"])


def flight_rack(pal):
    """A standing rack of breakers and dials, for a flight deck's back wall."""
    s.box("rack", (-0.45, 0.0, -0.35), (0.45, 1.9, 0.0), pal["casing"], bevel=0.015)
    for k in range(3):
        y = 0.75 + k * 0.36
        s.box("rack_face", (-0.4, y, -0.365), (0.4, y + 0.32, -0.345), pal["frame"], bevel=0.006)
    for r_ in range(4):
        for i in range(9):
            m = pal["glow_a"] if (i * 5 + r_) % 11 == 0 else pal["glow_b"] if (i + r_ * 3) % 9 == 0 else pal["dark"]
            s.box("breaker", (-0.34 + i * 0.08, 0.8 + r_ * 0.065, -0.385), (-0.31 + i * 0.08, 0.835 + r_ * 0.065, -0.36), m)
    for i in range(3):
        _dial(pal, -0.25 + i * 0.25, 1.27, -0.365, 0.085, i * 2)
    for i in range(5):
        s.box("vent_slot", (-0.34, 1.52 + i * 0.05, -0.37), (0.34, 1.54 + i * 0.05, -0.36), pal["dark"])
    kit.solid((-0.45, 0.0, -0.385), (0.45, 1.9, 0.0))


def _dial(pal, x, y, z, r, k):
    """A dial on a face at z, its hand somewhere."""
    s.cyl("dial_rim", (x, y, z - 0.005), r, 0.04, "z", pal["dark"], segments=20)
    s.cyl("dial", (x, y, z - 0.022), r * 0.86, 0.014, "z", pal["gauge"], segments=20)
    t = math.radians(30 + 50 * ((k * 7) % 5))
    c, n = math.cos(t), math.sin(t)
    hullkit.pipe([(x, y, z - 0.032), (x + c * r * 0.68, y + n * r * 0.68, z - 0.032)], 0.004, pal["dark"], "dial_hand", 4)


# --- The engine room ------------------------------------------------------------------------------------------------------------------

def reactor(pal, length, r=0.72, y=1.1):
    """The plant, lying fore and aft, its middle at the origin: a ribbed vessel on saddles, the core's glow in its ports, the feed
    heads at its ends."""
    h = length / 2
    s.cyl("vessel", (0.0, y, 0.0), r, length - 0.7, "z", pal["casing"], segments=28)
    for e in (-1.0, 1.0):
        s.cyl("vessel_head", (0.0, y, e * (h - 0.22)), r * 0.62 if e < 0 else r, 0.26, "z", pal["bare"], segments=28, radius2=r if e < 0 else r * 0.62)
        s.cyl("vessel_flange", (0.0, y, e * (h - 0.37)), r * 1.09, 0.1, "z", pal["dark"], segments=28)
    # Its aft end fed; in its forward one, which the doorway looks at, the sight glass, the bolts round it, the warning.
    s.cyl("vessel_nozzle", (0.0, y, h - 0.05), r * 0.28, 0.14, "z", pal["pipe"], segments=16)
    s.cyl("sight_rim", (0.0, y, -h + 0.07), r * 0.36, 0.1, "z", pal["trim"], segments=28)
    s.cyl("sight_seat", (0.0, y, -h + 0.06), r * 0.29, 0.1, "z", pal["dark"], segments=28)
    s.cyl("fx_sight_glass", (0.0, y, -h + 0.055), r * 0.24, 0.1, "z", pal["glow_c"], segments=24)
    for k in range(12):
        t = 2 * math.pi * (k + 0.5) / 12
        s.cyl("head_bolt", (r * 0.5 * math.cos(t), y + r * 0.5 * math.sin(t), -h + 0.09), 0.028, 0.05, "z", pal["dark"], segments=6)
    n = max(3, int(length / 0.7))
    for k in range(n):
        s.cyl("vessel_rib", (0.0, y, -h + 0.6 + (length - 1.2) * k / (n - 1)), r * 1.05, 0.06, "z", pal["frame"], segments=28)
    for k in range(n - 1):
        z = -h + 0.6 + (length - 1.2) * (k + 0.5) / (n - 1)
        s.cyl("coil", (0.0, y, z), r * 1.025, 0.16, "z", pal["copper"] if k % 2 else pal["bare"], segments=28)
        for sg in (-1.0, 1.0):
            s.cyl("port_rim", (sg * r, y, z), 0.1, 0.12, "x", pal["dark"], segments=16)
            s.cyl("fx_core_port", (sg * (r + 0.055), y, z), 0.07, 0.02, "x", pal["glow_c"], segments=16)
    for z in (-h + 0.75, h - 0.75):
        s.box("saddle", (-r * 0.85, 0.0, z - 0.12), (r * 0.85, y - r * 0.62, z + 0.12), pal["dark"], bevel=0.02)
        s.box("saddle_foot", (-r, 0.0, z - 0.2), (r, 0.05, z + 0.2), pal["trim"])
    kit.solid((-r * 1.1, 0.0, -h), (r * 1.1, y + r * 1.1, h))


def pump(pal, flip=False):
    """A coolant pump and its motor on a bedplate against a wall, its line up to the ceiling, a hand wheel on it."""
    f = -1.0 if flip else 1.0
    s.box("bedplate", (-0.55, 0.0, -0.7), (0.55, 0.1, -0.06), pal["dark"], bevel=0.015)
    s.cyl("pump_motor", (-f * 0.18, 0.42, -0.38), 0.22, 0.56, "x", pal["furniture"], segments=20, bevel=0.015)
    for k in range(6):
        s.cyl("motor_fin", (-f * (0.38 - k * 0.08), 0.42, -0.38), 0.235, 0.015, "x", pal["dark"], segments=20)
    s.cyl("pump_body", (f * 0.28, 0.42, -0.38), 0.27, 0.2, "x", pal["red"], segments=22, bevel=0.02)
    s.cyl("pump_out", (f * 0.28, 1.64, -0.38), 0.075, 2.11, "y", pal["pipe"], segments=14)
    for y in (0.78, 1.5, 2.2):
        s.cyl("pipe_flange", (f * 0.28, y, -0.38), 0.12, 0.05, "y", pal["bare"], segments=14)
    s.cyl("valve_stem", (f * 0.28, 1.5, -0.54), 0.016, 0.2, "z", pal["bare"], segments=8)
    ring = [(f * 0.28 + 0.11 * math.cos(math.pi * k / 4), 1.5 + 0.11 * math.sin(math.pi * k / 4), -0.62) for k in range(9)]
    hullkit.pipe(ring, 0.012, pal["red"], "hand_wheel", 6)
    for axis in ("x", "y"):
        s.cyl("wheel_spoke", (f * 0.28, 1.5, -0.62), 0.009, 0.22, axis, pal["red"], segments=6)
    for x in (-f * 0.36, f * 0.27):
        s.box("pump_foot", (x - 0.08, 0.09, -0.56), (x + 0.08, 0.24, -0.2), pal["dark"])
    kit.solid((-0.55, 0.0, -0.7), (0.55, 0.7, 0.0))
    kit.solid((f * 0.28 - 0.12, 0.7, -0.5), (f * 0.28 + 0.12, 2.65, -0.26))


def engine_board(pal, w=1.8):
    """The engineer's board: a sloped desk of levers under a wall of dials and switches."""
    s.box("board_body", (-w / 2, 0.0, -0.5), (w / 2, 0.91, 0.0), pal["casing"], bevel=0.02)
    kit.slab("board_desk", [(-w / 2, 0.9, -0.58), (w / 2, 0.9, -0.58), (w / 2, 0.9, -0.03), (-w / 2, 0.9, -0.03)],
             [(-w / 2, 0.94, -0.58), (w / 2, 0.94, -0.58), (w / 2, 1.1, -0.16), (-w / 2, 1.1, -0.16)], pal["casing"])
    s.box("board_back", (-w / 2 + 0.004, 1.05, -0.163), (w / 2 - 0.004, 1.95, 0.0), pal["frame"], bevel=0.015)
    n = int(w / 0.3)
    for k in range(n):
        _dial(pal, -w / 2 + w * (k + 0.5) / n, 1.72, -0.16, 0.1, k)
    for r_ in range(3):
        m = int(w / 0.1)
        for k in range(m):
            x = -w / 2 + 0.1 + (w - 0.2) * k / (m - 1)
            mat = pal["glow_a"] if (k * 3 + r_ * 5) % 13 == 0 else pal["glow_b"] if (k * 5 + r_) % 8 == 0 else pal["dark"]
            s.box("board_switch", (x - 0.018, 1.25 + r_ * 0.1, -0.18), (x + 0.018, 1.29 + r_ * 0.1, -0.155), mat)
    for k in range(int(w / 0.35)):
        x = -w / 2 + 0.2 + k * 0.35
        s.box("lever_slot", (x - 0.03, 0.94, -0.49), (x + 0.03, 0.995, -0.43), pal["dark"])
        s.cyl("lever", (x, 1.02, -0.46), 0.011, 0.12, "y", pal["bare"], segments=8)
        s.cyl("lever_knob", (x, 1.09, -0.46), 0.024, 0.035, "y", pal["red"], segments=12)
    kit.solid((-w / 2, 0.0, -0.58), (w / 2, 1.95, 0.0))


def cabinet_row(pal, n=3, w=0.7, d=0.55, h=2.05):
    """Switchgear: steel cabinets with vents, a warning strip and a lamp each."""
    x0 = -n * w / 2
    for k in range(n):
        a = x0 + k * w
        s.box("gear_cabinet", (a + 0.005, 0.0, -d), (a + w - 0.005, h, 0.0), pal["furniture"], bevel=0.015)
        s.box("gear_door", (a + 0.04, 0.12, -d - 0.015), (a + w - 0.04, h - 0.1, -d + 0.01), pal["frame"], bevel=0.008)
        for j in range(5):
            s.box("gear_vent", (a + 0.14, 0.25 + j * 0.06, -d - 0.02), (a + w - 0.14, 0.275 + j * 0.06, -d - 0.01), pal["dark"])
        s.box("gear_warning", (a + 0.14, 1.5, -d - 0.021), (a + w - 0.14, 1.58, -d - 0.01), pal["trim"])
        s.box("fx_gear_lamp", (a + w / 2 - 0.02, 1.72, -d - 0.03), (a + w / 2 + 0.02, 1.76, -d - 0.013), pal["glow_b"] if k % 3 else pal["glow_a"])
        s.box("gear_handle", (a + w - 0.12, 0.95, -d - 0.04), (a + w - 0.09, 1.12, -d - 0.01), pal["bare"])
    kit.solid((x0, 0.0, -d - 0.02), (-x0, h, 0.0))


def tool_wall(pal, w=1.6):
    """A bench with a vice and a board of tools over it."""
    s.box("bench_top", (-w / 2, 0.86, -0.62), (w / 2, 0.92, 0.0), pal["top"], bevel=0.01)
    for x in (-w / 2 + 0.04, w / 2 - 0.1):
        s.box("bench_frame", (x, 0.0, -0.58), (x + 0.06, 0.87, -0.04), pal["frame"], bevel=0.008)
    s.box("bench_shelf", (-w / 2 + 0.09, 0.25, -0.52), (w / 2 - 0.09, 0.28, -0.06), pal["frame"])
    s.box("bench_drawers", (w / 2 - 0.62, 0.45, -0.57), (w / 2 - 0.09, 0.865, -0.06), pal["furniture"])
    for k in range(3):
        s.box("bench_pull", (w / 2 - 0.46, 0.5 + k * 0.13, -0.59), (w / 2 - 0.26, 0.52 + k * 0.13, -0.565), pal["bare"])
    s.box("tool_board", (-w / 2, 1.1, -0.05), (w / 2, 1.9, 0.0), pal["casing"], bevel=0.006)
    for k in range(int((w - 0.1) / 0.16)):  # spanners
        x = -w / 2 + 0.12 + k * 0.16
        long = 0.16 + 0.025 * (k % 7)
        s.box("spanner", (x - 0.012, 1.76 - long, -0.066), (x + 0.012, 1.76, -0.045), pal["bare"])
        s.cyl("spanner_jaw", (x, 1.77, -0.056), 0.028, 0.024, "z", pal["bare"], segments=8)
    for k in range(3):
        x = -w / 2 + 0.2 + k * 0.4
        s.cyl("driver", (x, 1.27, -0.062), 0.016, 0.1, "y", pal["red"], segments=8)
        s.cyl("driver_shaft", (x, 1.18, -0.054), 0.005, 0.1, "y", pal["bare"], segments=6)
    vx = -w / 2 + 0.3
    s.box("vice_base", (vx - 0.07, 0.91, -0.6), (vx + 0.07, 0.975, -0.42), pal["dark"], bevel=0.008)
    for z0, z1 in ((-0.5, -0.45), (-0.6, -0.555)):
        s.box("vice_jaw", (vx - 0.08, 0.965, z0), (vx + 0.08, 1.05, z1), pal["red"], bevel=0.008)
    s.cyl("vice_screw", (vx, 1.0, -0.6), 0.013, 0.22, "z", pal["bare"], segments=8)
    s.cyl("vice_bar", (vx, 1.0, -0.69), 0.008, 0.16, "x", pal["bare"], segments=6)
    kit.solid((-w / 2, 0.0, -0.62), (w / 2, 0.92, 0.0))


def engine_room(r, pal, length=None, doors=()):
    """An engine room about the plant down its middle, its doorway in its forward wall: gangways either side of the plant; where it is
    wide enough, pumps, switchgear and the engineer's board along its sides; the plant's feeds up and aft through the thrust wall. doors: z spans
    of doorways in its sides, kept clear."""
    w = r["x1"] - r["x0"]
    z0, z1, top = r["z0"], r["z1"], r["y1"]
    length = length or min(3.6, z1 - z0 - 2.0)
    mid = z1 - 0.3 - length / 2
    rr = 0.8 if w > 8.0 else 0.62
    with at(0.0, mid):
        reactor(pal, length, r=rr)
    for sg in (-1.0, 1.0):
        x = sg * rr * 0.5
        hullkit.pipe([(x, 1.1 + rr * 0.8, mid + 0.4), (x, top - 0.28, mid + 0.4), (x, top - 0.28, z1 - 0.01)], 0.07, pal["hot"], "feed", 12)
        for z in (mid + 0.9, z1 - 0.4):
            s.box("feed_hanger", (x - 0.1, top - 0.37, z - 0.02), (x + 0.1, top - 0.004, z + 0.02), pal["dark"])
        if w < 6.0:
            continue
        wall = r["x1"] if sg > 0 else r["x0"]
        yaw = -90.0 if sg > 0 else 90.0
        a, c = max([z0] + [d[1] + 0.2 for d in doors]), z1
        with at(wall, a + 1.05, yaw):
            if sg < 0:
                engine_board(pal, 1.8)
            else:
                cabinet_row(pal, 3, 0.62)
        for k in range(min(3, int((c - a - 2.2) / 1.3))):
            with at(wall, c - 0.7 - k * 1.3, yaw):
                pump(pal, flip=sg > 0)


# --- What a module puts in its slot's room ------------------------------------------------------------------------------------------------

def _shelving(pal, w, crates):
    d = 0.75
    for x in (-w / 2, w / 2 - 0.05):
        for z in (-d, -0.08):
            s.box("shelf_post", (x, 0.0, z), (x + 0.05, 2.1, z + 0.05), pal["frame"])
    for y in (0.12, 0.82, 1.52):
        s.box("shelf", (-w / 2 + 0.02, y, -d + 0.02), (w / 2 - 0.02, y + 0.04, -0.04), pal["frame"])
        s.box("shelf_strap", (-w / 2 + 0.04, y + 0.28, -d + 0.005), (w / 2 - 0.04, y + 0.31, -d + 0.02), pal["trim"])
    for a, c, y, h, m in crates:
        x0 = -w / 2 + 0.07 + a * (w - 0.14)
        x1 = -w / 2 + 0.07 + c * (w - 0.14) - 0.04
        s.box("crate", (x0, y + 0.038, -d + 0.07), (x1, y + 0.04 + h, -0.1), pal[m], bevel=0.02)
        mx = (x0 + x1) / 2
        s.box("crate_latch", (mx - 0.04, y + 0.04 + h * 0.42, -d + 0.05), (mx + 0.04, y + 0.04 + h * 0.58, -d + 0.075), pal["bare"])
    kit.solid((-w / 2, 0.0, -d), (w / 2, 2.1, 0.0))


def module_drive(pal, w):
    """A drive section: the bank that feeds the extra drive, its coils, its board."""
    a, c = -w / 2 + 0.15, w / 2 - 1.35
    n = max(3, int((c - a) / 0.52))
    s.box("bank_bed", (a, 0.0, -0.72), (c, 0.16, -0.06), pal["dark"], bevel=0.015)
    for k in range(n):
        x = a + (c - a) * (k + 0.5) / n
        s.cyl("bank_cell", (x, 0.94, -0.38), 0.2, 1.6, "y", pal["casing"], segments=20)
        for y in (0.4, 0.8, 1.2, 1.55):
            s.cyl("bank_coil", (x, y, -0.38), 0.215, 0.12, "y", pal["copper"], segments=20)
        s.cyl("bank_cap", (x, 1.81, -0.38), 0.12, 0.16, "y", pal["bare"], segments=16)
        s.cyl("bus_riser", (x, 1.98, -0.38), 0.035, 0.24, "y", pal["copper"], segments=10)
        s.box("bank_lamp_block", (x - 0.05, 0.15, -0.64), (x + 0.05, 0.3, -0.54), pal["dark"])
        s.box("fx_bank_lamp", (x - 0.02, 0.2, -0.65), (x + 0.02, 0.26, -0.635), pal["glow_b"])
    hullkit.pipe([(a + 0.1, 2.1, -0.005), (a + 0.1, 2.1, -0.38), (c - 0.1, 2.1, -0.38)], 0.06, pal["bare"], "bus_bar", 12)
    kit.solid((a, 0.0, -0.72), (c, 2.15, 0.0))
    with at(w / 2 - 0.65, 0.0):
        engine_board(pal, 1.1)


def module_sensors(pal, w):
    """A sensor suite: racks of receivers and the operator's desk and seat."""
    n = max(2, int((w - 2.0) / 0.62))
    a = -w / 2 + 0.1
    for k in range(n):
        x0 = a + k * 0.62
        s.box("sensor_rack", (x0 + 0.005, 0.0, -0.62), (x0 + 0.615, 2.1, 0.0), pal["casing"], bevel=0.012)
        for j in range(7):
            y = 0.22 + j * 0.26
            s.box("rack_unit", (x0 + 0.05, y, -0.635), (x0 + 0.57, y + 0.22, -0.61), pal["frame"] if (j + k) % 3 else pal["dark"], bevel=0.005)
            for i in range(5):
                if (i * 3 + j * 5 + k * 7) % 4 < 2:
                    s.box("fx_rack_light", (x0 + 0.1 + i * 0.045, y + 0.09, -0.642), (x0 + 0.12 + i * 0.045, y + 0.11, -0.63),
                          pal["glow_b"] if (i + j) % 3 else pal["glow_a"])
    kit.solid((a, 0.0, -0.64), (a + n * 0.62, 2.1, 0.0))
    x = w / 2 - 0.85
    with at(x, 0.0):
        s.box("sensor_desk", (-0.75, 0.0, -0.6), (0.75, 0.77, 0.0), pal["casing"], bevel=0.015)
        s.box("sensor_top", (-0.77, 0.76, -0.72), (0.77, 0.8, 0.0), pal["top"], bevel=0.008)
        s.box("scope_case", (-0.72, 0.79, -0.2), (0.72, 1.6, 0.0), pal["frame"], bevel=0.015)
        for dx in (-0.36, 0.36):
            s.cyl("scope_rim", (dx, 1.2, -0.21), 0.27, 0.1, "z", pal["dark"], segments=28)
            s.cyl("fx_scope", (dx, 1.2, -0.26), 0.235, 0.02, "z", pal["glow_b"] if dx < 0 else pal["glow_a"], segments=28)
            s.box("scope_line", (dx - 0.004, 0.99, -0.277), (dx + 0.004, 1.41, -0.262), pal["dark"])
            s.box("scope_line", (dx - 0.21, 1.196, -0.278), (dx + 0.21, 1.204, -0.262), pal["dark"])
        for k in range(12):
            s.box("desk_key", (-0.5 + k * 0.085, 0.795, -0.5), (-0.44 + k * 0.085, 0.812, -0.44), pal["glow_a"] if k == 3 else pal["dark"])
        kit.solid((-0.77, 0.0, -0.72), (0.77, 1.6, 0.0))
    kit.seat((x, -1.2), 180.0, pal)


def module_cargo(pal, w):
    """Another hold: shelving to the ceiling, crates strapped into it."""
    half = (w - 0.4) / 2
    loads = ([(0.0, 0.5, 0.12, 0.5, "crate"), (0.5, 1.0, 0.12, 0.42, "crate_b"), (0.0, 0.34, 0.82, 0.45, "crate_b"), (0.34, 1.0, 0.82, 0.5, "crate"),
              (0.15, 0.8, 1.52, 0.42, "crate")],
             [(0.0, 0.62, 0.12, 0.52, "crate_b"), (0.62, 1.0, 0.12, 0.4, "crate"), (0.1, 0.55, 0.82, 0.48, "crate"), (0.55, 1.0, 0.82, 0.36, "crate"),
              (0.0, 0.45, 1.52, 0.4, "crate_b")])
    for k, sg in enumerate((-1.0, 1.0)):
        with at(sg * (half / 2 + 0.06), 0.0):
            _shelving(pal, half, loads[k])


def module_medbay(pal, w):
    """A medbay: the bed and its monitor, the supplies, a sink."""
    with at(-w / 2 + 1.2, 0.0):
        s.box("bed_base", (-0.75, 0.0, -0.72), (0.75, 0.51, -0.2), pal["enamel"], bevel=0.03)
        s.box("bed_pan", (-1.0, 0.5, -0.82), (1.0, 0.6, -0.12), pal["frame"], bevel=0.015)
        s.box("bed_pad", (-0.97, 0.59, -0.79), (0.97, 0.7, -0.15), pal["sheet"], bevel=0.04, segments=2)
        s.box("bed_pillow", (-0.93, 0.67, -0.68), (-0.55, 0.78, -0.26), pal["sheet"], bevel=0.04, segments=2)
        s.box("bed_blanket", (-0.2, 0.61, -0.8), (0.98, 0.725, -0.14), pal["green"], bevel=0.03, segments=2)
        s.cyl("bed_rail", (0.1, 0.86, -0.835), 0.014, 0.94, "x", pal["rail"], segments=8)
        for dx in (-0.35, 0.55):
            s.cyl("bed_rail_post", (dx, 0.7, -0.835), 0.012, 0.32, "y", pal["rail"], segments=8)
        s.box("monitor", (-0.85, 1.35, -0.14), (-0.2, 1.8, 0.0), pal["casing"], bevel=0.015)
        s.box("fx_monitor", (-0.81, 1.4, -0.15), (-0.24, 1.75, -0.135), pal["dark"])
        s.box("fx_monitor_trace", (-0.79, 1.56, -0.156), (-0.26, 1.575, -0.145), pal["glow_b"])
        s.cyl("drip_pole", (0.9, 1.22, -0.16), 0.014, 1.3, "y", pal["rail"], segments=8)
        s.box("drip_bag", (0.81, 1.5, -0.21), (0.99, 1.8, -0.17), pal["sheet"], bevel=0.015)
        s.box("exam_mount", (0.0, 1.98, -0.04), (0.2, 2.14, 0.0), pal["casing"], bevel=0.01)
        s.cyl("exam_arm", (0.1, 2.06, -0.26), 0.026, 0.5, "z", pal["casing"], segments=10)
        s.cyl("exam_lamp", (0.1, 2.01, -0.5), 0.2, 0.08, "y", pal["enamel"], segments=24)
        s.cyl("fx_exam_lamp", (0.1, 1.967, -0.5), 0.16, 0.014, "y", pal["glow_w"], segments=24)
        kit.solid((-1.0, 0.0, -0.85), (1.0, 0.72, 0.0))
    a = -w / 2 + 2.4
    c = w / 2 - 0.1
    s.box("med_kick", (a + 0.02, 0.0, -0.45), (c - 0.02, 0.11, -0.03), pal["dark"])
    s.box("med_units", (a, 0.1, -0.5), (c, 0.87, 0.0), pal["enamel"])
    s.box("med_top", (a - 0.01, 0.86, -0.53), (c + 0.01, 0.9, 0.0), pal["bare"], bevel=0.006)
    s.box("med_cupboard", (a, 1.45, -0.34), (c, 2.1, 0.0), pal["enamel"], bevel=0.01)
    m = (a + c) / 2
    for k in (1, 2):
        s.box("med_seam", (a + (c - a) * k / 3 - 0.004, 0.13, -0.503), (a + (c - a) * k / 3 + 0.004, 0.84, -0.49), pal["dark"])
    s.box("med_cross", (m - 0.16, 1.73, -0.352), (m + 0.16, 1.82, -0.33), pal["green"])
    s.box("med_cross", (m - 0.045, 1.615, -0.355), (m + 0.045, 1.935, -0.33), pal["green"])
    s.box("med_sink", (m - 0.2, 0.89, -0.44), (m + 0.2, 0.908, -0.14), pal["dark"])
    s.cyl("med_tap", (m, 1.0, -0.08), 0.013, 0.22, "y", pal["bare"], segments=8)
    s.cyl("med_spout", (m, 1.1, -0.16), 0.011, 0.17, "z", pal["bare"], segments=8)
    for k in range(2):
        s.cyl("med_jar", (a + 0.1 + k * 0.1, 0.957, -0.12), 0.035, 0.12, "y", pal["sheet"] if k else pal["bare"], segments=12)
    kit.solid((a, 0.0, -0.53), (c, 0.9, 0.0))
    kit.solid((a, 1.45, -0.34), (c, 2.1, 0.0))


def module_workshop(pal, w):
    """A workshop: the bench and its tools, the fabricator in its cabinet."""
    with at(-w / 2 + 1.1, 0.0):
        tool_wall(pal, 2.0)
    with at(w / 2 - 0.75, 0.0):
        s.box("fab_body", (-0.6, 0.0, -0.85), (0.6, 0.8, 0.0), pal["casing"], bevel=0.02)
        s.box("fab_head", (-0.6, 1.5, -0.85), (0.6, 1.95, 0.0), pal["casing"], bevel=0.02)
        s.box("fab_back", (-0.55, 0.77, -0.12), (0.55, 1.53, -0.03), pal["dark"])
        for sx in (-0.59, 0.51):
            s.box("fab_side", (sx, 0.78, -0.84), (sx + 0.08, 1.52, 0.0), pal["casing"])
        s.box("fab_plate", (-0.4, 0.79, -0.7), (0.4, 0.85, -0.2), pal["bare"], bevel=0.005)
        for z in (-0.72, -0.2):
            s.cyl("fab_rail", (0.0, 1.34, z), 0.015, 1.04, "x", pal["bare"], segments=8)
        s.box("fab_carriage", (0.02, 1.28, -0.76), (0.2, 1.42, -0.16), pal["trim"], bevel=0.01)
        s.cyl("fab_nozzle", (0.11, 1.22, -0.46), 0.025, 0.14, "y", pal["bare"], segments=10)
        s.box("fab_work", (-0.06, 0.84, -0.55), (0.2, 0.97, -0.36), pal["bare"], bevel=0.02)
        s.box("fx_fab_lamp", (-0.45, 1.485, -0.6), (0.45, 1.505, -0.3), pal["glow_w"])
        s.box("fx_fab_light", (0.4, 1.7, -0.862), (0.46, 1.76, -0.845), pal["glow_a"])
        bench_screen(pal, -0.15, 1.73, -0.85)
        kit.solid((-0.6, 0.0, -0.85), (0.6, 1.95, 0.0))


def bench_screen(pal, x, y, z):
    """A bench's own screen, on a face at z: its picture is the game's (PredationGameWorkshop.cpp), put where "bench_screen" is and facing
    away from "bench_case"."""
    w, h = 0.3, 0.3 * 608 / 1024
    s.box("bench_case", (x - w - 0.03, y - h - 0.03, z - 0.03), (x + w + 0.03, y + h + 0.03, z), pal["casing"], bevel=0.008)
    s.box("bench_screen", (x - w, y - h, z - 0.034), (x + w, y + h, z - 0.028), pal["dark"])


def module_lab(pal, w):
    """A laboratory: the bench with its microscope and sample racks, a cold cabinet, the analyser with its chamber and screen."""
    b0, b1 = -w / 2 + 0.1, w / 2 - 1.85
    n = max(3, int((b1 - b0) / 0.6))
    s.box("lab_kick", (b0 + 0.02, 0.0, -0.55), (b1 - 0.02, 0.1, 0.0), pal["dark"])
    s.box("lab_units", (b0, 0.09, -0.6), (b1, 0.87, 0.0), pal["enamel"])
    s.box("lab_top", (b0 - 0.01, 0.86, -0.65), (b1 + 0.01, 0.9, 0.0), pal["bare"], bevel=0.006)
    s.box("lab_splash", (b0, 0.9, -0.02), (b1, 1.3, 0.0), pal["enamel"])
    for k in range(n):
        a, c = b0 + (b1 - b0) * k / n, b0 + (b1 - b0) * (k + 1) / n
        s.box("lab_door", (a + 0.012, 0.13, -0.615), (c - 0.012, 0.83, -0.598), pal["enamel"], bevel=0.005)
        s.box("lab_pull", (c - 0.2, 0.74, -0.635), (c - 0.06, 0.755, -0.612), pal["bare"])
    x = b0 + 0.42  # the microscope
    s.box("scope_foot", (x - 0.1, 0.9, -0.44), (x + 0.1, 0.93, -0.2), pal["dark"], bevel=0.008)
    s.box("scope_arm", (x - 0.035, 0.92, -0.26), (x + 0.035, 1.2, -0.2), pal["enamel"], bevel=0.012)
    s.box("scope_neck", (x - 0.035, 1.15, -0.38), (x + 0.035, 1.22, -0.2), pal["enamel"], bevel=0.012)
    s.box("scope_stage", (x - 0.08, 1.0, -0.42), (x + 0.08, 1.015, -0.24), pal["dark"])
    s.cyl("scope_turret", (x, 1.12, -0.35), 0.035, 0.06, "y", pal["bare"], segments=14)
    s.cyl("scope_lens", (x, 1.06, -0.35), 0.014, 0.07, "y", pal["bare"], segments=10)
    hullkit.pipe([(x, 1.2, -0.33), (x, 1.3, -0.38), (x, 1.36, -0.46)], 0.022, pal["dark"], "scope_tube", 10)
    for sx in (-0.11, 0.11):
        s.cyl("scope_knob", (x + sx * 0.5, 0.98, -0.23), 0.025, 0.035, "x", pal["dark"], segments=12)
    s.box("fx_scope_lamp", (x - 0.02, 0.985, -0.37), (x + 0.02, 0.998, -0.33), pal["glow_w"])
    x = b0 + 0.95  # racks of sample tubes
    for r in range(2):
        z = -0.18 - r * 0.16
        for y in (0.925, 0.985):
            s.box("tube_rack", (x - 0.14, y, z - 0.035), (x + 0.14, y + 0.008, z + 0.035), pal["frame"])
        for dx in (-0.138, 0.13):
            s.box("tube_rack_end", (x + dx, 0.9, z - 0.035), (x + dx + 0.008, 1.0, z + 0.035), pal["frame"])
        for k in range(6):
            if (k * 5 + r * 3) % 7 != 3:
                s.cyl("tube", (x - 0.11 + k * 0.044, 0.965, z), 0.011, 0.11, "y", pal[("glow_b", "copper", "sheet", "crate_b")[(k + r) % 4]] if (k + r) % 4 else pal["green"], segments=10)
                s.cyl("tube_cap", (x - 0.11 + k * 0.044, 1.027, z), 0.013, 0.016, "y", pal["dark"], segments=10)
    s.box("lab_shelf", (b0 + 0.05, 1.52, -0.28), (b1 - 0.05, 1.55, 0.0), pal["frame"])
    s.box("fx_lab_lamp", (b0 + 0.2, 1.505, -0.2), (b1 - 0.2, 1.52, -0.14), pal["glow_w"])
    k, x = 0, b0 + 0.16
    while x < b1 - 0.16:  # jars and boxes along the shelf
        if k % 3 == 2:
            s.box("lab_box", (x - 0.07, 1.55, -0.22), (x + 0.09, 1.69, -0.05), pal["crate_b" if k % 2 else "casing"], bevel=0.008)
        else:
            s.cyl("lab_jar", (x, 1.63, -0.14), 0.05, 0.16, "y", pal["sheet" if k % 2 else "bare"], segments=14, bevel=0.006)
            s.cyl("lab_jar_lid", (x, 1.72, -0.14), 0.052, 0.025, "y", pal["dark"], segments=14)
        x += 0.19
        k += 1
    kit.solid((b0, 0.0, -0.65), (b1, 0.9, 0.0))
    c = (b1 + w / 2 - 1.3) / 2  # the cold cabinet, its samples lit behind its glass
    s.box("cold_case", (c - 0.25, 0.0, -0.55), (c + 0.25, 2.0, 0.0), pal["enamel"], bevel=0.015)
    s.box("cold_inside", (c - 0.2, 0.5, -0.556), (c + 0.2, 1.8, -0.5), pal["dark"])
    for y in (0.75, 1.05, 1.35, 1.62):
        s.box("cold_shelf", (c - 0.19, y, -0.57), (c + 0.19, y + 0.012, -0.55), pal["bare"])
        for j in range(5):
            if (j + int(y * 10)) % 4:
                s.cyl("cold_vial", (c - 0.15 + j * 0.075, y + 0.06, -0.565), 0.02, 0.09, "y", pal["green" if j % 2 else "sheet"], segments=8)
    s.box("fx_cold_lamp", (c - 0.18, 1.76, -0.57), (c + 0.18, 1.785, -0.552), pal["glow_w"])
    for lo, hi in (((c - 0.22, 0.47), (c - 0.19, 1.83)), ((c + 0.19, 0.47), (c + 0.22, 1.83)), ((c - 0.22, 0.46), (c + 0.22, 0.5)), ((c - 0.22, 1.8), (c + 0.22, 1.84))):
        s.box("cold_frame", (lo[0], lo[1], -0.6), (hi[0], hi[1], -0.55), pal["bare"])
    s.cyl("cold_handle", (c - 0.2, 1.15, -0.625), 0.011, 0.3, "y", pal["bare"], segments=8)
    kit.solid((c - 0.25, 0.0, -0.6), (c + 0.25, 2.0, 0.0))
    with at(w / 2 - 0.7, 0.0):  # the analyser
        s.box("analyser_body", (-0.6, 0.0, -0.8), (0.6, 1.0, 0.0), pal["casing"], bevel=0.02)
        s.box("analyser_head", (-0.6, 1.42, -0.8), (0.6, 1.98, 0.0), pal["casing"], bevel=0.02)
        s.box("analyser_back", (-0.58, 0.98, -0.2), (0.58, 1.44, 0.0), pal["dark"])
        for sx in (-0.6, 0.5):
            s.box("analyser_side", (sx, 0.98, -0.8), (sx + 0.1, 1.44, 0.0), pal["casing"])
        s.cyl("analyser_stage", (0.0, 1.02, -0.48), 0.2, 0.05, "y", pal["bare"], segments=28)
        s.cyl("analyser_dish", (0.0, 1.05, -0.48), 0.09, 0.02, "y", pal["sheet"], segments=20)
        s.cyl("analyser_gun", (0.0, 1.36, -0.48), 0.06, 0.14, "y", pal["bare"], segments=18, radius2=0.03)
        for dx in (-0.2, 0.2):
            s.cyl("analyser_arm", (dx, 1.22, -0.48), 0.018, 0.44, "y", pal["bare"], segments=10)
        s.box("fx_analyser_lamp", (-0.42, 1.405, -0.7), (0.42, 1.418, -0.6), pal["glow_b"])
        s.box("analyser_drawer", (-0.45, 0.35, -0.815), (0.45, 0.62, -0.79), pal["frame"], bevel=0.008)
        s.box("analyser_pull", (-0.12, 0.53, -0.84), (0.12, 0.555, -0.81), pal["bare"])
        for j in range(5):
            s.box("analyser_vent", (-0.45, 0.1 + j * 0.04, -0.806), (0.45, 0.115 + j * 0.04, -0.798), pal["dark"])
        bench_screen(pal, 0.0, 1.71, -0.8)
        s.box("fx_analyser_light", (0.45, 1.69, -0.81), (0.5, 1.74, -0.798), pal["glow_b"])
        kit.solid((-0.6, 0.0, -0.8), (0.6, 1.98, 0.0))


def module_armoury(pal, w):
    """A gun room: long guns upright in a barred rack, sidearms on a board, ammunition on the shelves and a bench to work at."""
    r0, r1 = -w / 2 + 0.1, -w / 2 + 2.2
    s.box("rack_plinth", (r0, 0.0, -0.46), (r1, 0.14, 0.0), pal["dark"])
    s.box("rack_back", (r0, 0.12, -0.05), (r1, 2.1, 0.0), pal["frame"])
    s.box("rack_head", (r0, 2.0, -0.46), (r1, 2.1, 0.0), pal["frame"], bevel=0.01)
    for x in (r0, r1 - 0.05):
        s.box("rack_side", (x, 0.12, -0.46), (x + 0.05, 2.04, 0.0), pal["frame"])
    s.box("rack_butts", (r0 + 0.05, 0.14, -0.34), (r1 - 0.05, 0.2, -0.05), pal["seat"])
    s.box("rack_barrels", (r0 + 0.05, 1.0, -0.2), (r1 - 0.05, 1.05, -0.05), pal["seat"])
    n = 7
    for k in range(n):
        if k == 4:  # (one out)
            continue
        x = r0 + 0.2 + (r1 - r0 - 0.4) * k / (n - 1)
        kit.slab("gun_stock", [(x - 0.02, 0.2, -0.29), (x - 0.02, 0.2, -0.15), (x - 0.02, 0.5, -0.17), (x - 0.02, 0.5, -0.25)],
                 [(x + 0.02, 0.2, -0.29), (x + 0.02, 0.2, -0.15), (x + 0.02, 0.5, -0.17), (x + 0.02, 0.5, -0.25)], pal["dark"])
        s.box("gun_receiver", (x - 0.024, 0.49, -0.26), (x + 0.024, 0.8, -0.16), pal["casing"], bevel=0.006)
        s.box("gun_magazine", (x - 0.015, 0.62, -0.4), (x + 0.015, 0.7, -0.25), pal["dark"], bevel=0.004)
        s.box("gun_grip", (x - 0.016, 0.5, -0.36), (x + 0.016, 0.55, -0.25), pal["seat"], bevel=0.004)
        s.box("gun_guard", (x - 0.022, 0.79, -0.24), (x + 0.022, 1.06, -0.17), pal["dark"], bevel=0.005)
        s.cyl("gun_barrel", (x, 1.17, -0.2), 0.011, 0.26, "y", pal["bare"], segments=10)
    for y in (0.75, 1.3):  # the bar across them, and its lock
        s.cyl("rack_bar", ((r0 + r1) / 2, y, -0.45), 0.014, r1 - r0 - 0.06, "x", pal["rail"], segments=10)
    s.box("rack_lock", ((r0 + r1) / 2 - 0.05, 0.69, -0.49), ((r0 + r1) / 2 + 0.05, 0.81, -0.43), pal["trim"], bevel=0.01)
    for k in range(5):  # sidearms over them
        x = r0 + 0.28 + (r1 - r0 - 0.56) * k / 4
        s.box("pistol_peg", (x - 0.01, 1.62, -0.12), (x + 0.01, 1.64, -0.04), pal["bare"])
        s.box("pistol_slide", (x - 0.09, 1.64, -0.1), (x + 0.1, 1.68, -0.07), pal["dark"], bevel=0.004)
        s.box("pistol_grip", (x + 0.04, 1.54, -0.1), (x + 0.085, 1.65, -0.072), pal["seat"], bevel=0.004)
    s.box("fx_rack_lamp", (r0 + 0.2, 1.985, -0.36), (r1 - 0.2, 2.0, -0.3), pal["glow_w"])
    kit.solid((r0, 0.0, -0.48), (r1, 2.1, 0.0))
    half = w / 2 - 0.1 - (r1 + 0.1)
    with at(r1 + 0.1 + half / 2, 0.0):
        s.box("gun_bench", (-half / 2, 0.86, -0.6), (half / 2, 0.91, 0.0), pal["top"], bevel=0.01)
        for x in (-half / 2 + 0.03, half / 2 - 0.09):
            s.box("bench_frame", (x, 0.0, -0.56), (x + 0.06, 0.87, -0.04), pal["frame"], bevel=0.008)
        for y in (0.12, 0.48):
            s.box("ammo_shelf", (-half / 2 + 0.05, y, -0.54), (half / 2 - 0.05, y + 0.03, -0.04), pal["frame"])
            for k in range(int((half - 0.2) / 0.28)):
                x = -half / 2 + 0.12 + k * 0.28
                tall = 0.2 if (k + int(y * 10)) % 3 else 0.26
                s.box("ammo_can", (x, y + 0.029, -0.46), (x + 0.24, y + 0.03 + tall, -0.1), pal["crate"], bevel=0.01)
                s.box("ammo_can_band", (x + 0.02, y + 0.07, -0.465), (x + 0.22, y + 0.11, -0.455), pal["trim"])
                s.box("ammo_can_latch", (x + 0.1, y + tall - 0.03, -0.475), (x + 0.14, y + 0.02 + tall, -0.455), pal["bare"])
        s.box("gun_mat", (-0.4, 0.909, -0.5), (0.3, 0.915, -0.15), pal["seat"])
        s.box("gun_receiver", (-0.2, 0.915, -0.36), (0.1, 0.955, -0.28), pal["casing"], bevel=0.006)
        s.cyl("gun_barrel", (-0.18, 0.925, -0.2), 0.011, 0.36, "x", pal["bare"], segments=10)
        s.cyl("oil_tin", (half / 2 - 0.2, 0.97, -0.16), 0.045, 0.12, "y", pal["red"], segments=14, bevel=0.006)
        s.cyl("oil_spout", (half / 2 - 0.2, 1.06, -0.16), 0.01, 0.07, "y", pal["bare"], segments=8)
        s.box("ammo_cabinet", (-half / 2, 1.35, -0.32), (half / 2, 2.1, 0.0), pal["furniture"], bevel=0.012)
        m = max(2, int(round(half / 0.55)))
        for k in range(m):
            a, c = -half / 2 + half * k / m, -half / 2 + half * (k + 1) / m
            s.box("cabinet_door", (a + 0.012, 1.38, -0.335), (c - 0.012, 2.07, -0.318), pal["furniture"], bevel=0.006)
            s.box("cabinet_mark", ((a + c) / 2 - 0.09, 1.9, -0.34), ((a + c) / 2 + 0.09, 1.96, -0.333), pal["trim"])
            s.box("cabinet_pull", (c - 0.09, 1.62, -0.355), (c - 0.065, 1.78, -0.332), pal["bare"])
        kit.solid((-half / 2, 0.0, -0.6), (half / 2, 0.91, 0.0))
        kit.solid((-half / 2, 1.35, -0.34), (half / 2, 2.1, 0.0))


def module_quarters(pal, w):
    """Crew quarters: two bunks, lockers, a desk."""
    with at(-w / 2 + 1.15, 0.0):
        bunks(pal)
    rest = w - 2.35
    with at(-w / 2 + 2.3 + 0.44, 0.0):
        lockers(pal, 2, 0.42)
    with at(w / 2 - (rest - 0.9) / 2 - 0.05, 0.0):
        desk(pal, min(rest - 1.0, 1.2))


def module_empty(pal, w):
    """A slot with nothing in it: tie-down rails in the floor, its lines brought to the wall and capped."""
    for z in (-0.5, -1.3):
        s.box("tie_rail", (-w / 2 + 0.3, 0.0, z - 0.06), (w / 2 - 0.3, 0.016, z + 0.06), pal["rail"])
        n = int((w - 0.8) / 0.6)
        for k in range(n + 1):
            s.cyl("tie_point", (-w / 2 + 0.4 + (w - 0.8) * k / n, 0.018, z), 0.035, 0.012, "y", pal["dark"], segments=12)
    s.box("service_panel", (-0.7, 0.9, -0.06), (0.7, 1.6, 0.0), pal["casing"], bevel=0.01)
    for k in range(4):
        x = -0.5 + k * 0.33
        s.cyl("line_stub", (x, 1.25, -0.1), 0.06 if k % 2 else 0.045, 0.1, "z", pal["pipe"], segments=14)
        s.cyl("line_cap", (x, 1.25, -0.16), 0.075 if k % 2 else 0.06, 0.04, "z", pal["trim"] if k % 2 else pal["bare"], segments=14)


ROOMS = dict(drive=module_drive, sensors=module_sensors, cargo=module_cargo, medbay=module_medbay, workshop=module_workshop, lab=module_lab,
             armoury=module_armoury, quarters=module_quarters, empty=module_empty)


def slot(n, r, back, pal):
    """A slot's room (kit.room) furnished for every module there is, along its wall on the `back` side (-1 port, 1 starboard)."""
    x = r["x0"] if back < 0 else r["x1"]
    for key, build in ROOMS.items():
        with fitted(n, key):
            with at(x, (r["z0"] + r["z1"]) / 2, 90.0 if back < 0 else -90.0):
                build(pal, r["z1"] - r["z0"] - 0.1)


# --- What a module puts on the hull outside its slot ---------------------------------------------------------------------------------------

def outside(n, sg, x, z, hm, length=2.9):
    """A slot's hardpoint on the hull's belt (its upright side at sg * x, plates included), for every module there is: its middle at z,
    y 0.5 to 1.9; blanked off while the slot is empty."""
    h = length / 2

    def bx(name, d0, d1, y0, y1, z0, z1, m, bevel=0.0):
        lo, hi = sorted((sg * (x + d0), sg * (x + d1)))
        return s.box(name, (lo, y0, z + z0), (hi, y1, z + z1), hm[m], bevel=bevel)

    def faired(name, d, y0, y1, z0, z1, m, k):
        """A low housing, its edges sloped back into the hull."""
        base = [(sg * (x - 0.02), y0, z + z0), (sg * (x - 0.02), y0, z + z1), (sg * (x - 0.02), y1, z + z1), (sg * (x - 0.02), y1, z + z0)]
        top = [(sg * (x + d), y0 + k * 0.5, z + z0 + k), (sg * (x + d), y0 + k * 0.5, z + z1 - k), (sg * (x + d), y1 - k * 0.5, z + z1 - k),
               (sg * (x + d), y1 - k * 0.5, z + z0 + k)]
        return kit.slab(name, base, top, hm[m])

    def frame(m="secondary"):
        for y0, y1, z0, z1 in ((0.5, 0.58, -h, h), (1.72, 1.8, -h, h), (0.58, 1.72, -h, -h + 0.08), (0.58, 1.72, h - 0.08, h)):
            bx("hardpoint_frame", -0.02, 0.05, y0, y1, z0, z1, m)

    with fitted(n, "empty"):
        frame()
        bx("blank", -0.02, 0.018, 0.6, 1.7, -h + 0.1, h - 0.1, "dark")
        for zz in (-h + 0.25, -h / 3, h / 3, h - 0.25):
            for y in (0.7, 1.6):
                s.cyl("bolt", (sg * (x + 0.02), y, z + zz), 0.04, 0.04, "x", hm["bare"], segments=8)
    with fitted(n, "drive"):  # a booster let into the flank, its nozzle aft
        faired("booster", 0.5, 0.45, 1.85, -h, h - 0.5, "primary", 0.5)
        s.bell("booster_bell", (sg * (x + 0.3), 1.15, z + h - 0.95), 0.9, 0.24, 0.4, hm["nozzle"], hm["dark"])
        bx("booster_band", 0.45, 0.525, 0.75, 1.55, -0.35, -0.2, "accent")
        bx("booster_vent", 0.45, 0.52, 0.8, 1.5, -0.75, -0.5, "dark")
    with fitted(n, "sensors"):  # an array's housing, its eyes
        faired("array", 0.32, 0.45, 1.85, -h, h, "secondary", 0.3)
        for k in range(3):
            c = -h + 0.45 + (length - 0.9) * (k + 0.5) / 3
            bx("array_face", 0.28, 0.345, 0.72, 1.58, c - 0.3, c + 0.3, "bare", 0.01)
            s.cyl("array_eye", (sg * (x + 0.35), 1.15, z + c), 0.16, 0.05, "x", hm["dark"], segments=20)
    with fitted(n, "cargo"):  # a loading door in its frame, its lugs
        frame("hazard_y")
        for k in range(5):
            a = -h + 0.12 + (length - 0.24) * k / 5
            bx("cargo_slat", -0.02, 0.04, 0.6, 1.7, a + 0.02, a + (length - 0.24) / 5 - 0.02, "patch", 0.01)
        for zz in (-h + 0.4, h - 0.4):
            bx("cargo_lug", 0.02, 0.12, 1.0, 1.3, zz - 0.07, zz + 0.07, "dark", 0.02)
    with fitted(n, "medbay"):  # its supply: a pale panel with the green cross, the oxygen bottles in their rack
        frame("bare")
        bx("med_panel", -0.02, 0.03, 0.6, 1.7, -h + 0.1, 0.1, "lettering")
        bx("med_mark", 0.02, 0.04, 1.06, 1.24, -0.95, -0.35, "med_green")
        bx("med_mark", 0.02, 0.043, 0.85, 1.45, -0.74, -0.56, "med_green")
        bx("med_rack", -0.02, 0.02, 0.6, 1.7, 0.13, h - 0.1, "dark")
        for k in range(3):
            s.cyl("med_bottle", (sg * (x + 0.09), 1.13, z + 0.4 + k * 0.32), 0.11, 0.86, "y", hm["lettering"], segments=16, bevel=0.03)
        for y in (0.85, 1.4):
            bx("med_strap", 0.0, 0.21, y - 0.025, y + 0.025, 0.2, h - 0.15, "dark")
    with fitted(n, "workshop"):  # its arm, folded flat along the flank, a work lamp
        bx("arm_bed", -0.02, 0.05, 0.6, 1.75, -h + 0.05, h - 0.05, "secondary", 0.01)
        s.cyl("arm_base", (sg * (x + 0.14), 1.4, z - h + 0.4), 0.2, 0.24, "x", hm["accent"], segments=20)
        bx("arm_upper", 0.1, 0.24, 1.3, 1.5, -h + 0.4, h - 0.55, "primary", 0.02)
        s.cyl("arm_elbow", (sg * (x + 0.15), 1.36, z + h - 0.5), 0.16, 0.24, "x", hm["dark"], segments=18)
        bx("arm_link", 0.12, 0.22, 0.86, 1.36, h - 0.58, h - 0.42, "dark", 0.01)
        bx("arm_fore", 0.1, 0.235, 0.82, 0.98, -h + 0.75, h - 0.45, "primary", 0.02)
        for d in (-0.06, 0.06):
            bx("arm_claw", 0.12, 0.2, 0.88 + d, 0.92 + d, -h + 0.4, -h + 0.78, "bare", 0.01)
        bx("arm_rest", 0.03, 0.13, 0.8, 1.0, -0.1, 0.1, "dark")
        bx("arm_lamp", 0.04, 0.14, 1.56, 1.7, h - 0.35, h - 0.1, "dark", 0.01)
        bx("fx_arm_lamp", 0.13, 0.15, 1.58, 1.68, h - 0.33, h - 0.12, "white")
    with fitted(n, "lab"):  # a sample lock, its round door bolted shut, and the filters its air goes out through
        frame("bare")
        bx("lab_panel", -0.02, 0.03, 0.6, 1.7, -h + 0.1, h - 0.1, "lettering")
        c = -h + 0.85
        s.cyl("lock_ring", (sg * (x + 0.06), 1.15, z + c), 0.5, 0.12, "x", hm["dark"], segments=32)
        s.cyl("lock_door", (sg * (x + 0.1), 1.15, z + c), 0.4, 0.14, "x", hm["primary"], segments=32, bevel=0.03)
        for k in range(8):
            a = math.radians(45 * k + 22.5)
            s.cyl("lock_bolt", (sg * (x + 0.13), 1.15 + 0.45 * math.sin(a), z + c + 0.45 * math.cos(a)), 0.035, 0.05, "x", hm["bare"], segments=8)
        bx("lock_handle", 0.16, 0.2, 1.11, 1.19, c - 0.22, c + 0.22, "accent", 0.01)
        for k in range(2):
            a = -h + 1.6 + k * (length - 1.85) / 2
            bx("filter_case", 0.0, 0.16, 0.72, 1.58, a, a + (length - 1.85) / 2 - 0.08, "secondary", 0.02)
            for j in range(5):
                bx("filter_vent", 0.155, 0.168, 0.82 + j * 0.14, 0.88 + j * 0.14, a + 0.06, a + (length - 1.85) / 2 - 0.14, "dark")
    with fitted(n, "armoury"):  # armour bolted over it, in three plates, hazard stripes along its foot
        for k in range(3):
            a = -h + length * k / 3
            faired("armour_plate", 0.14, 0.62, 1.82, a + 0.02, a + length / 3 - 0.02, "secondary", 0.09)
            for y in (0.82, 1.62):
                for zz in (a + 0.18, a + length / 3 - 0.18):
                    s.cyl("armour_bolt", (sg * (x + 0.145), y, z + zz), 0.035, 0.04, "x", hm["bare"], segments=8)
            bx("armour_rib", 0.1, 0.18, 1.0, 1.44, a + length / 6 - 0.05, a + length / 6 + 0.05, "primary", 0.015)
        bx("armour_sill", -0.02, 0.07, 0.48, 0.6, -h, h, "dark", 0.01)
        for k in range(int(length / 0.4)):
            bx("armour_stripe", 0.06, 0.078, 0.5, 0.58, -h + 0.1 + k * 0.4, -h + 0.28 + k * 0.4, "hazard_y")
    with fitted(n, "quarters"):  # windows, lit
        frame()
        bx("cabin_panel", -0.02, 0.03, 0.6, 1.7, -h + 0.08, h - 0.08, "primary")
        for k in range(3):
            c = -h + length * (k + 0.5) / 3
            bx("cabin_frame", 0.0, 0.08, 0.92, 1.5, c - 0.34, c + 0.34, "bare", 0.03)
            bx("fx_cabin_window", 0.075, 0.09, 1.0, 1.42, c - 0.26, c + 0.26, "glass_lit")
            bx("cabin_shade", 0.05, 0.13, 1.5, 1.56, c - 0.36, c + 0.36, "dark", 0.01)
