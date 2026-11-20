#!/bin/sh
# run_explore_cmd.sh — one-shot MOVE command from the icon bar.
#
# Usage: run_explore_cmd.sh APP REPLAY
# The bar click arms MOVE; the next world click queues the short walk and the
# pointer returns to its contextual behaviour.
set -u
app="${1:?usage: run_explore_cmd.sh APP REPLAY}"
replay="${2:?usage: run_explore_cmd.sh APP REPLAY}"
dir="${DARKSUN_SL:-$HOME/Games/DOS/DarkSun/SL/data}"

if [ ! -f "$dir/CHARSAVE.GFF" ] || [ ! -f "$dir/RGN2A.GFF" ]; then
    echo "explore_cmd: SKIP (no game data in $dir)"
    exit 0
fi

out=$(DSUN_CURSOR_DEBUG=1 "$app" -p null -d "$dir" --new-game \
      --replay "$replay" 2>&1)
rc=$?
printf '%s\n' "$out"

if [ "$rc" -ne 0 ]; then
    echo "explore_cmd: FAIL (exit $rc)"
    exit 1
fi
check() {
    if ! printf '%s\n' "$out" | grep -q "$1"; then
        echo "explore_cmd: FAIL (missing: $1)"
        exit 1
    fi
}
check "dsun: action MOVE (armed)"
check "dsun: world click 200,140 command=2"
check "dsun: queue path to"
check "dsun: queue cancel (arrived)"

echo "explore_cmd: OK"
exit 0
