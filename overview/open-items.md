---
title: Open items and runtime status
---

# Open items and runtime status

A living register of what is **verified at runtime**, what is still static
inference, and what is unresolved. Evidence lives in the linked pages; this
page only tracks status and the next probe.

## Runtime-verified (DOSBox-X MCP trace)

| item                                                             | evidence                                                                                                                             | page                                   |
| ---------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------ | -------------------------------------- |
| Debugger MCP control works (`mcp_server`, `tools/debug/mcpc.py`) | PING/CPU/EV/BP/DOS MCBS over the line protocol; resume via pty `RUN`                                                                 | [debugging](../exe/debugging.md)       |
| Save-state load (slot 8, F12+L)                                  | console: `Loading state from slot: 8` / `Loaded. (Slot 8)`                                                                           | [debugging](../exe/debugging.md)       |
| Resident image mapping                                           | `linear = file + 0x2E40` (PSP `0x0814`), relocations `+0x824`; load module ends `file 0x582A0`                                       | [debugging](../exe/debugging.md)       |
| `aoe_id` table (45 × 18)                                         | resident at linear `0x44A50` (file `0x41C10`), byte-identical to the file; row `i` = owning spell record (44/45, row 19 stale)        | [spells](../rules/spells.md)           |
| Overlay base `0x52EB0`                                           | `INT 21 AH=42` on handle 5 seeks `0x52EA0` / `0x52EB0`; payload seeks `0x60BC0`, `0x62030`                                           | [debugging](../exe/debugging.md)       |
| Overlay loader sites                                             | reads at `3EA0:0004` / `3EB7:000D`; boot + in-game payload loads (`0x6A3B0`, `0x750E0`, `0x5D990`, `0x5C8B0`, `0x5FEC0`, `0x6FDD0`)  | [debugging](../exe/debugging.md)       |
| Boot file opens                                                  | `DSUN.EXE` via `3E77:018E/028B`; data files via `3860:0009` (GPLDATA, DARKSAVE, DARKRUN, RGNFF, SEGOBJEX, RESOURCE, sound.cfg, CINE) | [debugging](../exe/debugging.md)       |
| `CHARSAVE.GFF` not opened at boot                                | boot open trace; loaded later (party/save screen)                                                                                    | [debugging](../exe/debugging.md)       |
| Request 16 real handler                                          | file `0x62FD9` = overlay 15 entry `0xFA9` (payload `0x62030`); boot read at segment `0x62C3`                                         | [gpl-host-api](../exe/gpl-host-api.md) |
| Request 19 handler                                               | stub overlay module `0x15E` (file `0x8008E`): `mov word [0x116A],1`                                                                  | [gpl-host-api](../exe/gpl-host-api.md) |
| Input path                                                       | synthetic clicks advance the Yes/No prompt; the response menu ignores them; BIOS-buffer/key injection does not work                  | [debugging](../exe/debugging.md)       |

## Still static inference (probable/provisional)

From [gpl-host-api](../exe/gpl-host-api.md) §6–7:

- DS1: 2, 3, 5, 6, 7, 14 (provisional), 16, 18, 19, 20.
- DS2: 1, 2, 3, 6, 7, 15, 19, 20, 26, 27, 29/30, 33, 36, 38, 44, 46, 47, 48, 51.
- Query arms 2/3/5 (typed hooks exist, original routines unconfirmed).

## Modern engine status (2026-11-26)

The arena MVP is implemented and covered by tests (`ctest`, 55/55; the
SDL_GPU tests skip with exit 77 when the machine has no usable GPU/renderer):

- **Entity placements**: `ETAB` is the entity table (OpenDS layout); the
  engine seeds world objects from it (RGN2A 103, RGN02 465 on-grid). The old
  "event table" reading was wrong; see
  [Entity placements](../formats/events.md).
- **Scene**: `dsun --scene arena` loads RGN2A, uses a four-member fixture
  party when DARKRUN has no save, enters at (31,20), and runs the opening
  idle script (`GPL 2`) automatically.
- **Scripts/events**: fixed 100 ms tick; area/entity/attack/idle dispatch;
  menu/input/getyn/wait genuinely suspend and resume the VM. No-orders
  creature scripts are re-dispatched while exploration is quiescent, which
  advances the arena gate state after the intro bout.
- **Dialogue UI**: wrapped console pages + `[MORE]`; GPL choices and getyn
  use the recorded `WIND 3008` response window at the bottom (318x58 at
  (1,140), five option rows, up/down pager), with keyboard and mouse input.
  Unavailable menu entries are evaluated and omitted before selection. Text
  uses the game's bitmap font (`RESOURCE.GFF` `FONT` 100, 6x9 glyphs).
- **UI art**: `engine/uiart.h` decodes every `RESOURCE.GFF` `BMP `/`ICON`
  chunk into a by-id table (frame 0 + frame count), drawn through
  `uiart_blit`; `tools/dsui --decode bmp:14000` prints one by eye. See
  [Graphics](../formats/graphics.md).
- **Combat**: deterministic initiative/move/melee/HP/death/victory/defeat;
  COMBAT status card; the whole party split around the leader on the field,
  camera on the active actor; player arrows/Enter/Esc; `--fight` auto-run.
- **Campaign start**: `--new-game` loads four shipped CHARSAVE templates,
  executes MAS99/MAS42 and opens the arena through normal triggers. `END`
  gates dialogue before `REQUEST 14`, which stages Celgor/rampager/sligs at
  their real map cells and runs an eased pixel camera pan, a paced
  action-timeline bout (cast/hit/fall beats, hit art, damage labels) and a
  return pan before the final speech and gate requests. Party `tport`
  performs a staged region switch with persistent campaign state; `new_game`
  (including the fx markers and beat spacing) and `new_game_travel` verify
  the opening/gate and 42 -> 41 arrival.
- **Replay**: `--replay` scripts the null backend and `--transcript` writes
  the console + signal transcript; `replay_arena`, `replay_branch`,
  `fight_scene`, `scriptfight_scene` and `test_combat` cover the slice.

Planned (decided 2026-11-23), in order — see
[Engine architecture](engine-architecture.md#ui-direction-decided-2026-11-23):

- Items/inventory UI, laid out with **Clay** (the first real Clay consumer).
- **SDL_GPU** presentation and display list: M0+M1+M2 are implemented
  (2026-11-26). `sdl3` auto-selects GPU and falls back to SDL_Renderer;
  GPU/renderer frames are pixel-identical; the Clay shell list is drawn by
  `sdl3_ui` (R8 atlas, palette LUT, clip batches) and matches the software
  replay pixel-for-pixel (`gpu_ui_parity`, `test_gpu_ui`).
- 9-slice widget chrome and the first real screen (the inventory) are
  implemented (M2.5 + inventory, 2026-11-26): `UI_CMD_IMAGE9`, the recorded
  band skin, OJFF/BMP item icons, selection/detail/paging/drop, and GPU vs
  software parity. Next: palette-swapped widget states and HUD migration,
  then the M3 hi-res shell decision.
- **CRT shader last**, after all gameplay/UI work.

Combat attacks are rated per combatant as a fraction of attacks per round,
with the remainder carried between rounds. The **rate is stored in the
character record as half-attacks at `+0x2a`** — traced in `DSUN.EXE` at
`0x72a77`, where the sheet renderer loads the record through the combat
record's `char_index` (`imul 0x47` into the DGROUP `0x1661` pool) and feeds
`byte [bx+0x2a]` to the `"%d%s*%dD%d%+d"` formatter (`halves>>1` plus an
optional `.5`). Live cast: 3 (1.5), 3, 2, 2. (The `+0x3f..+0x41` triple
is `high_level[3]`; an earlier note confused the two.) The sheet prints the computed value with the DGROUP format
`"%d%s*%dD%d%+d"` and the literal `".5"`. The live leader (class 10,
level 3) shows 1.5. Class 10 is the gladiator (the game's own name for the
row), which does get 3/2 at low level; the game points it at the fighter
experience row. Record layout verified: `+33..+35` `real_class[3]`,
`+36..+38` `level[3]`, `+39` base AC, `+40` base move, `+55..+59` the five
saving throws; see `wiki/formats/saves.md` for the full offset table and
`wiki/rules/README.md` for the class-id to experience-table mapping — the AI and the player
spend every attack the turn grants. Resolved (2026-11-25): the sheet's
1.5 for a level-3 gladiator is 2e **weapon specialization** (3/2 from 1st
with a melee weapon), not a custom class progression; the engine models it
with the `specialized` flag. The save record's `+0x3f..+0x41` are
`high_level[3]` (commit `09fc9d1`); no separate rate table is needed. Melee damage now uses the
readied weapon's IT1R dice when the item tables are loaded (the unarmed
fallback is 1d6), with the Strength damage column on top; the readied
missile weapon fires at the IT1R range (10-ft tiles) with the Dexterity
missile adjustment. Missile ammo, thrown weapons and the per-weapon missile
rate column are wired (2026-12-05): a matching ammo stack (class bit 8) is
counted down per shot and blocks fire at 0, a thrown weapon (bit 0x10)
consumes its own stack, and a missile-only weapon arms its IT1R `attacks`
rate (e.g. a bow's 2/round). Unlimited when no ammo item is present
(scripted/fixture weapons); pinned by `test_combat`. Spell damage comes
from the game's power table. The arena bout now fights the **real party**
plus Celgor as an allied defiler (5 vs 3 with a four-member party): the
chunk-74 `fight` opcode resolves the encounter from world state, and
request 14's allegiance-4 confirms the party joins, so the MVP no longer
substitutes Celgor alone. The award amounts are **not** computed from monster stats: every
fight chunk sets `GNUM[16]` to a literal constant and calls the shared
chunk 74 entry (135 = all members, 171 = one), which prints
"… receives N experience points!" before clearing the slot (chunk 74
`0x87`/`0xab`; callers e.g. chunk 5 `750`, chunk 8 `10`/`200`, chunk 10
`2000`, chunk 12 `1000`/`500`). The engine does the same: `--scriptfight`
prints "Each party member receives 750 experience points!" and applies it,
level-up included (verified 2026-12-05; `gpl_world_party_award` and the
all/single/guard paths are pinned by `test_gplworld`). Generic
request/status panels remain
primitives; the dialogue band and response window use their recorded art.
The full campaign additionally needs NPC cross-region transfers, region
revisit caching, save/load and the original New Game menu/cinematic. The
fresh-game DOS trace did not reach its menu, so the modern four-template
selection and `(31,20)` entry are explicit defaults, not original-caller proof.

Resolved 2026-11-17: the arena encounter's original start trigger — the
gladiator sequence runs through the GPL scripts now (`--scriptfight`):
chunk 3 @374 is the attacktrigger mobilization (field reads, hostility,
hunts, inlos arming), chunk 74 @89 the fight wrapper (`fight` opcode → the
native sim), chunk 74 @135/171 the award entries. Runtime trigger
registration statements arm real triggers (see
[Objects](../formats/objects.md) for the flow and
[gpl-field-resolver](../exe/gpl-field-resolver.md) for the fields).

## Unresolved

- **Live request arguments (`P0..P3`)**: request 16 is **live-confirmed** —
  handler at `0x6276:0FA9`, P2 read at `[bp+6]`, cache `0xD9A`=`0x11`, clean
  return. Request 19's handler is fully decoded statically (overlay 38,
  arm `0x15e` = `mov word [0x116a],1`) but has a single corpus call site,
  `GPL 20` @ `0x0661`, behind the dragon mindlink dialogue gate; a script
  sweep never reaches it.
- **CHARSAVE parser `CS:IP`** and the runtime `CHAR` layout (314-byte record):
  the **static half is captured**. `CHARSAVE.GFF` is referenced from overlay
  **19** (payload `0x149e0`), module `0x599` / file `0x67e29`:
  `pushl 0x04e2000a; push ds; push 0x11c2; push 0x10f6; lcall 0x530:0x0025`
  - the handle lives in the DGROUP dword `0x11c2`, opened only when it is
  zero, with `\n CHARSAVE.GFF file not ...` as its failure text. The
  companion at module `0x5d5` / file `0x67e65` tests the same handle and
  pushes it to `0x100:0x02b2`, with `Error: Unable to close c...` on
  failure. Runtime `CS:IP` still needs the save screen opened under
  `BPINT 21 3D`; the shipped save states all sit inside arena dialogue
  gates, which swallow the menu key, so this needs the dialogue finished
  first (or a windowed click sequence).
- **RDFF field-id resolution during live execution**: `gplrun` resolves field
  accesses against `SEGOBJEX.GFF`/`OBJEX.GFF`. The `B1–BF` bytes are _expression
  operands_, not standalone instructions — running them as entry points fails
  with "unsupported param kind" — so they are reached through enclosing
  instructions. SL chunks 1–218 ran without hitting one within 20k steps;
  needs a deeper entry or DS2 data. (`setrecord` does execute live:
  `obj=0x118 depth=1 value=8` from chunk 2 at `0x109`.)
  **String side closed (2026-11-16):** field `0x13` is the name (RDFF +50);
  the live arena intro verified `obj[0x8025].13` → "Gerakis" — arena slots
  are party-bound at runtime. Numeric ids still open.
  **Resolver hunt progress (2026-11-16 evening):** the interpreter's PC
  global is `4145:0x000A` (BPM there catches script launches), the driver is
  `6140:0x11BC` → scheduler `2D55:0965` (file `0x2B075`), and save 1 parks
  suspended contexts pointing _at the name operand_ (`754b:0`). The missing
  piece is the un-suspend moment that actually fetches bytecode — no CPU log
  window has caught a chunk-segment read yet. Next: single-step (pty F11
  escapes through `mcpc.py console`) from the `6140:0x11C4` BPM pause into
  the executor (`2BC4:000E` / `2A1D:0BF8` / `2BF9:0D53` are the armed
  candidates), then walk to the field resolver. Details:
  [debugging](../exe/debugging.md).
  **RESOLVED (2026-11-16 night, statically):** the runtime anchors made the
  Ghidra/file analysis decisive — the field numbering is engine-side
  per-entity-type tables (`get_field` at file `0xd669`, offsets table at
  DGROUP `0x4CB4`, type codes at `0x537A`), fully decoded in
  [GPL field resolver](../exe/gpl-field-resolver.md). The remaining runtime work is
  the table _builder_ and the arena-slot typing, not the numbering.
- **Overlay directory/runtime map**: which overlay loads at which segment;
  payloads are per-boot segments, buffers reused.
- **Formats**: RGN `ETAB` flag high bits, `RDFF`/`SCMD`/`OJFF`/`BMP`
  schemas, CINE chunk payloads, save ancillary kinds. (`ETAB` itself is
  decoded: it is the entity-placement table, not an event table.)
- **Engine slice**: 8-directional/wall-follow movement, combat rounds, trigger
  dispatch.
- **Retained UI**: the party strip is synced from the world party once per
  frame and cached; further chrome (party/details panels) should follow the
  same model rather than querying the VM context.
- **Party follow UI**: the leader can be switched at runtime
  (`gpl_world_set_main` resets the trail and re-ranks the followers); the
  modern portrait strip's mouse click is wired, but the manual's `1`-`4`
  selection keys are not (the platform input lacks digit events) and the
  `5`/`6` icon-visibility toggle is missing.
- **Portrait mapping**: the combat `icon` is the base-figure index 0..13
  (race/gender), and the strip crops RESOURCE `BMP 20000+figure`; the pool
  templates are Garn/Aticus/Deestan human males (0) and Seneca a human
  female (1). The 112 `PORT` faces are dialogue/NPC art. The exact original
  figure box crop (the game shows the standing figure clipped by a wider
  box) is approximated by the 32x32 top-centre crop.
- **Casting**: spells are engine data, not GPL; see
  [Spells](../rules/spells.md). The engine embeds the game's 196 x 32-byte
  power table, decodes the packed damage/save/duration words, rolls the
  target's real 2e saving throw and keeps an active-effect list. Casting
  is gated on the SPST/PSST known lists, uses the casting class's level and
  per-day slots, and reads the handler rules for the Cure family,
  Detonate, Vampiric Touch, Life Draining, Disintegrate and Project Force.
  Hold, fear, invisibility and charm are implemented, and the effect table
  now carries AC/save/damage modifiers (Armor, Shield, Spirit Armor,
  Barkskin, Magical Vestment, Ironskin, Resist Fire/Cold, Protection from
  Lightning, Inertial Barrier), plus Stoneskin's absorbed hits, Minor
  Globe's spell block, Mirror Image's duplicates, Lend Health and
  Deflection and Flesh Armor. Psionic Blast is implemented: a fifth of the
  target's maximum hit points and never lethal, following its compiled
  handler. Still open: the stat powers, whose handlers look like status-flag
  setters rather than castable "+1 stat" effects. Area geometry uses the
  record's area/target fields (sphere, line/wall, cone); the `aoe_id` table
  is extracted and closed - it names
  the owning spell record and carries per-spell area data, and no field in
  it separates the shapes (see [Spells](../rules/spells.md)). PSP costs are
  now implemented from the manual (initial plus per-round upkeep), the
  manual's power check (d100 against power score x 5%, half cost on
  failure), and the revised tables for Domination, Mass Domination and
  Superior Invisibility. The engine's own variable-cost formula was not
  recovered, so those tables are the source.
- **Combat presentation**: `gpl_combat` records `combat_event`s and the app
  plays them on a wall-clock beat timeline (cast/hit/fall/end), so the bout
  no longer resolves between two frames. Hits hold one `BMP 5014`
  damage-type icon (physical blood 0/1, acid 2, cold/lightning 3, gold star
  for spells 4) over the target, flash its sprite white and float a yellow
  damage number; death sprites are reaped after the fall beat. The
  combat card is text-only (no filled status panel), so the fight stays
  visible. Cast wind-up is a white flash on the caster and a card message,
  not the original's per-spell art (the five RESOURCE effect BMPs are the
  only effect art found). Spell-specific effects, sounds and the original's exact
  beat timings remain open.
- **Sprite animation**: humanoid/monster walk, attack and missile sequences
  come from the SCMD scripts (`OJFF +0x0E`, three drawn views, east/west
  mirrored) and run on the wall clock (`region_view_animate` /
  `region_view_play_action`). Equipment overlays, projectiles and the
  original's per-record sound effects are not drawn/played yet; static
  scenery still uses frame 0.
- **Action bar chrome**: icon-only 18x18 slots with hover tooltips and a
  MORE pager; spells use `ICON 21000+id-1`, psionics `ICON 3000+id-139`.
  Context-sensitive actions (exploration vs combat) and an explicit target
  picker remain; casting uses the mouse target or the first living foe.
- **Party follow bands**: followers path-follow the leader's trail at rest
  distances 2/3/4 with caps 3/4/5; a repeated tile in the leader's path is
  measured by its smallest trail index, so loops can look shorter than the
  physical distance.
- **Pathfinding scope**: `gpl_world_path_step` is a wall-aware BFS used by
  followers and the combat AI; it ignores actors (the move step enforces
  occupancy). Zones of control and opportunity attacks are still MVP
  placeholders.
- **Arena bout composition**: request 14 sets the party's allegiance to 4,
  and the chunk-74 `fight` opcode resolves the bout from world state, so
  the party joins. Done (2026-12-05): `start_arena_bout` now stages the
  real party (their character-record stats/class/level/spells) plus Celgor
  as an allied defiler, `--new-game` gives 5 vs 3 and still resolves to a
  victory with the award intact. A live capture of the original bout is
  still desirable to confirm Celgor's side and exact lineup.
- **Combat control details**: the MVP uses strict initiative turns and the
  current actor's keys. The original has **no** guard/wait hotkeys: a
  failed interaction - a plain click that neither moves nor attacks, or an
  attack order with no adjacent enemy - opens a three-entry popup. The
  strings `GUARD`/`WAIT`/`END TURN` sit at file `0x49595`/`0x4959B`/
  `0x495A0` and the menu call site is file `0x1DBB4` (pushes the three
  labels, then dispatches on the result: 1 = guard, 2 = wait, 3 = end turn
  through `0x41BE:0x0098` and `0x41BE:0x009D`; the log lines are
  `%Fs GUARDS` and `%Fs WAITS`). Implemented: the popup reuses `ui_menu`,
  Guard is +2 AC until the actor's next turn, Wait moves the actor to the
  end of the round. Guard's AC value is an inference - the compiled setter
  only stores a stance byte and its consumer is in a demand-loaded
  overlay. Still open: per-character selection, opponent cycling
  (`N`/`P`) and computer control.

## Field-resolver status (2026-11-24)

Closed this session: the special-id table (never populated, DS1 or DS2), the
`.13` name path (inline type-2 `+0x28`, string-operand path; special ids
cannot occur), and the `GNUM[16]` "xp computation" (the caller supplies it;
the arena bout awards nothing).

Narrowed: the `0x4CB4` offsets table reads zero in the two checkpoints where
DS was measured (`save/5`, `save/8`), and nothing in the image stores to it
— the only reference is the lookup's own read. The fill path is unknown.
Caution: DGROUP moves between boots, so offline `DGROUP+…` reads in the
checkpoint images are only valid after recovering that state's DGROUP.

Open: entity types other than 2 (the type index is the handle-table type;
capture it for a known entity), and the dedicated `0x47` accessor - the
type-2 row is `+0x04` (char_index) and the corpus confirms the two-step
`obj[X].47:NN` form, but the engine still resolves only the last id.

## Next probes

1. Deterministic trigger: patch an active GPL chunk (or the VM state) to issue
   request 16/19, then catch the stub-overlay seek `0007:FF30` and derive its
   base; arm `base+0x11C` and `base+0x15E`.
   **Static side confirmed (2026-11-25).** That block *is* overlay 38
   (payload `+0x2d080`, file `0x7ff30`, `0x140b` bytes) and it is the request
   dispatcher: `mov bx,[bp+6]; dec bx; cmp bx,0x13; jbe; shl bx; jmp
   *cs:0x177(bx)` - a 20-word jump table at module `0x177` (file `0x800a7`).
   Table entry 16 is `0x11c` and entry 19 is `0x15e`, i.e. the two arms in the
   open item are literally requests 16 and 19.
   **Why request 19 never shows up live:** a full sweep (DS1 chunks 1–220,
   DS2 chunks 1–340, entry 1, 20k steps) logs requests 2,5,7,9,14–18 for DS1
   and 28 codes for DS2, but never 19. The one corpus call site is `GPL 20`
   @ `0x0661` at the end of the dragon mindlink dialogue, and `gplrun` on
   chunk 20 spins in the dialogue gate before reaching it, so a plain sweep
   cannot. Reaching `[0x116a]=1` live needs that dialogue branch replayed,
   not a script patch.
   Still open: the runtime base (the overlay is not resident at the
   announcer or combat save points, so the seek has to be caught *during* a
   dispatch).
2. Party/save screen: `BPINT 21 3D` + name dump to capture the CHARSAVE open
   and the parser. **Static side captured (2026-11-25):** overlay 19,
   module `0x599` opens (`handle` = DGROUP `0x11c2`, only when zero) and
   module `0x5d5` closes/parses through `0x100:0x02b2`. The runtime trigger
   is the remaining half: the arena save states swallow Escape, and a
   windowed click run only advanced the dialogue, so the save screen has to
   be reached after that dialogue finishes.
3. ~~DS2 corpus: run `gplrun` with `OBJEX.GFF` to find a live `B1–BF`
   access for the RDFF proof.~~ **Done (2026-11-25).** The earlier "no
   `B1–BF` in 20k steps" was an artifact: `gplrun`'s ENTRY argument defaults
   to 1 and passing `0` runs a single step. With entry 1 the sweeps give
   1,815 depth-2 accesses over DS1 chunks 1–220 (chunk 174 alone: 1,811,
   `obj[0x8028].47:14`) and 1,853 over DS2 chunks 1–340 (`0f:25` ×1,818,
   `0f:28`, `0f:2a`, `0f:29`). DS1 resolves 9,655 of 9,660 record lookups
   and 19 field-`0x13` names (e.g. `obj[0x8025]` → "Templar"); DS2's objects
   in these chunks (37–44) are not RDFF ids at all, they only exist as
   `BMP ` chunks, so DS2 record values cannot be proven this way.
4. Arena encounter + idle triggers: trace the original fight trigger and the
   `noorders` schedule, and arm runtime `0x1B/0x1C/0x6F` registrations.

## Level-up, combat stat tables, and the arena loop (verified 2026-12-07)

Live DOSBox-X trace against SAVE01 and the intro arena (START GAME). The
findings below come from a real level-up observed in play plus memory
dumps/breakpoints; they correct earlier static assumptions.

### Level-up is an award-time recompute, not XP-polled

- The character record's XP is `+0x00` (u32) and the level byte `+0x24`
  (per class `+0x24..+0x26`). Writing either shows immediately on the
  **VIEW CHARACTER** sheet but does **not** level the character - not on the
  sheet, not when XP is set far over the threshold (tested to 1,000,000 vs a
  8000 requirement).
- The level-up fires only on the **experience-award path**: a fight's
  chunk-74 award (`gpl_world_party_award` / `member_update_levels`
  equivalent) recomputes each class level from XP and writes `+0x24` plus the
  derived columns. Set XP just under the threshold, win one wave, and the
  award levels the member.
- Observed: Gerakis (gladiator) 3 -> 4 at EXP 8804. The level-up recomputed
  HP 54 -> 66, AC 4 -> 3, and DAM to `1.5x1D6+12`, and updated HD/PSI. So the
  routine writes level + HP/AC/derived stats; the XP row thresholds are the
  printed 2e fighter column (fighter 4th = 8000, 5th = 16000).
- There is no "level up" button in the party stats view. The two icons
  top-left of each portrait are the **leader selector** and **auto-combat**
  toggle (auto-combat makes the member close and attack on its own).

### Absolute segment `0x3c0` is never populated in normal play

The melee stat-mod consumer `fn_7cbb0` reads `es = 0x3c0` (immediate) and
tests `es:[cls*4]` bits. A read/write watch on `3c0:0` and `3c0:80` fired for
**neither** a full four-party arena fight, a save load, nor the observed
level-up; the segment stayed all zero throughout. The class table at
`[DS:0x165d] -> (offset 4, segment): ...` **is** populated (the walker's input
rows, `0f 27` sentinels). So the STR/DEX/Con "bit-set" table is either unused
in DS1 or lives in a different runtime segment; it is **not** produced by
level-up. The modern engine's PHB stand-in stays INFERRED but is unreachable
in practice - the byte-verified term is the 0/1 bit-set test.

### DGROUP table pointers are `(offset : segment)`, offset `4`

The pointer cells `DS:0x165d/0x1661/0x1665/0x1669` hold `04 00 <seg lo>
<seg hi>`: **offset 0x0004, segment `<seg>`**. `les 0x1665,%bx` therefore
loads `bx=4, es=<seg>`; the tables start at offset 4 of the pointed segment,
not at `DS:0x<seg>`. Reading them as `DS:offset` yields the spurious
"all 0xFF / all zero" tables. Verified: combat records at `0x77bd:4`
("Gerakis"), IT1R at `0x7856:4`, class table at `0x7563:4`, character
records at `0x7771:4` (stride 71).

### THAC0 input row is absolute segment `0x420`

`fn_87666` does `mov $0x420,%es` then `es:[bx+3]` with `bx=i<<2`. Absolute
segment `0x420` (read as `420:0`) is populated in play: rows keyed by class
id 8..`0x18`, start `0x4200`, stride ~`0x1f`, `+4` = the per-class THAC0
column value. This is the runtime input the HD-based THAC0 formula indexes.

### The arena waves are the fastest live XP source

After the intro bout, linger in the arena: the announcer taunts ("Yell
something back at the Announcer?", answer with the `N` key) and sends
successive waves ("These gladiators wish to fight again!"). Each won wave
awards XP through the chunk-74 path. Auto-combat lets the party fight
unaided; per-unit turns still use the GUARD/WAIT/END TURN menu.

### Opcode coverage after the cheap-target sweep

`0x33 search` now has a DS1 host hook (`w_search`): the VM parses the value +
qualifier tail and the world resolves a live object handle to itself, the
none sentinels (`-1`/`0xffff`/`0x7fff`) and unknowns to `0xffff` (the original
`@file 0xa0c8` is a mouse picker; headless is deterministic). `0x24 shop`
already surfaces the `SHOP` request screen through the effect path (the
handler `@file 0xa962` evals the id and opens the shop UI far `0x4251:0x98`);
the id itself is not yet threaded to the screen. Both are pinned/covered by
`test_gplworld` and `test_gplvm`.

### Morale: DS1 has no morale check (verified negative, 2026-12-07)

There is no AD&D morale roll, no HP-fraction retreat rule and no rout die in
the arena fight. The combat AI reads the actor's status (`+0x1c`), allegiance
(`+0x1d`) and stat bytes, but never the combat-record HP; the actor flag word
`0x3b0:+0x41` is set by spells/scripts, not by HP. Every "flee/rout/panic"
string in `RESOURCE.GFF` belongs to a spell (ENTANGLE, FEAR). The only way a
combatant stops fighting is the **FEAR** effect (failed save -> effect 17),
which makes it spend its turns moving away (either side). The modern engine
models this and pins the absence of an invented morale roll
(`tests/test_morale.c`).

### Sprite/animator addresses: CORRECTED (2026-12-08)

**Earlier entries here (and in memory) wrongly declared the sprite/animator
addresses "broken". That was OUR error.** The numbers in the notes are
**code.bin offsets** (`code.bin = DSUN.EXE[0x5400:]`, i.e.
`file = codeoff + 0x5400`), NOT raw file offsets. Checked correctly:

- code.bin `0x20aff` -> file `0x25eff` = `55 8b ec 83 ec 04 56 8b` (a real
  prologue - the sprite-slot allocator).
- code.bin `0x20290` -> file `0x25690` = `55 8b ec 56 8b 56 06` (slot setter).
- code.bin `0x1f51a` -> file `0x2491a` = `55 8b ec 83 ec 22 56 57` (contains
  the `sub sp,0x22`).

Reading the *same number as a file offset* yields unrelated bytes
(`file 0x20aff` = `75 03 e9...`) - that is what misled the earlier passes. The
`units/*.asm` deck and the generated address index use code.bin offsets too.

What the recon (survey-sig) established from these real addresses:

- Segment **`0x3e60`** is real (`mov ax,0x3e60; mov es,ax` at code.bin
  0x1dfc3, 0x1e1cd, ..., 0x20861...), **record stride `0x10`** (16 B), count
  cell `ds:0x1f84` (cap `0x12c`). There is **no `0xc230`** immediate: the
  13-byte-slot-at-0x3e60:0xC230 model is fiction.
- `0x20aff` = sprite-slot allocator (`0x20ba6` = list add/find, append at
  `ds:0x1f84*0x10`); `0x2104f` = z-sort into a stack scratch array
  (`ds:0x5740` zeroed); `0x20d63`/`0x20dd5` = display-list insert/remove on
  **8-byte records at `ds:0x8e94`**, count `ds:0x1f74`.
- The per-object animator/draw step is `0x1fe55` (its record copy at
  0x203b2 writes 10-byte draw records at `ds:0x57d0`; clip test inline at
  0x2050d). Object slots are 0x20-byte at `ds:0x6694`.

Still not located: the top-level per-frame loop that drives 0x1fe55 over all
objects (likely reached by a far segment-table call, not a near `e8`).

### SCMD animator advance: one record per tick (verified 2026-12-08)

The animator advance loop's real body is at **file 0x1ffaf** (`55 8b ec 81
ec 4c 06 56 57`; NOTE this is a FILE offset, unlike the code.bin offsets in
the section above - `file 0x1ffaf` != code.bin `0x1fe55`, they are two
different animator-related functions), advance loop 0x20323–0x205b6 — *not* the `0x202d9` the
`units/*.asm` deck claims (that region is byte-displaced; see the address-model
note above). Verified flow:

- `0x20536`: `movb $0,es:0x10; mov al,-0x1fc(bp); mov al,es:0x11` — a **pure
  index write**. A jump record (flag 0x01) is never drawn; its target draws on
  the **next** tick. The "jump record double-shows at 2× rate" belief was a
  misreading of two compares against the *same* 6-byte entry.
- `0x205b6`: `cmpw $0,-0x16(bp)` closes every path — **one record per call**,
  no catch-up loop.

The engine previously had a 64-iteration catch-up loop in `object_animate`
(not oracle behaviour) and has been changed to one record per tick, stamping
with `now` like the oracle. `test_jump_rate` (`tests/test_region_anim.c`) pins
the exact 24-tick sequence at oracle speed (`region_view_scmd_speed(1,1)`).

### Offset discipline (read this before citing any address)

An address lives in one of **three spaces**; name it and check it:

- **code.bin offset** — `code.bin = DSUN.EXE[0x5400:]`, so
  `file = codeoff + 0x5400`. This is what `units/*.asm`, the generated
  address index and most notes use (`fn_20aff` = code.bin `0x20aff` =
  file `0x25eff`).
- **file offset** — a raw position in `DSUN.EXE` (e.g. the animator at
  file `0x1ffaf`; a *different* function from code.bin `0x1fe55`).
- **neither** — overlay payload, runtime-relocated code, DGROUP/key cells
  (e.g. `0x5d0`, `0x138c`, `0x3e60`, `0x1f74`). Resolve these from a live
  `EV`/byte read; a static `file − 0x5400` says nothing about them.

Code.bin and file offsets differ by `0x5400`, so the same number is
different bytes in each space. A whole round of "the sprite addresses are
broken" came from reading code.bin numbers as file offsets. **Always
disassemble the exact offset (in the right space) and paste the line before
trusting it.** Enforced in `AGENTS.md` → "Offset discipline".

### Sprite pipeline: the two-stage model (reconciled 2026-12-08)

The oracle draws sprites in three stages; the engine currently fuses them into
one painter's-order pass over the object array (`region.c`).

1. **Object records** — `DS:0x6694`, stride `0x20`, count `DS:0x1f72`
   (live-verified: 4 records then `0xFF` sentinels).
2. **Sprite records** — segment `0x3e60`, stride `0x10`: at code.bin `0x20a22`
   the engine does `mov ax,0x3e60; mov es,ax` then `es:0x6(%bx)` (dword) and
   `testb $0x2,es:0xe(%bx)` with `bx = si<<4`. Activity count `DS:0x1f84`
   (cap `0x12c`). **Note:** `0x3e60` is a *relocated* segment constant, so a
   raw `seg:off` dump of the literary value reads unrelated bytes; the
   *structure* (stride 0x10, +6 dword, +0xe flags) is what is verified. The old
   "`0x3e60:0xC230` 13-byte slots" was wrong on both counts.
3. **Display list + draw records** — z-sorted 8-byte entries at `DS:0x8e94`
   (count `DS:0x1f74`) built by `0x2104f`, then 10-byte draw records at
   `DS:0x57d0` `{x, y, w, h, zkey}` written by the animator's inline record copy
   (code.bin `0x203b2`), with a clip-rect test at `0x2050d` (rect
   x∈[bp+0xa],[bp+0x6], y∈[bp+0xc],[bp+0x8]).

Key code: `0x1fe55` animator/draw step (canonical: object = `0x6694 + slot*0x20`),
`0x20aff` slot allocator, `0x20ba6` list add/find, `0x2104f` z-sort,
`0x20d63`/`0x20dd5` list insert/remove. The top-level per-frame loop that
drives `0x1fe55` is still unsourced (reached by a far segment-table call).

### Sprite draw records: implemented (2026-12-09)

The live capture (write watch on `ds:0x57d0` in arena combat, code bp at the
verified store) pinned the per-object draw step at **file 0x26baa = code.bin
0x2176c**, which writes 10-byte records into the DGROUP array `ds:0x57d0`:

| off | field | source |
| --- | ----- | ------ |
| +0 | x | object record (`ds:0x6694 + idx*0x20`) +3 |
| +2 | y | +5 |
| +4 | w | +0x12 (signed byte) |
| +6 | h | +0x13 (signed byte) |
| +8 | zkey | the object index (back-reference, **not** a depth) |

The record is rectangle-rejected against the camera rect (code.bin `0x2050d`:
hidden when `x > right`, `x+w < left`, `y > bottom`, `y+h < top`). Draw order
is the caller-chosen slot (`ds:0x57d0 + slot*10`), not zkey.

Engine: `sprite_draw_rec` + `sprite_draw_rec_clip` (engine/map.h) model this;
`draw_object` builds the record and rejects before blitting; pinned in
`tests/test_actors.c`.

Live fact that settled an open question: in combat the active per-frame table
is **`0x57d0`**, not the `ds:0x8e94` 8-byte display list — `ds:0x1f74` stayed
`0` throughout. Still unmodelled: the slot **allocation/z-order** choice
(upstream of the writer; the engine keeps its painter's-order sort) and the
frame-index selection (`+7/+8`), also upstream.

### Sprite z-order: no spatial depth field (2026-12-09)

The byte at `seg 0x3e60` record `+0xf` — which an earlier note called a
"z-key" — is **always written as `0xFF`** by both sprite-record create paths
(`code.bin 0x20ad1`, `0x20b9c`); no data field feeds it. The draw pass sorts
by its current value (max 10-entry window, ascending), emits that window, then
`decb`s the byte (`0x21148`). Since all records start equal at `0xFF`, the
window is taken in **sprite-table (creation) order**, and successive passes
walk the same order 10 at a time.

So there is **no spatial depth field to decode**; the oracle's draw order is
table order via a 10-record sliding window. The record's `+0xa/+0xc` are
*packed coordinates* (helpers `0:0x60e` add / `0:0x431` compare), and there is
no stored width/height box — extents come from the BMP frame. The 8-byte list
at `ds:0x8e94` (count `ds:0x1f74`) is a coalesced distinct-position list
(insert `0x20d63` / remove `0x20dd5`), not bounding boxes.

Engine note: the current painter's-order sort is not the oracle's ordering,
but matching the oracle means reproducing table order in 10-record windows —
a visible ordering change that should be validated against screenshots before
adopting.

### Shop (GPL 0x24): contract verified, engine model implemented (2026-12-09)

**Handler** (`code.bin 0x5562`): `call 0x7d5f` (eval operand) → `push ax` →
`lcall 0x4251:0x98` (shop UI, an **FBOV overlay**, not statically readable) →
`pop cx` → `ret`. It **discards the result and stores no accumulator**, so
`0x24` has no return value.

**Operand**: a **shopkeeper entity** (`0x91 <u16BE>` = −106/−107 = `OJFF[abs]`).
Used exactly three times in the shipped GPL: chunk 23 `@0x1d0`, chunk 25
`@0x44e` and `@0x590`.

**Purchase detection is `search` (0x33), not shop's result** — chunk 25:
`retval(33)→GNUM[33]`, `shop -107`, `retval(33)→LNUM[0]`, then
`GNUM[33] > LNUM[0]` → "Thank you for your business" else "Perhaps you'll buy…"
(`GNUM[33] == 0` → "I have nothing left to sell"). `retval(0xNN)` is the nested
`0x8C 0xNN` call's return, and 0x33 is the opcode that stores the accumulator,
so the value behaves as the shopkeeper's **stock count**.

**Engine**: `engine/include/engine/shop.h` + `engine/src/save/shop.c` provide a
UI-agnostic model (`ds1_shop_open/refresh/price/cost/buy/sell/close`, status
enum, stock and sell lists). `w_service`'s `0x24` records the keeper and opens
the model; `w_search` returns the **stock count** for a shopkeeper (other
targets keep the old handle/`0xffff` mapping), so buying lowers the next search
result and the script's before/after test fires. Pinned by `tests/test_shop.c`.

**INFERRED / unknown**: the shop UI internals and the **price rule** (in the
overlay) — the model defaults to `ds1_item.value` at scale 1/1. Stock = the
keeper's item chain (no `give`/`take`/`setthing` near the calls).

**App still needs**: render `w->shop` (goods + sell lists, prices, money), route
clicks to `ds1_shop_buy/sell`, call `gpl_world_shop_close`, and call
`gpl_world_set_items` after loading SAVE/7 + IT1R/NAME.

### GPL `0x3A go` targets an object, not a tile (2026-12-09)

Evidence from shipped chunks (1..60, 21 `go` sites): param 1 is always an
**object id**, never coordinates — e.g. chunk 14 `clone -55, 3, ...` then
`go -41, -55` (same −55 = the cloned template); others pass −103/−148/−318 and
`GNAM[37]`/`GNAM[38]`. The 3-arg tile form is `0x3C goxy` (`goxy 82, 34, -41`),
and `0x09 getxy` packs x=low byte / y=high byte.

The engine previously read param 1 as a packed byte tile and set `x = y`. Now
`go` walks the mover to the **target's tile, snapshotted at issue time**
(distinct from `0x37 follow`, which keeps tracking). Opcode usage across the
corpus: clone 175, setrecord 44, **go 21**, setthing 1.

### GPL `0x25 clone`: six params, with a position (2026-12-09)

Handler at **file `0xa9c1`** (note: plain file offset; code.bin `0xa9c1` is
zeroed): `push 6; call 0xd57a` pops six VM cells, then pushes `es:0xc8`,
`es:0xc4` (bytes) and `es:0xc0`, `es:0xbc`, `es:0xb8`, `es:0xb4` (words) into
routine `0xcc27`, and stores its sign-extended AX into `es:0x31b`. `es:0xb4` is
param0 and the cells are consecutive, so:

| param | cell | meaning |
| ----- | ---- | ------- |
| p0 | 0xb4 | template (sprite = \|p0\|) |
| p1 | 0xb8 | **count** (the loop bound in `0xcc27`) |
| p2 | 0xbc | x |
| p3 | 0xc0 | y |
| p4 | 0xc4 | byte (spawn kind) |
| p5 | 0xc8 | byte (spawn kind) |

`0xcc27` loops `si < count`, calling far `0x4251:0x43` with
(template, x, y, byte4, byte5) and ORing each AX into the returned byte.
All 175 shipped sites pass exactly six args, with x/y = `GNAM[33]`/`GNAM[34]`
(the acting party position); p4 ∈ {1,5,6}, p5 ∈ {0,1}.

The engine previously created the copies at `(0,0)` and read only p0/p1. It now
applies the position, sprite and the two byte params (carried as `state`/`byte`;
their meaning lives in the unreadable `0x4251:0x43` overlay body, marked
INFERRED).

### GPL `0x40 setrecord`: depth 1 is the common form (2026-12-09)

Chain encoding: `0x40 | u16BE object | u8 depth | depth field bytes | value`.
A corpus scan of GPL chunks 1..60 found **203** setrecord blocks: **137 at
depth 1**, 21 at depth 2, 30 at depth 6 (plus a few others). The dominant
field id is **`0x4b`** (108 sites) = combat-record `+0x1e`; then `0x48`
(`+6`, the object id) and a scattering.

Objects: `>= 0x8000` mask to `0x7fff` and index party slots (`37 + slot`), so
`0x802c` = slot 7; `< 0x8000` are OJFF handles resolved through the runtime
handle table (`0x1a0a:0x623`).

The engine had an INFERRED `depth < 2 → no write` guard that made **137 of 203
shipped writes no-ops**, and read a depth-1 byte as the record *type*. Fixed:
depth 1 means the single byte is the field id and the record type is the
target's own (2 = combat record); depth ≥ 2 keeps the `{type,…,field}`
reading.

Tooling gap: `gpldis` does not decode the chain block (it prints bare
`setrecord` and mis-reads the chain bytes as the next opcode); the VM's
`exec_setrecord` is correct. A `gpldis` fix should consume
`complex_block_len()` like the VM.

Tooling note: `gpldis` now decodes the `0x40 setrecord` complex operand
(`obj 0xNNNN depth N .. = value`) instead of leaving it bare and re-reading
the chain bytes as the next instruction — that mis-decode had corrupted corpus
surveys. With the fix, accurate opcode frequencies over GPL chunks 1..60 are
**clone 177, setrecord 43, go 19, shop 3**; `setthing` (0x49) and `search`
(0x33) are used **nowhere** in the shipped scripts.

Correction to the numbers above: once `gpldis` decoded the operand, the real
depth distribution in GPL chunks 1..60 is **36 at depth 1, 7 at depth 2, none
deeper** (the earlier "203 blocks / 137 at depth 1 / 30 at depth 6" came from a
raw byte scan that counted false positives). The chain is
`{u16 object, u8 depth, depth × field-id}` — verified at file `0xc79c`/`0xc84d`
where the unpacker reads object, then depth (`mov ax,(%di)`), then loops
`si = 1..depth` over the next-byte reader. **Every byte is a field id; there is
no type byte** — the record type is the target's own (2 = combat record). The
engine previously read `fields[0]` as a type for depth ≥ 2, writing the wrong
offset on those 7 blocks; fixed, with depth1/depth2 tests.
