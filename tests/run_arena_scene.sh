#!/bin/sh
# run_arena_scene.sh — end-to-end check for the arena scene bootstrap.
#
# Usage: run_arena_scene.sh path/to/dsun
# Skips (exit 0) when the game data is not available, like the other tests.
set -u

app="${1:?usage: run_arena_scene.sh path/to/dsun}"
dir="${DARKSUN_SL:-$HOME/Games/DOS/DarkSun/SL/data}"
ppm="${TMPDIR:-/tmp}/dsun-arena-scene.ppm"

if [ ! -f "$dir/RGN2A.GFF" ] || [ ! -f "$dir/GPLDATA.GFF" ]; then
    echo "arena_scene: SKIP (no game data in $dir)"
    exit 0
fi

out=$(ENGINE_NULL_OUT="$ppm" "$app" -p null -d "$dir" --scene arena 2>&1)
rc=$?
rm -f "$ppm"

printf '%s\n' "$out"

if [ "$rc" -ne 0 ]; then
    echo "arena_scene: FAIL (exit $rc)"
    exit 1
fi

check() {
    if ! printf '%s\n' "$out" | grep -q "$1"; then
        echo "arena_scene: FAIL (missing: $1)"
        exit 1
    fi
}

# the region's entity placements became world objects
check "dsun: region 42: 103 objects"
# the no-save fixture is used and the main character is placed at the door
check "dsun: party: 4 members"
check "dsun: scene arena entry: (31,20)"
# the opening beat is registered as an idle trigger and runs by itself
check "dsun: idle trigger -> chunk 2 entry 1"
check "dsun: script 2 exited"
# the intro's name operand (obj 0x8025 = arena slot 37, bound to the main
# party member) is asserted by replay_arena's golden: "Do not worry,
# Gerakis." matches the original game's live output.

echo "arena_scene: OK"
exit 0
