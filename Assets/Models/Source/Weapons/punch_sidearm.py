# The Punch: a slab-sided pistol
import os, sys, math
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import kit
from kit import *

BORE = 0.0470
SIGHT = 0.0745
HALF = 0.0148
DOWN = Vector((0, -0.955, -0.296))     # along the grip

# --- slide: flat, deep cocking cuts at both ends, bolted front plate
slide = eased(prof([(-0.1060, 0.0300), (0.1080, 0.0300), (0.1080, 0.0600), (0.1010, 0.0670), (-0.0980, 0.0670), (-0.1060, 0.0600)], -HALF, HALF), 0.0024, 2)
for s in (-1, 1):
    a, b = min(s * (HALF - 0.0012), s * 0.03), max(s * (HALF - 0.0012), s * 0.03)
    for k in range(6):
        z = -0.0980 + k * 0.0064
        cut(slide, prof([(z, 0.0335), (z + 0.0030, 0.0335), (z + 0.0062, 0.0625), (z + 0.0032, 0.0625)], a, b))
    for k in range(4):
        z = 0.0700 + k * 0.0064
        cut(slide, prof([(z, 0.0335), (z + 0.0030, 0.0335), (z + 0.0062, 0.0560), (z + 0.0032, 0.0560)], a, b))
cut(slide, box((-0.03, 0.0480, -0.0300), (-0.0020, 0.08, 0.0200)), cyl(0.100, 0.120, 0.0082, BORE))
add(slide, 'slide', 'steel', 0.0006, 1, 40)
add(box((-0.0128, 0.0660, 0.0260), (0.0128, 0.0682, 0.0600)), 'slide', 'dark', 0.0008, 1)
for z in (0.0320, 0.0540):
    head = screw('slide', 1, 0, 0, 0.0028, 'bare', 0.0008, 0)
    head.data.transform(Matrix.Translation((0, 0.0682, z)) @ Matrix.Rotation(math.pi / 2, 4, 'Z'))
words('CIRRA', 'slide', 1, 0.0555, 0.0270, 0.0085, 'print', HALF)
words('PUNCH  P-15', 'slide', 1, 0.0425, 0.0270, 0.0040, 'print', HALF)
words('PUNCH  P-15', 'slide', -1, 0.0420, 0.0450, 0.0040, 'print', HALF)
# --- barrel, seen in the port and at the front
add(lathe([(-0.0300, 0.0095), (0.0220, 0.0095), (0.0225, 0.0074), (0.1110, 0.0074)], (0, BORE, 0), 'z', 28), 'barrel', 'bare', 0.0005, 1)
add(box((-0.0120, 0.0500, -0.0290), (0.0100, 0.0655, 0.0190)), 'barrel', 'bare', 0.0008, 1)
add(lathe([(0.1111, 0.0050), (0.1112, 0.0)], (0, BORE, 0), 'z', 20), 'barrel', 'dark', 0, 1)

# --- sights
post = prof([(-0.0960, 0.0660), (-0.0800, 0.0660), (-0.0830, SIGHT + 0.0010), (-0.0940, SIGHT + 0.0010)], -0.0105, 0.0105)
cut(post, box((-0.0024, 0.0700, -0.11), (0.0024, 0.09, -0.07)))
add(post, 'slide', 'dark', 0.0005, 1)
add(prof([(0.0880, 0.0660), (0.1000, 0.0660), (0.0985, SIGHT + 0.0010), (0.0935, SIGHT + 0.0010)], -0.0016, 0.0016), 'slide', 'dark', 0.0003, 1)
for x in (-0.0062, 0.0062):
    add(pin((x, SIGHT - 0.0020, -0.0942), 0.0012, 0.0006, 'z', 12), 'slide', 'dot', 0, 1)
add(pin((0, SIGHT - 0.0014, 0.0934), 0.0011, 0.0008, 'z', 12), 'slide', 'dot', 0, 1)

# --- frame
frame = eased(prof([(-0.1080, 0.0290), (-0.1000, 0.0180), (-0.0300, 0.0120), (0.0180, 0.0130), (0.0900, 0.0150), (0.0960, 0.0190), (0.0960, 0.0290)], -0.0138, 0.0138), 0.0018, 2)
for s in (-1, 1):
    cut(frame, box((min(s * 0.0120, s * 0.03), 0.0180, 0.0260), (max(s * 0.0120, s * 0.03), 0.0230, 0.0880)))
add(frame, 'frame', 'enamel', 0.0006, 1, 40)
tail = prof([(-0.1060, 0.0290), (-0.1240, 0.0270), (-0.1180, 0.0190), (-0.0960, 0.0120)], -0.0110, 0.0110)
add(tail, 'frame', 'enamel', 0.0020, 3)
bow = prof([(-0.0350, 0.0150), (-0.0400, -0.0060), (-0.0300, -0.0150), (0.0060, -0.0150), (0.0160, -0.0060), (0.0180, 0.0150)], -0.0058, 0.0058)
cut(bow, prof([(-0.0320, 0.0160), (-0.0350, -0.0050), (-0.0280, -0.0110), (0.0040, -0.0110), (0.0120, -0.0040), (0.0135, 0.0160)], -0.02, 0.02))
add(bow, 'frame', 'enamel', 0.0010, 2)
add(prof([(-0.0170, 0.0150), (-0.0100, 0.0150), (-0.0105, 0.0030), (-0.0070, -0.0075), (-0.0105, -0.0080), (-0.0160, 0.0020)], -0.0032, 0.0032), 'trigger', 'bare', 0.0009, 2)


def grip_ring(t, w, h, sq=3.0):
    at = Vector((0, 0.0180, -0.0660)) + DOWN * t
    return (at.z, at.y, w, h, 73, sq)


core = loft([grip_ring(-0.006, 0.0125, 0.0270), grip_ring(0.010, 0.0125, 0.0255), grip_ring(0.060, 0.0128, 0.0260), grip_ring(0.096, 0.0130, 0.0275)], 32)
add(core, 'frame', 'enamel', 0.0012, 2, 40, 45)
for s in (-1, 1):
    panel = loft([grip_ring(0.006, 0.0150, 0.0200, 3.4), grip_ring(0.012, 0.0162, 0.0220, 3.4), grip_ring(0.080, 0.0165, 0.0225, 3.4), grip_ring(0.088, 0.0150, 0.0205, 3.4)], 32)
    cut(panel, box((min(-s * 0.03, s * 0.0110), -0.12, -0.15), (max(-s * 0.03, s * 0.0110), 0.05, 0.02)))
    for k in range(7):
        a = Vector((0, 0.0180, -0.0660)) + DOWN * (0.022 + k * 0.0082)
        groove = box((min(s * 0.0152, s * 0.03), -0.0014, -0.0150), (max(s * 0.0152, s * 0.03), 0.0014, 0.0150))
        groove.data.transform(Matrix.Translation(a) @ Matrix.Rotation(math.radians(17), 4, 'X'))
        cut(panel, groove)
    add(panel, 'grips', 'rubber', 0.0006, 1, 40, 45)
add(prof([(-0.1125, 0.0300), (-0.1060, 0.0300), (-0.1060, 0.0440), (-0.1140, 0.0520), (-0.1200, 0.0490), (-0.1150, 0.0400)], -0.0042, 0.0042), 'hammer', 'bare', 0.0010, 2)
add(pin((0.0, 0.0085, -0.0335), 0.0042, 0.0330), 'release', 'orange', 0.0008, 1)
add(prof([(-0.0240, 0.0230), (0.0080, 0.0230), (0.0080, 0.0290), (-0.0160, 0.0290), (-0.0240, 0.0260)], 0.0136, 0.0162), 'catch', 'dark', 0.0006, 1)
for z, y in ((0.0140, 0.0205), (-0.0880, 0.0230)):
    for s in (-1, 1):
        screw('frame', s, y, z, 0.0024, 'dark', 0.0008, 0.0138)


# --- magazine: a steel box, holes down its sides
def magazine(part):
    def r(t, w, h):
        at = Vector((0, 0.0180, -0.0640)) + DOWN * t
        return (at.z, at.y, w, h, 73, 6.0)
    case = loft([r(-0.004, 0.0098, 0.0180), r(0.098, 0.0098, 0.0180)], 32)
    for k in range(6):
        at = Vector((0, 0.0180, -0.0700)) + DOWN * (0.024 + k * 0.0115)
        cut(case, pin(at, 0.0026, 0.05, 'x', 14))
        add(pin(at, 0.0030, 0.0165, 'x', 12), part + '_rounds', 'brass', 0, 1)
    add(case, part, 'steel', 0.0006, 1, 40, 45)
    top = Vector((0, 0.0180, -0.0600)) + DOWN * -0.0075
    add(lathe([(-0.0130, 0.0045), (0.0050, 0.0045), (0.0110, 0.0030), (0.0130, 0.0)], tuple(top), 'z', 16), part + '_rounds', 'brass', 0, 1)
    base = loft([r(0.096, 0.0140, 0.0255), r(0.106, 0.0145, 0.0265)], 32)
    add(base, part, 'rubber', 0.0014, 2, 40, 45)


magazine('magazine')
kit.WITH['magazine_rounds'] = 'magazine'
kit.LOOSE |= {'magazine', 'slide'}
kit.TWICE |= {'magazine'}
MAG = (0, -0.0300, -0.0790)
REST = {'magazine': (MAG, MAG), 'magazine_rounds': (MAG, MAG), 'hammer': ((0, 0.0320, -0.1090),) * 2}
SOCKETS = [socket('grip', (-0.035, -0.012, -0.072)), socket('carry', (0.012, 0.0, -0.090), (9.5, 6, 0)), socket('support', (0.035, -0.02, -0.06)), socket('muzzle', (0, BORE, 0.111)),
           socket('sight', (0, SIGHT, -0.088)), socket('magazine', MAG)]
HOLD = Hands((0.035, -0.02, -0.06), cup=(-0.035, -0.012, -0.072), wide=0.033)
UP = tuple(-DOWN)
FOOT = Vector((0, 0.0180, -0.0640)) + DOWN * 0.106


def out(d, x=0.0):
    # That far out of the grip, along it
    return Vector((x, 0, 0)) + DOWN * d


def on_foot(d, x=0.0):
    # Its foot in the palm
    return HOLD.at(FOOT + out(d + 0.004, x) + Vector((0.004, 0, -0.004)), UP, (-0.35, 0.2, 0.9))


def spare(t, hand, d, x=0.0, visible=1):
    return key(t, *HOLD.holding(hand, Vector(MAG) + out(d, x)), visible, 'left')


BACK = (0, 0, -0.034)
pouch, near, lined, home = on_foot(0.300, 0.110), on_foot(0.150, 0.030), on_foot(0.106), on_foot(0.0)
over = HOLD.at((0.004, 0.1050, -0.0660), (-0.1, -1, 0), (-0.95, 0, 0.3))
held = HOLD.at((0.004, 0.0700, -0.0700), (-0.1, -1, 0), (-0.95, 0, 0.3))
racked = HOLD.at((0.004, 0.0700, -0.1060), (-0.1, -1, 0), (-0.95, 0, 0.3))
away = HOLD.at((0.020, 0.0900, -0.1450), (-0.1, -1, 0), (-0.95, 0, 0.3))

CANT = ((-0.010, 0.050, -0.030), (-20, 14, 24))
WIND = ((-0.020, 0.070, -0.040), (-34, 6, -20))
SNAP = ((-0.005, 0.040, -0.030), (-12, 14, 34))


def drop(t, long):
    # Let go, thrown down and out
    return [key(0), key(t), key(t + 0.06, tuple(out(0.045)), ease='linear'), key(t + 0.13, tuple(out(0.120)), (0, 0, 6), ease='linear'), key(t + 0.17, tuple(out(0.170, 0.016)), (-8, 0, 16), 0), key(long, visible=0)]


def fresh(t, long):
    return [spare(0, pouch, 0.300, 0.110, 0), spare(t + 0.16, pouch, 0.300, 0.110), spare(t + 0.42, near, 0.150, 0.030), spare(t + 0.56, lined, 0.106), spare(t + 0.60, lined, 0.106), spare(t + 0.70, home, 0.0), key(t + 0.701), key(long)]


def change(t):
    return [key(t - 0.06, *WIND), key(t, *WIND), key(t + 0.10, *SNAP), key(t + 0.30, *CANT), key(t + 0.60, *CANT), key(t + 0.71, (-0.010, 0.074, -0.030), (-26, 14, 22)), key(t + 0.84, *CANT)]


def feed(t):
    return [key(0), key(0.06), key(t + 0.12, *pouch), key(t + 0.18, *pouch), key(t + 0.42, *near), key(t + 0.56, *lined), key(t + 0.60, *lined), key(t + 0.70, *home), key(t + 0.78, *home)]


CLIPS = [
    clip('reload', 1.50, root=[key(0)] + change(0.20) + [key(1.32), key(1.50)], hand_left=feed(0.20) + [key(1.28), key(1.50)], magazine=drop(0.20, 1.50), magazine_new=fresh(0.20, 1.50)),
    clip('reload_empty', 2.10,
         root=[key(0)] + change(0.20) + [key(1.34, (-0.015, 0.040, -0.030), (-10, 8, -12)), key(1.46, (-0.015, 0.040, -0.052), (-12, 8, -12)), key(1.54, (-0.015, 0.034, -0.014), (-3, 8, -10)), key(1.86), key(2.10)],
         hand_left=feed(0.20) + [key(1.25, *over), key(1.34, *held), key(1.38, *held), key(1.47, *racked), key(1.56, *away), key(1.86), key(2.10)],
         slide=[key(0, BACK), key(1.38, BACK), key(1.47, (0, 0, -0.038)), key(1.48, (0, 0, -0.038), ease='linear'), key(1.52), key(2.10)],
         magazine=drop(0.20, 2.10), magazine_new=fresh(0.20, 2.10)),
    clip('fire', 0.14, slide=[key(0), key(0.03, BACK, ease='linear'), key(0.05, BACK), key(0.10), key(0.14)], trigger=[key(0), key(0.02, (0, 0, -0.004)), key(0.10, (0, 0, -0.003)), key(0.14)],
         hammer=[key(0), key(0.02, (0, 0, 0), (-32, 0, 0)), key(0.10, (0, 0, 0), (-32, 0, 0)), key(0.14)]),
    clip('empty', 0.10, slide=[key(0, BACK), key(0.10, BACK)]),
    clip('equip', 0.60, root=[key(0, (0.02, -0.22, -0.10), (-50, 0, 30)), key(0.26, (0, 0.020, -0.03), (-14, 0, 10)), key(0.40, (0, 0.006, 0.010), (-2, 0, 2)), key(0.60)],
         hand_left=[key(0, (0.10, -0.18, -0.14)), key(0.24, (0.06, -0.08, -0.06)), key(0.42), key(0.60)]),
    clip('unequip', 0.35, root=[key(0), key(0.35, (0.02, -0.24, -0.08), (-48, 0, 30))]),
]
VIEWS = [((0.62, 0.16, 0.02), (0.0, 0.0, -0.01), 72), ((-0.62, 0.16, 0.0), (0.0, 0.0, -0.01), 72), ((0.20, 0.24, -0.40), (0.0, 0.02, 0.0), 50), ((0.30, 0.14, 0.34), (0.0, 0.0, -0.01), 50)]
main('punch_sidearm', SOCKETS, CLIPS, VIEWS, REST)
