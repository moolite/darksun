#!/bin/sh
# run_script_fight_scene.sh — the arena fight runs through the GPL scripts.
#
# Usage: run_script_fight_scene.sh path/to/dsun
# `--scriptfight` walks the gladiator sequence the way the scripts drive it:
# the mobilization handlers (chunk 3 @374, fired as the attacktriggers the
# party's strikes cause) read the combatant fields, hunt and arm the inlos
# fight triggers; chunk 74 @89 resolves the fight through the `fight`
# opcode; chunk 74 @135/171 print the award with the party names (field
# 0x13 of the bound combatant slots). The native sim only resolves the
# `fight` opcode's hostile set.
set -u

app="${1:?usage: run_script_fight_scene.sh APP}"
dir="${DARKSUN_SL:-$HOME/Games/DOS/DarkSun/SL/data}"
ppm="${TMPDIR:-/tmp}/dsun-scriptfight.ppm"
transcript="${TMPDIR:-/tmp}/dsun-scriptfight.txt"

if [ ! -f "$dir/RGN2A.GFF" ] || [ ! -f "$dir/GPLDATA.GFF" ]; then
    echo "scriptfight_scene: SKIP (no game data in $dir)"
    exit 0
fi

out=$(ENGINE_NULL_OUT="$ppm" "$app" -p null -d "$dir" --scene arena \
      --scriptfight --transcript "$transcript" 2>&1)
rc=$?
rm -f "$ppm"

printf '%s\n' "$out"

if [ "$rc" -ne 0 ]; then
    echo "scriptfight_scene: FAIL (exit $rc)"
    exit 1
fi

check() {
    if ! printf '%s\n' "$out" | grep -q "$1"; then
        echo "scriptfight_scene: FAIL (missing: $1)"
        exit 1
    fi
}

# the intro announcement ran first (the idle trigger still owns the opening)
check "dsun: idle trigger -> chunk 2 entry 1"
# the gladiators stepped onto the floor and three strikes ran the handlers
check "dsun: scriptfight: gladiators forward: 4 on the floor"
check "scriptfight: strike -> chunk 3 entry 374"
# the fight resolved through the fight opcode's wrapper (chunk 74 @89)
check "los trigger inlos chunk 74 entry 89"
check "dsun: scriptfight: fight opcode: 4 party vs 2 foes"
check "dsun: scriptfight: combat result: victory after"
# the award entries printed through the bound combatant slots
check "scriptfight: award all -> chunk 74 entry 135"
check "scriptfight: award one -> chunk 74 entry 171"
# the flow completed end to end
check "dsun: scriptfight: done: 3 strikes, fight resolved, 2 award entries"

# the award texts reached the console, with the party member's name read
# through field 0x13 (the binding the intro established)
for t in "Each party member" "receives" "experience points"; do
    if ! grep -q "$t" "$transcript" 2>/dev/null; then
        echo "scriptfight_scene: FAIL (transcript missing: $t)"
        exit 1
    fi
done
if ! grep -q "Gerakis receives" "$transcript" 2>/dev/null; then
    echo "scriptfight_scene: FAIL (transcript missing the field 0x13 name)"
    exit 1
fi

# the combatant fields were actually read (0x48 targets, 0x49 psp, 0x13 names)
if ! printf '%s\n' "$out" | grep -qE "dsun: field reads: [1-9]"; then
    echo "scriptfight_scene: FAIL (no field reads)"
    exit 1
fi

rm -f "$transcript"
echo "scriptfight_scene: OK"
exit 0
