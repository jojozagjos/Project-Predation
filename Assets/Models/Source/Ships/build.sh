#!/bin/sh
# Builds every ship model from its script: the .glb the game reads (Assets/Models/Ships) and the .blend beside the script.
#   sh Assets/Models/Source/Ships/build.sh [blender.exe]
BLENDER="${1:-/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}"
HERE="$(cd "$(dirname "$0")" && pwd)"
OUT="$HERE/../../Ships"
mkdir -p "$OUT"
for script in "$HERE"/*_hull.py "$HERE"/*_interior.py "$HERE"/*_shuttle.py; do
    [ -f "$script" ] || continue
    name="$(basename "$script" .py)"
    echo "== $name"
    "$BLENDER" --background --factory-startup --python "$script" -- "$OUT/$name.glb" "$HERE/$name.blend" 2>&1 | grep -E "TRIANGLES|Error|Traceback" || exit 1
done
