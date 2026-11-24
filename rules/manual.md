# Manual extracts — the tables the engine works from

Source: `docs/Manual.pdf` in the game install (49 PDF pages = 92 book
pages). Extracted with:

    nix shell nixpkgs#poppler-utils -c pdftotext -layout -f 45 -l 48 Manual.pdf out.txt

The tables below are transcribed from pp. 89-92 (appendix). Prose is
summarised, not copied.

## Level advancement (p. 90-91, imported)

Experience needed to reach the level; hit points per level.

| level | Fighter / Gladiator / Ranger | Cleric / Druid | Preserver | Thief | Psionicist |
| --- | --- | --- | --- | --- | --- |
| 1 | 0 | 0 | 0 | 0 | 0 |
| 2 | 2,000 / 2,250 / 2,250 | 1,500 | 2,500 | 1,250 | 2,200 |
| 3 | 4,000 / 4,500 / 4,500 | 3,000 | 5,000 | 2,500 | 4,400 |
| 4 | 8,000 / 9,000 / 9,000 | 6,000 | 10,000 | 5,000 | 8,800 |
| 5 | 16,000 / 18,000 / 18,000 | 13,000 | 20,000 | 10,000 | 16,500 |
| 6 | 32,000 / 36,000 / 36,000 | 27,500 | 40,000 | 20,000 | 30,000 |
| 7 | 64,000 / 75,000 / 75,000 | 55,000 | 60,000 | 40,000 | 55,000 |
| 8 | 125,000 / 150,000 / 150,000 | 110,000 | 90,000 | 70,000 | 100,000 |
| 9 | 250,000 / 300,000 / 300,000 | 225,000 | 135,000 | 110,000 | 200,000 |

Hit points: fighters, gladiators and rangers roll **1d10** per level;
clerics and druids **1d8**; thieves and psionicists **1d6**; preservers
**1d4**.

Two things this settles:

- the **gladiator uses the Paladin/Ranger table** (2,250 / 4,500 / ...),
  not the fighter table — which is what `DS_XP_ROW_GLADIATOR` already does,
  and the shipped game does *not* do (its stored row for class 10 is the
  fighter row). The manual is on the engine's side.
- the manual gives the **druid the cleric table** (1,500 / 3,000 / ...),
  while the 2e Player's Handbook and the game's own stored table both use
  2,000 / 4,000 / 7,500. The engine keeps the PHB/game numbers; this is the
  one place the manual is the odd one out.

## Racial ability adjustments (p. 89, imported)

| race | adjustments |
| --- | --- |
| Dwarf | +2 Con, +1 Str, -1 Dex, -2 Cha |
| Elf | +2 Dex, +1 Int, -1 Wis, -2 Con |
| Half-elf | +1 Dex, -1 Con |
| Half-giant | +4 Str, +2 Con, -2 Int, -2 Wis, -2 Cha |
| Halfling | +2 Dex, +2 Wis, -1 Con, -1 Cha, -2 Str |
| Human | none |
| Mul | +2 Str, +1 Con, -1 Int, -2 Cha |
| Thri-kreen | +2 Dex, +1 Wis, -1 Int, -2 Cha |

The half-giant's +4 Strength is why the pregenerated Gerakis has Strength
24 - and that is what identified race id 5 (see `character-creation.md`).

## Spell progression (p. 91-92, imported)

Cleric spells per level, by caster level (levels 1-5 of spell):

| caster level | 1 | 2 | 3 | 4 | 5 |
| --- | --- | --- | --- | --- | --- |
| 1 | 1 | - | - | - | - |
| 2 | 2 | - | - | - | - |
| 3 | 2 | 1 | - | - | - |
| 4 | 3 | 2 | - | - | - |
| 5 | 3 | 3 | 1 | - | - |
| 6 | 3 | 3 | 2 | - | - |
| 7 | 3 | 3 | 2 | 1 | - |
| 8 | 3 | 3 | 3 | 2 | - |
| 9 | 4 | 4 | 3 | 2 | 1 |

Preserver spells per level:

| caster level | 1 | 2 | 3 | 4 | 5 |
| --- | --- | --- | --- | --- | --- |
| 1 | 1 | - | - | - | - |
| 2 | 2 | - | - | - | - |
| 3 | 2 | 1 | - | - | - |
| 4 | 3 | 2 | - | - | - |
| 5 | 4 | 2 | 1 | - | - |
| 6 | 4 | 2 | 2 | - | - |
| 7 | 4 | 3 | 2 | 1 | - |
| 8 | 4 | 3 | 3 | 2 | - |
| 9 | 4 | 3 | 3 | 2 | 1 |

Cleric Wisdom bonus spells (p. 91), extra spells per spell level:

| Wisdom | 1 | 2 | 3 | 4 | 5 |
| --- | --- | --- | --- | --- | --- |
| 15 | 2 | 1 | - | - | - |
| 16 | 2 | 2 | - | - | - |
| 17 | 2 | 2 | 1 | - | - |
| 18 | 2 | 2 | 1 | 1 | - |
| 19 | 3 | 2 | 1 | 2 | - |
| 20 | 3 | 3 | 1 | 3 | - |
| 21 | 3 | 3 | 2 | 3 | 1 |
| 22 | 3 | 3 | 2 | 4 | 2 |

## Rules summary (prose, not copied)

- **Eight classes**: Fighter, Gladiator, Ranger, Cleric, Druid, Preserver,
  Psionicist, Thief. Eight races: dwarf, elf, half-elf, half-giant,
  halfling, human, mul, thri-kreen.
- **Clerics, druids and rangers choose an elemental sphere** (earth, air,
  fire, water) at creation. Clerics get major access to their element and
  minor access to the Sphere of the Cosmos; rangers can cast from their
  sphere from 8th level; druids hold the Sphere of the Cosmos plus their
  element. A cleric's element also restricts which weapons may be used.
- **Alignment**: party members must be good or neutral; evil is not allowed.
- **Experience**: multi-class characters divide all earned experience
  equally between classes. This matches the save format - the stored XP is
  the per-class share, so a two-class character at 2,120 in each slot has
  earned 4,240 in total.
- **Dual-class** is human only and may be done twice, for three classes;
  the old class's abilities are lost until the new class passes its level.
- Prime requisites of 16+ give a 10% experience bonus.

## Engine notes

Already implemented (`engine/src/engine/rules.c`): the eight experience
tables, `ds_rules_class_xp_row` / `ds_rules_class_group` /
`ds_rules_class_level`, THAC0, saving throws, attacks per round,
specialisation, and the ability-score tables.

Not implemented yet, in the order a creator needs them:

1. **Racial ability adjustments** - the table above; nothing in the engine
   applies it (`ds_rules_race_adj` is the natural entry point).
2. **Hit dice per class** (d10/d8/d6/d4) - HP is only ever read from a
   save or a fixture.
3. **Spell progression and the Wisdom bonus table** - the engine stores
   which spells a character knows but cannot derive the slots.
4. **Sphere access** - the element is a bitmask in the saved spell data
   (Air `0x80`, Earth `0x40`, Fire `0x20`, Water `0x10`) and nothing in the
   engine interprets it.
5. **Prime-requisite experience bonus** (10% when a prime requisite is 16+).
