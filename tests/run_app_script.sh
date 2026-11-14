#!/bin/sh
# run_app_script.sh — end-to-end check: the app runs a GPL chunk headlessly,
# steps its context on the result, and renders frames.
#
# Usage: run_app_script.sh path/to/dsun
# Skips (exit 0) when the game data is not available, like the data-dependent
# C tests.
set -u

app="${1:?usage: run_app_script.sh path/to/dsun}"
dir="${DARKSUN_SL:-$HOME/Games/DOS/DarkSun/SL/data}"
ppm="${TMPDIR:-/tmp}/dsun-app-script.ppm"

if [ ! -f "$dir/RGN02.GFF" ] || [ ! -f "$dir/GPLDATA.GFF" ]; then
    echo "app_script: SKIP (no game data in $dir)"
    exit 0
fi

out=$(ENGINE_NULL_OUT="$ppm" "$app" -p null -d "$dir" -r 2 -x 8,1 2>&1)
rc=$?
rm -f "$ppm"

printf '%s\n' "$out"

if [ "$rc" -ne 0 ]; then
    echo "app_script: FAIL (exit $rc)"
    exit 1
fi
if ! printf '%s\n' "$out" | grep -q "dsun: script 8 exited"; then
    echo "app_script: FAIL (script 8 did not exit cleanly)"
    exit 1
fi
if ! printf '%s\n' "$out" | grep -q "dsun: party:"; then
    echo "app_script: FAIL (party was not loaded)"
    exit 1
fi
if ! printf '%s\n' "$out" | grep -q "dsun: region 2:"; then
    echo "app_script: FAIL (region 2 was not loaded)"
    exit 1
fi

echo "app_script: OK"
exit 0
