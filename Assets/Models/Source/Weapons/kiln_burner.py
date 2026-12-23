# The Kiln: a road burner made to be carried, its fuel canister twisted into a collar underneath
import os, sys, math
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import kit
from kit import *

BORE = 0.060
SIGHT = 0.122
DY, DZ = -0.016, 0.097      # its grip, from the shotgun's


def pipe(points, r, seg=6):
    # A bent pipe through these points
    cu = bpy.data.curves.new('p', 'CURVE')
    cu.dimensions = '3D'
    cu.bevel_depth = r
    cu.bevel_resolution = seg
    cu.resolution_u = 6
    cu.use_fill_caps = True
    sp = cu.splines.new('BEZIER')
    sp.bezier_points.add(len(points) - 1)
    for bp, p in zip(sp.bezier_points, points):
        bp.co = p
        bp.handle_left_type = bp.handle_right_type = 'AUTO'
    ob = bpy.data.objects.new('p', cu)
    scene.collection.objects.link(ob)
    deps = bpy.context.evaluated_depsgraph_get()
    me = bpy.data.meshes.new_from_object(ob.evaluated_get(deps))
    bpy.data.objects.remove(ob)
    return link(me)


# --- body: a pressure tube with domed ends, strapped to the frame
body = lathe([(-0.200, 0.0120), (-0.196, 0.0185), (-0.184, 0.0238), (-0.172, 0.0250), (0.082, 0.0250), (0.094, 0.0238), (0.106, 0.0185), (0.110, 0.0150)], (0, BORE, 0), 'z', 40)
add(body, 'receiver', 'enamel', 0.0006, 1, 40, 50)
for z in (-0.150, -0.030, 0.076):
    band = tube(z - 0.0065, z + 0.0065, 0.0266, 0.0240, BORE, 0, 40)
    add(band, 'receiver', 'steel', 0.0006, 1)
    add(box((-0.0055, BORE + 0.0245, z - 0.0055), (0.0055, BORE + 0.0310, z + 0.0055)), 'receiver', 'steel', 0.0010, 2)
    add(pin((0, BORE + 0.0282, z), 0.0024, 0.0160), 'receiver', 'dark', 0.0004, 1)
frame = eased(prof([(-0.190, 0.042), (-0.172, 0.014), (-0.030, 0.014), (-0.014, 0.004), (0.084, 0.004), (0.096, 0.020), (0.096, 0.044), (0.060, 0.048), (-0.150, 0.048)], -0.0165, 0.0165), 0.0025, 2)
cut(frame, lathe([(-0.02, 0.0245), (0.0135, 0.0245)], (0, 0, 0.036), 'y', 36))
add(frame, 'receiver', 'steel', 0.0008, 1, 40)
for z, y in ((-0.160, 0.032), (-0.050, 0.026), (0.086, 0.026)):
    for s in (-1, 1):
        screw('receiver', s, y, z, 0.0034, 'dark', 0.0012, 0.0165)
words('CIRRA', 'receiver', 1, 0.0370, -0.118, 0.0080, 'print', 0.0165)
words('KILN  F-2', 'receiver', 1, 0.0235, -0.122, 0.0040, 'print', 0.0165)
words('CIRRA', 'receiver', -1, 0.0370, -0.118, 0.0080, 'print', 0.0165)
handle(DY, DZ)

# --- the collar the canister twists into
collar = lathe([(-0.0060, 0.0330), (0.0180, 0.0330)], (0, 0, 0.036), 'y', 36)
cut(collar, lathe([(-0.02, 0.0262), (0.0140, 0.0262)], (0, 0, 0.036), 'y', 36))
for k in range(12):
    a = k * math.tau / 12
    cut(collar, pin((0.0345 * math.cos(a), 0.0060, 0.036 + 0.0345 * math.sin(a)), 0.0030, 0.05, 'y', 12))
add(collar, 'receiver', 'dark', 0.0006, 1, 40, 45)
add(box((0.0300, 0.0000, 0.0300), (0.0375, 0.0100, 0.0420)), 'catch', 'orange', 0.0014, 2)

# --- the small bottle down the left, its valve and pipe
SIDE = (0.0365, 0.0820)
add(lathe([(-0.160, 0.0050), (-0.157, 0.0110), (-0.150, 0.0148), (-0.143, 0.0155), (0.012, 0.0155), (0.020, 0.0145), (0.028, 0.0095), (0.031, 0.0062), (0.040, 0.0062)], (SIDE[0], SIDE[1], 0), 'z', 32), 'receiver', 'orange', 0.0004, 1, 40, 50)
for z in (-0.120, -0.010):
    add(tube(z - 0.0050, z + 0.0050, 0.0168, 0.0148, SIDE[1], SIDE[0], 32), 'receiver', 'dark', 0.0005, 1)
    arm = box((0.0100, 0.0755, z - 0.0040), (0.0260, 0.0815, z + 0.0040))
    add(arm, 'receiver', 'dark', 0.0010, 1)
add(lathe([(0.036, 0.0088), (0.050, 0.0088)], (SIDE[0], SIDE[1], 0), 'z', 6), 'receiver', 'brass', 0.0008, 1)
wheel = lathe([(-0.0030, 0.0105), (0.0030, 0.0105)], (SIDE[0] + 0.0150, SIDE[1], 0.043), 'x', 24)
for k in range(8):
    a = k * math.tau / 8
    cut(wheel, pin((SIDE[0] + 0.0150, SIDE[1] + 0.0118 * math.cos(a), 0.043 + 0.0118 * math.sin(a)), 0.0026, 0.02, 'x', 10))
add(wheel, 'receiver', 'dark', 0.0006, 1)
add(pin((SIDE[0] + 0.0080, SIDE[1], 0.043), 0.0026, 0.0140), 'receiver', 'bare', 0.0003, 1)
add(pipe([(SIDE[0], SIDE[1], 0.048), (SIDE[0], SIDE[1], 0.066), (0.0250, 0.0830, 0.092), (0.0130, 0.0775, 0.122), (0.0130, 0.0775, 0.190), (0.0130, 0.0775, 0.246), (0.0200, 0.0800, 0.276)], 0.0030), 'receiver', 'brass', 0, 1, 30, 60)

# --- a gauge turned up to the eye
GAUGE = (0.0230, 0.1010, -0.150)
face = lathe([(-0.0100, 0.0125), (0.0060, 0.0125)], (0, 0, 0), 'z', 32)
cut(face, lathe([(-0.02, 0.0106), (-0.0050, 0.0106)], (0, 0, 0), 'z', 32))
dial = lathe([(-0.0068, 0.0107), (-0.0045, 0.0107)], (0, 0, 0), 'z', 32)
needle = box((-0.0006, -0.0020, -0.0090), (0.0006, 0.0080, -0.0082))
turned(needle, -35, 'Z')
for ob, finish, bevel in ((face, 'bare', 0.0005), (dial, 'dot', 0), (needle, 'hull', 0)):
    turned(ob, 28, 'X')
    moved(ob, GAUGE)
    add(ob, 'receiver', finish, bevel, 1)
add(pipe([(0.0230, 0.0980, -0.146), (0.0200, 0.0880, -0.140), (0.0140, 0.0780, -0.134)], 0.0034), 'receiver', 'brass', 0, 1, 30, 60)

# --- fore end: a wrapped tube to hold, then the burner in its guard
hold = loft([(0.112, 0.0500, 0.0205, 0.0205, 0, 2.2), (0.118, 0.0500, 0.0230, 0.0232, 0, 2.2), (0.254, 0.0500, 0.0230, 0.0232, 0, 2.2), (0.260, 0.0500, 0.0205, 0.0205, 0, 2.2)], 40)
for k in range(10):
    z = 0.128 + k * 0.0130
    ring = tube(z, z + 0.0042, 0.040, 0.0216, 0.0500, 0, 40)
    cut(hold, ring)
add(hold, 'handguard', 'rubber', 0, 1, 40, 45)
add(lathe([(0.100, 0.0135), (0.400, 0.0135)], (0, BORE, 0), 'z', 28), 'barrel', 'dark', 0.0005, 1)
guard = tube(0.266, 0.424, 0.0245, 0.0222, BORE, 0, 48)
for row in range(5):
    for k in range(10):
        a = (k + 0.5 * (row % 2)) * math.tau / 10
        hole = lathe([(0.010, 0.0050), (0.040, 0.0050)], (0, 0, 0), 'z', 14)
        hole.data.transform(Matrix.Translation((0, BORE, 0.290 + row * 0.0260)) @ Matrix.Rotation(a, 4, 'Z') @ Matrix.Rotation(math.pi / 2, 4, 'Y'))
        cut(guard, hole)
add(guard, 'barrel', 'steel', 0, 1, 40, 40)
for z in (0.268, 0.420):
    add(tube(z - 0.0035, z + 0.0035, 0.0260, 0.0130 if z < 0.3 else 0.0225, BORE, 0, 48), 'barrel', 'dark', 0.0006, 1)
horn = lathe([(0.392, 0.0135), (0.402, 0.0135), (0.440, 0.0195), (0.448, 0.0195)], (0, BORE, 0), 'z', 40)
cut(horn, lathe([(0.402, 0.0080), (0.4481, 0.0172), (0.460, 0.0190)], (0, BORE, 0), 'z', 40))
add(horn, 'barrel', 'bare', 0.0005, 1)
add(lathe([(0.4035, 0.0085), (0.4040, 0.0)], (0, BORE, 0), 'z', 24), 'barrel', 'dark', 0, 1)

# --- the pilot burner slung underneath, and the striker that lights it
PILOT = (0, 0.0285, 0.452)
add(pipe([(0, 0.0290, 0.262), (0, 0.0270, 0.340), (0, 0.0270, 0.410), (0, 0.0285, 0.436)], 0.0042), 'barrel', 'brass', 0, 1, 30, 60)
cup = lathe([(0.428, 0.0052), (0.436, 0.0072), (0.450, 0.0072)], (0, 0.0285, 0), 'z', 20)
cut(cup, cyl(0.438, 0.460, 0.0054, 0.0285))
add(cup, 'barrel', 'bare', 0.0004, 1)
for z in (0.300, 0.400):
    add(box((-0.0030, 0.0275, z - 0.0040), (0.0030, 0.0380, z + 0.0040)), 'barrel', 'steel', 0.0006, 1)
STRIKE = (0.0225, 0.0800, 0.280)
add(pin((0.0225, 0.0800, 0.280), 0.0060, 0.0100), 'barrel', 'dark', 0.0005, 1)
lever = prof([(0.2745, 0.0785), (0.2855, 0.0785), (0.2835, 0.1080), (0.2765, 0.1080)], 0.0270, 0.0310)
add(lever, 'charger', 'bare', 0.0008, 1)
add(pin((0.0330, 0.1090, 0.280), 0.0062, 0.0180, 'x', 18), 'charger', 'orange', 0.0010, 2)

# --- sights: a carrying bar with a notch, and a post
rail = prof([(-0.118, 0.0850), (-0.108, 0.0850), (-0.100, 0.1050), (0.052, 0.1050), (0.060, 0.0850), (0.070, 0.0850), (0.058, 0.1130), (-0.106, 0.1130)], -0.0060, 0.0060)
add(rail, 'receiver', 'dark', 0.0016, 2)
notch = box((-0.0070, 0.1120, -0.0990), (0.0070, SIGHT + 0.0010, -0.0960))
cut(notch, box((-0.0036, SIGHT - 0.0050, -0.11), (0.0036, SIGHT + 0.01, -0.08)))
add(notch, 'receiver', 'dark', 0.0006, 1)
add(prof([(0.262, 0.0820), (0.274, 0.0820), (0.2710, SIGHT), (0.2670, SIGHT)], -0.0012, 0.0012), 'barrel', 'dark', 0.0002, 1)
add(box((-0.0011, SIGHT - 0.0040, 0.2660), (0.0011, SIGHT - 0.0004, 0.2672)), 'barrel', 'dot', 0, 1)

# --- stock: one tube, wrapped, with a pressed plate
add(cyl(-0.405, -0.194, 0.0105, BORE, 0, 24), 'stock', 'steel', 0.0004, 1)
add(lathe([(-0.356, 0.0140), (-0.352, 0.0155), (-0.232, 0.0155), (-0.228, 0.0140)], (0, BORE, 0), 'z', 28), 'stock', 'rubber', 0.0006, 1)
butt = prof([(-0.398, 0.0860), (-0.398, -0.0300), (-0.408, -0.0340), (-0.408, 0.0880)], -0.0180, 0.0180)
add(butt, 'stock', 'steel', 0.0014, 2)
add(pipe([(0, 0.0500, -0.300), (0, 0.0180, -0.350), (0, -0.0160, -0.400)], 0.0050), 'stock', 'steel', 0, 1, 30, 60)
add(prof([(-0.407, 0.0880), (-0.407, -0.0360), (-0.419, -0.0380), (-0.423, 0.0280), (-0.421, 0.0900)], -0.0195, 0.0195), 'stock', 'rubber', 0.0028, 3)

# --- the canister
CAN = (0, -0.076, 0.036)
R = 0.0405
shell = lathe([(-0.166, 0.0300), (-0.163, 0.0360), (-0.156, R), (-0.030, R), (-0.018, 0.0360), (-0.0100, 0.0270), (-0.0080, 0.0215)], (0, 0, 0.036), 'y', 40)
add(shell, 'magazine', 'enamel', 0.0006, 1, 40, 50)
add(lathe([(-0.0100, 0.0220), (0.0120, 0.0220)], (0, 0, 0.036), 'y', 32), 'magazine', 'bare', 0.0010, 2)
for k in range(3):
    a = math.radians(20 + k * 120)
    add(lathe([(0.0030, 0.0040), (0.0085, 0.0040)], (0.0215 * math.cos(a), 0, 0.036 + 0.0215 * math.sin(a)), 'y', 10), 'magazine', 'bare', 0.0004, 1)
for y0, y1, finish in ((-0.060, -0.044, 'orange'), (-0.148, -0.142, 'steel'), (-0.038, -0.034, 'steel')):
    add(lathe([(y0, R + 0.0010), (y1, R + 0.0010)], (0, 0, 0.036), 'y', 40), 'magazine', finish, 0.0004, 1)
foot = lathe([(-0.174, 0.0335), (-0.160, 0.0335)], (0, 0, 0.036), 'y', 36)
cut(foot, lathe([(-0.18, 0.0290), (-0.168, 0.0290)], (0, 0, 0.036), 'y', 36))
add(foot, 'magazine', 'rubber', 0.0010, 1)

kit.LOOSE |= {'magazine'}
kit.TWICE |= {'magazine'}
REST = {'magazine': (CAN, CAN), 'charger': (STRIKE, STRIKE)}
SOCKETS = [socket('grip', (-0.036, -0.030, -0.165)), socket('carry', (0.03, 0.020, -0.108), (9.5, 6, 0)), socket('support', (0, 0.045, 0.186)), socket('muzzle', (0, BORE, 0.448)), socket('pilot', PILOT),
           socket('sight', (0, SIGHT, -0.0975)), socket('eye', (0, SIGHT, -0.330)), socket('magazine', CAN)]
HOLD = Hands((0, 0.045, 0.186), (0, 0.027, 0.186))


def about(v, a):
    # Turned about the canister's own middle
    c, s = math.cos(math.radians(a)), math.sin(math.radians(a))
    return (v[0] * c + v[2] * s, v[1], -v[0] * s + v[2] * c)


def on_can(turn=0.0, x=0.0, y=0.0, z=0.0, back=20.0):
    # The palm on its left side, the fingers round the front, going round with it
    a = turn - back
    spot = about((R + 0.002, 0, -0.010), a)
    along = about((0, 0.18, 1), a)
    return HOLD.at((CAN[0] + spot[0] - along[0] * 0.036 + x, CAN[1] - 0.018 + y, CAN[2] + spot[2] - along[2] * 0.036 + z), about((-1, 0, 0.15), a), along)


def spare(t, hand, x=0.0, y=0.0, z=0.0, turn=0.0, visible=1):
    return key(t, *HOLD.holding(hand, (CAN[0] + x, CAN[1] + y, CAN[2] + z), (0, turn, 0)), visible, 'left')


TWIST = 55.0
grab = on_can()
loose = on_can(TWIST, 0, -0.004, 0, 40)
away = on_can(TWIST, 0.050, -0.060, 0.010, 40)
pouch = HOLD.at((0.13, -0.340, -0.160), (-1, 0.4, 0), (0, -0.2, 1))
carry = on_can(TWIST, 0.030, -0.190, -0.010, 40)
lined = on_can(TWIST, 0.0, -0.062, 0.0, 40)
seated = on_can(TWIST, 0.0, -0.002, 0.0, 40)
locked = on_can(0.0)
reach = HOLD.at((0.0700, 0.1120, 0.2960), (-0.5, 0, -1), (-1, 0.35, 0.3))
struck = HOLD.at((0.0700, 0.1000, 0.2580), (-0.5, 0, -1), (-1, 0.35, 0.3))

CANT = ((0.012, 0.050, -0.030), (-12, 6, 26))
TURNED = ((0.018, 0.052, -0.030), (-12, 10, 31))
LIFT = ((0.012, 0.066, -0.028), (-15, 6, 24))


def body_moves(t):
    return [key(t - 0.22, *CANT), key(t, *CANT), key(t + 0.18, *TURNED), key(t + 0.30, (0.012, 0.062, -0.030), (-15, 6, 32)), key(t + 0.46, *CANT), key(t + 1.20, *CANT), key(t + 1.32, *LIFT), key(t + 1.44, *CANT),
            key(t + 1.62, (0.006, 0.050, -0.030), (-12, 3, 22)), key(t + 1.76, *CANT)]


def old_can(t, long):
    # Twisted free, then let go of
    return [key(0), key(t), key(t + 0.18, (0, -0.004, 0), (0, TWIST, 0)), key(t + 0.21, (0, -0.010, 0), (0, TWIST, 0), ease='linear'), key(t + 0.33, (0.012, -0.090, 0.006), (4, TWIST + 6, 6), ease='linear'),
            key(t + 0.38, (0.022, -0.140, 0.010), (8, TWIST + 10, 10), 0), key(long, visible=0)]


def new_can(t, long):
    return [spare(0, pouch, 0.10, -0.260, -0.150, TWIST, 0), spare(t + 0.50, pouch, 0.10, -0.260, -0.150, TWIST), spare(t + 0.92, carry, 0.030, -0.190, -0.010, TWIST), spare(t + 1.14, lined, 0, -0.062, 0, TWIST), spare(t + 1.20, lined, 0, -0.062, 0, TWIST),
            spare(t + 1.32, seated, 0, -0.002, 0, TWIST), key(t + 1.321, (0, -0.002, 0), (0, TWIST, 0)), key(t + 1.40, (0, -0.002, 0), (0, TWIST, 0)), key(t + 1.62), key(long)]


def hand_moves(t):
    return [key(t - 0.06, *grab), key(t, *grab), key(t + 0.18, *loose), key(t + 0.22, *loose), key(t + 0.34, *away), key(t + 0.62, *pouch), key(t + 0.70, *pouch), key(t + 0.92, *carry), key(t + 1.14, *lined), key(t + 1.20, *lined), key(t + 1.32, *seated),
            key(t + 1.40, *seated), key(t + 1.62, *locked), key(t + 1.70, *locked)]


CLIPS = [
    clip('reload', 2.70, root=[key(0)] + body_moves(0.36) + [key(2.40), key(2.70)], hand_left=[key(0), key(0.10)] + hand_moves(0.36) + [key(2.34), key(2.70)], magazine=old_can(0.36, 2.70), magazine_new=new_can(0.36, 2.70)),
    clip('reload_empty', 3.50,
         root=[key(0)] + body_moves(0.36) + [key(2.44, (0.004, 0.022, -0.020), (-5, 4, 12)), key(2.56, (0.004, 0.022, -0.028), (-7, 4, 12)), key(2.72, (0.004, 0.018, -0.018), (-3, 4, 9)), key(3.20), key(3.50)],
         charger=[key(0), key(2.46), key(2.56, rot=(-48, 0, 0), ease='linear'), key(2.64, rot=(-48, 0, 0)), key(2.76), key(3.50)],
         hand_left=[key(0), key(0.10)] + hand_moves(0.36) + [key(2.36, *reach), key(2.46, *reach), key(2.56, *struck), key(2.66, *struck), key(3.12), key(3.50)],
         magazine=old_can(0.36, 3.50), magazine_new=new_can(0.36, 3.50)),
    clip('fire', 0.10, trigger=[key(0, (0, 0, -0.004)), key(0.10, (0, 0, -0.004))]),
    clip('equip', 0.80, root=[key(0, (0.03, -0.28, -0.10), (-50, 0, 40)), key(0.36, (0.01, 0.020, -0.02), (-12, 4, 14)), key(0.52, (0, 0.010, -0.010), (-4, 0, 4)), key(0.66, (0, -0.006, 0.006), (1.2, 0, -1)), key(0.80)],
         hand_left=[key(0, (0.06, -0.16, -0.18), (0, 0, 10)), key(0.28, (0.02, -0.05, -0.05)), key(0.46), key(0.80)]),
    clip('unequip', 0.45, root=[key(0), key(0.45, (0.03, -0.30, -0.10), (-48, 0, 40))]),
]
VIEWS = [((1.2, 0.30, 0.10), (0.0, 0.0, 0.0), 50), ((-1.2, 0.30, 0.0), (0.0, 0.0, 0.0), 50), ((0.36, 0.42, -0.68), (0.0, 0.03, 0.0), 38), ((0.55, 0.12, 0.65), (0.0, 0.0, 0.10), 46)]
main('kiln_burner', SOCKETS, CLIPS, VIEWS, REST)
