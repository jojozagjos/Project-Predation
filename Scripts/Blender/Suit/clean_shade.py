# Takes the false stripes and speckle out of a baked shading map of the suit (where two surfaces met in the bake).
# python clean_shade.py suit.psuit <atlas number> in.png out.png     (Blender's own python)
import struct
import sys

import numpy as np
import OpenImageIO as oiio


def read(path):
    data = open(path, "rb").read()
    at = 0

    def get(fmt):
        nonlocal at
        out = struct.unpack_from("<" + fmt, data, at)
        at += struct.calcsize("<" + fmt)
        return out if len(out) > 1 else out[0]

    def text():
        nonlocal at
        n = get("B")
        at += n
        return data[at - n:at].decode()

    assert data[:4] == b"PSUT"
    at = 8
    [text() for _ in range(get("I"))]
    get("ff")
    [text() for _ in range(get("I"))]
    for _ in range(get("I")):
        get("5i12f")
    vertex = np.dtype([("p", "<f4", 3), ("n", "<f4", 3), ("uv", "<f4", 2), ("c", "u1", 4), ("j", "u1", 4), ("w", "u1", 4)])
    parts = []
    for _ in range(get("I")):
        name, atlas, _finish, _bone = text(), get("B"), get("B"), get("i")
        text(), get("ii")
        printed = text()
        get("f")
        nv, ni = get("II")
        v = np.frombuffer(data, vertex, nv, at)
        at += nv * 44
        i = np.frombuffer(data, "<u4", ni, at).reshape(-1, 3)
        at += ni * 4
        if not printed:  # a patch has a picture of its own
            parts.append((name, atlas, v, i))
    return parts


def islands(parts, atlas, size):
    """Which piece of the unwrap each pixel is of, 0 for none."""
    ids = np.zeros((size, size), np.int32)
    count = 0
    lengths = []
    for _name, a, v, tris in parts:
        if a != atlas:
            continue
        uv = np.round(v["uv"] * 65536).astype(np.int64)
        _, same = np.unique(uv, axis=0, return_inverse=True)
        same = same.reshape(-1)
        root = np.arange(same.max() + 1)

        def find(k):
            while root[k] != k:
                root[k] = root[root[k]]
                k = root[k]
            return k

        for t in same[tris]:
            r = find(t[0])
            root[find(t[1])] = r
            root[find(t[2])] = r
        names = {}
        for t, s in zip(tris, same[tris]):
            r = find(s[0])
            if r not in names:
                count += 1
                names[r] = count
            q = v["uv"][t] * size
            p = v["p"][t]
            across = np.linalg.norm(q[1] - q[0])
            if across > 1:
                lengths.append(np.linalg.norm(p[1] - p[0]) / across * size)
            lo = np.clip(np.floor(q.min(0)).astype(int) - 1, 0, size - 1)
            hi = np.clip(np.ceil(q.max(0)).astype(int) + 1, 0, size - 1)
            area = (q[1, 0] - q[0, 0]) * (q[2, 1] - q[0, 1]) - (q[2, 0] - q[0, 0]) * (q[1, 1] - q[0, 1])
            if abs(area) < 1e-6:
                continue
            x, y = np.meshgrid(np.arange(lo[0], hi[0] + 1) + 0.5, np.arange(lo[1], hi[1] + 1) + 0.5)
            b = ((x - q[0, 0]) * (q[2, 1] - q[0, 1]) - (q[2, 0] - q[0, 0]) * (y - q[0, 1])) / area
            c = ((q[1, 0] - q[0, 0]) * (y - q[0, 1]) - (x - q[0, 0]) * (q[1, 1] - q[0, 1])) / area
            slack = 0.7 * max(np.linalg.norm(q[1] - q[0]), np.linalg.norm(q[2] - q[1]), np.linalg.norm(q[0] - q[2])) / abs(area)
            inside = (b >= -slack) & (c >= -slack) & (1 - b - c >= -slack)
            ids[lo[1]:hi[1] + 1, lo[0]:hi[0] + 1][inside] = names[r]
    return ids, float(np.median(lengths))


def running(a, r, pick):
    for axis in (0, 1):
        pad = [(r, r) if k == axis else (0, 0) for k in (0, 1)]
        view = np.lib.stride_tricks.sliding_window_view(np.pad(a, pad, mode="edge"), 2 * r + 1, axis=axis)
        a = pick(view, axis=-1)
    return a


def main():
    psuit, atlas, source, out = sys.argv[1], int(sys.argv[2]), sys.argv[3], sys.argv[4]
    image = oiio.ImageBuf(source).get_pixels(oiio.UINT8)
    shade = image[..., 0].astype(np.float32)
    ids, metres = islands(read(psuit), atlas, shade.shape[0])
    print("pieces", ids.max(), "covered", float((ids > 0).mean()), "metres across the whole map", metres)
    done = shade.copy()
    for k in range(1, ids.max() + 1):
        ys, xs = np.nonzero(ids == k)
        if len(ys) == 0:
            continue
        box = (slice(max(ys.min() - 3, 0), ys.max() + 4), slice(max(xs.min() - 3, 0), xs.max() + 4))
        mine = ids[box] == k
        a = shade[box]
        r = int(np.clip(min(mine.shape) // 4, 2, 24))
        # Filled up over what is dark and narrow, never past the piece's own edge
        up = running(np.where(mine, a, 0.0), r, np.max)
        closed = running(np.where(mine, up, 255.0), r, np.min)
        closed = np.where(mine, np.maximum(closed, a), 0.0)
        s = max(r // 2, 1)
        soft = closed
        weight = mine.astype(np.float32)
        for _ in range(2):
            soft = running(soft, s, np.mean)
            weight = running(weight, s, np.mean)
        soft = np.where(weight > 0.02, soft / np.maximum(weight, 0.02), a)
        # The bleed round the piece with it
        near = running(mine.astype(np.float32), 3, np.max) > 0
        free = near & ((ids[box] == k) | (ids[box] == 0))
        done[box] = np.where(free, soft, done[box])
    result = np.repeat(np.clip(done + 0.5, 0, 255).astype(np.uint8)[..., None], image.shape[2], axis=2)
    buf = oiio.ImageBuf(oiio.ImageSpec(result.shape[1], result.shape[0], result.shape[2], oiio.UINT8))
    buf.set_pixels(oiio.ROI(), result)
    buf.write(out)


main()
