#!/bin/sh
# run_fight_scene.sh — the arena encounter resolves headlessly.
#
# Usage: run_fight_scene.sh path/to/dsun
# `--fight` starts the encounter immediately and auto-plays it; the test
# requires a deterministic victory. Defeat is covered by test_combat.
set -u

app="${1:?usage: run_fight_scene.sh APP}"
dir="${DARKSUN_SL:-$HOME/Games/DOS/DarkSun/SL/data}"

if [ ! -f "$dir/RGN2A.GFF" ] || [ ! -f "$dir/GPLDATA.GFF" ]; then
    echo "fight_scene: SKIP (no game data in $dir)"
    exit 0
fi

out=$("$app" -p null -d "$dir" --scene arena --fight 2>&1)
rc=$?
printf '%s\n' "$out"

if [ "$rc" -ne 0 ]; then
    echo "fight_scene: FAIL (exit $rc)"
    exit 1
fi
if ! printf '%s\n' "$out" | grep -q "dsun: combat: Combat! 4 party vs 2 foes."; then
    echo "fight_scene: FAIL (combat did not start with 4 vs 2)"
    exit 1
fi
if ! printf '%s\n' "$out" | grep -q "dsun: combat result: victory after"; then
    echo "fight_scene: FAIL (no victory)"
    exit 1
fi
if ! printf '%s\n' "$out" | grep -q "dsun: combat: .* falls\."; then
    echo "fight_scene: FAIL (no combatant died)"
    exit 1
fi
# the whole party is split onto the field and the foes stage in view
if [ "$(printf '%s\n' "$out" | grep -c 'dsun: combat stage: party ')" -ne 4 ]; then
    echo "fight_scene: FAIL (party not split into four actors)"
    exit 1
fi
if [ "$(printf '%s\n' "$out" | grep -c 'dsun: combat stage: foe ')" -ne 2 ]; then
    echo "fight_scene: FAIL (foes not staged)"
    exit 1
fi
if printf '%s\n' "$out" | grep 'dsun: combat stage:' | grep -q '(0,0)'; then
    echo "fight_scene: FAIL (actor left at the map corner)"
    exit 1
fi

echo "fight_scene: OK"
exit 0
