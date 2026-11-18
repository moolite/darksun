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
check "$list" "entries  *6155"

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

# scripts: GPLDATA GPL chunks list, and the three text forms agree with
# the reference tools (bodies byte-equal; --info prepends its own header)
bindir=$(dirname "$app")
list=$("$app" "$dir" --list)
check "$list" "gpl scripts *217"
txt="${TMPDIR:-/tmp}/dsexplore-gpl.txt"
"$app" "$dir" --info gpl:9 --script-format sexp > "$txt"
tail -n +2 "$txt" > "${txt}.1"
"$bindir/gplast" dump "$dir/GPLDATA.GFF" 9 > "${txt}.2"
if ! cmp -s "${txt}.1" "${txt}.2"; then
    echo "explore_tool: FAIL (sexp form != gplast dump)"
    exit 1
fi
"$app" "$dir" --info gpl:9 --script-format disasm > "$txt"
tail -n +2 "$txt" > "${txt}.1"
"$bindir/gpldis" "$dir/GPLDATA.GFF" 9 > "${txt}.2"
tail -n +2 "${txt}.2" > "${txt}.3"
if ! cmp -s "${txt}.1" "${txt}.3"; then
    echo "explore_tool: FAIL (disasm form != gpldis)"
    exit 1
fi
# raw-shape chunks: these kept undecodable bytes that once crashed the
# BASIC writer (NULL parameters in the CALL case)
for gid in 7 22 189; do
    "$app" "$dir" --info gpl:$gid >/dev/null || {
        echo "explore_tool: FAIL (--info gpl:$gid)"
        exit 1
    }
done
# the default (BASIC-like) form carries the structured constructs
basic=$("$app" "$dir" --info gpl:9)
check "$basic" 'IF (.*) THEN'
check "$basic" "REQUEST 5, -2002, 0, 0"
check "$basic" 'PRINT 115, "Stop!'
check "$basic" "END IF"
# export writes the same bytes --info prints (minus the header)
"$app" "$dir" --export gpl:9 --script-format basic --out "$txt" >/dev/null || {
    echo "explore_tool: FAIL (export gpl:9)"
    exit 1
}
if ! head -2 "$txt" | grep -q "^END$"; then
    echo "explore_tool: FAIL (gpl export missing listing)"
    exit 1
fi

# layout shots: the unloaded selector and a script listing preview run
# under the dummy video driver (no display needed in CI)
sh1="${TMPDIR:-/tmp}/dsexplore-sel.bmp"
sh2="${TMPDIR:-/tmp}/dsexplore-gpl.bmp"
SDL_VIDEODRIVER=dummy ENGINE_SDL_HIDDEN=1 "$app" "$dir" --shot "$sh1" >/dev/null || {
    echo "explore_tool: FAIL (selector shot)"
    exit 1
}
if [ ! -s "$sh1" ]; then
    echo "explore_tool: FAIL (selector shot empty)"
    exit 1
fi
SDL_VIDEODRIVER=dummy ENGINE_SDL_HIDDEN=1 "$app" "$dir" --shot "$sh2" \
    --region 2A --select gpl:9 >/dev/null || {
    echo "explore_tool: FAIL (gpl preview shot)"
    exit 1
}
if [ ! -s "$sh2" ]; then
    echo "explore_tool: FAIL (gpl preview shot empty)"
    exit 1
fi

rm -f "$out" "$out2" "$txt" "$txt".1 "$txt".2 "$txt".3 "$sh1" "$sh2"
echo "explore_tool: OK"
exit 0
