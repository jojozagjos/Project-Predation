# The ship_panel and bay_panel sets: painted bulkhead panels, and ribbed plate. Five metres across each.
import os, sys
import numpy as np
import OpenImageIO as oiio

N = 2048
METRES = 5.0
out = sys.argv[1]
mm = N / (METRES * 1000.0)
Y, X = np.meshgrid(np.arange(N, dtype=np.float32) + 0.5, np.arange(N, dtype=np.float32) + 0.5, indexing="ij")


def ss(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def edge(p, step):
    """How far to the nearest line, `step` pixels apart, the first at nought"""
    q = np.mod(p, step)
    return np.minimum(q, step - q)


def save(a, path):
    a = (np.clip(a, 0, 1) * 255 + 0.5).astype(np.uint8)
    a = a if a.ndim == 3 else a[..., None].repeat(3, 2)
    o = oiio.ImageOutput.create(path)
    spec = oiio.ImageSpec(N, N, 3, "uint8")
    spec.attribute("Compression", "jpeg:95")
    o.open(path, spec)
    o.write_image(np.ascontiguousarray(a))
    o.close()


def write(name, height, colour, rough):
    """`height` in pixels"""
    dx = (np.roll(height, -1, 1) - np.roll(height, 1, 1)) * 0.5
    dy = (np.roll(height, -1, 0) - np.roll(height, 1, 0)) * 0.5
    nz = 1 / np.sqrt(1 + dx * dx + dy * dy)
    os.makedirs(f"{out}/{name}", exist_ok=True)
    save(np.stack([-dx * nz, dy * nz, nz], -1) * 0.5 + 0.5, f"{out}/{name}/{name}_Normal.jpg")
    save(colour[..., None] * np.array([0.985, 1.0, 1.005]), f"{out}/{name}/{name}_BaseColor.jpg")
    save(rough, f"{out}/{name}/{name}_Roughness.jpg")


# Tall panels, their screws set in along the edges
wide, tall = N / 4, N / 2
ex, ey = edge(X, wide), edge(Y, tall)
nearest = np.minimum(ex, ey)
height = 3.0 * ss(1.0, 6.0, nearest)
seam = 1 - ss(0.8, 2.6, nearest)
screws = np.zeros_like(X)
for u in (55 * mm, wide - 55 * mm):
    for v in (55 * mm, tall / 2, tall - 55 * mm):
        d = np.hypot(np.mod(X, wide) - u, np.mod(Y, tall) - v)
        screws = np.maximum(screws, 1 - ss(3.0, 4.2, d))
height -= 1.2 * screws
write("ship_panel", height, 0.62 * (1 - 0.72 * seam) * (1 - 0.3 * screws), 0.55 + 0.25 * seam)

# Pressed ribs up the plate, stopped short of its seams
pitch = N / 16
rib = np.abs(np.mod(X, pitch) - pitch / 2)
end = edge(Y, tall)
reach = np.hypot(rib, np.maximum(0, 60 * mm + 48 * mm - end))
ribs = 1 - ss(26 * mm, 56 * mm, reach)
ribs[end < 52 * mm] = 0
seams = np.minimum(edge(X, N / 2), end)
seam = 1 - ss(0.8, 2.6, seams)
write("bay_panel", 13 * mm * ribs * 1.6 + 2.0 * ss(1.0, 5.0, seams), 0.62 * (1 - 0.7 * seam), 0.6 + 0.2 * seam)
