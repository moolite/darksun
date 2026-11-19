#!/bin/sh
# run_explore_queue.sh — click-to-walk queues a short path.
#
# Usage: run_explore_queue.sh APP REPLAY
set -u
app="${1:?usage: run_explore_queue.sh APP REPLAY}"
replay="${2:?usage: run_explore_queue.sh APP REPLAY}"
dir="${DARKSUN_SL:-$HOME/Games/DOS/DarkSun/SL/data}"

if [ ! -f "$dir/RGN2A.GFF" ]; then
    echo "explore_queue: SKIP (no game data in $dir)"
    exit 0
fi

out=$("$app" -p null -d "$dir" --scene arena --replay "$replay" 2>&1)
rc=$?
printf '%s\n' "$out"

if [ "$rc" -ne 0 ]; then
    echo "explore_queue: FAIL (exit $rc)"
    exit 1
fi
if ! printf '%s\n' "$out" | grep -q "dsun: queue path to"; then
    echo "explore_queue: FAIL (no queued path)"
    exit 1
fi
if ! printf '%s\n' "$out" | grep -q "dsun: queue cancel (arrived)"; then
    echo "explore_queue: FAIL (the queued walk did not finish)"
    exit 1
fi
n=$(printf '%s\n' "$out" | grep -c "dsun: queue step")
if [ "$n" -lt 2 ]; then
    echo "explore_queue: FAIL (only $n queued steps)"
    exit 1
fi

echo "explore_queue: OK"
exit 0
