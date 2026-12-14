# The suit exported with the suit locker's other kinds and the work clothes (Phase 9), in the background:
#
#   blender --background Assets/Models/Source/Suit/suit.blend --python Scripts/Blender/Suit/export_options.py [-- bake] [only <prefix>...]
#
# Opens suit.blend and never saves it: the suit's own light pieces are as they are there, so its atlases (suit_gear, suit_cloth) still
# fit; the other kinds are built over it (build_options.py, build_clothes.py), their light copies made and unwrapped into atlases of
# their own (suit_extra, suit_clothes) -- baked when asked to (the shapes must be baked again whenever they change) -- and all of it
# written to Assets/Models/Suit/suit.psuit.

import os, sys
import bpy

HERE = os.path.dirname(os.path.abspath(__file__))
ns = {"__name__": "suit"}
for f in ("suitlib.py", "build_body.py", "build_gear.py", "surface.py", "game.py", "build_options.py", "build_clothes.py"):
    with open(os.path.join(HERE, f), encoding="utf-8") as text:
        exec(compile(text.read(), f, "exec"), ns)
args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []

M = ns["materials"]()
ns["build_options"](M)
ns["build_clothes"](M)
COLL, LP = ns["COLL"], ns["LP"]
ns["mark_replaced"](LP.objects, "LP_")
ns["mark_replaced"](COLL.objects)
made = [ns["make_low_one"](ob) for ob in list(COLL.objects) if "suit_to_atlas" in ob]
ns["lift_prints"](["HelmetNumber_2"])
for atlas in (2, 3):
    ns["unwrap"]([ob for ob in made if ob["suit_atlas"] == atlas])
for ob in made:
    if "suit_print" in ob:
        ns["print_uv"](ob)
print("MADE", len(made), "pieces,", sum(ns["tris"](ob.data) for ob in made), "triangles")
if "bake" in args:
    for step in ns["bake_steps"](("extra", "clothes")):
        print("STEP", step)
print("EXPORTED", ns["export_suit"]())
