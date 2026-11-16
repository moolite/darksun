#!/bin/sh
# run_debug_snapshot.sh — the debug console snapshot reports the live state.
#
# Usage: run_debug_snapshot.sh path/to/dsun REPLAY_SCRIPT
# Runs the arena-master dialogue without answering its menu, so the final
# snapshot shows a suspended script and the open MENU panel. The same lines
# are what the Nuklear overlay displays in the SDL3 build.
set -u

app="${1:?usage: run_debug_snapshot.sh APP REPLAY}"
replay="${2:?usage: run_debug_snapshot.sh APP REPLAY}"
dir="${DARKSUN_SL:-$HOME/Games/DOS/DarkSun/SL/data}"
out="${TMPDIR:-/tmp}/dsun-debug-snapshot.out"

if [ ! -f "$dir/RGN2A.GFF" ] || [ ! -f "$dir/GPLDATA.GFF" ]; then
    echo "debug_snapshot: SKIP (no game data in $dir)"
    exit 0
fi

"$app" -p null -d "$dir" --scene arena -x 4,1 --debug --replay "$replay" \
    --transcript "$out" >/dev/null 2>&1
rc=$?

if [ "$rc" -ne 0 ]; then
    echo "debug_snapshot: FAIL (exit $rc)"
    exit 1
fi

check() {
    if ! grep -q "$1" "$out"; then
        echo "debug_snapshot: FAIL (missing: $1)"
        grep '^DEBUG' "$out" | head -20
        exit 1
    fi
}

check 'DEBUG.*scene: arena region=0x2A'
check 'DEBUG.*context: dialogue'
check 'DEBUG.*script: chunk=4 entry=1'
check 'DEBUG.*SUSPENDED'
check 'DEBUG.*ui: top=MENU'
check 'DEBUG.*panels: menu=1'
check 'DEBUG.*world: objects='
check 'DEBUG.*party HP:'
check 'DEBUG.*signals:'

echo "debug_snapshot: OK"
exit 0
