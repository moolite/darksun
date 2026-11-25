# Spells and spell effects — engine-native, not GPL

Short answer: **spells are engine data and engine code. GPL scripts never
define or cast a spell.** A spell is a 32-byte record in a power table
inside `DSUN.EXE`; the cast path, saving throws, durations and effect
dispatch are compiled engine code. GPL only starts and observes fights.

## The evidence

1. **No GPL cast opcode.** The VM's opcode table (`engine/src/gpl/gpl.c`,
   `MNEMONICS`, 0x00-0x80) has no cast entry. The nearest opcodes are
   `damage` (0x2D), `p damage` (0x0B), `fight` (0x36), `request` (0x22) and
   the attack/tile triggers; none takes a spell id.
2. **No request code casts.** `tools/gplreq.py` decodes the DS1 request
   dispatcher: codes 1..20 are rest, object activation, flag writes, random
   encounter (8), coordinate placement and arena/fight plumbing (14).
   There is no cast/power code.
3. **The GPL corpus has no spell definitions.** `strings GPLDATA.GFF`
   finds only "Psionic Blast" and "Spellbook" as dialogue text. The 217 GPL
   chunks carry no spell records, names, damage dice or durations.
4. **The mechanics live in the EXE.** DS1 keeps a 196 x 32-byte power table
   at file offset `0x41F70` (records 0..171 = SPIN 1..172, 172..178 = stat
   powers SPIN 249..255, 179..195 = innate monster powers). The
   per-spell level is the first byte of the 138 x 7-byte array at
   `0x4512C`. Names and descriptions are `SPIN` chunks in `RESOURCE.GFF`.
5. **The cast path is compiled.** OpenDS's `spell-effects.md` pins the DS1
   casting module (ovr32), the status/effect services (ovr28), the
   per-round effect processor (ovr30) and the spell applier (ovr9); the
   original's own symbol inventory names CastSpell/DoMagicAndPsi.

So a port has to implement the rules itself; there is nothing to reuse from
the script VM. That is exactly what the engine does.

## The record (32 bytes)

Measured against the local `DSUN.EXE`; the field order matches OpenDS
`object-formats.md` section 6.

Spell ids group by class: **1..69 preserver, 70..138 cleric/priest,
139..172 psionic, 249..255 stat powers**. `ds_spells.first_cleric_spell`
holds the 70 boundary so another ruleset can move it.

```
+0  u8   data0          ai type / repeat count
+1  i16  range          feet; -2 touch, -1 self
+3  u8   range_per_level
+4  u8   duration packed (low nibble dice, high nibble sides)
+5  u16  duration_per_level
+7  i16  duration unit  0 instant, 60 rounds, 600 turns, 3600 hours,
                        -9999 indefinite, -1 event
+9  u16  area
+11 u8   area_per_level
+12 u8   target         1 point, 2 wall/line, 3 ally, 4 enemy,
                        5 anyone, 6 cone, 7 self
+13 i16  cast FX
+15 u8   cast sound
+16 i8   thrown
+17 u16  special
+19 u8   thrown sound
+20 i16  hit / FX
+22 u8   hit sound
+23 i8   aoe shape id
+24 u8   data1
+25 i8   effect byte   (0 = the generic damage/duration path)
+26 u16  damage type   (1 poison, 2 fire, 4 cold, 8 blunt, 0x10 cutting,
                        0x20 piercing, 0x40 acid, 0x80 electric,
                        0x100 draining, 0x200 magic, 0x400 mental,
                        0x800 death)
+28 u32  damage packed
```

### Damage word

```
byte0  plus(5) | dice_plus(3)
byte1  div(3)  | dice(5)
byte2  sides(4)| scale(4)
byte3  savable(1) | save_mod(4s) | save_type(3)
```

Decoded by `ds_spell_damage_dice()`:

- `div == 0`: flat `dice`d`sides` + `plus`.
- `div == 1`: `(dice_plus * level + dice)`d`sides` + `plus * level`.
  Fireball 1 die/level; Burning Hands 1d3 + 2/level.
- `div > 1`, `scale` set: `((level + dice_plus) / div)`d`sides` + `plus`.
  Magic Missile `((level+1)/2)d4+1`.
- `div > 1`, no `scale`: flat `dice_plus` dice (Flame Arrow 5d6).

`sides == 0` means no dice (handler-side damage or a pure effect).

### Save

`save_type`: 1 poison, 2 wands, 3 petrification, 4 breath, 5 spells,
6 paralyzation, 7 death, 8 magic. `save_mod` is a signed 4-bit number;
the catalogue prints it after the category (`spells-2` = save at -2).
`ds_spell_save_category()` maps the type onto the five 2e save columns.

### Duration

`(NdS + duration_per_level * level)` units; the unit multiplier is the
original's time encoding (60 = rounds). `-9999` is indefinite and `-1`
expires by event. The engine converts to combat rounds in
`duration_rounds()`.

### Effect byte

The effect byte is not a central table index. The original turns it into a
bit in a per-target 10-byte status block and dispatches special behaviour
in compiled case chains (OpenDS enumerated them; there is no jump table).
Examples: 10 charm family, 17 fear, 23/24 invisibility, 34 hold,
51 web/entangle/quicksand, 40 resist fire, 36 resist cold.

The engine keeps the same split: the data carries the effect byte and the
duration; `engine/src/rules/spells_ds1.c` labels the effects whose meaning
follows from the spell text, and the engine implements only what it can
state exactly. Today that is **hold** (loses its turn), **fear** (flees
instead of acting), **invisibility** (the AI cannot find the target) and
**charm** (the target fights for the caster until expiry). The same rule
table carries the numeric AC/save/damage modifiers: Armor (AC 6), Shield
(AC 4), Spirit Armor (AC 4, +3 saves), Barkskin (+1 AC per 4 levels, +1
saves), Magical Vestment (AC 5 +1 per 3 levels past 5), Ironskin (physical
immunity), Resist Fire/Cold and Protection from Lightning (half damage of
that type), and Inertial Barrier (half poison/gas, cold, piercing and
acid). Effects without a rule stay uncastable.

### Psionic disciplines

The 34 powers fall into the manual's three disciplines by id range:
**psychokinesis (Kinetics) 139-144, psychometabolism (Metabolic) 145-158,
telepathy (Telepath) 159-172**. This is the manual's chapter order
(Detonate/Disintegrate/Project Force, then the psychokinetic devotions;
Animal Affinity/Energy Containment/Life Draining, then the psychometabolic
devotions; Domination .. Thought Shield), and it matches the per-character
`PSIN` chunk.

`PSIN` is 7 bytes = **three 16-bit discipline flags plus an `0xff`
terminator**: flag 0 Kinetics, flag 1 Metabolic, flag 2 Telepath. A
psionicist may hold all three (the creation screen's PSIONICS toggle
selects them like clerical spheres); a wild talent has one. Verified on
CHARSAVE: Garn/Killer/Ulf (fighter/rangers) have one flag each and their
`PSST` powers sit in that discipline (plus the shared Mind Blank); the
psionicist pool characters have all three flags and powers from all three
ranges.

### PSP costs (psionics)

The manual prints an INITIAL COST and MAINTENANCE COST for every power
(book pp. 80-86). They are transcribed into `ds1_psionic_costs[]` in
`engine/src/rules/spells_ds1.c`; the combat record's `+2` PSP and the
character record's base PSP (`+0x0c`) supply the pool. "Varies" is stored
as `-1` and those powers are refused until a handler can pick the amount.

| id | power | initial | upkeep |
|---:|---|---:|---:|
| 139 | Detonate | 18 | - |
| 140 | Disintegrate | 40 | - |
| 141 | Project Force | 10 | - |
| 142 | Ballistic Attack | 5 | - |
| 143 | Control Body | 8 | 8 |
| 144 | Inertial Barrier | 7 | 5 |
| 145 | Animal Affinity | 15 | 4 |
| 146 | Energy Containment | 10 | - |
| 147 | Life Draining | 11 | - |
| 148 | Absorb Disease | 12 | - |
| 149 | Adrenalin Control | 8 | 4 |
| 150 | Biofeedback | 6 | 3 |
| 151 | Body Weaponry | 9 | 4 |
| 152 | Cell Adjustment | 5 | - |
| 153 | Displacement | 6 | 3 |
| 154 | Enhanced Strength | varies | varies |
| 155 | Flesh Armor | 8 | 4 |
| 156 | Graft Weapon | 10 | 1 |
| 157 | Lend Health | 4 | - |
| 158 | Share Strength | 6 | 2 |
| 159 | Domination | varies | varies |
| 160 | Mass Domination | varies | varies |
| 161 | Psychic Crush | 7 | - |
| 162 | Superior Invisibility | varies | 5 |
| 163 | Tower of Iron Will | 6 | - |
| 164 | Ego Whip | 4 | - |
| 165 | Id Insinuation | 5 | - |
| 166 | Intellect Fortress | 4 | - |
| 167 | Mental Barrier | 3 | - |
| 168 | Mind Bar | 6 | 4 |
| 169 | Mind Blank | 0 | - |
| 170 | Psionic Blast | 10 | - |
| 171 | Synaptic Static | 15 | 10 |
| 172 | Thought Shield | 1 | - |

Initial cost is spent once per cast; upkeep is charged at the start of
every round while an effect is active. A caster whose `max_psp` is 0
(scripted or unknown records) is not blocked by the cost but still has the
pool decremented.

Each power also carries the manual's POWER SCORE line (ability and signed
modifier), transcribed alongside the cost. Activation rolls d100 against
`(ability + modifier) x 5%`, clamped to a score of 1..20; a roll of 100
always fails, so even a 20 score can fail occasionally. A failed attempt
uses the character's action and spends half the initial cost (rounded up).
Actors with `max_psp == 0` skip the roll because their sheet is unknown.

Variable costs follow the revised Dark Sun psionics tables:

- **Domination** and **Mass Domination** pay by the subject's level/HD:
  6/3, 12/6, 22/11, 32/16 or 50/25 (initial/upkeep) for 1-5, 6-10, 11-15,
  16-20 and 21+. Mass Domination pays one such cost per subject, up to five,
  and each charmed victim keeps its own upkeep.
- **Superior Invisibility** costs 6 PSP per creature hidden from and 5/round.
- **Enhanced Strength** sets Strength to 24, charges twice the added points
  to activate and one PSP per added point per round.

The engine data does not carry this table. The 32-byte power records have no
cost field and no flat cost array matches the manual. The routine earlier
taken for a PSP helper is not one: `ovr5` file `0x56cc0+0x20a1` indexes the
21-byte **item** pool and the 20-byte IT1R pool, checks IT1R flags bit
`0x02` (psionic-capable item), subtracts the cost from the item's `+2`
(charges) and returns the remainder, calling `0xa0:0x1cd6` when it is
empty - a charged-item helper. The callers still compute the amount, so the
variable-cost formula remains unlocated; the revised Dark Sun tables above
are the source for the variable cases.

### Area geometry

The shape comes from the record itself: `area`/`area_per_level` in feet
(10-ft map tiles) and the `target` field - value 1 is a sphere, 2 a
one-tile-wide line/wall, 6 a 90-degree cone. Fireball is therefore an
8-tile sphere, Wall of Fire a line, Cone of Cold a cone. Other area
targets (Mass Domination) fall back to every opponent.

The record's `+23` byte is an **aoe shape id**. It is not a small enum:
the 45 area spells each carry a distinct value in 1..44 (`0xff` = no
area, 149 records). Those ids index a 45 x 18-byte table of `0x32a`
bytes at file `0x41c10` (segment-table entry 117, immediately before the
power records at `0x41f70`). Each row holds a high word in
`0x2010`..`0x20e5`, a small offset, and a tail of small signed values
such as `3c 00 14 00 14 00` (60, 20, 20) or `a0 00 b0 ff`
(160, -80).

So the ids select per-spell area data - a row with a sprite-like id in
`0x2010`..`0x20e5` and its own sizes/offsets - rather than a shape enum.
That is consistent with the ids being one per spell: the original can
give every area spell its own footprint.

The table is resident, not loader-only, and the runtime copy is
byte-identical to the file: in the combat state it sits at linear
`0x44a50` (file `0x41c10` plus the usual `0x2e40` image delta), so
nothing in it is relocated. The `0x3a8` literal in ovr32 is the
compiler's segment encoding of table entry 117 (`117 << 3 = 0x3a8`),
which is why that routine resolves to this table.

Row `i`'s first word is the **spell record index that owns aoe id `i`**.
That holds for 44 of the 45 rows; row 19 is stale (it still names record
47, and no spell uses id 19). It is not a shape code.

`target` plus `area` therefore stay the geometry source in the engine.
The row's remaining bytes - the `0x20xx` id, the byte at `+7`, and the
three trailing sizes such as `60/40/40` or `160/-80` - are per-spell
area data the cast path feeds to its own routines. Their exact meaning
is still unlabelled, but no field in the row separates a sphere from a
line or a cone.

Cell Adjustment's exact engine value is also known: the per-spell handler
at ovr32:0xA02 pushes 2 before the shared heal routine, so it heals a flat
2 hit points.

### Psionic Blast

The ovr32 dispatch table is two parallel 38-entry arrays at module
`0xD96` (record index) and `0xDE2` (handler offset); record 169 (SPIN 170)
maps to `0x0B2B`. That handler:

```
mov al,[bp+0x10] ; arg 0 = apply, anything else skips
les bx,[bp-0x8]  ; the target's charrec
mov ax,es:[bx+8] ; base_hp
shl ax,1 ; cwtd ; idiv 10   ; base_hp * 2 / 10
les bx,[bp-0xc]  ; the target's combat record
mov dx,es:[bx]   ; hp
sub dx,ax        ; hp - a fifth of the maximum
jg  apply        ; only when the result is still positive
jmp tail         ; otherwise no hit at all
```

So it removes a fifth of the target's maximum and **cannot kill**: when
the subtraction would reach zero the original skips the hit entirely.
The SPIN text says "thinks it has lost 80% ... when it loses 20% it falls
unconscious", which does not match a single 20% hit; the compiled handler
is the authority here, and the engine follows it (one fifth, spent PSP,
no lethal case).

The same table gives record 172 (RESTORE PSIONIC STRENGTH POINTS) the
handler at `0x09C6`, which is a stub pushing `0x44` and its argument into
a shared routine, and records 178/186 the shared `0x0C82` - a status-flag
setter, not a stat write. The seven stat powers (`SPIN 249..255`,
records 172..178) therefore do not look like castable "+1 stat" effects;
they stay unimplemented pending a closer read.


## Engine layout

Same data/code split as the ruleset:

| file | role |
|---|---|
| `engine/include/engine/spell.h` | decoded record, dice and flags; public API |
| `engine/src/rules/spells_ds1.c` | the raw 196 records, SPIN names, levels, effect labels |
| `engine/src/engine/spell.c` | packed-word decoding, save mapping, targeting, effect lookup |
| `engine/src/combat/combat.c` | applies damage, saves and effects to combatants |

`ds_ruleset.spells` points at the table, so another game is another
`ds_spells` file and no engine change. `ds_spells_active()` follows the
active ruleset and falls back to DS1.

Combat now:

- gates casting on the **known lists**: `SPST` (ids 1..138) and `PSST`
  (139..172) from CHARSAVE; scripted actors fall back to their small
  `spells[]` list;
- keeps **one slot pool per casting class** and picks the pool from the
  spell id: ids 1..69 are preserver, 70..138 are priest (the data's
  `first_cleric_spell`). A fighter/preserver casts at the preserver level,
  and a cleric/preserver keeps the two pools apart. Slots are per fight;
  psionics spend PSP instead;
- looks spells up by id with `ds_spell_find()` (the app's spell bar already
  uses the same ids);
- rolls damage with `ds_spell_damage_dice()` and scales area spells by
  `ds_spell_is_area()` (point/wall/cone records with a nonzero area);
- rolls the target's saving throw from the 2e class/level tables
  (`combatant.saves`), applying `save_mod`;
- reads the **handler-side dice/behaviour** for the spells whose damage
  word is empty: Cure Light (1d8), Cure Serious (2d8+1), Cure Critical
  (3d8+3), Detonate (1d10), Vampiric Touch (1d6 per two levels, drained to
  the caster), Life Draining (1d6 drain), Disintegrate (failed death save
  kills) and Enhanced Strength (set to 24, variable cost). Project Force
  adds the target's effective AC to its 1d6. Psionic Blast takes a fifth
  of the target's maximum hit points and skips the hit when that would
  reach zero, so it never kills. Healing picks the wounded ally (or self)
  and the AI heals below half HP;
- applies effect rules through `ds_spell_effect_rule()` and keeps an
  active-effect list on each combatant, ticking one round at a time. AC
  effects change the effective AC (armour sets, barkskin/vestment add),
  save bonuses lower the target number, resistance bits halve the matching
  damage type, Stoneskin spends a charge to absorb a hit, and a Minor
  Globe rejects spells up to its level, and Mirror Image redirects a hit
  to an image;
- blocks movement/attacks/casting while HELD, makes a FEARED actor flee,
  and hides INVISIBLE actors from the AI's target search.

## Verified numbers

`tests/test_spell.c` pins the formulas against the printed text:
FIREBALL 9d6 at 9th, MAGIC MISSILE 5d4+1 at 9th, BURNING HANDS 1d3+6 at
3rd, FLAME ARROW 5d6, WEB save at -2, HOLD PERSON 2 rounds/level, the
handler dice for the Cure family and Detonate, and DETONATE's empty damage
word. `tests/test_combat.c` pins the known-list gate, the 5th-level
preserver's single 3rd-level slot, Cure Light healing and its HEAL event,
Detonate's 1d10, Vampiric Touch's 2d6 drain at 4th, Disintegrate's failed
save, Project Force's 1d6+AC, fear's flight, invisibility's
untargetability, charm's side switch/expiry, the AC stacking of Armor +
Barkskin + Magical Vestment, Ironskin's physical immunity, Stoneskin's
charge consumption, Minor Globe's spell block and Mirror Image's image
redirection. The hold test also pins 2 rounds/level and the lost turn.

## Still open

- The stat powers `SPIN 249..255` (records 172..178). Only two reach the
  ovr32 dispatch: 249 (record 172) is a real **restore PSP** power
  (`0x09C6`, effect `0x44`), and 255 (record 178) shares handler `0x0C82`
  with innate monster records 186/187 (it reaches an item/armor message
  path, not a stat write). 250-254 have no handler and their records are
  stray copies (effect byte `0x22` hold, `0x33` web). None of 249-255 is in
  `PSST`, which covers 139-172 only, so they are not player-castable.
- Minor Spell Turning (49, effect byte 0) is the only anti-magic spell
  beyond Minor Globe; its behaviour is not located (no ovr32 handler).
- The `aoe_id` table is extracted (see above): it carries the owning spell
  record plus per-spell area data, and no shape enum. Area geometry uses the
  record's `area`/`target` fields. Lightning Bolt is target 1 / area 40 in
  the data itself, so a point area is faithful and the manual's "in its path"
  is a rules-text difference.
- Alignment-dependent effects: Protection from Evil's +2 is not applied
  because combatants carry no alignment. Spirit Armor's +3 is applied to
  all saves (it is "versus magical attacks" in the text).
- The engine's exact variable-cost formula was not recovered statically;
  the revised Dark Sun tables are used instead.
- Power-score feedback in the UI (the check happens, but the character
  sheet does not display the score yet).
- An explicit target picker: casting uses the mouse target or the first
  living foe; allies can be healed by clicking them.
- Spell-specific art and sounds, and the original's exact beat timings.
