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
    "arena bout: 5 party vs 3 foes, focus=-296" \
    "camera pan (" \
    "camera pan complete" \
    "script resumed and finished"; do
    if ! grep -q "$text" "$log"; then
        echo "new_game: FAIL (missing: $text)"
        exit 1
    fi
done
if ! grep -q 'end gate holds on "Gladiators: Step forward, into the arena!' "$log"; then
    echo "new_game: FAIL (post-bout dialogue missing)"
    exit 1
fi
if ! grep -q "arena bout stage: Celgor (28,29), rampager (34,29), sligs (34,27)/(34,31)" "$log"; then
    echo "new_game: FAIL (bout not staged on the arena platform)"
    exit 1
fi
# the bout is paced by the presentation timeline: the caster acts first,
# then each hit is shown with the hit art and a damage label
if ! grep -q "dsun: fx cast -296 spell 28" "$log"; then
    echo "new_game: FAIL (Celgor's cast was not shown on the timeline)"
    exit 1
fi
if ! grep -q "dsun: fx: hit art BMP 5014, 5 damage icon(s)" "$log"; then
    echo "new_game: FAIL (hit animation art did not load)"
    exit 1
fi
hits=$(grep -c "dsun: fx hit" "$log")
if [ "${hits:-0}" -lt 3 ]; then
    echo "new_game: FAIL (expected 3 paced hits, got ${hits:-0})"
    exit 1
fi
if [ "$(grep -c "dsun: fx fall" "$log")" -lt 3 ]; then
    echo "new_game: FAIL (falls not shown on the timeline)"
    exit 1
fi
# the beats must be spread over wall-clock time, not all in one frame
cast_ms=$(sed -n 's/.*dsun: fx cast -296 .* at \([0-9]*\)ms/\1/p' "$log" | head -1)
last_ms=$(sed -n 's/.*dsun: fx hit .* at \([0-9]*\)ms/\1/p' "$log" | tail -1)
if [ -z "$cast_ms" ] || [ -z "$last_ms" ] || [ $((last_ms - cast_ms)) -lt 1000 ]; then
    echo "new_game: FAIL (the bout was not paced over time)"
    exit 1
fi
if ! grep -q "arena bout cleanup: 4 actors removed" "$log"; then
    echo "new_game: FAIL (bout actors not cleaned up)"
    exit 1
fi
if grep -q "ENDCLOSE" "$out"; then
    echo "new_game: FAIL (dialogue controls leaked into visible text)"
    exit 1
fi
if ! grep -q "camera pan complete" "$log" ||
    ! grep -q "arena gate open requested" "$log" ||
    ! grep -q "arena gate collision cleared" "$log"; then
    echo "new_game: FAIL (arena gate did not open)"
    exit 1
fi
echo "new_game: OK"
exit 0
