# The Riveter: a short stamped-steel automatic, its cocking handle on the left to be slapped home
import os, sys, math
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import kit
from kit import *

BORE = 0.060
SIGHT = 0.119
HALF = 0.0185
DY, DZ = -0.016, 0.097      # its grip, from the shotgun's

# --- upper: a pressed channel, ribs along it, spot welds
upper = eased(prof([(-0.196, 0.044), (-0.190, 0.036), (0.126, 0.036), (0.126, 0.086), (0.116, 0.092), (-0.180, 0.092), (-0.196, 0.080)], -HALF, HALF), 0.0060, 3)
cut(upper, box((-0.03, 0.0560, -0.070), (-0.0060, 0.0790, 0.000)))
# The cocking handle's way, with a notch turned up at its back end
cut(upper, box((0.0060, 0.0740, 0.016), (0.03, 0.0800, 0.112)), box((0.0060, 0.0740, 0.016), (0.03, 0.0872, 0.0265)))
for s in (-1, 1):
    for lo, hi in (((-0.176, 0.0500), (-0.086, 0.0545)), ((-0.176, 0.0620), (-0.086, 0.0665))) + ((((0.012, 0.0500), (0.116, 0.0545)),) if s < 0 else ()):
        cut(upper, box((min(s * (HALF - 0.0014), s * 0.03), lo[1], lo[0]), (max(s * (HALF - 0.0014), s * 0.03), hi[1], hi[0])))
add(upper, 'receiver', 'enamel', 0.0008, 1, 40)
for z in (-0.150, -0.105, -0.060, 0.080, 0.110):
    for s in (-1, 1):
        add(pin((s * (HALF - 0.0001), 0.0415, z), 0.0026, 0.0010), 'receiver', 'dark', 0.0003, 1)
lip = prof([(-0.076, 0.0520), (0.006, 0.0520), (0.006, 0.0560), (-0.076, 0.0560)], -HALF - 0.0020, -HALF + 0.001)
add(lip, 'receiver', 'dark', 0.0006, 1)
bolt = lathe([(-0.110, 0.0112), (0.010, 0.0112)], (-0.0035, 0.0675, 0), 'z', 28)
for k in range(4):
    cut(bolt, box((-0.03, 0.05, -0.062 + k * 0.009), (-0.0125, 0.09, -0.058 + k * 0.009)))
add(bolt, 'bolt', 'bare', 0.0005, 1)

# --- lower, the magazine's housing, the back plate
lower = eased(prof([(-0.190, 0.040), (-0.172, 0.014), (-0.030, 0.014), (-0.022, -0.020), (0.052, -0.012), (0.060, 0.040)], -0.0170, 0.0170), 0.0025, 2)
cut(lower, prof([(-0.012, -0.05), (0.042, -0.05), (0.050, 0.030), (-0.006, 0.030)], -0.0135, 0.0135))
add(lower, 'receiver', 'steel', 0.0008, 1, 40)
mouth = prof([(-0.026, -0.022), (0.052, -0.0135), (0.053, -0.0060), (-0.027, -0.0140)], -0.0200, 0.0200)
cut(mouth, prof([(-0.013, -0.05), (0.042, -0.05), (0.050, 0.030), (-0.007, 0.030)], -0.0135, 0.0135))
add(mouth, 'receiver', 'dark', 0.0012, 2)
for z, y in ((-0.160, 0.030), (-0.040, 0.028), (0.044, 0.026)):
    for s in (-1, 1):
        screw('receiver', s, y, z, 0.0034, 'dark', 0.0012, 0.0170)
add(prof([(-0.0480, 0.0050), (-0.0380, 0.0050), (-0.0360, 0.0140), (-0.0480, 0.0140)], -0.0065, 0.0065), 'catch', 'orange', 0.0012, 2)
words('CIRRA', 'receiver', 1, 0.0830, -0.130, 0.0088, 'print', HALF)
words('RIVETER  C-30', 'receiver', 1, 0.0335, -0.112, 0.0040, 'print', 0.0170)
words('CIRRA', 'receiver', -1, 0.0830, -0.130, 0.0088, 'print', HALF)
handle(DY, DZ)

# --- cocking handle on the left
CHARGE = (HALF, 0.0770, 0.103)
add(lathe([(-0.0080, 0.0028), (0.0120, 0.0028)], CHARGE, 'x', 14), 'charger', 'bare', 0.0003, 1)
grip = lathe([(0.0080, 0.0048), (0.0100, 0.0066), (0.0270, 0.0066), (0.0300, 0.0050)], CHARGE, 'x', 20)
add(grip, 'charger', 'orange', 0.0006, 2)

# --- fore end: a perforated box round the barrel, a rubber grip underneath
shroud = eased(prof([(0.120, 0.036), (0.292, 0.040), (0.292, 0.082), (0.284, 0.088), (0.120, 0.088)], -0.0165, 0.0165), 0.0050, 3)
cut(shroud, box((-0.0125, 0.0400, 0.110), (0.0125, 0.0840, 0.300)))
for k in range(6):
    z = 0.146 + k * 0.024
    for y in (0.0745,):
        cut(shroud, pin((0, y, z), 0.0058, 0.08, 'x', 18))
    cut(shroud, pin((0, 0.088, z), 0.0050, 0.03, 'y', 18))
add(shroud, 'handguard', 'steel', 0.0006, 1, 40)
pads = loft([(0.128, 0.0450, 0.0200, 0.0160, 0, 3.4), (0.133, 0.0445, 0.0222, 0.0185, 0, 3.4), (0.262, 0.0465, 0.0215, 0.0165, 0, 3.4), (0.272, 0.0450, 0.0222, 0.0195, 0, 3.4), (0.278, 0.0450, 0.0200, 0.0170, 0, 3.4)], 32)
cut(pads, box((-0.0160, 0.036, 0.10), (0.0160, 0.09, 0.30)))
for k in range(9):
    cut(pads, box((-0.03, 0.020, 0.140 + k * 0.0135), (0.03, 0.0290, 0.145 + k * 0.0135)))
add(pads, 'handguard', 'rubber', 0.0006, 1, 40, 45)
add(lathe([(0.110, 0.0110), (0.300, 0.0100), (0.352, 0.0096)], (0, BORE, 0), 'z', 28), 'barrel', 'dark', 0.0005, 1)
hider = lathe([(0.340, 0.0132), (0.396, 0.0132), (0.400, 0.0118)], (0, BORE, 0), 'z', 32)
cut(hider, cyl(0.360, 0.410, 0.0088, BORE))
for k in range(5):
    a = k * math.tau / 5 + math.pi / 2
    slot = box((0.006, -0.0022, 0.360), (0.02, 0.0022, 0.390))
    slot.data.transform(Matrix.Translation((0, BORE, 0)) @ Matrix.Rotation(a, 4, 'Z'))
    cut(hider, slot)
add(hider, 'barrel', 'steel', 0.0006, 1, 40)
add(lathe([(0.3600, 0.0060), (0.3601, 0.0)], (0, BORE, 0), 'z', 20), 'barrel', 'dark', 0, 1)

# --- sights
rear = prof([(-0.176, 0.0900), (-0.136, 0.0900), (-0.140, 0.1040), (-0.172, 0.1040)], -0.0090, 0.0090)
add(rear, 'receiver', 'dark', 0.0010, 2)
ring = lathe([(-0.0030, 0.0150), (0.0030, 0.0150)], (0, SIGHT, -0.156), 'z', 40)
join(ring, box((-0.0050, 0.1020, -0.1590), (0.0050, 0.1060, -0.1530)))
cut(ring, lathe([(-0.01, 0.0126), (0.01, 0.0126)], (0, SIGHT, -0.156), 'z', 40))
add(ring, 'receiver', 'dark', 0.0008, 2)
add(prof([(0.262, 0.0860), (0.290, 0.0860), (0.286, 0.0980), (0.268, 0.0980)], -0.0085, 0.0085), 'handguard', 'dark', 0.0010, 2)
add(prof([(0.2740, 0.095), (0.2830, 0.095), (0.2800, SIGHT), (0.2770, SIGHT)], -0.0011, 0.0011), 'handguard', 'dark', 0.0002, 1)
hood = lathe([(-0.0050, 0.0185), (0.0050, 0.0185)], (0, SIGHT - 0.0005, 0.2785), 'z', 40)
cut(hood, lathe([(-0.02, 0.0171), (0.02, 0.0171)], (0, SIGHT - 0.0005, 0.2785), 'z', 40), box((-0.0110, SIGHT + 0.0050, 0.26), (0.0110, SIGHT + 0.03, 0.30)))
add(hood, 'handguard', 'dark', 0.0004, 1)
add(box((-0.0011, SIGHT - 0.0030, 0.2758), (0.0011, SIGHT - 0.0002, 0.2768)), 'handguard', 'dot', 0, 1)

# --- stock: two bent rods and a plate
for s in (-1, 1):
    add(cyl(-0.408, -0.180, 0.0046, 0.0720, s * 0.0135, 18), 'stock', 'steel', 0.0003, 1)
add(prof([(-0.192, 0.0820), (-0.192, 0.0480), (-0.206, 0.0480), (-0.212, 0.0560), (-0.212, 0.0780), (-0.206, 0.0820)], -0.0180, 0.0180), 'stock', 'dark', 0.0016, 2)
add(prof([(-0.330, 0.0650), (-0.346, 0.0650), (-0.346, 0.0790), (-0.330, 0.0790)], -0.0180, 0.0180), 'stock', 'dark', 0.0014, 2)
butt = prof([(-0.402, 0.0860), (-0.402, -0.0360), (-0.412, -0.0400), (-0.412, 0.0880)], -0.0180, 0.0180)
cut(butt, box((-0.0100, -0.020, -0.42), (0.0100, 0.040, -0.39)))
add(butt, 'stock', 'steel', 0.0014, 2)
rear_pad = prof([(-0.411, 0.0880), (-0.411, -0.0400), (-0.422, -0.0420), (-0.426, 0.0300), (-0.424, 0.0900)], -0.0195, 0.0195)
add(rear_pad, 'stock', 'rubber', 0.0028, 3)

# --- magazine: pressed steel, long windows down both sides, the rounds showing
CENTRE = (0.016, -0.075)


def spine(t):
    # Down the magazine, bending forward as it goes
    y = 0.030 - t * 0.182
    return 0.0170 + 0.030 * (t ** 1.8), y


def magazine(part):
    n = 12
    front, back = [], []
    for k in range(n + 1):
        z, y = spine(k / n)
        lean = math.atan2(spine(min(k / n + 0.02, 1.02))[0] - spine(max(k / n - 0.02, 0))[0], 0.182 * 0.04) if k else 0
        c, s = math.cos(lean), math.sin(lean)
        front.append((z + 0.0245 * c, y + 0.0245 * s))
        back.append((z - 0.0245 * c, y - 0.0245 * s))
    shape = prof(front + back[::-1], -0.0118, 0.0118)
    inner = []
    for k in range(15):
        t = 0.30 + k * 0.0440
        z, y = spine(t)
        lean = math.atan2(spine(t + 0.02)[0] - spine(t - 0.02)[0], 0.182 * 0.04)
        inner.append((z, y, lean))
    for s in (-1, 1):
        a = [(z + 0.0150 * math.cos(l), y + 0.0150 * math.sin(l)) for z, y, l in inner]
        b = [(z - 0.0150 * math.cos(l), y - 0.0150 * math.sin(l)) for z, y, l in inner]
        cut(shape, prof(a + b[::-1], min(s * 0.0060, s * 0.03), max(s * 0.0060, s * 0.03)))
    add(shape, part, 'steel', 0.0010, 2)
    for z, y, l in inner[:-1]:
        for s in (-1, 1):
            r = lathe([(-0.0150, 0.0036), (0.0040, 0.0036), (0.0060, 0.0026), (0.0130, 0.0022), (0.0150, 0.0008)], (0, 0, 0), 'z', 12)
            r.data.transform(Matrix.Translation((s * 0.0066, y - 0.002, z)) @ Matrix.Rotation(-l, 4, 'X'))
            add(r, part + '_rounds', 'brass', 0, 1)
    for t in (0.42, 0.62, 0.82):
        z, y = spine(t)
        l = math.atan2(spine(t + 0.02)[0] - spine(t - 0.02)[0], 0.182 * 0.04)
        rib = box((-0.0124, -0.0016, -0.0250), (0.0124, 0.0016, 0.0250))
        rib.data.transform(Matrix.Translation((0, y, z)) @ Matrix.Rotation(-l, 4, 'X'))
        add(rib, part, 'steel', 0.0006, 1)
    z, y = spine(1.0)
    l = math.atan2(spine(1.02)[0] - spine(0.98)[0], 0.182 * 0.04)
    base = eased(box((-0.0150, -0.0090, -0.0290), (0.0150, 0.0040, 0.0290)), 0.0022, 2)
    base.data.transform(Matrix.Translation((0, y - 0.002, z)) @ Matrix.Rotation(-l, 4, 'X'))
    add(base, part, 'rubber', 0.0006, 1)


magazine('magazine')
kit.WITH['magazine_rounds'] = 'magazine'
kit.LOOSE |= {'magazine', 'bolt'}
kit.TWICE |= {'magazine'}
MAG = (0, CENTRE[1], CENTRE[0])
REST = {'magazine': (MAG, MAG), 'magazine_rounds': (MAG, MAG), 'charger': (CHARGE, CHARGE)}
SOCKETS = [socket('grip', (-0.036, -0.030, -0.165)), socket('carry', (0.03, 0.020, -0.108), (9.5, 6, 0)), socket('support', (0, 0.045, 0.186)), socket('muzzle', (0, BORE, 0.400)),
           socket('sight', (0, SIGHT, -0.156)), socket('eye', (0, SIGHT, -0.330)), socket('magazine', MAG)]
HOLD = Hands((0, 0.045, 0.186), (0, 0.027, 0.186))


def on_mag(x=0.0, y=0.0, z=0.0, palm=(-1, 0, 0.1), along=(0, 0.35, 1)):
    # Its lower half in the hand, the fingers round the front
    return HOLD.at((0.0135 + x, -0.092 + y, 0.006 + z), palm, along)


def spare(t, hand, x=0.0, y=0.0, z=0.0, turn=(0, 0, 0), visible=1):
    return key(t, *HOLD.holding(hand, (MAG[0] + x, MAG[1] + y, MAG[2] + z), turn), visible, 'left')


LOCKED = (0, 0.0060, -0.0810)
pouch = on_mag(0.09, -0.260, -0.200, (-0.75, 0.65, 0), (-0.4, -0.1, 0.9))
carry = on_mag(0.040, -0.150, -0.020)
lined = on_mag(0.0, -0.078, -0.012)
pushed = on_mag(0.0, -0.006, -0.001)
under = HOLD.at((0.010, -0.215, 0.044), (0, 1, 0.1), (-0.7, 0, 0.8))
slap = HOLD.at((0.004, -0.172, 0.046), (0, 1, 0.1), (-0.7, 0, 0.8))
# Its fingers up in front of the handle, the hand clear of the gun's side
HOOK = ((-0.25, 0, -1), (-0.15, 1, 0))
hook = HOLD.pinch((0.0500, 0.0790, 0.1160), *HOOK)
hooked = HOLD.pinch((0.0500, 0.0790, 0.0350), *HOOK)
notched = HOLD.pinch((0.0500, 0.0850, 0.0350), *HOOK)
# Knocked down with the edge of the fist, thumb up
EDGE = ((-1, 0.1, 0.1), (0, 0.15, 1))
above = HOLD.at((0.0740, 0.1450, -0.0250), *EDGE)
struck = HOLD.at((0.0640, 0.1060, -0.0300), *EDGE)
past = HOLD.at((0.0900, 0.0500, -0.0200), *EDGE)


def flick(t, long):
    # The old one thrown clear with a turn of the wrist
    return [key(0), key(t), key(t + 0.05, (0, -0.030, 0.002), ease='linear'), key(t + 0.12, (0.012, -0.100, 0.010), (0, 0, 8), ease='linear'), key(t + 0.17, (0.080, -0.140, 0.018), (-12, 0, 32), 0), key(long, visible=0)]


def fresh(t, long):
    return [spare(0, pouch, 0.09, -0.260, -0.200, (0, 0, 0), 0), spare(t + 0.20, pouch, 0.09, -0.260, -0.200), spare(t + 0.52, carry, 0.040, -0.150, -0.020), spare(t + 0.72, lined, 0, -0.078, -0.012), spare(t + 0.78, lined, 0, -0.078, -0.012),
            spare(t + 0.90, pushed, 0, -0.006, -0.001), key(t + 0.901, (0, -0.006, -0.001)), key(t + 1.23, (0, -0.006, -0.001)), key(t + 1.25), key(long)]


CANT = ((0.010, 0.040, -0.030), (-10, 6, 26))
WIND = ((-0.010, 0.050, -0.030), (-16, -4, -24))
THROW = ((0.030, 0.046, -0.030), (-12, 10, 44))


def change(t):
    return [key(t - 0.18, *WIND), key(t - 0.02, *WIND), key(t + 0.12, *THROW), key(t + 0.36, *CANT), key(t + 0.80, *CANT), key(t + 0.90, (0.010, 0.050, -0.030), (-12, 6, 24)), key(t + 1.02, *CANT), key(t + 1.21, *CANT),
            key(t + 1.26, (0.008, 0.066, -0.026), (-14, 6, 20)), key(t + 1.38, *CANT)]


CLIPS = [
    clip('reload', 2.20, root=[key(0)] + change(0.26) + [key(1.95), key(2.20)],
         hand_left=[key(0), key(0.04), key(0.44, *pouch), key(0.50, *pouch), key(0.78, *carry), key(0.98, *lined), key(1.04, *lined), key(1.16, *pushed), key(1.20, *pushed), key(1.42, *under), key(1.49, *slap), key(1.54, *slap), key(1.64, *under), key(1.90), key(2.20)],
         magazine=flick(0.26, 2.20), magazine_new=fresh(0.26, 2.20)),
    clip('reload_empty', 3.00,
         root=[key(0), key(0.22, (0.010, 0.030, -0.030), (-6, 6, 16)), key(0.44, (0.010, 0.030, -0.046), (-9, 6, 16)), key(0.54, (0.010, 0.030, -0.040), (-7, 6, 14))] + change(0.86) + [key(2.38, (0.006, 0.030, -0.030), (-6, 6, 14)),
               key(2.46, (0.006, 0.012, -0.022), (-1, 6, 18)), key(2.60, (0.004, 0.016, -0.014), (-3, 3, 8)), key(2.84), key(3.00)],
         charger=[key(0), key(0.26), key(0.42, (0, 0, LOCKED[2])), key(0.48, LOCKED), key(2.43, LOCKED), key(2.45, (0, 0, LOCKED[2]), ease='linear'), key(2.49), key(3.00)],
         bolt=[key(0, (0, 0, -0.045)), key(0.26, (0, 0, -0.045)), key(0.42, (0, 0, -0.062)), key(2.45, (0, 0, -0.062), ease='linear'), key(2.49), key(3.00)],
         hand_left=[key(0), key(0.20, *hook), key(0.26, *hook), key(0.42, *hooked), key(0.48, *notched), key(0.54, *notched), key(1.02, *pouch), key(1.10, *pouch), key(1.38, *carry), key(1.58, *lined), key(1.64, *lined), key(1.76, *pushed), key(1.80, *pushed),
                    key(1.98, *under), key(2.04, *slap), key(2.08, *slap), key(2.35, *above), key(2.37, *above), key(2.43, *struck), key(2.50, *past), key(2.54, *past), key(2.88), key(3.00)],
         magazine=flick(0.86, 3.00), magazine_new=fresh(0.86, 3.00)),
    clip('fire', 0.085, bolt=[key(0), key(0.025, (0, 0, -0.045), ease='linear'), key(0.075), key(0.085)], trigger=[key(0, (0, 0, -0.004)), key(0.085, (0, 0, -0.004))]),
    clip('empty', 0.10, bolt=[key(0, (0, 0, -0.045)), key(0.10, (0, 0, -0.045))]),
    clip('equip', 0.68, root=[key(0, (0.03, -0.35, -0.1), (-40, 4, 26)), key(0.0425, (0.0242, -0.282, -0.0806), (-33.0205, 3.302, 21.4633)), key(0.085, (0.0185, -0.2162, -0.0618), (-25.9216, 2.5922, 16.8491)), key(0.1275, (0.0136, -0.1591, -0.0455), (-19.4549, 1.9455, 12.6457)), key(0.17, (0.0097, -0.1131, -0.0323), (-13.973, 1.3973, 9.0824)), key(0.2125, (0.0067, -0.0778, -0.0222), (-9.5736, 0.9574, 6.2228)), key(0.255, (0.0044, -0.0517, -0.0148), (-6.2042, 0.6204, 4.0327)), key(0.2975, (0.0028, -0.0332, -0.0095), (-3.7346, 0.3735, 2.4275)), key(0.34, (0.0017, -0.0204, -0.0058), (-2.0044, 0.2004, 1.3029)), key(0.3825, (0.001, -0.0119, -0.0034), (-0.8524, 0.0852, 0.5541)), key(0.425, (0.0006, -0.0065, -0.0018), (-0.1328, 0.0133, 0.0863)), key(0.4675, (0.0003, -0.0031, -0.0009), (0.2774, -0.0277, -0.1803)), key(0.51, (0.0001, -0.0011, -0.0003), (0.4612, -0.0461, -0.2998)), key(0.5525, (0, 0, 0), (0.4018, -0.0402, -0.2612)), key(0.595, (0, 0.0002, 0.0001), (0.2189, -0.0219, -0.1423)), key(0.6375, (0, 0.0001, 0), (0.0585, -0.0059, -0.038)), key(0.68, (0, 0, 0), (0, 0, 0))],
         hand_left=[key(0, (0.05, -0.17, -0.16), (0, 0, 0)), key(0.1496, (0.031, -0.1054, -0.0992), (0, 0, 0)), key(0.2856, (0.01, -0.034, -0.032), (0, 0, 0)), key(0.408, (0, 0, 0), (0, 0, 0)), key(0.68, (0, 0, 0), (0, 0, 0))]),
    clip('unequip', 0.42, root=[key(0, (0, 0, 0), (0, 0, 0)), key(0.042, (0.0005, -0.0064, -0.0017), (-1.2449, 0.0593, 0.8299)), key(0.084, (0.0019, -0.0243, -0.0064), (-3.7098, 0.1767, 2.4732)), key(0.126, (0.0041, -0.0522, -0.0137), (-6.9751, 0.3321, 4.65)), key(0.168, (0.007, -0.0882, -0.0232), (-10.8583, 0.5171, 7.2389)), key(0.21, (0.0103, -0.1306, -0.0344), (-15.2403, 0.7257, 10.1602)), key(0.252, (0.014, -0.1778, -0.0468), (-20.0316, 0.9539, 13.3544)), key(0.294, (0.018, -0.2281, -0.06), (-25.1601, 1.1981, 16.7734)), key(0.336, (0.0221, -0.2797, -0.0736), (-30.5652, 1.4555, 20.3768)), key(0.378, (0.0261, -0.3309, -0.0871), (-36.1941, 1.7235, 24.1294)), key(0.42, (0.03, -0.38, -0.1), (-42, 2, 28))]),
]
VIEWS = [((1.2, 0.30, 0.10), (0.0, 0.0, 0.0), 50), ((-1.2, 0.30, 0.0), (0.0, 0.0, 0.0), 50), ((0.36, 0.42, -0.68), (0.0, 0.03, 0.0), 38), ((0.55, 0.12, 0.45), (0.0, 0.0, 0.05), 46)]
main('riveter_carbine', SOCKETS, CLIPS, VIEWS, REST)
