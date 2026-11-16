#!/bin/sh
# run_replay_arena.sh — deterministic arena-scene replay.
#
# Usage: run_replay_arena.sh path/to/dsun INPUT_SCRIPT GOLDEN_TRANSCRIPT
# Runs the opening scene headlessly with scripted input and compares the
# transcript (console text + signal log) byte-for-byte.
set -u

app="${1:?usage: run_replay_arena.sh APP SCRIPT GOLDEN}"
script="${2:?usage: run_replay_arena.sh APP SCRIPT GOLDEN}"
golden="${3:?usage: run_replay_arena.sh APP SCRIPT GOLDEN}"
dir="${DARKSUN_SL:-$HOME/Games/DOS/DarkSun/SL/data}"
out="${TMPDIR:-/tmp}/dsun-replay-arena.out"

if [ ! -f "$dir/RGN2A.GFF" ] || [ ! -f "$dir/GPLDATA.GFF" ]; then
    echo "replay_arena: SKIP (no game data in $dir)"
    exit 0
fi

"$app" -p null -d "$dir" --scene arena --replay "$script" \
    --transcript "$out" >/dev/null 2>&1
rc=$?

if [ "$rc" -ne 0 ]; then
    echo "replay_arena: FAIL (exit $rc)"
    exit 1
fi
if ! cmp -s "$golden" "$out"; then
    echo "replay_arena: FAIL (transcript differs)"
    diff -u "$golden" "$out" | head -40
    exit 1
fi

echo "replay_arena: OK"
exit 0
