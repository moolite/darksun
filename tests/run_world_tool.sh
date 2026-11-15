#!/bin/sh
# run_world_tool.sh — end-to-end check for the headless world renderer.
#
# Renders a region twice (with and without the actor layer) and checks both
# PPMs are well formed and differ, so actor drawing is exercised; --list must
# report the world state. Skips when the game data is missing.
set -u

tool="${1:?usage: run_world_tool.sh path/to/dsworld}"
dir="${DARKSUN_SL:-$HOME/Games/DOS/DarkSun/SL/data}"
save="${DARKSUN_SAVE:-$dir}"
tmp="${TMPDIR:-/tmp}"
with="$tmp/dsworld-actors.ppm"
without="$tmp/dsworld-noactors.ppm"
log="$tmp/dsworld.log"
list="$tmp/dsworld-list.txt"

if [ ! -f "$dir/RGN02.GFF" ] || [ ! -f "$dir/SEGOBJEX.GFF" ]; then
    echo "world_tool: SKIP (no game data in $dir)"
    exit 0
fi

if ! "$tool" "$dir" -r 2 -s "$save" -o "$with" >"$log" 2>&1; then
    echo "world_tool: FAIL (render with actors)"
    cat "$log"
    exit 1
fi
if ! "$tool" "$dir" -r 2 -s "$save" -o "$without" --no-actors \
     >>"$log" 2>&1; then
    echo "world_tool: FAIL (render without actors)"
    cat "$log"
    exit 1
fi

# P6 header is 15 bytes; a 320x200 frame is 192000 bytes of RGB
expect=$((15 + 320 * 200 * 3))
for f in "$with" "$without"; do
    size=$(wc -c <"$f" | tr -d ' ')
    if [ "$size" != "$expect" ]; then
        echo "world_tool: FAIL ($f is $size bytes, expected $expect)"
        exit 1
    fi
    if [ "$(head -c 2 "$f")" != "P6" ]; then
        echo "world_tool: FAIL ($f is not a P6 PPM)"
        exit 1
    fi
done

# the actor layer only draws when there is something to draw: a party (or,
# in future, real object data). Without a save the region has no actors.
if printf '%s\n' "$(cat "$tmp/dsworld.log" 2>/dev/null)" >/dev/null; then :; fi
if "$tool" "$dir" -r 2 -s "$save" --list 2>/dev/null | grep -q "(main)"; then
    if cmp -s "$with" "$without"; then
        echo "world_tool: FAIL (the actor layer did not change the frame)"
        exit 1
    fi
else
    echo "world_tool: note: no party in $save, actor-layer diff skipped"
fi

if ! "$tool" "$dir" -r 2 -s "$save" --list >"$list" 2>&1; then
    echo "world_tool: FAIL (--list)"
    cat "$list"
    exit 1
fi
if ! grep -q "^region 2:" "$list" || ! grep -q "objects with sprites:" "$list"; then
    echo "world_tool: FAIL (--list did not report the world)"
    cat "$list"
    exit 1
fi
if [ -n "${DARKSUN_SAVE:-}" ] && ! grep -q "(main)" "$list"; then
    echo "world_tool: FAIL (--list did not report a main character)"
    cat "$list"
    exit 1
fi

rm -f "$with" "$without" "$log" "$list"
echo "world_tool: OK"
exit 0
