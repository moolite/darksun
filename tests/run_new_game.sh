#!/bin/sh
set -u
app="${1:?usage: run_new_game.sh APP REPLAY}"
replay="${2:?usage: run_new_game.sh APP REPLAY}"
dir="${DARKSUN_SL:-$HOME/Games/DOS/DarkSun/SL/data}"
log="${TMPDIR:-/tmp}/dsun-new-game.log"
out="${TMPDIR:-/tmp}/dsun-new-game.out"
if [ ! -f "$dir/CHARSAVE.GFF" ] || [ ! -f "$dir/RGN2A.GFF" ]; then
    echo "new_game: SKIP (no game data in $dir)"
    exit 0
fi
if ! "$app" -p null -d "$dir" --new-game --replay "$replay" \
    --transcript "$out" >"$log" 2>&1; then
    echo "new_game: FAIL (startup exited unsuccessfully)"
    exit 1
fi
for text in \
    "new game: 4 CHARSAVE templates" \
    "party: 4 members (main: Garn)" \
    "master 99: rc=0 steps=36" \
    "master 42: rc=0 steps=115" \
    "triggers: 45" \
    "idle trigger -> chunk 2 entry 1" \
    "arena bout: 4 party vs 3 foes, focus=-296" \
    "script resumed and finished"; do
    if ! grep -q "$text" "$log"; then
        echo "new_game: FAIL (missing: $text)"
        exit 1
    fi
done
if ! grep -q "Do not worry" "$out" || ! grep -q "Garn" "$out" ||
    ! grep -q "Gladiators: Step forward" "$out"; then
    echo "new_game: FAIL (opening transcript incomplete)"
    exit 1
fi
if grep -q "ENDCLOSE" "$out"; then
    echo "new_game: FAIL (dialogue controls leaked into visible text)"
    exit 1
fi
if ! grep -q "SIGNAL.*1	14	k1 c14 -2059" "$out"; then
    echo "new_game: FAIL (arena bout request missing)"
    exit 1
fi
if ! grep -q "SIGNAL.*1	5	k1 c5 -2059" "$out" ||
    ! grep -q "SIGNAL.*1	11	k1 c11 -2059 30 21" "$out"; then
    echo "new_game: FAIL (arena gate did not open)"
    exit 1
fi
echo "new_game: OK"
exit 0
