#!/bin/sh
# run_bar_hover.sh — icon-only action bar: the hover tooltip names the slot.
#
# Usage: run_bar_hover.sh APP REPLAY
set -u
app="${1:?usage: run_bar_hover.sh APP REPLAY}"
replay="${2:?usage: run_bar_hover.sh APP REPLAY}"
dir="${DARKSUN_SL:-$HOME/Games/DOS/DarkSun/SL/data}"

if [ ! -f "$dir/CHARSAVE.GFF" ] || [ ! -f "$dir/RGN2A.GFF" ]; then
    echo "bar_hover: SKIP (no game data in $dir)"
    exit 0
fi

out=$(DSUN_UI_DEBUG=1 "$app" -p null -d "$dir" --new-game --replay "$replay" 2>&1)
rc=$?
printf '%s\n' "$out"

if [ "$rc" -ne 0 ]; then
    echo "bar_hover: FAIL (exit $rc)"
    exit 1
fi
if ! printf '%s\n' "$out" | grep -q "dsun: bar hover DETONATE"; then
    echo "bar_hover: FAIL (hovering a bar slot did not name the action)"
    exit 1
fi
if ! printf '%s\n' "$out" | grep -q "dsun: bar hover -"; then
    echo "bar_hover: FAIL (the hover did not clear when the pointer left)"
    exit 1
fi

echo "bar_hover: OK"
exit 0
