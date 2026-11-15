#!/bin/sh
# run_trig_tool.sh — end-to-end check for the trigger lister/dispatcher.
#
# Registers region 2's MAS master script and checks the CLI reports the
# trigger table, an area trigger for a known tile, and entity triggers per
# event. Skips when the game data is missing.
set -u

tool="${1:?usage: run_trig_tool.sh path/to/dstrig}"
dir="${DARKSUN_SL:-$HOME/Games/DOS/DarkSun/SL/data}"
tmp="${TMPDIR:-/tmp}"

if [ ! -f "$dir/GPLDATA.GFF" ]; then
    echo "trig_tool: SKIP (no GPLDATA in $dir)"
    exit 0
fi

fail() {
    echo "trig_tool: FAIL ($1)"
    shift
    [ "$#" -gt 0 ] && printf '%s\n' "$@"
    exit 1
}

count=$("$tool" "$dir" -r 2 --count 2>&1) || fail "--count" "$count"
printf '%s\n' "$count" | grep -q "^region 2: [0-9][0-9]* triggers$" ||
    fail "--count output" "$count"
n=$(printf '%s\n' "$count" | sed 's/.*: \([0-9]*\) triggers/\1/')
[ "$n" -gt 0 ] || fail "no triggers registered" "$count"

list=$("$tool" "$dir" -r 2 --list 2>&1) || fail "--list" "$list"
lines=$(printf '%s\n' "$list" | grep -c "kind=")
[ "$lines" = "$n" ] || fail "--list line count ($lines vs $n)" "$list"

area=$("$tool" "$dir" -r 2 --enter 61,104 2>&1) || fail "--enter" "$area"
printf '%s\n' "$area" | grep -q "^enter (61,104): kind=6a " ||
    fail "--enter (61,104) did not match the 0x6a box" "$area"
printf '%s\n' "$area" | grep -q "chunk=76" ||
    fail "--enter did not report the box's chunk" "$area"

talk=$("$tool" "$dir" -r 2 --object -322 --event talk 2>&1) ||
    fail "--object talk" "$talk"
printf '%s\n' "$talk" | grep -q "^talk -322: kind=6e " ||
    fail "talk -322 did not match" "$talk"
printf '%s\n' "$talk" | grep -q "chunk=59" ||
    fail "talk -322 did not report its chunk" "$talk"

look=$("$tool" "$dir" -r 2 --object -322 --event look 2>&1) ||
    fail "--object look" "$look"
printf '%s\n' "$look" | grep -q "^look -322: none$" ||
    fail "look -322 should have no trigger" "$look"

missing=$("$tool" "$dir" -r 2 --enter 0,0 2>&1) || fail "--enter 0,0" "$missing"
printf '%s\n' "$missing" | grep -q "^enter (0,0): none$" ||
    fail "--enter 0,0 should have no trigger" "$missing"

echo "trig_tool: OK ($n triggers)"
exit 0
