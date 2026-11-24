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
| saving throws | PHB by class group | five categories, level brackets |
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

Still unverified from a printed page: the class/level THAC0 and saving
throw progressions, attacks per round and specialization. Those need the
full PHB (or DMG) tables.

## Not yet wired

- weapon dice and rate of fire (IT1R `+11..+14`): damage is 1d6 + STR
- XP tables and level-up gains
- spell/psionic effects and their saves
- encumbrance and movement rates beyond the record's base move
