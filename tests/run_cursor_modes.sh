#!/bin/sh
# run_cursor_modes.sh — combat mouse UI: mode cycle and attack cursor.
#
# Usage: run_cursor_modes.sh APP REPLAY
# Starts the arena fight, cycles the cursor with the right button
# (walk -> attack -> look -> walk), selects ATTACK on the action bar and
# hovers an enemy. The app must report the mode changes, the action pick and
# the blocked attack cursor (the enemy is out of reach for this turn).
set -u
app="${1:?usage: run_cursor_modes.sh APP REPLAY}"
replay="${2:?usage: run_cursor_modes.sh APP REPLAY}"
dir="${DARKSUN_SL:-$HOME/Games/DOS/DarkSun/SL/data}"

if [ ! -f "$dir/RGN2A.GFF" ]; then
    echo "cursor_modes: SKIP (no game data in $dir)"
    exit 0
fi

out=$(DSUN_CURSOR_DEBUG=1 "$app" -p null -d "$dir" \
      --scene arena --replay "$replay" 2>&1)
rc=$?
printf '%s\n' "$out"

if [ "$rc" -ne 0 ]; then
    echo "cursor_modes: FAIL (exit $rc)"
    exit 1
fi

check() {
    if ! printf '%s\n' "$out" | grep -q "$1"; then
        echo "cursor_modes: FAIL (missing: $1)"
        exit 1
    fi
}

check "dsun: cursor -> ATTACK"
check "dsun: cursor -> LOOK"
check "dsun: cursor -> WALK"
check "dsun: action ATTACK"
check "dsun: attack cursor blocked"
check "dsun: world click"

echo "cursor_modes: OK"
exit 0
