# The gloves' cuffs laid smoothly from the sleeve down onto the hand's own wrist, and the sleeve tucked inside them.
# python cuffs.py [the suit as gloves.py left it] [where to]
import math, os, struct, sys
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
SUIT = os.path.normpath(os.path.join(HERE, "..", "..", "..", "Assets", "Models", "Suit", "suit.psuit"))
SLOPE = math.sqrt(0.5)
WRIST = np.array([0.207 + (1.4724 - 0.890) * SLOPE, 1.4724 - (1.4724 - 0.890) * SLOPE, 0.0])
DOWN = np.array([SLOPE, -SLOPE, 0.0])
ACROSS = np.cross(DOWN, [0.0, 0.0, 1.0])
# Along the forearm from the wrist: the cuff's open end and where it is down on the hand, metres
OPEN, HAND = -0.060, 0.038
# Each kind: how much fuller than the plain one, how far apart its folds are, how deep, and from where along it
CUFFS = {"skinned_gloves_0": (0.0, 0.021, 0.0011, -0.052), "skinned_cloth_gloves_1": (0.0, 0.021, 0.0011, -0.052), "skinned_cloth_gloves_2": (0.0055, 0.0165, 0.0018, -0.016)}

data = open(sys.argv[1] if len(sys.argv) > 1 else SUIT, "rb").read()
at = 4


def take(form):
    global at
    out = struct.unpack_from("<" + form, data, at)
    at += struct.calcsize("<" + form)
    return out if len(out) > 1 else out[0]


def text():
    global at
    n = data[at]
    at += 1 + n
    return data[at - n:at].decode()


def ease(x, a, b):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


assert take("I") == 5
for _ in range(take("I")):
    text()
take("2f")
roles = [text() for _ in range(take("I"))]
joints = take("I")
at += joints * 68
vertex = np.dtype([("p", "<f4", 3), ("n", "<f4", 3), ("uv", "<f4", 2), ("c", "u1", 4), ("j", "u1", 4), ("w", "u1", 4)])
start = at
parts = []
for _ in range(take("I")):
    begin = at
    name = text()
    take("BBi"), text(), take("ii"), text(), take("f")
    head = data[begin:at]
    nv, ni = take("I"), take("I")
    v = np.frombuffer(data, vertex, nv, at).copy()
    at += nv * 44
    tri = np.frombuffer(data, "<u4", ni, at).reshape(-1, 3).copy()
    at += ni * 4
    parts.append([name, head, v, tri])
tail = data[at:]


# Along the arm, round it (0 to 1) and out from its middle, as the right arm
def around(p, side):
    q = p.astype(float) * (side, 1, 1) - WRIST
    s = q @ DOWN
    a, b = q @ ACROSS, q[:, 2]
    return s, (np.arctan2(b, a) / (2 * math.pi)) % 1.0, np.hypot(a, b)


def placed(s, turn, r, side):
    a = turn * 2 * math.pi
    return (WRIST + np.outer(s, DOWN) + np.outer(r * np.cos(a), ACROSS) + np.outer(r * np.sin(a), [0, 0, 1.0])) * (side, 1, 1)


# The hand's own outline at the wrist, all the way round
hand = next(p for p in parts if p[0] == "Hand_right")[2]["p"]
hs, ht, hr = around(hand, 1)
BINS = 48


def outline(s):
    near = np.abs(hs - s) < 0.007
    found = np.zeros(BINS)
    for k in range(BINS):
        gap = np.abs((ht - (k + 0.5) / BINS + 0.5) % 1.0 - 0.5)
        m = near & (gap < 0.035)
        found[k] = hr[m].max() if m.any() else np.nan
    ok = ~np.isnan(found)
    found = np.interp(np.arange(BINS), np.arange(BINS)[ok], found[ok], period=BINS)
    spectrum = np.fft.rfft(found)
    spectrum[9:] = 0
    return np.fft.irfft(spectrum, BINS)


STEPS = np.linspace(-0.012, 0.040, 13)
OUTLINES = np.array([outline(s) for s in STEPS])


def on_hand(s, turn):
    s = np.clip(s, STEPS[0], STEPS[-1])
    u = (s - STEPS[0]) / (STEPS[1] - STEPS[0])
    i = np.clip(u.astype(int), 0, len(STEPS) - 2)
    f = u - i
    x = turn * BINS - 0.5
    k = np.floor(x).astype(int)
    g = x - k
    row = lambda j: OUTLINES[j, k % BINS] * (1 - g) + OUTLINES[j, (k + 1) % BINS] * g
    return row(i) * (1 - f) + row(i + 1) * f


def cuff(kind, s, turn):
    fuller, apart, deep, since = CUFFS[kind]
    sleeve = 0.0525 + fuller
    down = ease(s, -0.050, 0.019)
    r = sleeve * (1 - down) + (on_hand(s, turn) + (0.0024 + 0.3 * fuller) * (1 - ease(s, 0.004, 0.03)) + 0.0013) * down
    # Soft folds, deepest where it narrows
    r += deep * np.sin((s + 0.004 * np.sin(turn * 4 * math.pi)) * 2 * math.pi / apart) * ease(s, since, since + 0.016) * (1 - ease(s, 0.008, 0.024))
    # The open end rolled, the other gone under the hand's skin
    r -= 0.0035 * (1 - ease(s, OPEN, OPEN + 0.004))
    return r - 0.004 * ease(s, HAND - 0.003, HAND)


def islands(v, tri):
    _, same = np.unique(np.round(v["p"] * 20000).astype(int), axis=0, return_inverse=True)
    same = same.ravel()
    parent = np.arange(same.max() + 1)

    def top(x):
        while parent[x] != x:
            parent[x] = parent[parent[x]]
            x = parent[x]
        return x
    for t in tri:
        a, b, c = (top(same[k]) for k in t)
        parent[b] = a
        parent[top(c)] = a
    return np.array([top(x) for x in same])


# Every triangle of those picked in four
def finer(v, tri, mine):
    keep = tri[~mine[tri].all(1)]
    split = tri[mine[tri].all(1)]
    made, extra, out = {}, [], []

    def middle(a, b):
        key = (min(a, b), max(a, b))
        if key not in made:
            one = v[a].copy()
            for field in ("p", "n", "uv"):
                one[field] = (v[a][field] + v[b][field]) * 0.5
            made[key] = len(v) + len(extra)
            extra.append(one)
        return made[key]
    for a, b, c in split:
        ab, bc, ca = middle(a, b), middle(b, c), middle(c, a)
        out += [(a, ab, ca), (ab, b, bc), (ca, bc, c), (ab, bc, ca)]
    return np.concatenate([v, np.array(extra, dtype=v.dtype)]), np.concatenate([keep, np.array(out, dtype=tri.dtype)]), np.concatenate([mine, np.ones(len(extra), bool)])


def normals(v, tri, mine):
    _, same = np.unique(np.round(v["p"] * 20000).astype(int), axis=0, return_inverse=True)
    same = same.ravel()
    p = v["p"].astype(float)
    face = np.cross(p[tri[:, 1]] - p[tri[:, 0]], p[tri[:, 2]] - p[tri[:, 0]])
    total = np.zeros((same.max() + 1, 3))
    for k in range(3):
        np.add.at(total, same[tri[:, k]], face)
    n = total[same]
    n /= np.maximum(np.linalg.norm(n, axis=1), 1e-12)[:, None]
    turned = np.median(np.sign(np.sum(n * v["n"], axis=1)))
    v["n"][mine] = (n * (-1 if turned < 0 else 1))[mine]


# With the forearm at its open end, the hand at the other
def follow(v, mine, s, bones):
    of_hand = np.round(ease(s, -0.014, 0.022) * 255).astype(int)
    v["j"][mine] = (bones[0], bones[1], 0, 0)
    v["w"][mine] = np.stack([255 - of_hand, of_hand, 0 * of_hand, 0 * of_hand], axis=1)


# The forearm's bone and the hand's, by side
FOREARMS = {}
sleeve = next(p for p in parts if p[0] == "SuitHigh")[2]
for side in (-1, 1):
    s, turn, r = around(sleeve["p"], side)
    fore = sleeve["j"][(sleeve["p"][:, 0] * side > 0.3) & (s > -0.1) & (s < -0.03) & (r < 0.07)][:, 0]
    FOREARMS[side] = (int(np.bincount(fore).argmax()), int(np.bincount(fore).argmax()) + 1)
print(FOREARMS)

for part in parts:
    name, _, v, tri = part
    if name in CUFFS:
        group = islands(v, tri)
        for side in (-1, 1):
            s, turn, r = around(v["p"], side)
            arm = v["p"][:, 0] * side > 0.3
            bones = FOREARMS[side]
            for one in np.unique(group[arm]):
                mine = group == one
                if s[mine].max() > 0.06:
                    continue  # On the back of the hand
                role = roles[v["c"][mine][0][0]]
                if role == "Glove":
                    v, tri, mine = finer(v, tri, mine)
                    group = np.concatenate([group, np.full(len(v) - len(group), one)])
                    s, turn, r = around(v["p"], side)
                    arm = v["p"][:, 0] * side > 0.3
                    ms, mt, mr = s[mine], turn[mine], r[mine]
                    # Its ends straight, however ragged they were
                    lo, hi = np.zeros(24), np.zeros(24)
                    for k in range(24):
                        near = np.abs((mt - (k + 0.5) / 24 + 0.5) % 1.0 - 0.5) < 0.05
                        lo[k], hi[k] = ms[near].min(), ms[near].max()
                    at_k = mt * 24 - 0.5
                    low = np.interp(at_k, np.arange(24), lo, period=24)
                    high = np.interp(at_k, np.arange(24), hi, period=24)
                    ns = OPEN + np.clip((ms - low) / (high - low), 0, 1) * (HAND - OPEN)
                    # Its lining, inside it
                    q = v["n"][mine] * (side, 1, 1)
                    radial = np.cos(mt * 2 * math.pi)[:, None] * ACROSS + np.sin(mt * 2 * math.pi)[:, None] * np.array([0, 0, 1.0])
                    inside = np.sum(q * radial, axis=1) < -0.2
                    nr = cuff(name, ns, mt) - np.where(inside, 0.003, 0)
                    nr = np.where((ns > HAND - 0.002) & (mr < 0.016), mr * 0.8, nr)
                    print("CUFF", name, side, int(mine.sum()), "lining", int(inside.sum()))
                else:
                    v, tri, mine = finer(v, tri, mine)
                    group = np.concatenate([group, np.full(len(v) - len(group), one)])
                    s, turn, r = around(v["p"], side)
                    arm = v["p"][:, 0] * side > 0.3
                    ms, mt, mr = s[mine], turn[mine], r[mine]
                    radial = np.cos(mt * 2 * math.pi)[:, None] * ACROSS + np.sin(mt * 2 * math.pi)[:, None] * np.array([0, 0, 1.0])
                    faces = np.sum(v["n"][mine] * (side, 1, 1) * radial, axis=1)
                    ns = ms - (0.026 if name.endswith("_1") else 0.0)
                    thick = {"HardShell": 0.0065, "Strap": 0.0026}.get(role, 0.0034) * ease(faces, -0.1, 0.6)
                    nr = cuff(name, ns, mt) - 0.0008 + thick
                    print("BAND", name, side, role, int(mine.sum()))
                v["p"][mine] = placed(ns, mt, nr, side)
                follow(v, mine, ns, bones)
                normals(v, tri, mine)
        part[2], part[3] = v, tri
    elif name == "SuitHigh":
        # The sleeve's end inside every cuff
        for side in (-1, 1):
            s, turn, r = around(v["p"], side)
            mine = (v["p"][:, 0] * side > 0.3) & (s > -0.057) & (s < 0.03) & (r < 0.09)
            inside = cuff("skinned_gloves_0", s[mine], turn[mine]) - 0.0055
            v["p"][mine] = placed(s[mine], turn[mine], np.minimum(r[mine], inside), side)
            print("SLEEVE", side, int(mine.sum()))

out = bytearray(data[:start])
out += struct.pack("<I", len(parts))
for name, head, v, tri in parts:
    out += head + struct.pack("<II", len(v), tri.size) + v.tobytes() + tri.astype("<u4").tobytes()
open(sys.argv[2] if len(sys.argv) > 2 else SUIT, "wb").write(bytes(out + tail))
