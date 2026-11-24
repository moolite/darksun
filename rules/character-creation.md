# Character creation — data the creator has to produce

Everything below was verified against live save states and the shipped
`DSUN.EXE`; the evidence is in `wiki/formats/saves.md` and
`wiki/rules/README.md`. It is the input a character creator needs in order to
write a character the game (and the engine's loader) accepts.

## What a character is on disk

A character is a **71-byte record** (`DS1_CHAR_RECORD_SIZE`). The engine
decodes it with `ds1_char_record_parse`; the game keeps a pool of them and
indexes it by the combat record's `char_index`.

| off | size | field | creation input |
| --- | --- | --- | --- |
| `+0x00` | 4 | current XP | starting XP (shared by every class) |
| `+0x04` | 4 | high XP | second XP field; equal to current for single-class |
| `+0x08` | 2 | base HP | rolled HP |
| `+0x0a` | 2 | high HP | |
| `+0x0c` | 2 | base PSP | psionic points (every character has some) |
| `+0x10` | 2 | object handle | `0x800a + slot` |
| `+0x12` | 2 | legal-class bitmask | |
| `+0x18` | 1 | **race** | see below |
| `+0x19` | 1 | **gender** | 1 male, 2 female |
| `+0x1a` | 1 | **alignment** | 4, 5, 6, 7 seen; 1-9 is the 2e range |
| `+0x1b` | 6 | stats | str dex con int wis cha |
| `+0x21` | 3 | **real_class[3]** | class ids, 0 = empty slot |
| `+0x24` | 3 | **level[3]** | one level per class slot |
| `+0x27` | 1 | base AC | 10 unarmored |
| `+0x28` | 1 | base move | 12 |
| `+0x2a` | 1 | attacks per round ×2 | 3 = 3/2, 2 = 1 |
| `+0x37` | 5 | saving throws | |
| `+0x3f` | 3 | high_level[3] | mirrors `level[]` for every character seen |

## The class list (from the shipped Manual.pdf)

A full-text sweep of every game file found exactly **eight** class names, and
the manual's *Character Classes* chapter lists the same eight:

| class | ability requirements | races allowed | elemental choice |
| --- | --- | --- | --- |
| Fighter | Str 9 | all | - |
| Gladiator | Dex 12, Str 13, Con 15 | all | - |
| Ranger | Str 13, Dex 13, Wis 14, Con 14 | elf, half-elf, halfling, human, thri-kreen | **yes** |
| Cleric | Wis 9 | all | **yes** (earth, air, fire, water) |
| Druid | Wis 12, Cha 15 | half-elf, halfling, human, mul, thri-kreen | **yes** |
| Preserver | Int 9 | elf, half-elf, human | - |
| Psionicist | Con 11, Int 12, Wis 15 | all | - |
| Thief | Dex 9 | all | - |

Clerics get major access to their element's sphere and minor access to the
Sphere of the Cosmos. Rangers pick an elemental sphere at creation and can
cast from it once they reach 8th level. Druids likewise pick an element and
hold major access to the Sphere of the Cosmos plus their element.

Party alignments must be **good or neutral** - the manual forbids evil.

Multi-class is for demihumans and thri-kreen (all XP divided equally);
dual-class is human-only and may be done twice, giving three classes.

This is why the id space has entries beyond the eight names: the game's
class table is 18 entries but the game only ever *names* eight, so ids that
share a row also share a name. An id like 3 is a real class entry that
displays as "Cleric" and is not created by the four elemental cleric
choices (those are all id 1).

## Races

The manual names eight races (dwarf, elf, half-elf, half-giant, halfling,
human, mul, thri-kreen). The ids:

| id | race | evidence |
| --- | --- | --- |
| 1 | human | Railune, Cermak |
| 2 | dwarf | Morbad, Cenna, Deestan |
| 3 | elf | Roxpar, Killer |
| 4 | half-elf | inferred (order) |
| 5 | **half-giant** | Gerakis has Strength 24, which only a half-giant reaches |
| 6 | halfling | inferred (order) |
| 7 | mul | inferred (order) |
| 8 | **thri-kreen** | K'ratchek, the four-armed party member |

Ids 4, 6 and 7 are the remaining slots in that order and are not yet
confirmed by a character of known race.

## Classes

`real_class[]` holds up to **three** ids; single-class characters leave the
rest at 0 and have one non-zero `level`. The game maps an id to one of eight
experience tables (`DSUN.EXE 0x45f69`, exposed as
`ds_rules_class_xp_row`):

| id | 0-7 | 8 | 9 | 10 | 11 | 12-13 | 14-16 | 17 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| table | priest | druid | fighter | gladiator | wizard | psionic | ranger | rogue |

Confirmed by live characters: **1 cleric, 8 druid, 9 fighter, 10 gladiator,
11 preserver, 12 psionicist, 17 thief**. Ids 0-7 share the cleric table and
id 1 is the cleric itself; the other ids in that range are distinct classes
the creator would have to name (only "Cleric" is known there).

**XP is shared by all of a character's classes.** Each class levels on its
own table when that one value crosses a threshold, so a fighter/thief at 2120
is 2nd in both and a psionicist/preserver/thief at 2522 is 2nd/2nd/3rd. A
creator picks the level; it then has to encode the XP and the per-class
levels consistently (`ds_rules_class_level` checks this).

## Cleric elements are a sphere bitmask, not a class id

Four clerics, one per element, are all **class id 1** with byte-identical
records. The element is a bitmask in the character's spell data:

| element | mask |
| --- | --- |
| Air | `0x80` |
| Earth | `0x40` |
| Fire | `0x20` |
| Water | `0x10` |

Bits 7-4 in that order; bits 3-0 are presumably the paraelements. The creator
must set this alongside the class, because the class id carries no element
information — the only observable difference between the four is the spell
list.

## Psionics

The game distinguishes three kinds (player-confirmed), but only two psionic
ids exist in the table (12, 13) and every psionicist seen so far is id 12.
Which field carries the kind is still open; the `PSIN` chunk in the character
pool holds three selection markers, which is the likely place.

## Open

- names for class ids 0-7 (except 1) and 13-16,
- race ids 5 and 8,
- how the three psionic kinds are encoded.
