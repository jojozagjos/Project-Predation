"""CHV Atlas Benedict's plan, read by both her scripts (atlas_interior.py, atlas_hull.py) so her rooms' windows and her hull's
openings never part: the bands she is divided in along her length, and every window through her skin.

Her rooms run +-13.5 (HW), her decks 0-2 inside the hull and 3-4 in the island over her starboard side. Along her, bow to stern:
  A  -62.0 .. -50.25   forepeak, the bow deck, the observation room (its windows forward)
  B  -50.0 .. -38.25   \
  C  -38.0 .. -26.25    | rooms either side of the corridor down her middle, on every deck
  D  -26.0 .. -14.25   /
  E  -14.0 .. -6.25    the island's lift to starboard (decks 0-4), the bridge over it on deck 4
  F  -6.0 .. 3.25      the fore hall (the bay's forward door) / the lobby / the operations hall
  G  3.5 .. 19.5       the bay, the halls beside it, the galleries over those looking into it
  H  19.75 .. 29.3     the aft hall (the bay's aft door), the ramp halls either side; the middle lift aft of it (decks 0-2)
  I  29.55 .. 44.0     the engine hall, two storeys; the machinery deck over it
"""

HW = 13.5           # her rooms' half-width
SKIN = 0.52         # from a room's face out to her skin
W = HW + SKIN       # her hull's half-width
TOP = 9.3           # her hull's top, the flight deck
D = 3.0

A = (-62.0, -50.25)
B = (-50.0, -38.25)
C = (-38.0, -26.25)
Dn = (-26.0, -14.25)
E = (-14.0, -6.25)
F = (-6.0, 3.25)
G = (3.5, 19.5)
H = (19.75, 29.3)
I = (29.55, 44.0)

ISLAND_IN = 2.0     # the island's inboard rooms' face (deck 3); its rooms run out to HW
LIFT = (4.0, (E[0] + E[1]) / 2)        # the island's lift: its shaft's middle (x, z), its doors to +x
MIDDLE_LIFT = (0.0, 27.9)              # the middle lift (decks 0-2), its doors to -z into the aft hall

# The ramps: (x0, x1, z0, z1), each swinging down and out to its own side.
RAMPS = [(-HW, -8.0, 22.5, 26.0), (8.0, HW, 22.5, 26.0)]

# Windows through her skin. Side ones: (x of the room's face, z0, z1, y0, y1); forward ones: (z of the room's face, x0, x1, y0, y1).
LOW = (1.1, 1.9)
MID = (D + 1.1, D + 1.9)
HIGH = (2 * D + 1.0, 2 * D + 2.0)
SIDE = []
for sg in (-1.0, 1.0):
    x = sg * HW
    for band in (B, C, Dn):
        m = (band[0] + band[1]) / 2
        SIDE += [(x, m - 2.0, m + 2.0) + LOW, (x, m - 3.0, m + 3.0) + MID, (x, m - 3.0, m + 3.0) + HIGH]
    m = (E[0] + E[1]) / 2
    SIDE += [(x, m - 1.5, m + 1.5) + LOW, (x, m - 2.0, m + 2.0) + MID, (x, m - 2.0, m + 2.0) + HIGH]
    SIDE += [(x, F[0] + 1.5, F[1] - 1.5) + LOW, (x, F[0] + 1.0, F[1] - 1.0) + MID]          # fore rooms, the lobby
    SIDE += [(x, z0, z1) + LOW for z0, z1 in (((4.5, 7.5), (14.0, 17.5)) if sg < 0 else ((5.5, 9.0), (16.2, 19.0)))]  # the halls beside
    #                                                                                         the bay (clear of their stairs)
    SIDE += [(x, -4.0, 2.0) + HIGH, (x, 6.0, 18.0) + HIGH]                                   # the operations hall
    SIDE += [(x, 21.0, 27.5) + MID, (x, 21.0, 27.5) + HIGH, (x, 32.0, 41.0) + HIGH]          # aft rooms, the machinery deck
# The galleries' outboard walls, aft of the briefing screens; the island's.
SIDE += [(-HW, 13.0, 18.5) + MID, (HW, 12.0, 18.5) + MID]
ISLAND_SIDE = [(HW, -13.0, -7.5, 3 * D + 1.0, 3 * D + 2.0), (HW, -5.0, 2.0, 3 * D + 1.0, 3 * D + 2.0),
               (ISLAND_IN, -5.0, 2.0, 3 * D + 1.0, 3 * D + 2.0),
               (HW, -13.0, -7.0, 4 * D + 0.9, 4 * D + 2.3)]
FORWARD = [(A[0], -8.5, -3.2, 2 * D + 0.9, 2 * D + 2.3), (A[0], -2.6, 2.6, 2 * D + 0.9, 2 * D + 2.3), (A[0], 3.2, 8.5, 2 * D + 0.9, 2 * D + 2.3),
           (E[0], 6.3, 9.3, 4 * D + 0.9, 4 * D + 2.3), (E[0], 9.9, 12.9, 4 * D + 0.9, 4 * D + 2.3)]
AFTWARD = [(E[1], 6.5, 12.7, 4 * D + 1.0, 4 * D + 2.0)]   # the bridge's back, out over the island's roof
