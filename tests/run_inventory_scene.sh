#!/bin/sh
# run_inventory_scene.sh — the inventory opens from the exploration/dialogue
# input path and its screen is composed into the frame. Skips when the game
# data is not installed.
#
# Usage: run_inventory_scene.sh path/to/dsun REPLAY_SCRIPT
set -u

app="${1:?usage: run_inventory_scene.sh path/to/dsun REPLAY}"
replay="${2:?usage: run_inventory_scene.sh path/to/dsun REPLAY}"
dir="${DARKSUN_SL:-$HOME/Games/DOS/DarkSun/SL/data}"
ppm="${TMPDIR:-/tmp}/dsun-inventory.ppm"

if [ ! -f "$dir/RGN2A.GFF" ] || [ ! -f "$dir/GPLDATA.GFF" ]; then
    echo "inventory_scene: SKIP (no game data in $dir)"
    exit 0
fi

out=$(ENGINE_NULL_OUT="$ppm" "$app" -p null -d "$dir" --scene arena \
    --replay "$replay" --frames 30 2>&1)
rc=$?

printf '%s\n' "$out"

if [ "$rc" -ne 0 ]; then
    echo "inventory_scene: FAIL (exit $rc)"
    rm -f "$ppm"
    exit 1
fi
if ! printf '%s\n' "$out" | grep -q "dsun: inventory open"; then
    echo "inventory_scene: FAIL (inventory did not open)"
    rm -f "$ppm"
    exit 1
fi
if [ ! -s "$ppm" ]; then
    echo "inventory_scene: FAIL (missing $ppm)"
    exit 1
fi
if [ "$(head -c 2 "$ppm")" != "P6" ]; then
    echo "inventory_scene: FAIL (not a P6 PPM)"
    rm -f "$ppm"
    exit 1
fi
rm -f "$ppm"
echo "inventory_scene: OK"
exit 0
