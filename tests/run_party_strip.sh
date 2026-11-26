#!/bin/sh
# run_party_strip.sh — the party strip selects a new leader.
#
# Usage: run_party_strip.sh APP REPLAY
# After the arena opening, click the third portrait slot (Seneca at x=2,
# y=2*40+16); the app must switch the dynamic main member and log it.
set -u
app="${1:?usage: run_party_strip.sh APP REPLAY}"
replay="${2:?usage: run_party_strip.sh APP REPLAY}"
dir="${DARKSUN_SL:-$HOME/Games/DOS/DarkSun/SL/data}"

if [ ! -f "$dir/CHARSAVE.GFF" ] || [ ! -f "$dir/RGN2A.GFF" ]; then
    echo "party_strip: SKIP (no game data in $dir)"
    exit 0
fi

out=$(DSUN_UI_DEBUG=1 "$app" -p null -d "$dir" --new-game --replay "$replay" 2>&1)
rc=$?
printf '%s\n' "$out"

if [ "$rc" -ne 0 ]; then
    echo "party_strip: FAIL (exit $rc)"
    exit 1
fi
if ! printf '%s\n' "$out" | grep -q "dsun: leader -> Seneca"; then
    echo "party_strip: FAIL (portrait click did not change the leader)"
    exit 1
fi
if ! printf '%s\n' "$out" | grep -q "dsun: action DETONATE"; then
    echo "party_strip: FAIL (action-bar click did not select the power)"
    exit 1
fi
if ! printf '%s\n' "$out" | grep -q "dsun: party view open"; then
    echo "party_strip: FAIL (HUD PARTY button did not open the roster)"
    exit 1
fi
if ! printf '%s\n' "$out" | grep -q "dsun: party strip on"; then
    echo "party_strip: FAIL (party strip never became visible)"
    exit 1
fi
# The strip is a retained UI: once it is on, idle scripts must not toggle it
# (the old context-driven check hid it for a frame on every noorders tick).
if ! printf '%s\n' "$out" |
    awk '/dsun: party strip on/{seen=1; next} seen && /dsun: party strip off/{n++}
         END{exit n ? 1 : 0}'; then
    echo "party_strip: FAIL (strip flickered after becoming visible)"
    exit 1
fi

echo "party_strip: OK"
exit 0
