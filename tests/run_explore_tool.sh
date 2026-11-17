#!/bin/sh
# run_explore_tool.sh — dsexplore's catalog, info and export paths.
#
# Usage: run_explore_tool.sh path/to/dsexplore
# Skips (exit 0) when the game data is not available, like the other tests.
set -u

app="${1:?usage: run_explore_tool.sh APP}"
dir="${DARKSUN_SL:-$HOME/Games/DOS/DarkSun/SL/data}"
out="${TMPDIR:-/tmp}/dsexplore.ppm"

if [ ! -f "$dir/RGN2A.GFF" ] || [ ! -f "$dir/RESOURCE.GFF" ]; then
    echo "explore_tool: SKIP (no game data in $dir)"
    exit 0
fi

check() {
    if ! printf '%s\n' "$1" | grep -q "$2"; then
        echo "explore_tool: FAIL (missing: $2 in: $1)"
        exit 1
    fi
}

# the catalog: the region's decoded assets plus the interface art
list=$("$app" "$dir" --list)
check "$list" "tiles  *230"
check "$list" "RESOURCE bmps  *105"
check "$list" "RESOURCE icons  *292"
check "$list" "palettes  *48"
check "$list" "entries  *5938"

# info
check "$("$app" "$dir" --info bmp:4002)" "bmp 4002 243x47"
check "$("$app" "$dir" --info tile:0)" "tile 0 16x16"

# export: BMP 4002 (the dialogue face) under the verified arena palette
"$app" "$dir" --export bmp:4002 --palette 41 --out "$out" >/dev/null || {
    echo "explore_tool: FAIL (export bmp:4002)"
    exit 1
}
if ! head -2 "$out" | grep -q "P6"; then
    echo "explore_tool: FAIL (not a PPM)"
    exit 1
fi
if ! head -2 "$out" | grep -q "243 47"; then
    echo "explore_tool: FAIL (wrong dimensions)"
    exit 1
fi
# deterministic: a second export is byte-identical
out2="${out}.2"
"$app" "$dir" --export bmp:4002 --palette 41 --out "$out2" >/dev/null
if ! cmp -s "$out" "$out2"; then
    echo "explore_tool: FAIL (export not deterministic)"
    exit 1
fi
# sampled pixels under PAL 41: stone face tones (palette 26 / its shade 13);
# the (1,1) pin also fixes the row order — the file is top-down, proven by a
# pixel-exact match of this art against capture/dsun_007 at (58,6)
hdr=14  # "P6\n243 47\n255\n"
p1=$(tail -c +$((hdr + (1 * 243 + 1) * 3 + 1)) "$out" | head -c 3 | od -An -tu1 | tr -d ' \n')
p2=$(tail -c +$((hdr + (3 * 243 + 120) * 3 + 1)) "$out" | head -c 3 | od -An -tu1 | tr -d ' \n')
check "$p1" "^125125150$"
check "$p2" "^125125150$"

# portraits: GPLDATA PORT chunks, 32x32 through the same decoder (entry_bitmap
# used to decode into the other out-param, leaving this one uninitialised)
"$app" "$dir" --export port:118 --palette 41 --out "$out" >/dev/null || {
    echo "explore_tool: FAIL (export port:118)"
    exit 1
}
if ! head -2 "$out" | grep -q "32 32"; then
    echo "explore_tool: FAIL (wrong portrait dimensions)"
    exit 1
fi

# a region tile with the region's own palette (the auto arm)
"$app" "$dir" --export tile:0 --out "$out" >/dev/null || {
    echo "explore_tool: FAIL (export tile:0)"
    exit 1
}
if ! head -2 "$out" | grep -q "16 16"; then
    echo "explore_tool: FAIL (tile dimensions)"
    exit 1
fi

rm -f "$out" "$out2"
echo "explore_tool: OK"
exit 0
