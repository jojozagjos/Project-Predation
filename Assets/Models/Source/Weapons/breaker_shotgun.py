# The Breaker: a short pump gun with five shells racked along its left side
import os, sys, math
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import kit
from kit import *

BORE = 0.082      # the barrel's middle
TUBE = 0.046      # the magazine's
SIGHT = 0.126     # the line of sight
HALF = 0.0175     # half the receiver's width

# --- receiver: a milled block with a stepped top, sheet covers screwed on
body = eased(prof([(-0.268, 0.052), (-0.260, 0.032), (0.020, 0.028), (0.034, 0.036), (0.034, 0.100), (-0.178, 0.100), (-0.252, 0.087), (-0.268, 0.076)], -HALF, HALF), 0.0042, 2)
for s in (-1, 1):
    # Milled hollows, fore and aft
    for hollow in ([(-0.018, 0.040), (0.022, 0.044), (0.022, 0.066), (-0.018, 0.066)], [(-0.250, 0.052), (-0.246, 0.046), (-0.200, 0.046), (-0.200, 0.0560), (-0.250, 0.0600)] if s > 0 else None):
        if hollow:
            cut(body, prof(hollow, s * (HALF - 0.0022) if s > 0 else -HALF - 0.01, HALF + 0.01 if s > 0 else -HALF + 0.0022))
cut(body, box((-0.030, 0.066, -0.128), (-0.008, 0.094, -0.050)),            # ejection port
    box((-0.0095, 0.010, -0.158), (0.0095, 0.047, -0.070)))                 # loading port
add(body, 'receiver', 'steel', 0.0008, 1, 40)
port = prof([(-0.136, 0.060), (-0.042, 0.060), (-0.042, 0.066), (-0.128, 0.066), (-0.128, 0.094), (-0.136, 0.100)], -HALF - 0.0016, -HALF + 0.002)
add(port, 'receiver', 'dark', 0.0006, 1)
for z, y in ((-0.242, 0.072), (-0.236, 0.042), (0.024, 0.082), (-0.160, 0.040)):
    screw('receiver', -1, y, z, 0.0036, 'dark', 0.0012, HALF)
words('CIRRA', 'receiver', -1, 0.0585, -0.196, 0.0095, 'print', HALF)
words('BREAKER  S-5', 'receiver', -1, 0.0465, -0.196, 0.0042, 'print', HALF)
words('12 GA', 'receiver', -1, 0.0560, 0.002, 0.0044, 'print', HALF - 0.0022)
# The floor plate round the loading port
gate = prof([(-0.172, 0.0225), (-0.166, 0.0195), (-0.060, 0.0195), (-0.052, 0.0225), (-0.052, 0.0290), (-0.172, 0.0300)], -0.0135, 0.0135)
cut(gate, box((-0.0095, 0.010, -0.158), (0.0095, 0.047, -0.070)))
add(gate, 'receiver', 'bare', 0.0010, 2)

# --- bolt, seen through the port
bolt = lathe([(-0.132, 0.0118), (-0.052, 0.0118), (-0.048, 0.0100)], (-0.0045, 0.0805, 0), 'z', 28)
cut(bolt, box((-0.020, 0.070, -0.112), (-0.0135, 0.0775, -0.094)))
add(bolt, 'bolt', 'bare', 0.0006, 1)
add(box((-0.0172, 0.083, -0.110), (-0.0145, 0.0865, -0.052)), 'bolt', 'dark', 0.0005, 1)

# --- the lift that carries a shell up, in the port underneath
add(prof([(-0.156, 0.033), (-0.074, 0.030), (-0.072, 0.032), (-0.154, 0.0365)], -0.0085, 0.0085), 'lift', 'bare', 0.0006, 1)

# --- barrel, magazine tube, the clamp that ties them
add(lathe([(0.030, 0.0150), (0.060, 0.0150), (0.066, 0.0118), (0.438, 0.0112)], (0, BORE, 0), 'z', 32), 'barrel', 'steel', 0.0008, 1)
crown = tube(0.436, 0.486, 0.0150, 0.0094, BORE)
for k in range(6):
    a = k * math.tau / 6 + math.pi / 6
    cut(crown, box((math.cos(a) * 0.0150 - 0.0026, BORE + math.sin(a) * 0.0150 - 0.0026, 0.470), (math.cos(a) * 0.0150 + 0.0026, BORE + math.sin(a) * 0.0150 + 0.0026, 0.492)))
add(crown, 'barrel', 'dark', 0.0006, 1)
add(lathe([(0.440, 0.0092), (0.4405, 0.0)], (0, BORE, 0), 'z', 24), 'barrel', 'dark', 0, 1)
add(cyl(0.028, 0.392, 0.0128, TUBE), 'barrel', 'steel', 0.0006, 1)
cap = lathe([(0.390, 0.0128), (0.392, 0.0150), (0.416, 0.0150), (0.421, 0.0120)], (0, TUBE, 0), 'z', 32)
for k in range(12):
    a = k * math.tau / 12
    cut(cap, lathe([(0.386, 0.0016), (0.4135, 0.0016)], (math.cos(a) * 0.0156, TUBE + math.sin(a) * 0.0156, 0), 'z', 8))
add(cap, 'barrel', 'dark', 0.0005, 1)
clamp = prof([(0.352, TUBE - 0.0175), (0.376, TUBE - 0.0175), (0.376, BORE + 0.0160), (0.352, BORE + 0.0160)], -0.0155, 0.0155)
cut(clamp, cyl(0.340, 0.390, 0.0127, TUBE), cyl(0.340, 0.390, 0.0111, BORE), box((-0.020, 0.0612, 0.340), (-0.004, 0.0648, 0.390)), box((0.004, 0.0612, 0.340), (0.020, 0.0648, 0.390)))
add(clamp, 'barrel', 'dark', 0.0018, 2)
for s in (-1, 1):
    screw('barrel', s, 0.063, 0.364, 0.0042, 'bare', 0.0016, 0.0155)

# --- a stamped heat guard over the barrel
guard = tube(0.074, 0.338, 0.0186, 0.0172, BORE, 0.0, 40)
cut(guard, box((-0.03, BORE - 0.03, 0.05), (0.03, BORE - 0.0030, 0.36)))
for k in range(8):
    z = 0.100 + k * 0.030
    for a in (28, 90, 152):
        c, s = math.cos(math.radians(a)), math.sin(math.radians(a))
        slot = join(lathe([(0.012, 0.0030), (0.022, 0.0030)], (0, 0, 0.0065), 'x', 12), lathe([(0.012, 0.0030), (0.022, 0.0030)], (0, 0, -0.0065), 'x', 12), box((0.012, -0.0030, -0.0065), (0.022, 0.0030, 0.0065)))
        slot.data.transform(Matrix.Translation((0, BORE, z)) @ Matrix.Rotation(math.radians(a), 4, 'Z'))
        cut(guard, slot)
add(guard, 'barrel', 'enamel', 0.0004, 1)
for z in (0.082, 0.330):
    band = tube(z - 0.006, z + 0.006, 0.0198, 0.0180, BORE, 0.0, 40)
    cut(band, box((-0.03, BORE - 0.03, z - 0.02), (0.03, BORE - 0.0040, z + 0.02)))
    add(band, 'barrel', 'dark', 0.0005, 1)

# --- sights: a ring at the back, a post between ears at the front
base = prof([(-0.172, 0.0985), (-0.100, 0.0985), (-0.100, 0.1050), (-0.108, 0.1085), (-0.164, 0.1085), (-0.172, 0.1050)], -0.0100, 0.0100)
add(base, 'receiver', 'dark', 0.0010, 2)
ring = lathe([(-0.0032, 0.0108), (0.0032, 0.0108)], (0, SIGHT, -0.150), 'z', 32)
join(ring, prof([(-0.158, 0.106), (-0.142, 0.106), (-0.1468, 0.120), (-0.1532, 0.120)], -0.0058, 0.0058))
cut(ring, lathe([(-0.01, 0.0072), (0.01, 0.0072)], (0, SIGHT, -0.150), 'z', 32))
add(ring, 'receiver', 'dark', 0.0008, 2)
foot = prof([(0.396, BORE + 0.0085), (0.430, BORE + 0.0085), (0.426, BORE + 0.0175), (0.404, BORE + 0.0175)], -0.0072, 0.0072)
add(foot, 'barrel', 'dark', 0.0008, 2)
add(prof([(0.408, 0.098), (0.422, 0.098), (0.4185, SIGHT), (0.4135, SIGHT)], -0.0012, 0.0012), 'barrel', 'dark', 0.0002, 1)
for s in (-1, 1):
    add(prof([(0.405, 0.098), (0.425, 0.098), (0.421, SIGHT + 0.0035), (0.411, SIGHT + 0.0035)], s * 0.0056, s * 0.0074), 'barrel', 'dark', 0.0004, 1)
add(box((-0.0011, SIGHT - 0.0042, 0.4128), (0.0011, SIGHT - 0.0008, 0.4137)), 'barrel', 'dot', 0, 1)

# --- pump: ribbed rubber over a steel sleeve, a lip at the front
rings = [(0.082, TUBE - 0.001, 0.0205, 0.0195, 0, 3.0), (0.086, TUBE - 0.001, 0.0232, 0.0218, 0, 3.0)]
for k in range(8):
    z = 0.094 + k * 0.0165
    rings += [(z, TUBE - 0.0015, 0.0240, 0.0225, 0, 3.0), (z + 0.0095, TUBE - 0.0015, 0.0240, 0.0225, 0, 3.0),
              (z + 0.0110, TUBE - 0.0015, 0.0216, 0.0202, 0, 3.0), (z + 0.0150, TUBE - 0.0015, 0.0216, 0.0202, 0, 3.0)]
rings += [(0.228, TUBE - 0.0030, 0.0250, 0.0245, 0, 3.0), (0.236, TUBE - 0.0040, 0.0258, 0.0262, 0, 3.0), (0.242, TUBE - 0.0040, 0.0235, 0.0240, 0, 3.0)]
grip = loft(rings, 24)
cut(grip, cyl(0.05, 0.30, 0.0140, TUBE), box((-0.03, TUBE + 0.0165, 0.05), (0.03, 0.09, 0.30)))
add(grip, 'pump', 'rubber', 0, 1, 40, 38)
sleeve = tube(0.074, 0.250, 0.0166, 0.0134, TUBE)
cut(sleeve, box((-0.03, TUBE + 0.0150, 0.05), (0.03, 0.09, 0.30)))
add(sleeve, 'pump', 'bare', 0.0005, 1)
for s in (-1, 1):
    add(box((s * 0.0140 - 0.0012, TUBE + 0.002, -0.060), (s * 0.0140 + 0.0012, TUBE + 0.010, 0.080)), 'pump', 'bare', 0.0005, 1)

# --- grip frame, trigger and its guard
handle()

# --- stock: a bent steel strut and a rubber shoulder pad
add(prof([(-0.262, 0.086), (-0.262, 0.056), (-0.300, 0.056), (-0.316, 0.064), (-0.316, 0.080), (-0.290, 0.086)], -0.0150, 0.0150), 'stock', 'steel', 0.0020, 2)
strut = prof([(-0.300, 0.0800), (-0.300, 0.0640), (-0.430, 0.0600), (-0.505, -0.0330), (-0.540, -0.0330), (-0.540, 0.0780), (-0.470, 0.0800)], -0.0085, 0.0085)
cut(strut, prof([(-0.4460, 0.0600), (-0.4520, 0.0480), (-0.5080, -0.0170), (-0.5260, -0.0170), (-0.5260, 0.0600)], -0.03, 0.03))
add(strut, 'stock', 'steel', 0.0022, 2)
cheek = loft([(-0.350, 0.0740, 0.0140, 0.0130, 0, 2.8), (-0.356, 0.0740, 0.0165, 0.0155, 0, 2.8), (-0.488, 0.0735, 0.0165, 0.0155, 0, 2.8), (-0.494, 0.0735, 0.0140, 0.0130, 0, 2.8)], 28)
add(cheek, 'stock', 'rubber', 0.0010, 2, 40, 50)
pad = prof([(-0.538, 0.0860), (-0.538, -0.0420), (-0.556, -0.0480), (-0.562, 0.0200), (-0.558, 0.0880)], -0.0175, 0.0175)
for k in range(6):
    cut(pad, box((-0.03, -0.030 + k * 0.019, -0.575), (0.03, -0.0265 + k * 0.019, -0.5545)))
add(pad, 'stock', 'rubber', 0.0030, 3)
for s in (-1, 1):
    screw('stock', s, 0.071, -0.282, 0.0052, 'bare', 0.0014, 0.0150)

# --- the shell rack: a folded plate off the left side, a spring clip for each shell
RACK = [(-0.164 + k * 0.0275) for k in range(5)]
SHELL_X, SHELL_Y = 0.0325, 0.0640
plate = prof([(-0.184, 0.036), (-0.028, 0.036), (-0.028, 0.092), (-0.184, 0.092)], HALF, HALF + 0.0030)
add(plate, 'receiver', 'enamel', 0.0010, 2)
for z in (-0.178, -0.034):
    for y in (0.0415, 0.0865):
        screw('receiver', 1, y, z, 0.0030, 'dark', 0.0010, HALF + 0.0030)
for z in RACK:
    hold = lathe([(-0.0070, 0.0122), (0.0070, 0.0122)], (SHELL_X, SHELL_Y - 0.004, z), 'y', 28)
    join(hold, box((HALF + 0.001, SHELL_Y - 0.011, z - 0.0070), (SHELL_X, SHELL_Y + 0.003, z + 0.0070)))
    cut(hold, lathe([(-0.02, 0.0106), (0.02, 0.0106)], (SHELL_X, SHELL_Y - 0.004, z), 'y', 28), box((SHELL_X + 0.0060, SHELL_Y - 0.03, z - 0.02), (SHELL_X + 0.03, SHELL_Y + 0.03, z + 0.02)))
    add(hold, 'receiver', 'dark', 0.0004, 1)


def shell(part, at, axis):
    # Its brass at the bottom when it stands in the rack
    add(lathe([(-0.0190, 0.0101), (0.0290, 0.0101), (0.0330, 0.0084), (0.0318, 0.0040), (0.0312, 0.0)], at, axis, 24), part, 'hull', 0.0004, 1)
    add(lathe([(-0.0330, 0.0), (-0.0330, 0.0112), (-0.0312, 0.0112), (-0.0308, 0.0104), (-0.0180, 0.0104)], at, axis, 24), part, 'brass', 0.0003, 1)


for k, z in enumerate(RACK):
    shell('rack_%d' % (k + 1), (SHELL_X, SHELL_Y, z), 'y')
# The one in the hand, made lying along the gun
HELD = (0.0, 0.0, 0.3)
shell('shell', HELD, 'z')
kit.LOOSE |= {'shell', 'pump'}

SOCKETS = [socket('grip', (-0.036, -0.014, -0.262)), socket('carry', (0.03, 0.04, -0.205), (9.5, 6, 0)), socket('support', (0, TUBE, 0.108)), socket('muzzle', (0, BORE, 0.486)),
           socket('sight', (0, SIGHT, -0.150)), socket('eye', (0, SIGHT, -0.360)), socket('magazine', (0, 0.02, -0.114))]
BACK = (0, 0, -0.085)
HOLD = Hands((0, TUBE, 0.108), (0, TUBE - 0.0235, 0.108))
RACKED = (SHELL_X, SHELL_Y, RACK[-1])
UP = (-90, 0, 0)          # a shell standing in the rack

# Off the rack, down and round to the port underneath, pushed home with the thumb
grab = HOLD.pinch((SHELL_X, SHELL_Y - 0.010, RACK[-1]), (-1, 0.2, 0), (0, 0.6, 0.8))
pull = HOLD.pinch((SHELL_X + 0.030, SHELL_Y - 0.030, RACK[-1] - 0.01), (-1, 0.2, 0), (0, 0.7, 0.7))
under = HOLD.pinch((0.004, -0.004, -0.122), (-0.2, 1, 0), (-0.25, 0, 0.95))
inside = HOLD.pinch((0, 0.034, -0.106), (-0.1, 1, 0), (-0.25, 0, 0.95), 0.066)
home = HOLD.pinch((0, 0.034, -0.086), (-0.1, 1, 0), (-0.25, 0, 0.95), 0.066)
clear = HOLD.pinch((0.012, -0.020, -0.100), (-0.3, 1, 0), (-0.25, 0, 0.95))
pouch = HOLD.pinch((0.16, -0.30, -0.24), (-0.4, 0.6, 0), (0, -0.5, 0.8))


def in_hand(t, hand, spot, turn=(0, 0, 0), visible=1):
    return key(t, *HOLD.holding(hand, spot, turn), visible, 'left')


def later(t):
    # The hand's turns over to the rack and back given their time
    was, now = (0, 0.20, 0.25, 0.33, 0.46, 0.53, 0.60, 0.70), (0, 0.27, 0.31, 0.40, 0.54, 0.61, 0.68, 0.80)
    for a, b, c, d in zip(was, was[1:], now, now[1:]):
        if t <= b:
            return c + (d - c) * (t - a) / (b - a)
    return now[-1]


def slowed(keys):
    return [{**k, 'time': later(k['time'])} for k in keys]


rolled = [key(0, (0.02, 0.045, -0.05), (-6, 10, 62)), key(0.14, (0.02, 0.045, -0.05), (-6, 10, 60)), key(0.30, (0.02, 0.040, -0.05), (-4, 10, 66)), key(0.52, (0.02, 0.043, -0.05), (-6, 10, 62)),
          key(0.60, (0.02, 0.052, -0.045), (-8, 10, 60)), key(0.70, (0.02, 0.045, -0.05), (-6, 10, 62))]
lift = [key(0), key(0.50), key(0.58, (0, 0.008, 0), (0, 0, 0)), key(0.70)]


def feed(name, first, first_at, first_turn):
    return clip(name, 0.80, root=slowed(rolled), lift=slowed(lift),
                hand_left=slowed([key(0, *clear), key(0.25, *first), key(0.27, *first), key(0.34, *(pull if name == 'reload' else first)), key(0.46, *under), key(0.53, *inside), key(0.60, *home), key(0.70, *clear)]),
                shell=slowed([in_hand(0, first, first_at, first_turn, 0), in_hand(0.20, first, first_at, first_turn), in_hand(0.25, first, first_at, first_turn),
                       in_hand(0.33, pull, (SHELL_X + 0.030, SHELL_Y - 0.020, RACK[-1] - 0.01), (-70, 0, 0)) if name == 'reload' else in_hand(0.33, first, first_at, first_turn),
                       in_hand(0.46, under, (0.004, -0.004, -0.122)), in_hand(0.53, inside, (0, 0.034, -0.110)), in_hand(0.58, home, (0, TUBE, -0.050)), in_hand(0.581, home, (0, TUBE, -0.050), (0, 0, 0), 0)]))


# Run dry: the action open, one shell straight over the top into the port, the pump slammed shut
PORT = (-0.018, 0.0800, -0.092)
lob = HOLD.pinch((0.004, 0.150, -0.080), (0.1, -1, 0), (-0.8, 0, 0.5))
drop = HOLD.pinch((PORT[0] - 0.006, PORT[1] + 0.012, PORT[2]), (0.75, -0.65, 0), (-0.55, -0.55, 0.5))
press = HOLD.pinch(PORT, (0.75, -0.65, 0), (-0.55, -0.55, 0.5))
back = (BACK, (0, 0, 0))
none = ((0, 0, 0), (0, 0, 0))
CLIPS = [
    clip('cycle', 0.88, pump=[key(0), key(0.08), key(0.24, BACK), key(0.32, BACK), key(0.46), key(0.88)], bolt=[key(0), key(0.08), key(0.24, BACK), key(0.32, BACK), key(0.46), key(0.88)],
         hand_left=[key(0), key(0.08), key(0.24, BACK), key(0.32, BACK), key(0.46), key(0.88)],
         root=[key(0), key(0.08), key(0.24, (0.004, 0.010, -0.018), (-5, 1, 5)), key(0.32, (0.004, 0.010, -0.018), (-5, 1, 5)), key(0.46, (0, -0.004, 0.010), (1.5, 0, -2)), key(0.62), key(0.88)]),
    feed('reload', grab, RACKED, UP),
    feed('reload_pouch', pouch, (0.16, -0.30, -0.24), (0, 0, 0)),
    clip('reload_empty', 1.84,
         root=[key(0), key(0.40, (0.01, 0.03, -0.04), (-4, 8, 34)), key(0.58, (0.01, 0.03, -0.04), (-4, 8, 34)), key(0.90, (-0.03, 0.035, -0.04), (-10, -14, -38)), key(1.18, (-0.03, 0.030, -0.04), (-10, -14, -36)),
               key(1.52, (0, 0.012, -0.02), (-5, 0, -4)), key(1.64, (0, -0.006, 0.014), (2, 0, 2)), key(1.84)],
         pump=[key(0, BACK), key(1.52, BACK), key(1.62), key(1.84)], bolt=[key(0, BACK), key(1.52, BACK), key(1.62), key(1.84)],
         hand_left=[key(0, *back), key(0.44, *grab), key(0.50, *grab), key(0.60, *pull), key(0.82, *lob), key(0.98, *drop), key(1.08, *press), key(1.12, *press), key(1.48, *back), key(1.52, *back), key(1.62), key(1.84)],
         shell=[in_hand(0, grab, RACKED, UP, 0), in_hand(0.44, grab, RACKED, UP), in_hand(0.50, grab, RACKED, UP), in_hand(0.60, pull, (SHELL_X + 0.030, SHELL_Y - 0.020, RACK[-1] - 0.01), (-70, 0, 0)),
                in_hand(0.82, lob, (0.004, 0.150, -0.080)), in_hand(0.98, drop, (PORT[0] - 0.006, PORT[1] + 0.012, PORT[2])), in_hand(1.08, press, PORT), key(1.081, (PORT[0], PORT[1] - TUBE, PORT[2] - 0.120)),
                key(1.52, (PORT[0], PORT[1] - TUBE, PORT[2] - 0.120)), key(1.62, (0, PORT[1] - TUBE, -0.040 - 0.120)), key(1.621, visible=1), key(1.84)]),
    clip('fire', 0.14, trigger=[key(0), key(0.02, (0, 0, -0.005)), key(0.09, (0, 0, -0.004)), key(0.14)]),
    clip('empty', 0.10, pump=[key(0, BACK), key(0.10, BACK)], bolt=[key(0, BACK), key(0.10, BACK)], hand_left=[key(0, BACK), key(0.10, BACK)]),
    clip('equip', 0.72, root=[key(0, (0.03, -0.44, -0.09), (-26, 4, 24)), key(0.045, (0.0242, -0.3547, -0.0726), (-21.473, 3.3035, 19.8212)), key(0.09, (0.0186, -0.2724, -0.0557), (-16.8806, 2.597, 15.5821)), key(0.135, (0.0137, -0.2011, -0.0411), (-12.7029, 1.9543, 11.7258)), key(0.18, (0.0098, -0.1436, -0.0294), (-9.1626, 1.4096, 8.4578)), key(0.225, (0.0068, -0.0993, -0.0203), (-6.3197, 0.9723, 5.8336)), key(0.27, (0.0045, -0.0666, -0.0136), (-4.1386, 0.6367, 3.8203)), key(0.315, (0.003, -0.0433, -0.0089), (-2.5349, 0.39, 2.3399)), key(0.36, (0.0018, -0.0271, -0.0055), (-1.4056, 0.2162, 1.2975)), key(0.405, (0.0011, -0.0162, -0.0033), (-0.6475, 0.0996, 0.5977)), key(0.45, (0.0006, -0.0092, -0.0019), (-0.1677, 0.0258, 0.1548)), key(0.495, (0.0003, -0.0047, -0.001), (0.1122, -0.0173, -0.1036)), key(0.54, (0.0001, -0.002, -0.0004), (0.2468, -0.038, -0.2278)), key(0.585, (0, -0.0004, -0.0001), (0.2296, -0.0353, -0.2119)), key(0.63, (0, 0.0001, 0), (0.1291, -0.0199, -0.1191)), key(0.675, (0, 0.0001, 0), (0.0352, -0.0054, -0.0325)), key(0.72, (0, 0, 0), (0, 0, 0))],
         hand_left=[key(0, (0.05, -0.17, -0.15), (0, 0, 0)), key(0.1584, (0.031, -0.1054, -0.093), (0, 0, 0)), key(0.3024, (0.01, -0.034, -0.03), (0, 0, 0)), key(0.432, (0, 0, 0), (0, 0, 0)), key(0.72, (0, 0, 0), (0, 0, 0))]),
    clip('unequip', 0.42, root=[key(0, (0, 0, 0), (0, 0, 0)), key(0.042, (0.0005, -0.0072, -0.0017), (-0.7706, 0.0593, 0.7706)), key(0.084, (0.0019, -0.0275, -0.0064), (-2.2966, 0.1767, 2.2966)), key(0.126, (0.0041, -0.059, -0.0137), (-4.3179, 0.3321, 4.3179)), key(0.168, (0.007, -0.0998, -0.0232), (-6.7218, 0.5171, 6.7218)), key(0.21, (0.0103, -0.1478, -0.0344), (-9.4345, 0.7257, 9.4345)), key(0.252, (0.014, -0.2012, -0.0468), (-12.4005, 0.9539, 12.4005)), key(0.294, (0.018, -0.2581, -0.06), (-15.5753, 1.1981, 15.5753)), key(0.336, (0.0221, -0.3165, -0.0736), (-18.9213, 1.4555, 18.9213)), key(0.378, (0.0261, -0.3744, -0.0871), (-22.4059, 1.7235, 22.4059)), key(0.42, (0.03, -0.43, -0.1), (-26, 2, 26))]),
]

REST = {'rack_%d' % (k + 1): ((SHELL_X, SHELL_Y, z),) * 2 for k, z in enumerate(RACK)}
REST['shell'] = (HELD, (0, TUBE, 0.120))
VIEWS = [((1.55, 0.42, 0.10), (0.0, 0.03, -0.03), 52), ((-1.55, 0.42, 0.0), (0.0, 0.03, -0.03), 52), ((0.36, 0.50, -0.85), (0.0, 0.045, 0.0), 38), ((0.75, -0.55, -0.30), (0.0, 0.03, -0.12), 52)]
main('breaker_shotgun', SOCKETS, CLIPS, VIEWS, REST)
