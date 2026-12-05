---
title: Rules as written (AD&D 2e)
---

# Rules as written

The engine implements the printed rules, not the shipped games'
adjustments: the SSI games changed things for playability and for the
campaign, so where they disagree we follow the books. `engine/rules.{c,h}`
is the transcription; `tests/test_rules.c` pins every breakpoint.

Sources: AD&D 2e *Player's Handbook* (class tables, ability tables) and
*Dark Sun Campaign Setting (revised)* (p. 24 classes). The setting book
extracts to text with `nix shell nixpkgs#poppler-utils -c pdftotext`.

## Implemented

| rule | table | notes |
|---|---|---|
| attacks per round | PHB, warrior column | half-attacks: 1, 3/2 at 7, 2 at 13 |
| weapon specialization | PHB | 3/2 at 1, 2 at 7, 5/2 at 13 |
| THAC0 | PHB by class group | warriors 21-level; priest/rogue/wizard brackets |
| saving throws | game formula (`DSUN.EXE 0x45F7C`) | five categories, per-level base/rate/cap |
| Strength | PHB | hit/damage, 18/xx, 19-25 |
| Dexterity | PHB | AC and missile adjustment |
| Constitution | PHB | HP per die, warrior vs other |

## Dark Sun specifics

- Gladiator (setting p. 24): fighter tables, Paladin/Ranger XP table,
  proficient with all weapons, may specialize in any number of weapons,
  +4 unarmed, +1 AC per 5 levels from 5th (armor only), followers at 9th.
  No attack-rate ability of its own; the sheet's `1.5*1D8+11` is the
  specialist 3/2.
- Dwarf focus (+1 saves, +2 proficiencies), thri-kreen and half-giant
  ability ranges: see the race chapter.

## Verification against the books

`/home/lor/Documents/'AD&D 2e Complete Starter Set (Yellow Box).pdf'`
(81 MB, OCR text layer, extract with `pdftotext -layout`) carries the
ability tables and the basic combat procedure but **not** the class
progression tables — it is the intro set, with the PC numbers on cards.

Checked so far:

- **Strength** hit/damage 3-18 match exactly (18 = +1/+2);
- **Constitution** 3-18 match (warrior parenthesised bonus at 17/18);
- **Dexterity** defensive column matches; the *missile* column was wrong in
  the first cut (I had copied the defensive values) — corrected to
  -5/-4/-3/-2/-1/0 for 1-6, +1 at 16, +2 at 17-18;
- **THAC0 20 at 1st level** for a fighter, as implemented.

`/home/lor/Documents/'Players Handbook Revised (Premium Edition).pdf'`
has the class tables. Verified against it:

- **Table 15 (warrior melee attacks)**: 1-6 = 1, 7-12 = 3/2, 13+ = 2 —
  matches;
- **Table 35 (specialist attacks)**: melee 3/2 at 1-6, 2 at 7-12, 5/2 at
  13+ — matches (the other columns are missile types we do not use yet);
- **Table 53 (calculated THAC0s)**: warriors 20→1 one per level; priests
  20 (1-3), 18, 16, 14, 12, 10, 8; **rogues** 20 (1-2) then 19/18/17/…
  every two levels; **wizards** 20 (1-3) then 19/18/17/… every three. The
  first cut had the rogue and wizard brackets starting one step late, and
  the wizard THAC0 at 6th level wrong — both corrected;
- **Saving throws are not the PHB brackets.** `DSUN.EXE 0x45F7C` holds
  three bytes per save (base, rate, cap) for the four groups (file order
  priest, warrior, wizard, rogue) and the code computes
  `base - min(rate*(level-1)/100, cap)`. This is what the creator and the
  level-up code use: a ranger (warrior) is 13/15/14/16/16 at 3rd and
  12/14/13/15/15 at 4th; a psionicist (rogue) is 13/13/12/16/14 at 3rd
  where the PHB rogue bracket says 13/14/12/16/15. The engine implements
  the formula (`ds_save_growth`); the PHB Table 60 rows remain only as a
  fallback for rulesets without growth data.

Table 54 confirms the improvement rates used (priest 2/3, rogue 1/2,
warrior 1/1, wizard 1/3). Table 1 (Strength) also matches row for row,
including the exceptional ranges (18/51-75 = +2/+3, 18/00 = +3/+6) and
19-25 (+3/+7 through +7/+14).

Dexterity (Table 2, compiled appendix p. 308 / PDF 309) is now transcribed
in full too: the missile column is -6 at Dex 1, and 23 stays at +4 (only
24-25 reach +5); the defensive column reaches -5 at 23, -6 at 24. Two
entries in the first cut were off by one (Dex 1 missile, Dex 23 missile).

Constitution (Table 3) is transcribed in full, including the warrior
parenthetical column (17 +3, 18 +4, 19 +5, 20 +5, 21-23 +6, 24-25 +7)
and the system-shock / resurrection / poison rows; two warrior entries in
the first cut were wrong (17 was +2, 23 was +7). Every book table the
engine uses is now page-verified.

## Experience tables (from the game, not the book)

`DSUN.EXE` file `0x3e5a4`-`0x3e6dc` holds the class progression tables as
**16-bit words, one per level (1-20), level 1 = 0**, and they are the 2e
printed tables **divided by 100**:

| row | file offset | levels | first steps |
| --- | --- | --- | --- |
| priest | `0x3e5a4` | 20 | 1500, 3000, 6000, 13000, 27500, 55000, 110000, 225000, 450000 |
| druid | `0x3e5cc` | 10, then the priest tail | 2000, 4000, 7500, 12500, 20000, 35000, 60000, 90000, 125000 |
| warrior | `0x3e5f4` | 20 | 2000, 4000, 8000, 16000, 32000, 64000, 125000, 250000, 500000 |
| warrior (2nd copy) | `0x3e61c` | 20 | identical - fighter and gladiator |
| wizard | `0x3e644` | 20 | 2500, 5000, 10000, 20000, 40000, 60000, 90000, 135000, 250000 |
| rogue / bard | `0x3e6bc` | 20 | 1200, 2500, 5000, 10000, 20000, 40000, 70000, 110000, 160000 |

Every printed value matches the PHB once multiplied by 100, so the game did
not homebrew the progression - it homebrewed the *storage*. The divide
truncates, so the rogue's printed 1250 is **1200** in play (the stored word
is 12). Small, but real: a rogue reaches 2nd level 50 XP early.

The paladin and ranger rows are in the same block but do not align to whole
20-entry rows; they are not transcribed yet.

## Experience and level in the live character records

Save states give the party's live records directly (71-byte stride; the pool
is found by a signature of four consecutive records whose `+0x2a` rate byte
reads 3/3/2/2 - the rate confirmed above). Fields:

| offset | meaning | evidence |
| --- | --- | --- |
| `+0x00` | experience (u32), duplicated at `+0x04` | the only field that changes between states |
| `+0x24` | level | 3/2/1/2 across the party |

The states span one arena battle, so the same four characters read:

| character | before | after | level |
| --- | --- | --- | --- |
| 0 | 4244 | 5428 | 3 |
| 1 | 2580 | 2972 | 2 |
| 2 | 1244 | 2428 | 1 |
| 3 | 2580 | 2972 | 2 |

Those pairs match the stored tables: 5428 sits between the warrior's 4000
(3rd) and 8000 (4th), and 2428 is below the wizard's 2500 (2nd) but above
the warrior's 2000 - so character 2 is not a warrior, which is consistent
with a mixed party.

**The 1250-vs-1200 question is still open**: this party has no rogue, and
only the rogue/bard row (and paladin's 2250) is affected by the truncation.
One rogue at 1200-1249 XP would settle it.

## Character record layout (verified against a custom party)

`save/10.sav` holds a hand-built party whose composition is known, which
pins the fields:

| offset | field | check |
| --- | --- | --- |
| `+0x00` | XP of the first class | Morbad 2120 (thief: 2nd level), Railune 4244 (fighter: 3rd) |
| `+0x04` | XP of the second class | Morbad 3000 (fighter: 2nd), Roxpar 3000 (fighter: 2nd) |
| `+0x18` | race | 1 human, 2 dwarf, 3 elf - matches all four |
| `+0x19` | gender | 1 male, 2 female - matches all four |
| `+0x24`,`+0x25`,`+0x26` | level per class | Railune 3/0/0; Morbad 2/2/0; Roxpar 2/2/0; **Killer 2/2/3** |

Killer (Psionic/Preserver/Thief) is the first hard evidence of the
three-class limit: three level slots, and the third class is a level above
the other two. A single-class character leaves the trailing slots at zero
and repeats its XP in both XP slots.

The pairs check out against the stored tables: fighter 4244 -> 3rd
(4000), fighter 3000 -> 2nd (2000), preserver 3000 -> 2nd (2500),
thief 2120 -> 2nd (1250, and also 1200 truncated - this pair does not
discriminate).

The 1250-vs-1200 truncation is **closed as not worth chasing**: the arena
awards many hundreds of XP per fight, so a 50-point window is invisible in
play. Level is driven by the stored word, and the stored word for the rogue
row is 12, so the game uses 1200. No capture needed.

## Not yet wired

- spell/psionic effects and their saves
- encumbrance and movement rates beyond the record's base move

(Weapon dice, rate of fire, XP tables/level-up and missile ammo/thrown/
rate are wired; see [open items](../overview/open-items.md).)

## Classes: ids, experience tables and levels

The character record stores `real_class[3]` (save `+0x21..+0x23`). The game
maps a class id to one of eight experience tables with the byte table at
`DSUN.EXE 0x45f69`:

| id | 0-7 | 8 | 9 | 10 | 11 | 12 | 13 | 14-16 | 17 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| file table (`0x45f69`) | priest | druid | fighter | gladiator | wizard | psionic | psionic | ranger | rogue |
| level-up | priest | druid | fighter | gladiator | wizard | psionic | **ranger** | ranger | rogue |

Ids confirmed against live characters: **1 cleric, 9 fighter, 10 gladiator,
11 preserver, 12 psionicist, 13-16 ranger, 17 thief**, and **8 druid** (a
druid at 4000 XP is 3rd level, which only the druid row gives). **3** is a
priest-table class (a dwarf fighter/psionicist/x at 2200 XP is 2nd in all
three) whose name is not yet known; the ids 0-7 all point at the priest
table. The level-up follows the chosen base class, not the file table: a
live probe (2026-11-25) kept a 5th-level Air ranger (13) at 5th through
30968 and 32043 XP (the psionic 6th level is 30000) and made it 6th only at
36542, past the ranger 36000. The names behind 0-7 are still open.

XP is shared by every class of a character, and each class levels on its own
table when that value crosses the threshold. Eight live characters (the
shipped party and a hand-built one) satisfy this exactly - e.g. a
psionicist/preserver/thief at 2522 XP is 2nd (2,200), 2nd (2,500) and 3rd
(2,500). The engine derives the levels from the stored XP and checks them
against `level[3]` in its tests.

The psionic table is the Complete Psionics Handbook one (2,200 / 4,400 /
8,800 / 16,500 / 30,000 ...), which matches the stored row exactly, and
CPsiH Table 7 gives psionicists the rogue THAC0 progression - so
`ds_rules_class_group` maps them to the rogue group. Their saving throws
follow the game's per-level formula with the rogue row: 13/13/12/16/14 at
3rd level (live human psionicist, save/11), where the PHB rogue bracket
is 13/14/12/16/15. No separate psionicist save table is needed.

The game points the gladiator at the fighter row, but Dark Sun Campaign
Setting (revised) p. 24 gives the gladiator the Paladin/Ranger table, so the
engine uses that (`DS_XP_ROW_GLADIATOR`). This is observable in a save: at
4000 XP the game stores a 3rd-level gladiator while the book table says 2nd.
The loader keeps the stored `level[]`, so a loaded character is exactly what
the game had; only a recomputation would use the book value.

### The cleric element is a sphere bitmask, not a class id

Four clerics created with one element each (Air, Earth, Fire, Water;
save/14-17) are **all class id 1** and have byte-identical 71-byte character
records. So the id space does not encode the element. The element lives in a
sphere bitmask that differs per character:

| element | mask |
| --- | --- |
| Air | `0x80` |
| Earth | `0x40` |
| Fire | `0x20` |
| Water | `0x10` |

i.e. bits 7-4 in the order Air, Earth, Fire, Water (bits 3-0 are presumably
the paraelements). The bitmask sits in the character's spell data, which is
why the four clerics differ only in their spell lists and in the structures
holding them - never in `real_class`. An earlier note here claimed the
element was the class id; that was wrong, it compared two different
*classes*, not two elements of one class.

The engine does not decode the mask: it keeps the spell list, which is what
the element actually changes.

**Still open:** the class names behind ids 0-7 and 13-16 (cosmetic: the
engine already keeps the id and the spell list).

See `wiki/rules/character-creation.md` for the packed form of all of
this: the record fields, race/gender/alignment ids, the class-id to table
map and the cleric element bitmask, i.e. what a character creator has to
produce.

Imported reference tables (level advancement, racial ability adjustments,
spell progression) live in `wiki/rules/manual.md`.

Spells and psionics are engine data, not GPL: see `wiki/rules/spells.md`
for the evidence, the 32-byte power record, the packed damage/duration
words and the engine's data/code split.

## Code layout: data separate from the engine

All rule *data* lives in `engine/src/rules/ruleset_ds1.c` as tables in a
`ds_ruleset` (`engine/include/engine/ruleset.h`): attacks, THAC0, saving
throws, the ability tables, racial adjustments, class ids, experience
tables, hit dice, spell progression and the Wisdom bonus.

`engine/src/engine/rules.c` contains no numbers at all - it walks whatever
tables the active ruleset supplies. The engine asks for rules through
`ds_rules_*()` (in `engine/include/engine/rules.h`) and never sees the
tables, so another game or a house-ruled variant is a new ruleset file plus
`ds_rules_use()`. `ds_rules_use(NULL)` restores the DS1 set, and the test
suite installs a variant to prove the indirection is real.

Spell data follows the same rule: `engine/src/rules/spells_ds1.c` holds the
196 power records, SPIN names, levels and effect labels; `engine/src/engine/
spell.c` decodes and answers rules questions; `engine/src/combat/combat.c`
applies them. `ds_ruleset.spells` selects the table.
