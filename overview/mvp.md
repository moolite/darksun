---
title: MVP — the arena scene, start to finish
---

# MVP — the arena scene, start to finish

**Goal.** Play *Shattered Lands*' opening scene end to end from the shipped
data: the arena intro script runs on scene entry, the player can walk the
arena and talk to its people, the dialogue menus actually branch on the
player's choice, the first arena fight is played out with a minimal but real
combat loop, and the scene resolves on victory or defeat. Character creation,
saving and everything past the first fight are **not** part of this
milestone.

## The scene, identified in the data

The opening is the arena, **region `0x2A`**, driven by its MAS master script
(`MAS 42`, 25 triggers). Evidence is reproducible with the existing tools:

```
build/dstrig ~/Games/DOS/DarkSun/SL/data -r 2A --list
build/gplrun ~/Games/DOS/DarkSun/SL/data/GPLDATA.GFF 2 1
build/gplrun ~/Games/DOS/DarkSun/SL/data/GPLDATA.GFF 4 1
```

| trigger | target | script | what it is |
|---|---|---|---|
| `0x6F` noorders | object `-2059` | `GPL 2` entry 1 | the announcer's opening speech |
| `0x6E` talk | object `-1203` | `GPL 4` entry 1 | "What do you have to say for yourself, gladiator?" |
| `0x65` attack | `-2600`, `-1203`, `-318`, `-1202`, `-229`, `-87` | `GPL 3`, `GPL 5` | the fight and its guard reactions |
| `0x70` usewith | `-319`, `-318`, `-1202` | `GPL 5` | use-object reactions |
| `0x66` look | `-2600`, `-1258` | `GPL 5` | look descriptions |
| `0x68`/`0x6A` area | six tiles/lines | `GPL 3`, `GPL 5` | doors and arena exits |

`GPL 2` in the VM already produces the whole opening announcement:

> This day the mage Celgor will battle a fearsome rampager.
> Watch and enjoy!
> Do not worry, *&lt;name&gt;*. Your turn will come soon. Stand back and watch
> the battle.
> … Gladiators: Step forward, into the arena!

`-2059` is the arena **Door** placement (tile 31,21), not the party leader.
The idle trigger is registered on that door, so the MVP fires idle triggers
once when the scene starts. The announcement's name comes from a field read
in `GPL 2` (PC `0x2599`); the current resolver leaves it blank.

## Status (2026-11-18)

The slice is implemented and covered by headless tests (36/36 in `ctest`):

```
build/dsun -p null --scene arena                     # scene + opening intro
build/dsun -p null --scene arena --fight             # 4-vs-2 combat, auto-run
build/dsun -p null --scene arena -x 4,1 \
    --replay tests/scenes/branch_first.txt --transcript out.txt
```

- `arena_scene`: region 0x2A, 103 entity placements, fixture party, entry
  (31,20), idle intro `GPL 2` runs.
- `replay_arena`: the console + signal transcript
  (`tests/scenes/arena.golden`) is byte-identical on repeat runs.
- `replay_branch`: keyboard and pointer runs select available responses and
  assert the NPC's actual follow-up text ("Release more monsters" vs the
  blasphemer warning), not merely the echoed choice. The arena master exposes
  five responses after the `0x16` variable-write fix.
- `fight_scene`: `--fight` resolves the 4-vs-2 encounter in a deterministic
  victory; `test_combat` also covers a forced defeat.
- **Debug console**: `F1`/backquote or `--debug` opens a Nuklear overlay with
  the scene, context stack, active script chunk/entry/PC/steps/suspended, top
  UI panel and pending panels, world/party/combat and the last signals. The
  window is high-resolution: the game texture is integer-scaled while the
  debug UI renders at native pixels; `debug_snapshot` checks the headless
  `DEBUG` transcript.
- Units: `test_combat`, `test_ui` (combat card + paging), `test_gplworld`
  (place/spawn/clone), `test_party` (fixture + AC/stats).

## Campaign bootstrap and first travel (2026-11-18)

`dsun --new-game` now starts a persistent campaign rather than a single script.
It loads the first four shipped `CHARSAVE` templates (Garn, Aticus, Seneca and
Deestan), enters `RGN2A` at the current MVP coordinate `(31,20)`,
executes `MAS99` (36 steps), then `MAS42` (115 steps), and lets the registered
idle event launch `GPL2@1`. The two masters and the party loop leave **45
triggers** armed. `new_game` pins this sequence and the opening transcript,
including “Do not worry, Garn.”

The opening now continues through the actual arena sequence. `END` is a real
dialogue gate: the script stops with the page on screen and cannot reach the
next action until the reader dismisses it. `GPL2@1` then calls `REQUEST 14`
with the event object (`GNAM[39]` = `-2059`); the request is a host-suspended
arena bout. The original handler stages its actors relative to the active
member: Celgor (`OJFF` 296) at `(x-3,y+18)`, the rampager (171) at
`(x+3,y+18)`, and the sligs (269) at `(x+3,y+16)` / `(x+3,y+20)`. The MVP
entry tile is nine rows north of the arena's dark central platform (map
cells `(31,29)`), so the layout is anchored on the platform instead of the
entry: Celgor `(28,29)`, rampager `(34,29)`, sligs `(34,27)` / `(34,31)` —
the fight plays in the middle of the arena, on the dark square. Celgor joins
the allied side for the exhibition. The staged clones are hidden when the
bout ends, so the winning mage no longer stays on his last combat tile.

The camera uses a real-time pixel controller: a 1200 ms `easeInOutQuad` pan
to Celgor, then the fight itself is played as a wall-clock action timeline
(one beat per combat event: cast ~500 ms, each hit ~650 ms, fall ~250 ms),
a 1400 ms result hold, then a 1000 ms eased pan back to the main character
before the script resumes. Rendering offsets the region and object layers by
the fractional pixel remainder, so the motion is sub-tile and pixel-exact.
The final “Gladiators: Step forward” page follows. The original's
palette-cycle faux-animation (four ranges: 1–5, 6–10, 11–15, 240–248, reload
2) also runs on a wall-clock pump in 83 ms steps rather than scheduler
passes; see [palettes](../formats/palettes.md).

No-orders dispatch is no longer one-shot: while exploration is quiescent, the
fixed tick runs a ready creature script roughly once per second. That next
`GPL2` state performs `REQUEST 5, -2059` plus the two cell-unblock requests,
opening the arena gate. `new_game` drives the full opening, bout and gate with
`tests/scenes/arena_auto.txt`.

This is a defined modern default-party path, **not yet a trace of the original
menu/cinematic caller**. The original New Game menu selection and initial
coordinate have not been runtime-confirmed; character creation and cinematics
are skipped. `CHARSAVE` holds five templates, but this path deliberately takes
four rather than implying that the DOS menu always chooses those four.

Party `tport` is now a real region operation. It is queued until the current
script exits, then the app stages the destination before destroying the old
region, preserves party/inventory/money/flags/RNG, retains the 16 global MAS99
triggers, rebuilds the region world and main party object, uploads the new
palette, runs the destination MAS, and dispatches the arrival-area trigger.
Shared RESOURCE/GPLDATA/SEGOBJEX files and the VM live in the campaign arena;
region assets and map objects use a replaceable 128 MiB region arena.

The first verified transition is the actual escape handler `GPL3@1716`: answer
Yes to the slave-pens prompt, travel **42 -> 41 at (79,65)**, execute `MAS41`
(144 steps, 132 total triggers), and launch `GPL137@3397`. The
`new_game_travel` replay checks all of these and that Garn's four-member party
survives. Its direct `-x 3,1716` entry deliberately skips earlier story flags;
the arrival handler's additional `GFLG[22]` text path is therefore not expected
in that test.

Engine-provided `GNAM` cells are now real: 32–36 are mode/x/y/aux/region,
37–40 and 43–44 are the six current/event/query/OTHER object registers, 41 is
the game clock and 42 is party money. `GETXY`, `GETPARTY` and `SETOTHER`
update the corresponding cells; trigger startup fills actor/event/region
context. `REQUEST 14` reports object `-2059`, pinned in `arena.golden`.

VM corrections required by the real masters: `global ret` unwinds a caller and
preserves its actual MAS/GPL code pointer; `getparty(previous)` iterates party
handles with `9999` as start/end; nested `RET(GETYN)` suspends and then resumes
its enclosing expression with the player's answer. `END` and `CLOSE` are
control strings, not visible dialogue: `END` holds the page for the reader,
`CLOSE` closes the text/picture windows and clears the buffer, and `0x2B
continue` writes “Press continue” and holds a page beat. DS1 requests 18/20
are native arms, not PARTY screens.

Still open for the full story: NPC cross-region `tport` transfers (currently
only logged), region-revisit state caching, save/load, the original New Game
menu/cinematic, and a complete 38-region story graph.

## Scene boundary

- **Start:** load region `0x2A`, place the party at the arena entry tile,
  arm the MAS triggers, and let the idle trigger fire once → `GPL 2`.
- **Finish:** the arena fight resolves. The scene spawns its opponents, the
  app pushes a `COMBAT` context, the player fights with the minimal loop
  below, and on victory or a party wipe the combat context pops, the result
  is recorded, and the run stops. What the original game does after the fight
  (the escape chapter) is the next milestone.

## In scope

1. **World.** Region 0x2A grid, party of four, the scene's actors with
   positions/sprites, object lookup by the ids the scripts use, camera follow.
2. **World ticking.** A fixed-step, deterministic tick that advances movement
   orders, the game clock/passtime and idle (`noorders`) evaluation. Nothing
   runs per frame; dialog/combat contexts hold the world.
3. **Scripts.** The bytecode VM runs the scene's chunks (`GPL 2`, `4`, `3`,
   `5`) and can genuinely **suspend** on a menu, prompt, yes/no or wait and
   **resume with the player's answer**. No default answers.
4. **Events.** Trigger registration (already done) plus dispatch for what this
   scene uses: `0x6F` idle, `0x6E` talk, `0x66` look, `0x65` attack, `0x70`
   usewith, `0x68/0x69/0x6A/0x6B` area. One-shot/cooldown rules; no trigger
   re-entry while a modal context is open.
5. **Actions.** `place`/`spawn`/`clone` (movement *and creation*), `tport`,
   `showpic`/`clearpic`, `sound`/`music`, `setrecord`, `getparty`,
   `get range`, `clear los`, map-flag requests, and the combat start/result.
   Every call is recorded in the signal log; nothing is silently dropped.
6. **Dialogue UI.** Wrapped text with page advance, a selectable menu list, an
   input prompt and a yes/no panel, on the existing placeholder font. Keys
   route to the modal panel first; the exploration input path is untouched.
7. **Combat (minimal).** A real, deterministic loop for the arena fight:
   combatants on the map grid, initiative order, one move + one attack per
   turn, AC-based to-hit and HP damage, death, and victory when all opponents
   fall / defeat on a party wipe. Melee plus a first native spell slice
   (see the intro-defiler paragraph); ranged weapons use the readied missile
IT1R row, while tactics and XP remain open.
   Combat owns its own context and blocks exploration.
8. **Replay harness.** A headless, deterministic run of the whole scene from a
   recorded input script, with a golden transcript, plus a branch test and a
   fight test (win and lose).

### Minimal combat rules (approximation)

The MVP needs a real fight, not the original game's full ruleset. This is the
smallest loop that makes the arena encounter a game:

- **Combatants.** The four party members plus the opponents the scene spawns;
  HP comes from the party records (`SAVE/5`), AC and stats from the object
  records (`OJFF`). Fall back to fixed values for missing fields.
- **Initiative.** `d10 + dex modifier`, descending, rerolled each round; ties
  broken by dexterity then id. Party turns are player-driven; opponents act in
  the same order.
- **A turn.** Move up to 3 tiles (8-way, blocked by walls and occupied tiles)
  and make one melee attack against an adjacent enemy, or wait.
- **Attack.** `d20 + level/2` vs AC; on a hit, `1d6 + strength modifier`
  damage (minimum 1). These formulas are placeholders until the original
  combat tables are recovered; they are isolated behind one function.
- **Death and result.** HP ≤ 0 marks the combatant dead; its sprite stays
  until the fall beat is played (`gpl_combat_reap`), so the hit animation is
  seen over the body. Victory when every opponent is down; defeat when every
  party member is down. The result is reported to the scene and the combat
  context pops.
- **Determinism.** The combat RNG is the world's LCG with a fixed seed, and
  the loop is driven by the same fixed-step tick as exploration, so a replay
  reproduces every roll.

### Combat presentation timeline

The rules resolve an action atomically (a `FIREBALL` damages every opponent
in one call), which used to make the arena bout end between two frames.
`gpl_combat` now appends a `combat_event` for everything that visibly
happened — `TURN`, `ROUND`, `MOVE`, `ATTACK`, `CAST`, `HIT`, `MISS`, `FALL`,
`END` — with the actor/target object, damage, spell id and move tile. The app
clears the queue before an action and replays it one beat at a time;
`gpl_combat_event_count/_at` are the read side. Only after the queue has
played does the next auto turn run.

Durations are wall-clock (not frame counts): round 450 ms, turn 300, move
150, attack 180, cast 500, hit 650, miss 350, fall 250, end 400. On a `CAST`
the caster flashes white and the card shows “Celgor casts FIREBALL!”; on a
`HIT` one of `BMP 5014`'s five **damage-type icons** (light/heavy physical
blood for melee, acid, a cold/lightning cloud, gold stars for spells) is held
over the target for 600 ms, its sprite flips to a white silhouette for 200 ms
and a yellow damage number floats up for 1100 ms. The effect anchor is the sprite bbox
centre, so splats land on the body rather than the feet. The result card is
withheld until the last beat has played. The combat card itself is text-only
— unlike the other `STATUS` panels it has no filled rectangle or border, so
the arena and the hit animation stay visible behind the log lines. See
[graphics](../formats/graphics.md) for the art.

### Sprite animation

Party members, humanoids and monsters play their original `SCMD` animation
scripts (`OJFF +0x0E`), not a generic frame flip. Each has a stand, walk,
attack and missile sequence for the three drawn views — south (front), north
(back) and east/west (one side profile, mirrored by the SCMD record flag).
`region_view_animate` runs on the wall clock, with each SCMD record played at
twice its 96 Hz delay (`SCMD_TIME_SCALE 2`): a tile change starts the walk
for the movement's facing, an idle turn re-applies the stand frame, and the
sequence returns to standing when its stop record's delay expires.
`region_view_play_action` starts the attack (action 4) or cast/missile
(action 5) beat when a combat event plays, facing the target. Walkable
sprites anchor at each frame's bottom centre; scenery keeps its `OJFF` anchor.
ETAB placements keep their exact region pixel: the tile part drives collision
and the sub-tile remainder (`x%16`, `y%16`, kept in `gpl_object.x_off/y_off`)
keeps props off the tile-centre snap. The app draws walls and entities in one
painter's-order pass, row by row, so a wall covers the entities standing
behind it (`region_view_render_scene`).
`test_sprite` pins the script ids and the N/S/E/W walk/attack/mirror frames.

## Out of scope

- Combat beyond the arena fight: player spell targeting, the full
  power-table AI, status effects/durations, monster AI
  beyond "move to nearest and attack", morale, XP/level-up, combat
  inventory.
- New game / character creation, save and load.
- Inventory, shop, rest, party-management screens.
- Real `FONT`/`BUTN`/`WIND`/`EBOX`/`ICON` art, picture decoding, music/sound
  playback. The placeholders stay.
- WoTR, pathfinding, inlos/notinlos and timer triggers unless the scene needs
  them (region 0x2A does not).

## Definition of done

Status: met in the headless slice. D1 is covered by three focused replays
(intro, dialogue branch, fight) rather than one continuous script, and D5
still needs a manual SDL walk-through.

D1. **Headless scene run.** The opening loads 0x2A and runs the intro
    (`replay_arena`), branches on two dialogue choices (`replay_branch`) and
    resolves the fight (`fight_scene`). A single continuous walk+talk+fight
    script is a remaining test gap.

D2. **Golden transcript.** The run emits an ordered log of text, menu
    prompts/answers, requests, context changes, combat events and the final
    result that matches `tests/scenes/arena.golden`. Re-running gives
    byte-identical output (deterministic RNG, fixed tick step, no wall clock).

D3. **Choices branch.** Two replays that pick different menu entries produce
    different transcripts and different follow-up text; no run takes the
    default answer while the panel is open.

D4. **No silent drops.** Every VM call in the exercised paths is implemented
    or lands in the signal log; the arena chunks (`GPL 2/3/4/5`) execute with
    no unknown opcode on the exercised paths.

D5. **Interactive parity.** The SDL build plays the same scene: text pages
    advance, menus are selectable with the keyboard, the camera follows, and
    the same input sequence reaches the same result.

D6. **The fight is real.** Combat has initiative, movement, to-hit and damage
    rolls, HP loss, death, and victory/defeat; both outcomes are reachable in
    the headless tests and the result is deterministic for a fixed seed.

D7. **Combat UI.** The card shows the active character's base-figure
    portrait, HP/AC and the remaining move/attack budget; the bottom action
    bar lists WAIT, END and the character's known powers with their icons.
    The pointer is contextual, with no modes: arrow on open ground, sword
    over an enemy (plus the red-slash overlay when the attack is not
    possible this turn), eyes over an interactable object. Clicking an enemy
    walks up to it within the remaining move actions and attacks in one
    action. Victory/defeat still resolves before the context pops.

D8. **Regression.** `ctest` is green, including the scene, branch and combat
    tests.

## Work items (implemented)

**W1 — Scene bootstrap.** Done: `--scene arena` loads RGN2A, enters at
(31,20), and uses `ds1_party_fixture()` (four members with the live-save
names/stats, handles -32000..-32003) when DARKRUN has no SAVE/5 party. The
main character is -32000; `-2059` is a door, not the party.

**W2 — Object instances.** Done: `region_view_world_fill` decodes `ETAB` as
the entity-placement table (x/y pixels, z, flags, signed OJFF id), skips
off-grid staging records, keeps the first instance of a duplicate OJFF id as
the GPL handle and gives duplicates synthetic handles. RGN2A loads 103
objects, RGN02 465 on-grid. `w_place` creates missing script actors.
Collision is the region `GMAP`, not the sprite: the fill forwards bit
`0x40` (MAP_BLOCK) and `0x80` verbatim, while the low five bits are only
the render wall index (walls are anchored in front of the solid tile).
Props on blocked tiles become impassable exactly as in the original; the
GPL `map flag` arm (host codes 10–13) toggles the same bits at runtime.

**W3 — Fixed-step tick + events.** Done: 100 ms fixed tick in exploration;
idle triggers fire once at scene start; area, entity (talk/use/pickup/
usewith/look) and bump-attack dispatch; no re-entry while a modal context
runs. Runtime trigger registrations are accepted/logged but not armed.

**W4 — VM suspend/resume.** Done: `Menu`, `InputString/Number/Money`,
`getyn` and `wait` stop the run with a resume PC; `gpl_vm_supply_menu/input/
yn` continue at the chosen target/value, and `gpl_vm_tick_wait` advances a
wait by one fixed world tick, resuming when the waited object's order clears
(the original `0x62` hands the pass to that object's AI, not to a UI
countdown — see [subsystems](../exe/subsystems.md)). Input resumes after the
instruction's operands, not at `pc+1`.

**W5 — Dialogue UI.** Done: console pages with `[MORE]` and Enter paging; a
compact menu above the console; prompt/yes-no above it; picture cards leave
the bottom third free; `ui_render` draws the console under modal panels.

**W6 — Scene actions.** Done: showpic/clearpic, sound/music, tport, place
(find-or-create), spawn (template sprite), clone, getxy/goxy/get range, map
flags, set-state; requests and services are logged through the app (`APP_UI`
is installed). `request 14` is native apply; 19/0x35 start combat. Runtime
inlos/notinlos/noorders registration is accepted but not armed.

**W7 — Minimal combat model.** Done: `engine/src/combat` with initiative,
3-tile movement, d20-vs-AC melee, damage, death, victory/defeat, a combat log
and a deterministic LCG. Party AC/stats come from SAVE/5 (fixture values
when absent). Formulas remain placeholders.

**W8 — Encounter + combat UI.** Done: the encounter starts when the party
moves into the arena (y <= 12) after the intro, or immediately with
`--fight`; the COMBAT status card is the only combat window (round/actor,
HP/AC, move/attack pips and the latest combat log line), because the
dialogue band closes on `CLOSE` and reopens with the next speech.
`ui_combat_open` also hides the band defensively. The card carries the
active party member's base-figure portrait (`BMP 20000+figure`). Arrows move,
Enter attacks the nearest adjacent foe, Esc ends the turn and runs the
enemies; the full combat log streams to stderr (readable in the debug
console) instead of the dialogue band.

**Mouse UI (2026-11-20).** The action bar is icon-only: square 18x18 slots
sized by the 16x16 art, up to 16 per page, and the action name appears as a
tooltip when the pointer hovers a slot (the text never widens a button). It
opens with the three one-shot pointer commands, the game menu's Walk/Look/
Attack plates (`ICON 10110`/`10111`/`10112`), then END TURN (the `ICON 6010`
hourglass) in a fight and the character's known powers. A command click arms
that action for the next world click only: ATTACK forces the 0x65 trigger
(or the melee engage), LOOK the 0x66 trigger (in a fight it prints the
target's HP/AC into the card), MOVE walks even when the tile holds an
interactable object; afterwards the pointer is contextual again, and a
right-click disarms. WAIT was dropped: it and END were the same engine
action. Powers use the original's computed mapping (the DSUN.EXE loader
subtracts one from the stored id and branches on 138): spells `ICON 21000 +
spell_id - 1`, psionics `ICON 3000 + psionic_id - 139` (34 rune plates).
Unsupported spells report "cannot be cast here".

The pointer has no modes: it is the arrow on open ground, the sword over an
enemy (with the adjacent `ICON 6004` red-slash overlay when the attack is
not possible: already attacked, or not reachable within the remaining 3 walk
actions), and the eye (`ICON 6007`; `10103` is the ranged-attack darts, not
an eye) over an object with an interaction trigger. It is hidden while over
the bar, where the button highlight and tooltip give the feedback. A left
click is one action: on an enemy it walks up to the target and attacks; on
open ground in combat it consumes up to the movement allowance; in
exploration it queues a short path (at most 8 tiles, refused otherwise) and
walks it one fixed-tick step at a time, dispatching the region's move/door
area triggers (0x68/0x69/0x6A/0x6B) on every entered tile like keyboard
movement. A dialogue or modal opening under a queued walk stops the queue
immediately (the player usually has to react; the check is a closed-to-open
transition, so a click issued while the band is already up still walks and
triggered speech interrupts the walk). A blocked step runs the same 0x65
attacktrigger bump as the keyboard. Clicking an interactable object queues
the walk to an adjacent tile and then runs the first of
talk/use/pickup/usewith/look/attack (0x6E/0x6D/0x6C/0x70/0x66/0x65). The
right button cancels a queued walk and any armed command; keyboard movement
also cancels both. In combat the strip is replaced by the card and only the
bar is shown.

**Combat actors and the original model (2026-11-19).** The manual confirms
the original keeps every party member as a separate map icon (`5` shows all
icons while moving, `6` only the leader) and gives each character its own
combat turn (`Q` ends the turn, `G`/`W` guard/wait, `N`/`P` cycle opponents,
Space toggles computer control). The engine now walks the party the same way:
every member has a map object from region entry, and the leader's recent path
is kept as a breadcrumb trail. `gpl_world_move_party` moves the leader one
tile immediately and pushes the trail; `gpl_world_party_step` runs on the
fixed 100 ms tick and drags each ranked follower at most one tile per tick.
Roles are relative to the current main member and re-ranked every tick by
trail index, so P1/P2/P3 always mean closest/middle/farthest: P1 sits 1-3
steps behind (rest 2), P2 2-4 (rest 3), P3 3-5 (rest 4). A follower prefers
the trail tile; when it is occupied it stays put, and when the leader has
just overrun it (sharing a tile) it steps to a free neighbour, so living
members never share a tile. Off the trail the follower paths over the
walkable grid (`gpl_world_path_step`): a member left behind a wall walks to
the doorway and then to its resting trail tile instead of pressing into the
wall. The same path search drives the combat AI, so enemies route around
walls too. Switching the main member automatically resets
the trail and re-ranks the others — the old leader becomes a follower; no
handle or slot is hardcoded, so the leader is a runtime choice.
`gpl_world_party_gather` still spreads the living members around the leader
at region entry/after a fight and restarts the trail; dead members stay
hidden where they fell. Combat therefore starts from the actors' real
positions, not from a teleport into formation; the camera follows the active
character during a player-controlled fight. Opponents stage on free walkable
tiles two to five tiles south of the party, in view below the top window,
with the arena's rampager/slig art (171/269) instead of the earlier effect
placeholders. The gated-intro resume path now also arms the step-forward
encounter (`arena_intro_done` was only set on an ungated exit).

**Party strip and portraits (2026-11-19).** The party/character window is
native engine code — the GPL corpus has no party-window script. The combat
record's `icon` field (u16 at +24) is the **base-figure index** 0..13, not a
PORT id: it is the race/gender appearance `(race-1)*2 + (gender-1)` (with the
tail indices 12 mul male / 13 thri-kreen female), and `RESOURCE.GFF` `BMP`
20000+index is the 14-piece standing-figure set the original View Character
screen draws. The live party's 8/13/0/7 are half-giant male, thri-kreen
female, human male and half-elf female. The CHARSAVE pool templates carry
0/0/1/0: Garn/Aticus/Deestan are human males and Seneca a human female
(Shandra, the fifth template, is 9 = half-giant female); `--scene` uses the
live save's figures 8/13/0/7. The app draws a Baldur's-Gate-like strip of
four 36x40 slots at x=2, y=16 on the left. Each slot shows the top-centre
32x32 of its race/gender figure, cropped from `BMP 20000+figure` — the same
standing portrait as the original character screen — rather than a 32x32
`PORT` face; `PORT` chunks are dialogue/NPC faces. The strip is visible only
in exploration with no other chrome: hidden while the dialogue band is open,
while a picture/menu/request/input panel is up, and during the combat/bout
card. The leader's slot is gold-framed with a left marker; clicking another
living member calls `gpl_world_set_main` and resets the follow trail, and
the camera follows the new main. The strip is a retained model:
`party_ui_sync` copies the shared world party into the app once per frame and
the figure art is the preloaded UI table, so visibility depends only on
*visible* chrome (dialogue band, picture, menu, request/input, combat/bout).
A noorders script running in a dialogue context with nothing on screen does
not touch the strip — the earlier context-driven check hid and rebuilt it for
one frame on every idle tick, which flickered.
`DSUN_UI_DEBUG=1` logs strip on/off transitions; `party_strip` asserts there
is no `off` after the first `on`.

**Action bar and spell data (2026-11-19).** The bottom 16 px strip lists the
selected leader's actions (ATTACK, WAIT, END TURN) and known powers/spells.
The per-character known lists come from the CHARSAVE `SPST`/`PSST`/`PSIN`
chunks: `SPST` is 138 bytes (spell ids 1-138), `PSST` 34 bytes (psionic ids
139-172), each byte `0x08` = known; `PSIN` selects the seven psionic
disciplines. The default party are fighters with five wild psionics:
DETONATE, BALLISTIC ATTACK, CONTROL BODY, INERTIAL BARRIER, MIND BLANK
(indices 0, 3, 4, 5, 30). Button names are parsed from the RESOURCE `SPIN`
text (the name before `:`). The bar is retained like the portrait strip,
hidden with visible chrome, and a click logs `dsun: action <name>`.
Player casting is wired: clicking a known power casts it at the mouse
target (or the first living foe). The catalogue is in the engine:
`engine/src/rules/spells_ds1.c` holds the game's 196 x 32-byte power table,
`engine/src/engine/spell.c` decodes the packed damage/save/duration words,
and combat resolves them with the 2e saving throws and an active-effect
list. Casting is gated on the SPST/PSST known lists and uses the casting
class's level and slots. There is **no GPL cast opcode** — casting is
engine-native end to end, so there is no VM path to reuse; see
`wiki/rules/spells.md`.

**Intro defiler spells (2026-11-19, generalised 2026-11-24).** The staged
arena mage (the cloned `RDFF` 296 "Defiler", named Celgor) has level 9 and
FIREBALL (28), LIGHTNING BOLT (33) and MAGIC MISSILE (9). `gpl_combat_cast`
now reads the game's power table rather than a hardcoded slice: fireball is
`level d6`, magic missile `((level+1)/2)d4+1`, saves use the target's real
2e saving throw, and any spell with a damage word resolves the same way.
Hold, fear and invisibility effects have landed (lost turns, flight and
untargetability); the Cure family and Detonate read their handler-side
dice. The
combat AI casts before melee whenever it has a supported spell, so the
intro bout is spell-driven: Celgor's fireball does 16/32/29 and the three
foes fall in one turn, the result phase follows, and the bout camera then
returns. The spell list/level are a modern intro choice (the native AI
would pick from the defiler class list and the power table); the full
remaining handler-side spells, charm/resistance effects, per-spell art and
an explicit target picker are still open.

Still open: the remaining spell handlers and effect behaviours, PSP costs
and per-spell art/sounds (the mouse target works); the live DARKRUN party's
spell masks are not decoded by this engine yet (the SAVE/5 loader leaves
them zero); leader selection via the manual's `1`-`4` keys
needs the platform input hook (mouse selection works), and the `5`/`6`
icon-visibility toggle is not implemented.
The path bands use the smallest trail index when the leader's path repeats a
tile, so loops measure shorter than the physical distance. Request 14's
"party allegiance 4" suggests the whole party joins the arena bout, while
the MVP bout still stages Celgor alone (1 vs 3); the latter needs a live
capture before changing the flow.

**W9 — Replay harness and tests.** Done: the null backend reads
`ENGINE_NULL_INPUT` scripts (`BUTTON N`, `+` combinations), `--replay` wires
them, `--transcript` writes console + signal lines. Golden/branch/fight tests
are registered in CMake.

**W10 — Docs.** Done: this page, `open-items.md`, and the corrected
`formats/events.md` (`ETAB` is entity placements).

## Known gaps and risks

- **Object instance source: closed.** `ETAB` is the entity-placement table and
  the world loads it; off-grid staging records are skipped.
- **`noorders` (0x6F) semantics are approximated.** The MVP fires idle
  triggers once at scene start instead of on an idle schedule.
- **Runtime triggers are not armed.** `notinlostrigger`, `noorderstrigger`
  and `inlostrigger` are accepted and logged, but only MAS triggers run.
- **The arena encounter start is chosen, not recovered.** The fight starts
  when the party enters y <= 12 after the intro; the original fight trigger
  is still unpinned.
- **Party-name field read is blank.** `GPL 2` reads `obj[0x8025].13` for the
  announcement; the resolver has no value for it yet.
- **Palette for 0x2A** is still the default (39); the arena's sand colours
  are unverified.
- **Combat formulas are placeholders** (`d20 + level/2`, `d6 + str mod`); the
  original tables are still open.
