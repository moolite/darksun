#!/bin/sh
# run_replay_branch.sh — the arena-master dialogue takes the chosen branch.
#
# Usage: run_replay_branch.sh path/to/dsun FIRST_SCRIPT SECOND_SCRIPT
# Runs GPL 4 twice with different menu answers and requires both transcripts
# to succeed, differ, and contain the corresponding choice text.
set -u

app="${1:?usage: run_replay_branch.sh APP FIRST SECOND}"
first="${2:?usage: run_replay_branch.sh APP FIRST SECOND}"
second="${3:?usage: run_replay_branch.sh APP FIRST SECOND}"
dir="${DARKSUN_SL:-$HOME/Games/DOS/DarkSun/SL/data}"
out1="${TMPDIR:-/tmp}/dsun-branch-first.out"
out2="${TMPDIR:-/tmp}/dsun-branch-second.out"

if [ ! -f "$dir/RGN2A.GFF" ] || [ ! -f "$dir/GPLDATA.GFF" ]; then
    echo "replay_branch: SKIP (no game data in $dir)"
    exit 0
fi

"$app" -p null -d "$dir" --scene arena -x 4,1 --replay "$first" \
    --transcript "$out1" >/dev/null 2>&1
rc1=$?
"$app" -p null -d "$dir" --scene arena -x 4,1 --replay "$second" \
    --transcript "$out2" >/dev/null 2>&1
rc2=$?

if [ "$rc1" -ne 0 ] || [ "$rc2" -ne 0 ]; then
    echo "replay_branch: FAIL (exit $rc1/$rc2)"
    exit 1
fi
if cmp -s "$out1" "$out2"; then
    echo "replay_branch: FAIL (choices produced the same transcript)"
    exit 1
fi
if ! grep -q "Bravery comes easily from behind" "$out1"; then
    echo "replay_branch: FAIL (first choice text missing)"
    exit 1
fi
if ! grep -q "You need to learn respect" "$out1"; then
    echo "replay_branch: FAIL (first NPC response missing)"
    exit 1
fi
if ! grep -q "I spit in the face of Tectuktitlay" "$out2"; then
    echo "replay_branch: FAIL (second choice text missing)"
    exit 1
fi
if ! grep -q "Be careful, gladiator" "$out2"; then
    echo "replay_branch: FAIL (second NPC response missing)"
    exit 1
fi

if [ "$#" -ge 3 ]; then
    pointer="$3"
    out3="${TMPDIR:-/tmp}/dsun-branch-pointer.out"
    "$app" -p null -d "$dir" --scene arena -x 4,1 --replay "$pointer" \
        --transcript "$out3" >/dev/null 2>&1
    if [ "$?" -ne 0 ] || ! grep -q "I spit in the face of Tectuktitlay" "$out3" ||
        ! grep -q "Be careful, gladiator" "$out3"; then
        echo "replay_branch: FAIL (pointer choice did not take its branch)"
        exit 1
    fi
fi

echo "replay_branch: OK"
exit 0
