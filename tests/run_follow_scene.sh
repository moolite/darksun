#!/bin/sh
# run_follow_scene.sh — the party trails the leader without sharing tiles.
#
# Usage: run_follow_scene.sh APP REPLAY
# Walks the arena party away from the gate and back so the leader crosses the
# followers' tiles, then checks the DSUN_PARTY_DEBUG dump of the last follow
# tick: every living member must be on a distinct tile.
set -u
app="${1:?usage: run_follow_scene.sh APP REPLAY}"
replay="${2:?usage: run_follow_scene.sh APP REPLAY}"
dir="${DARKSUN_SL:-$HOME/Games/DOS/DarkSun/SL/data}"

if [ ! -f "$dir/RGN2A.GFF" ] || [ ! -f "$dir/GPLDATA.GFF" ]; then
    echo "follow_scene: SKIP (no game data in $dir)"
    exit 0
fi

out=$(DSUN_PARTY_DEBUG=1 "$app" -p null -d "$dir" --scene arena \
      --replay "$replay" 2>&1)
rc=$?
printf '%s\n' "$out"

if [ "$rc" -ne 0 ]; then
    echo "follow_scene: FAIL (exit $rc)"
    exit 1
fi
if ! printf '%s\n' "$out" | grep -q "dsun: follow trail "; then
    echo "follow_scene: FAIL (no follow tick ran)"
    exit 1
fi
party=$(printf '%s\n' "$out" | grep "dsun: party .* at (" | tail -n 4)
n=$(printf '%s\n' "$party" | grep -c " at (")
distinct=$(printf '%s\n' "$party" | sed -n 's/.* at (\([^)]*\)).*/\1/p' |
           sort -u | wc -l)
if [ "$n" -lt 2 ] || [ "$distinct" -ne "$n" ]; then
    echo "follow_scene: FAIL ($distinct distinct tiles for $n members)"
    exit 1
fi

echo "follow_scene: OK"
exit 0
