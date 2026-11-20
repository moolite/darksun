#!/bin/sh
# run_mouse_combat.sh — contextual combat pointer (no cursor modes).
#
# Usage: run_mouse_combat.sh APP REPLAY
# Starts the arena fight and hovers/clicks an enemy. The app must report the
# blocked attack cursor (the foe is out of this turn's reach) and route the
# click to that combatant.
set -u
app="${1:?usage: run_mouse_combat.sh APP REPLAY}"
replay="${2:?usage: run_mouse_combat.sh APP REPLAY}"
dir="${DARKSUN_SL:-$HOME/Games/DOS/DarkSun/SL/data}"

if [ ! -f "$dir/RGN2A.GFF" ]; then
    echo "mouse_combat: SKIP (no game data in $dir)"
    exit 0
fi

out=$(DSUN_CURSOR_DEBUG=1 "$app" -p null -d "$dir" \
      --scene arena --replay "$replay" 2>&1)
rc=$?
printf '%s\n' "$out"

if [ "$rc" -ne 0 ]; then
    echo "mouse_combat: FAIL (exit $rc)"
    exit 1
fi

check() {
    if ! printf '%s\n' "$out" | grep -q "$1"; then
        echo "mouse_combat: FAIL (missing: $1)"
        exit 1
    fi
}

check "dsun: action ATTACK (armed)"
check "dsun: attack cursor blocked"
check "dsun: world click .* -> Beast"
check "dsun: action LOOK (armed)"
check "dsun: look Beast: HP"
if printf '%s\n' "$out" | grep -q "dsun: cursor ->"; then
    echo "mouse_combat: FAIL (cursor modes are still active)"
    exit 1
fi

echo "mouse_combat: OK"
exit 0
