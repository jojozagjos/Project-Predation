# The Plumb: a straight-pull rifle fed by a five-chamber block that steps through it from left to right
import os, sys, math
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import kit
from kit import *

BORE = 0.070
SCOPE = 0.137
HALF = 0.0180
STEP = 0.0124     # from one chamber to the next
FULL = (2 * STEP, 0, 0)

# --- receiver: a solid billet, the block's way through it and the bolt's slot along the right
body = eased(prof([(-0.272, 0.052), (-0.262, 0.030), (0.062, 0.026), (0.080, 0.034), (0.080, 0.094), (0.070, 0.100), (-0.236, 0.100), (-0.272, 0.086)], -HALF, HALF), 0.0040, 2)
cut(body, box((-0.05, 0.0535, -0.0470), (0.05, 0.0865, 0.0410)), box((-0.05, 0.0590, -0.2300), (-0.0050, 0.0810, -0.0560)))
for s in (-1, 1):
    cut(body, prof([(-0.030, 0.034), (0.030, 0.034), (0.024, 0.046), (-0.024, 0.046)], min(s * (HALF - 0.002), s * 0.03), max(s * (HALF - 0.002), s * 0.03)))
add(body, 'receiver', 'steel', 0.0008, 1, 40)
# Bright plates the block slides on
for s in (-1, 1):
    plate = prof([(-0.054, 0.0480), (0.048, 0.0480), (0.048, 0.0920), (-0.054, 0.0920)], min(s * (HALF - 0.001), s * (HALF + 0.0024)), max(s * (HALF - 0.001), s * (HALF + 0.0024)))
    cut(plate, box((-0.05, 0.0535, -0.0470), (0.05, 0.0865, 0.0410)))
    add(plate, 'receiver', 'enamel', 0.0008, 1)
    for z in (-0.0505, 0.0445):
        for y in (0.0505, 0.0895):
            screw('receiver', s, y, z, 0.0020, 'dark', 0.0008, HALF + 0.0024)
for z, y in ((-0.246, 0.044), (-0.090, 0.040), (0.068, 0.044), (0.068, 0.086)):
    screw('receiver', -1, y, z, 0.0034, 'dark', 0.0012, HALF)
    screw('receiver', 1, y, z, 0.0034, 'dark', 0.0012, HALF)
words('CIRRA', 'receiver', 1, 0.0820, -0.150, 0.0095, 'print', HALF)
words('PLUMB  L-5', 'receiver', 1, 0.0690, -0.150, 0.0042, 'print', HALF)
words('PUSH', 'receiver', 1, 0.0455, 0.020, 0.0034, 'orange', HALF - 0.002)

# --- the block and its five rounds
BLOCK_AT = (0, BORE, -0.003)


def block(part):
    bar = eased(box((-0.0312, 0.0545, -0.0440), (0.0312, 0.0855, 0.0380)), 0.0022, 2)
    for k in range(5):
        x = (k - 2) * STEP
        cut(bar, cyl(-0.0480, -0.0405, 0.0053, BORE, x, 20), cyl(0.0300, 0.0420, 0.0044, BORE, x, 20))
    for k in range(4):
        x = (k - 1.5) * STEP
        cut(bar, box((x - 0.0012, 0.0535, -0.030), (x + 0.0012, 0.0565, 0.024)), box((x - 0.0012, 0.0835, -0.030), (x + 0.0012, 0.0865, 0.024)))
    add(bar, part, 'bare', 0.0005, 1, 40)
    for k in range(5):
        x = (k - 2) * STEP
        add(lathe([(-0.0445, 0.0), (-0.0445, 0.0049), (-0.0425, 0.0049), (-0.0410, 0.0052)], (x, BORE, 0), 'z', 18), part, 'brass', 0, 1)
        add(lathe([(-0.04465, 0.0), (-0.04465, 0.0018)], (x, BORE, 0), 'z', 10), part, 'bare', 0, 1)
        add(lathe([(0.0300, 0.0042), (0.0340, 0.0038), (0.0390, 0.0022), (0.0410, 0.0)], (x, BORE, 0), 'z', 14), part, 'brass', 0, 1)
    tab = prof([(-0.016, 0.0600), (0.012, 0.0600), (0.012, 0.0800), (-0.016, 0.0800)], 0.0300, 0.0345)
    add(tab, part, 'orange', 0.0012, 2)


block('block')

# --- bolt: slides straight back, its handle out to the right
add(lathe([(-0.200, 0.0085), (-0.196, 0.0100), (-0.060, 0.0100), (-0.056, 0.0085), (-0.0500, 0.0085)], (-0.0030, BORE, 0), 'z', 28), 'bolt', 'bare', 0.0005, 1)
for k in range(5):
    add(tube(-0.176 + k * 0.006, -0.1735 + k * 0.006, 0.0106, 0.0090, BORE, -0.0030, 28), 'bolt', 'dark', 0.0003, 1)
KNOB = (-0.0560, 0.0600, -0.0880)
arm = prof([(-0.0960, 0.0640), (-0.0800, 0.0640), (-0.0800, 0.0760), (-0.0960, 0.0760)], -0.0290, -0.0060)
add(arm, 'bolt', 'bare', 0.0016, 2)
stub = lathe([(0.0, 0.0050), (0.030, 0.0042)], (0, 0, 0), 'x', 18)
turned(stub, 0, 'X')
stub.data.transform(Matrix.Translation((-0.0250, 0.0705, -0.0880)) @ Matrix.Rotation(math.radians(180 + 20), 4, 'Z'))
add(stub, 'bolt', 'bare', 0.0004, 1)
knob = lathe([(-0.0130, 0.0060), (-0.0110, 0.0088), (0.0070, 0.0092), (0.0110, 0.0078), (0.0120, 0.0)], (0, 0, 0), 'x', 24)
knob.data.transform(Matrix.Translation(KNOB) @ Matrix.Rotation(math.radians(180 + 20), 4, 'Z'))
add(knob, 'bolt', 'orange', 0.0008, 2)

# --- barrel: heavy, stepped, a slab brake on the end
add(lathe([(0.078, 0.0175), (0.112, 0.0175), (0.118, 0.0142), (0.340, 0.0130), (0.346, 0.0112), (0.560, 0.0104)], (0, BORE, 0), 'z', 32), 'barrel', 'steel', 0.0006, 1)
nut = lathe([(0.082, 0.0205), (0.100, 0.0205)], (0, BORE, 0), 'z', 8, math.pi / 8)
add(nut, 'barrel', 'dark', 0.0010, 2)
brake = eased(box((-0.0165, BORE - 0.0125, 0.552), (0.0165, BORE + 0.0125, 0.606)), 0.0030, 2)
cut(brake, cyl(0.590, 0.620, 0.0062, BORE))
for k in range(3):
    cut(brake, box((-0.03, BORE - 0.0075, 0.5620 + k * 0.0125), (0.03, BORE + 0.0075, 0.5685 + k * 0.0125)))
add(brake, 'barrel', 'dark', 0.0008, 1, 40)
add(cyl(0.556, 0.602, 0.0080, BORE), 'barrel', 'dark', 0.0004, 1)
add(lathe([(0.6022, 0.0048), (0.6023, 0.0)], (0, BORE, 0), 'z', 20), 'barrel', 'dark', 0, 1)

# --- fore end: brown resin, two steel bands
fore = loft([(0.084, 0.0420, 0.0195, 0.0200, 0, 3.4), (0.090, 0.0415, 0.0215, 0.0220, 0, 3.4), (0.200, 0.0430, 0.0212, 0.0205, 0, 3.2), (0.300, 0.0480, 0.0195, 0.0170, 0, 3.0), (0.318, 0.0500, 0.0180, 0.0150, 0, 3.0)], 32)
for s in (-1, 1):
    for k in range(6):
        cut(fore, box((s * 0.0205 - 0.0016, 0.0360, 0.124 + k * 0.021), (s * 0.0205 + 0.0016, 0.0520, 0.134 + k * 0.021)))
cut(fore, box((-0.03, 0.0620, 0.07), (0.03, 0.12, 0.33)))
add(fore, 'stock', 'resin', 0.0008, 2, 40, 45)
for z, r in ((0.108, 0.0232), (0.296, 0.0212)):
    band = loft([(z - 0.006, 0.0530, r, 0.0350 if z < 0.2 else 0.0290, 0, 3.2), (z + 0.006, 0.0530, r, 0.0350 if z < 0.2 else 0.0290, 0, 3.2)], 32)
    add(band, 'stock', 'steel', 0.0010, 2)
    for s in (-1, 1):
        screw('stock', s, 0.0530, z, 0.0032, 'bare', 0.0010, r)

# --- grip and trigger
handle(0.002, 0.0, 'resin')

# --- stock: two steel tubes, a resin cheek piece, a thick pad
add(prof([(-0.266, 0.090), (-0.266, 0.050), (-0.292, 0.050), (-0.300, 0.058), (-0.300, 0.084), (-0.292, 0.090)], -0.0155, 0.0155), 'stock', 'steel', 0.0020, 2)
add(cyl(-0.556, -0.290, 0.0085, 0.0780), 'stock', 'steel', 0.0004, 1)
low = cyl(-0.566, -0.290, 0.0070, 0.0560)
turned(low, -13, 'X', (0, 0.0560, -0.290))
add(low, 'stock', 'steel', 0.0004, 1)
cheek = loft([(-0.348, 0.0830, 0.0150, 0.0150, 0, 3.0), (-0.354, 0.0850, 0.0185, 0.0190, 0, 3.0), (-0.490, 0.0850, 0.0185, 0.0190, 0, 3.0), (-0.498, 0.0830, 0.0150, 0.0150, 0, 3.0)], 32)
add(cheek, 'stock', 'resin', 0.0010, 2, 40, 45)
for z in (-0.380, -0.466):
    for s in (-1, 1):
        screw('stock', s, 0.0800, z, 0.0036, 'bare', 0.0010, 0.0183)
add(prof([(-0.544, 0.0960), (-0.544, -0.0180), (-0.556, -0.0220), (-0.556, 0.0980)], -0.0160, 0.0160), 'stock', 'steel', 0.0016, 2)
pad = prof([(-0.555, 0.0980), (-0.555, -0.0220), (-0.572, -0.0260), (-0.578, 0.0360), (-0.574, 0.1000)], -0.0185, 0.0185)
for k in range(5):
    cut(pad, box((-0.03, -0.008 + k * 0.020, -0.59), (0.03, -0.004 + k * 0.020, -0.5715)))
add(pad, 'stock', 'rubber', 0.0030, 3)

# --- scope: a plain tube in two clamps
rail = box((-0.0100, 0.0985, -0.232), (0.0100, 0.1060, 0.070))
for k in range(18):
    cut(rail, box((-0.02, 0.1030, -0.224 + k * 0.0165), (0.02, 0.11, -0.218 + k * 0.0165)))
add(rail, 'receiver', 'dark', 0.0006, 1)
glass = lathe([(-0.246, 0.0190), (-0.206, 0.0190), (-0.190, 0.0145), (-0.020, 0.0145), (0.012, 0.0215), (0.066, 0.0215)], (0, SCOPE, 0), 'z', 36)
cut(glass, cyl(-0.260, -0.241, 0.0165, SCOPE, 0, 32), cyl(0.056, 0.080, 0.0192, SCOPE, 0, 32))
add(glass, 'scope', 'dark', 0.0008, 2)
add(cyl(-0.2425, -0.2405, 0.0166, SCOPE), 'scope', 'smoke', 0, 1)
add(cyl(0.0545, 0.0565, 0.0193, SCOPE), 'scope', 'smoke', 0, 1)
for k in range(10):
    a = k * math.tau / 10
    add(box((-0.0012, 0.0186, -0.236), (0.0012, 0.0198, -0.212)), 'scope', 'rubber', 0.0003, 1)
    pieces[-1][0].data.transform(Matrix.Translation((0, SCOPE, 0)) @ Matrix.Rotation(a, 4, 'Z'))
for z in (-0.168, -0.048):
    ring = tube(z - 0.009, z + 0.009, 0.0178, 0.0143, SCOPE, 0, 32)
    join(ring, box((-0.0110, 0.1030, z - 0.009), (0.0110, SCOPE - 0.0155, z + 0.009)))
    add(ring, 'scope', 'steel', 0.0008, 2)
    for s in (-1, 1):
        lug = box((min(s * 0.0165, s * 0.0230), SCOPE - 0.0040, z - 0.0065), (max(s * 0.0165, s * 0.0230), SCOPE + 0.0040, z + 0.0065))
        add(lug, 'scope', 'steel', 0.0008, 1)
        screw('scope', s, SCOPE, z, 0.0026, 'bare', 0.0008, 0.0230)
for at, axis in (((0, SCOPE + 0.0195, -0.106), 'y'), ((-0.0195, SCOPE, -0.106), 'x')):
    add(lathe([(-0.0070, 0.0100), (0.0040, 0.0100), (0.0050, 0.0088), (0.0080, 0.0088)], at, axis, 24), 'scope', 'steel', 0.0006, 1) if axis == 'y' else add(lathe([(-0.0080, 0.0088), (-0.0050, 0.0088), (-0.0040, 0.0100), (0.0070, 0.0100)], at, axis, 24), 'scope', 'steel', 0.0006, 1)

kit.LOOSE |= {'block', 'bolt'}
kit.TWICE |= {'block'}
REST = {'block': (BLOCK_AT, BLOCK_AT)}
SOCKETS = [socket('grip', (-0.036, -0.012, -0.262)), socket('carry', (0.03, 0.04, -0.205), (9.5, 6, 0)), socket('support', (0, 0.043, 0.122)), socket('muzzle', (0, BORE, 0.606)),
           socket('sight', (0, SCOPE, -0.240)), socket('eye', (0, SCOPE, -0.345)), socket('magazine', (0, BORE, 0)), socket('step', (STEP, 0, 0))]
HOLD = Hands((0, 0.043, 0.122), (0, 0.0195, 0.122))
FIRE = Hands((-0.036, -0.012, -0.262), fire=(-0.036, -0.012, -0.262))

# The right hand on the bolt's knob, and the bolt drawn
DRAWN = (0, 0, -0.0800)
HOOK = ((0.75, -0.65, 0), (0.15, -0.10, 1), 0.050, 0.016)
KNOBBED = FIRE.pinch(KNOB, *HOOK)
drawn = FIRE.pinch((KNOB[0], KNOB[1], KNOB[2] + DRAWN[2]), *HOOK)
off = FIRE.pinch((KNOB[0] - 0.020, KNOB[1] + 0.012, KNOB[2] - 0.040), *HOOK)
tipped = ((-0.070, 0.045, -0.030), (-6, 6, -26))


def on_block(x, y=0.0, z=0.0, palm=(-1, 0.12, 0), along=(0, 0.25, 1)):
    # The palm against the back of the block's outer end, the fingers along it and round its front
    return HOLD.at((0.0350 + FULL[0] + x, BORE + y - 0.012, z - 0.040), palm, along)


def spare(t, hand, x, y=0.0, z=0.0, turn=(0, 0, 0), visible=1):
    return key(t, *HOLD.holding(hand, (FULL[0] + x, BORE + y, BLOCK_AT[2] + z), turn), visible, 'left')


pouch = on_block(0.110, -0.360, -0.330, (-1, 0.6, 0), (0, -0.3, 1))
carry = on_block(0.120, -0.060, -0.060)
ready = on_block(0.062)
seated = on_block(0.0)
off_block = on_block(0.050, -0.020, 0.020)


def swap(name, long):
    shown = ((0.020, 0.040, -0.040), (-7, 14, 24))
    return clip(name, long,
                root=[key(0), key(0.30, *tipped), key(0.56, (tipped[0][0], tipped[0][1], -0.048), (-8, 6, -26)), key(1.05, *shown), key(1.42, *shown), key(1.52, (-0.012, 0.040, -0.040), (-6, 7, 10)), key(1.66, (0.010, 0.042, -0.040), (-7, 12, 18)),
                      key(1.95, (-0.040, 0.040, -0.035), (-6, 4, -14)), key(2.12, (-0.040, 0.034, -0.012), (-3, 4, -14)), key(2.45), key(long)],
                hand_right=[key(0), key(0.30, *KNOBBED), key(0.36, *KNOBBED), key(0.54, *drawn), key(1.98, *drawn), key(2.10, *KNOBBED), key(2.18, *KNOBBED), key(2.28, *off), key(2.50), key(long)],
                bolt=[key(0), key(0.36), key(0.54, DRAWN), key(1.98, DRAWN), key(2.10), key(long)],
                hand_left=[key(0), key(0.20), key(0.62, *pouch), key(0.72, *pouch), key(1.05, *carry), key(1.28, *ready), key(1.36, *ready), key(1.50, *seated), key(1.62, *seated), key(1.78, *off_block), key(2.15), key(long)],
                block=[key(0), key(1.36), key(1.42, (-0.030, 0, 0)), key(1.50, (-0.085, 0.004, 0), (0, 0, 8), ease='linear'), key(1.56, (-0.140, 0.002, 0.002), (0, 4, 26), 0), key(long, visible=0)],
                block_new=[spare(0, pouch, 0.110, -0.360, -0.330, (0, 0, 0), 0), spare(0.70, pouch, 0.110, -0.360, -0.330), spare(1.05, carry, 0.120, -0.060, -0.060), spare(1.28, ready, 0.062), spare(1.36, ready, 0.062),
                           spare(1.50, seated, 0.0), key(1.501, FULL), key(long, FULL)])


CLIPS = [
    clip('cycle', 1.40,
         root=[key(0), key(0.10), key(0.36, *tipped), key(0.60, (tipped[0][0], tipped[0][1], -0.052), (-9, 6, -26)), key(0.66, (tipped[0][0], tipped[0][1], -0.052), (-9, 6, -26)), key(0.80, (tipped[0][0], tipped[0][1] - 0.006, -0.014), (-4, 6, -24)),
               key(0.92, *tipped), key(1.24), key(1.40)],
         hand_right=[key(0), key(0.12), key(0.40, *KNOBBED), key(0.45, *KNOBBED), key(0.60, *drawn), key(0.66, *drawn), key(0.80, *KNOBBED), key(0.88, *KNOBBED), key(0.97, *off), key(1.18), key(1.40)],
         bolt=[key(0), key(0.45), key(0.60, DRAWN), key(0.66, DRAWN), key(0.80), key(1.40)]),
    swap('reload', 2.80),
    swap('reload_empty', 2.80),
    clip('fire', 0.14, trigger=[key(0), key(0.02, (0, 0, -0.005)), key(0.09, (0, 0, -0.004)), key(0.14)]),
    clip('equip', 0.84, root=[key(0, (0.04, -0.485, -0.11), (-23, 6, 30)), key(0.0525, (0.0323, -0.3919, -0.0889), (-19.0288, 4.964, 24.8202)), key(0.105, (0.025, -0.3028, -0.0687), (-15.0425, 3.9241, 19.6206)), key(0.1575, (0.0187, -0.2262, -0.0513), (-11.4353, 2.9831, 14.9156)), key(0.21, (0.0135, -0.1642, -0.0372), (-8.3827, 2.1868, 10.9339)), key(0.2625, (0.0096, -0.1163, -0.0264), (-5.9252, 1.5457, 7.7285)), key(0.315, (0.0066, -0.0805, -0.0183), (-4.0268, 1.0505, 5.2523)), key(0.3675, (0.0045, -0.0545, -0.0124), (-2.6138, 0.6819, 3.4093)), key(0.42, (0.003, -0.0361, -0.0082), (-1.5993, 0.4172, 2.0861)), key(0.4725, (0.0019, -0.0233, -0.0053), (-0.8979, 0.2342, 1.1712)), key(0.525, (0.0012, -0.0147, -0.0033), (-0.4332, 0.113, 0.565)), key(0.5775, (0.0007, -0.009, -0.002), (-0.1409, 0.0368, 0.1838)), key(0.63, (0.0004, -0.0051, -0.0012), (0.0291, -0.0076, -0.0379)), key(0.6825, (0.0002, -0.0022, -0.0005), (0.0887, -0.0231, -0.1157)), key(0.735, (0.0001, -0.0006, -0.0001), (0.0653, -0.017, -0.0852)), key(0.7875, (0, -0.0001, 0), (0.0204, -0.0053, -0.0265)), key(0.84, (0, 0, 0), (0, 0, 0))],
         hand_left=[key(0, (0.05, -0.19, -0.17), (0, 0, 0)), key(0.1848, (0.031, -0.1178, -0.1054), (0, 0, 0)), key(0.3528, (0.01, -0.038, -0.034), (0, 0, 0)), key(0.504, (0, 0, 0), (0, 0, 0)), key(0.84, (0, 0, 0), (0, 0, 0))]),
    clip('unequip', 0.46, root=[key(0, (0, 0, 0), (0, 0, 0)), key(0.046, (0.0005, -0.0081, -0.0017), (-0.7114, 0.1186, 0.9485)), key(0.092, (0.0019, -0.031, -0.0064), (-2.1199, 0.3533, 2.8265)), key(0.138, (0.0041, -0.0666, -0.0137), (-3.9858, 0.6643, 5.3143)), key(0.184, (0.007, -0.1125, -0.0232), (-6.2048, 1.0341, 8.273)), key(0.23, (0.0103, -0.1667, -0.0344), (-8.7088, 1.4515, 11.6117)), key(0.276, (0.014, -0.227, -0.0468), (-11.4466, 1.9078, 15.2622)), key(0.322, (0.018, -0.2911, -0.06), (-14.3772, 2.3962, 19.1696)), key(0.368, (0.0221, -0.357, -0.0736), (-17.4658, 2.911, 23.2877)), key(0.414, (0.0261, -0.4223, -0.0871), (-20.6823, 3.4471, 27.5764)), key(0.46, (0.03, -0.485, -0.1), (-24, 4, 32))]),
]
VIEWS = [((1.55, 0.42, 0.10), (0.0, 0.03, 0.0), 50), ((-1.55, 0.42, 0.0), (0.0, 0.03, 0.0), 50), ((0.40, 0.50, -0.85), (0.0, 0.045, 0.0), 38), ((-0.55, 0.35, -0.55), (0.0, 0.06, -0.06), 52)]
main('plumb_rifle', SOCKETS, CLIPS, VIEWS, REST)
