#!/bin/sh
set -u
app="${1:?usage: run_new_game_travel.sh APP REPLAY}"
replay="${2:?usage: run_new_game_travel.sh APP REPLAY}"
dir="${DARKSUN_SL:-$HOME/Games/DOS/DarkSun/SL/data}"
log="${TMPDIR:-/tmp}/dsun-new-game-travel.log"
out="${TMPDIR:-/tmp}/dsun-new-game-travel.out"
if [ ! -f "$dir/RGN29.GFF" ] || [ ! -f "$dir/RGN2A.GFF" ]; then
    echo "new_game_travel: SKIP (no game data in $dir)"
    exit 0
fi
if ! "$app" -p null -d "$dir" --new-game -x 3,1716 --replay "$replay" \
    --transcript "$out" >"$log" 2>&1; then
    echo "new_game_travel: FAIL (transition exited unsuccessfully)"
    exit 1
fi
for text in \
    "script resumed and finished" \
    "travel 42 -> 41 at (79,65): master rc=0 steps=144 triggers=132" \
    "campaign: 4 members (main: Garn)" \
    "area trigger -> chunk 137 entry 3397" \
    "script 137 exited after 5 steps"; do
    if ! grep -q "$text" "$log"; then
        echo "new_game_travel: FAIL (missing: $text)"
        exit 1
    fi
done
if ! grep -q "TRAVEL 32766,41" "$out"; then
    echo "new_game_travel: FAIL (party tport missing from transcript)"
    exit 1
fi
echo "new_game_travel: OK"
exit 0
