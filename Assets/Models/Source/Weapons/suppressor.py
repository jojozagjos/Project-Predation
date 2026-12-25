# The suppressor: a steel can over the end of a barrel, z from where it meets the muzzle
import os, sys, math
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from kit import *

R = 0.0165
LONG = 0.1320

# The collar it screws on by, back over the muzzle
collar = lathe([(-0.0120, 0.0112), (-0.0108, 0.0128), (0.0100, 0.0128), (0.0125, 0.0150)], (0, 0, 0), 'z', 32)
for k in range(12):
    groove = box((-0.0009, 0.0118, -0.0100), (0.0009, 0.0150, 0.0080))
    turned(groove, k * 30, 'Z')
    cut(collar, groove)
add(collar, 'can', 'dark', 0.0004, 1, 40)
# The can, a step and three rings along it
can = lathe([(0.0120, R - 0.0016), (0.0136, R), (LONG - 0.0100, R), (LONG - 0.0086, R - 0.0012), (LONG - 0.0010, R - 0.0012), (LONG, R - 0.0024)], (0, 0, 0), 'z', 40)
for z in (0.0300, 0.0350, 0.0400):
    ring = tube(z, z + 0.0018, 0.03, R - 0.0008, seg=40)
    cut(can, ring)
# Flats for a spanner near its end
for s in (-1, 1):
    cut(can, box((min(s * (R - 0.0016), s * 0.03), -0.03, LONG - 0.0240), (max(s * (R - 0.0016), s * 0.03), 0.03, LONG - 0.0140)))
cut(can, cyl(LONG - 0.0200, LONG + 0.01, 0.0052, seg=24))
add(can, 'can', 'steel', 0.0005, 1, 40)
add(lathe([(LONG - 0.0199, 0.0051), (LONG - 0.0198, 0.0)], (0, 0, 0), 'z', 20), 'can', 'dark', 0, 1)
words('CIRRA', 'can', 1, -0.0030, 0.0620, 0.0062, 'print', R - 0.0002)

VIEWS = [((0.42, 0.12, 0.06), (0.0, 0.0, 0.06), 60), ((-0.30, 0.16, 0.30), (0.0, 0.0, 0.06), 60)]
main('suppressor', [], [], VIEWS)
