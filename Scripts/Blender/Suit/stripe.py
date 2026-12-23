# The painted band on the helmet laid down on its shell, over the crown only.
# python stripe.py [the suit] [where to]     (Blender's own python)
import os, struct, sys
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
SUIT = os.path.normpath(os.path.join(HERE, "..", "..", "..", "Assets", "Models", "Suit", "suit.psuit"))
BAND, SHELL = "HelmetStripe", "head_helmet_0"
MIDDLE = np.array([0.0, 1.69, 0.0])
# From in front of the crown to behind it, degrees back from straight up; half as wide, how proud of the shell, metres
FRONT, BACK, HALF, PROUD = -34.0, 40.0, 0.0125, 0.0016
ROWS = 36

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


assert take("I") == 5
for _ in range(take("I")):
    text()
take("2f")
for _ in range(take("I")):
    text()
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

shell = next(p for p in parts if p[0] == SHELL)
a, b, c = (shell[2]["p"][shell[3][:, k]].astype(float) for k in range(3))


# How far out along `d` from `o` the shell is
def out_to(o, d):
    e1, e2 = b - a, c - a
    h = np.cross(d, e2)
    det = (e1 * h).sum(1)
    safe = np.where(np.abs(det) < 1e-12, 1e-12, det)
    s = o - a
    u = (s * h).sum(1) / safe
    q = np.cross(s, e1)
    w = (q @ d) / safe
    t = (e2 * q).sum(1) / safe
    hit = (np.abs(det) > 1e-12) & (u >= -1e-4) & (w >= -1e-4) & (u + w <= 1.0001) & (t > 0)
    return t[hit].max()


band = next(p for p in parts if p[0] == BAND)
old = band[2]
pick = old[np.argmax(old["p"][:, 1])]
columns = [(-HALF, -0.004), (-HALF, PROUD * 0.6), (-HALF * 0.86, PROUD), (0.0, PROUD), (HALF * 0.86, PROUD), (HALF, PROUD * 0.6), (HALF, -0.004)]
points = np.zeros((ROWS, len(columns), 3))
for i, turn in enumerate(np.radians(np.linspace(FRONT, BACK, ROWS))):
    d = np.array([0.0, np.cos(turn), np.sin(turn)])
    end = min(i, ROWS - 1 - i)
    for k, (x, up) in enumerate(columns):
        o = MIDDLE + (x, 0.0, 0.0)
        # Its ends go down into the shell
        points[i, k] = o + d * (out_to(o, d) + (-0.004 if end == 0 else up))
new = np.zeros(ROWS * len(columns), vertex)
new[:] = pick
new["p"] = points.reshape(-1, 3)
along = np.gradient(points, axis=0)
across = np.gradient(points, axis=1)
n = np.cross(along, across)
size = np.linalg.norm(n, axis=2, keepdims=True)
n = np.where(size > 1e-9, n / np.maximum(size, 1e-9), n[:, 3:4] / np.linalg.norm(n[:, 3:4], axis=2, keepdims=True))
if n[ROWS // 2, 3, 1] < 0:
    n = -n
new["n"] = n.reshape(-1, 3)
tris = []
w = len(columns)
for i in range(ROWS - 1):
    for k in range(w - 1):
        p = i * w + k
        tris += [(p, p + w, p + 1), (p + 1, p + w, p + w + 1)]
tris = np.array(tris, "<u4")
flat = new["p"][tris]
if np.cross(flat[:, 1] - flat[:, 0], flat[:, 2] - flat[:, 0])[:, 1].sum() < 0:
    tris = tris[:, ::-1]
band[2], band[3] = new, tris

with open(sys.argv[2] if len(sys.argv) > 2 else SUIT, "wb") as f:
    f.write(data[:start])
    f.write(struct.pack("<I", len(parts)))
    for name, head, v, tri in parts:
        f.write(head + struct.pack("<II", len(v), tri.size) + v.tobytes() + tri.astype("<u4").tobytes())
    f.write(tail)
print(BAND, len(new), "points", len(tris), "triangles", new["p"].min(0).round(3), new["p"].max(0).round(3))
