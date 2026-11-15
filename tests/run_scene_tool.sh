#!/bin/sh
# run_scene_tool.sh — checks the static scene renderer (no game logic).
# Renders the whole map, the layers separately and a viewport, and checks the
# expected image sizes and stats. Skips when the game data is missing.
set -u

tool="${1:?usage: run_scene_tool.sh path/to/dsscene}"
dir="${DARKSUN_SL:-$HOME/Games/DOS/DarkSun/SL/data}"
tmp="${TMPDIR:-/tmp}"

if [ ! -f "$dir/RGN02.GFF" ] || [ ! -f "$dir/SEGOBJEX.GFF" ]; then
    echo "scene_tool: SKIP (no game data in $dir)"
    exit 0
fi

fail() {
    echo "scene_tool: FAIL ($1)"
    shift
    [ "$#" -gt 0 ] && printf '%s\n' "$@"
    exit 1
}

# whole map: 128 x 98 tiles at 16 px
whole="$tmp/scene-whole.ppm"
stats=$("$tool" "$dir" -r 2 -o "$whole" --stats 2>&1) || fail "whole map" "$stats"
size=$(wc -c <"$whole" | tr -d ' ')
# P6 header for 2048x1568 is 17 bytes ("P6\n2048 1568\n255\n")
expect=$((17 + 2048 * 1568 * 3))
[ "$size" = "$expect" ] || fail "whole map is $size bytes, expected $expect"
printf '%s\n' "$stats" | grep -q "^map 128x98" || fail "map size line" "$stats"
printf '%s\n' "$stats" | grep -q "^floor cells [1-9]" || fail "no floors" "$stats"
printf '%s\n' "$stats" | grep -q "wall cells [1-9]" || fail "no walls" "$stats"
printf '%s\n' "$stats" | grep -q "^assets:" || fail "asset line" "$stats"

# layers separately must differ (a wall over a floor is not the floor alone)
floors="$tmp/scene-floors.ppm"
walls="$tmp/scene-walls.ppm"
"$tool" "$dir" -r 2 -o "$floors" --layers floors >/dev/null 2>&1 || fail "floors"
"$tool" "$dir" -r 2 -o "$walls" --layers walls >/dev/null 2>&1 || fail "walls"
cmp -s "$floors" "$walls" && fail "floor and wall layers are identical"

# viewport: 20 x 12 tiles = 320 x 192 px
view="$tmp/scene-view.ppm"
"$tool" "$dir" -r 2 -o "$view" --view 10,10,20,12 >/dev/null 2>&1 || fail "view"
size=$(wc -c <"$view" | tr -d ' ')
expect=$((15 + 320 * 192 * 3))
[ "$size" = "$expect" ] || fail "viewport is $size bytes, expected $expect"

# scale doubles both dimensions
"$tool" "$dir" -r 2 -o "$view" --view 10,10,20,12 --scale 2 >/dev/null 2>&1 ||
    fail "scale"
size=$(wc -c <"$view" | tr -d ' ')
expect=$((15 + 640 * 384 * 3))
[ "$size" = "$expect" ] || fail "scaled view is $size bytes, expected $expect"

rm -f "$whole" "$floors" "$walls" "$view"
echo "scene_tool: OK"
exit 0
