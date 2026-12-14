#!/bin/sh
# Builds every ship model from its script: the .glb the game reads (Assets/Models/Ships; the shuttle's in Assets/Models/Vehicles)
# and the .blend beside the script.
#   sh Assets/Models/Source/Ships/build.sh [blender.exe]
BLENDER="${1:-/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}"
HERE="$(cd "$(dirname "$0")" && pwd)"
mkdir -p "$HERE/../../Ships" "$HERE/../../Vehicles"
for script in "$HERE"/*_hull.py "$HERE"/*_interior.py "$HERE"/shuttle.py "$HERE"/suit_locker.py "$HERE"/door_control.py; do
    [ -f "$script" ] || continue
    name="$(basename "$script" .py)"
    OUT="$HERE/../../Ships"
    [ "$name" = "shuttle" ] && OUT="$HERE/../../Vehicles"
    echo "== $name"
    "$BLENDER" --background --factory-startup --python "$script" -- "$OUT/$name.glb" "$HERE/$name.blend" 2>&1 | grep -E "TRIANGLES|Error|Traceback" || exit 1
done
