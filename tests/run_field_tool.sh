#!/bin/sh
# run_field_tool.sh — end-to-end check for the field resolver CLI.
# Skips when the object data is missing.
set -u

tool="${1:?usage: run_field_tool.sh path/to/dsfield}"
dir="${DARKSUN_SL:-$HOME/Games/DOS/DarkSun/SL/data}"

if [ ! -f "$dir/SEGOBJEX.GFF" ] && [ ! -f "$dir/OBJEX.GFF" ]; then
    echo "field_tool: SKIP (no SEGOBJEX/OBJEX in $dir)"
    exit 0
fi

fail() {
    echo "field_tool: FAIL ($1)"
    shift
    [ "$#" -gt 0 ] && printf '%s\n' "$@"
    exit 1
}

out=$("$tool" "$dir" --object 5 --fields 0 2>&1) || fail "resolve" "$out"
printf '%s\n' "$out" | grep -q "^object 5 (RDFF len [0-9]*)" ||
    fail "resolve output" "$out"
printf '%s\n' "$out" | grep -q -- "-> [0-9-][0-9]*$" ||
    fail "resolve did not print a value" "$out"

chain=$("$tool" "$dir" --object 5 --fields 0:2 2>&1) || fail "chain" "$chain"
printf '%s\n' "$chain" | grep -q "0x00 0x02 ->" ||
    fail "chain output" "$chain"

rec=$("$tool" "$dir" --object 5 --record 2>&1) || fail "record" "$rec"
printf '%s\n' "$rec" | grep -q "^record 5: len=[0-9][0-9]*$" ||
    fail "record header" "$rec"

name=$("$tool" "$dir" --object 5 --string 2>&1) || fail "string" "$name"
printf '%s\n' "$name" | grep -q '^object 5 name: "Wyvern Master"$' ||
    fail "string name" "$name"
name16=$("$tool" "$dir" --object 40 --string 2>&1) ||
    fail "string16" "$name16"
printf '%s\n' "$name16" |
    grep -q '^object 40 name: "Cheee-smak-tunk!"$' ||
    fail "16-char name (no terminator)" "$name16"

missing=$("$tool" "$dir" --object 999999 --fields 0 2>&1) ||
    fail "missing" "$missing"
printf '%s\n' "$missing" | grep -q "^object 999999: unresolved" ||
    fail "missing object should be unresolved" "$missing"

# RDFF 8 is a short record, so field 200 is past its end
far=$("$tool" "$dir" --object 8 --fields 200 2>&1) || fail "far" "$far"
printf '%s\n' "$far" | grep -q "field beyond the record" ||
    fail "out-of-range field should be flagged" "$far"

echo "field_tool: OK"
exit 0
