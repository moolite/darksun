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

| id | 0-7 | 8 | 9 | 10 | 11 | 12 | 13 | 14-16 | 17 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| file table (`0x45f69`) | priest | druid | fighter | gladiator | wizard | psionic | psionic | ranger | rogue |
| level-up | priest | druid | fighter | gladiator | wizard | psionic | **ranger** | ranger | rogue |

The file entry for id 13 is not what the level-up uses: the original levels
an Air ranger (13) on the ranger row, like 14-16 (live probe below). The
engine's `ds_rules_class_xp_row` stores the effective (level-up) mapping.

Confirmed by live characters: **1 cleric, 8 druid, 9 fighter, 10 gladiator,
11 preserver, 12 psionicist, 13-16 ranger, 17 thief**. Ids 0-7 share the
cleric table and id 1 is the cleric itself; the other ids in that range are
distinct classes the creator would have to name (only "Cleric" is known
there).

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

The three kinds are the manual's psionic **disciplines**: psychokinesis
(Kinetics), psychometabolism (Metabolic) and telepathy (Telepath). They are
stored in the per-character `PSIN` chunk as **three 16-bit flags** plus an
`0xff` terminator (`01 00 01 00 01 00 ff` = all three). A psionicist may
select all three (the creation screen's PSIONICS toggle works like the
clerical sphere list); a wild talent gets one.

The flag order is Kinetics/Metabolic/Telepath, confirmed by the `PSST`
known lists: Garn's powers are psychokinetic with flag 0, Killer's are
psychometabolic with flag 1, Ulf's are telepathic with flag 2, and the
psionicist pool characters have all three flags and powers from every
range. The powers themselves group by id range: **139-144 Kinetics,
145-158 Metabolic, 159-172 Telepath** (the manual's chapter order; see
[Spells](spells.md)).

## CHARSAVE.GFF is the pre-made character pool

The creation screen's `ADD` list is read from `CHARSAVE.GFF`, not from the
current save. Confirmed by swapping the file: a 20-character `CHARSAVE.GFF`
with a pristine `DARKRUN.GFF` lists 20 names, and the shipped 5-character
file lists Garn, Aticus, Seneca, Deestan, Shandra.

The file is a normal GFF holding `GFFI`, one `CACT` chunk (the character
records), `SPST`/`PSST` (know/psionic lists) and `PSIN`. The engine opens it
read/write (`INT 21 AH=3Dh, AL=2`), reads it, and closes it again, so the
pool can also be rewritten in place.

## The creator's in-progress model (save/13–19, 2026-11-25)

The creator does not use a special draft format: a character being built is
the same **pair of runtime records** a party member uses, stored adjacently.

- **71-byte character record** (`+0` …): XP 3000/3000 (the level-3 threshold),
  HP, PSP, handle `0x8300`, race/gender/alignment, stats, classes, levels,
  AC 10, move 12, attack halves, saves, high_level.
- **58-byte combat record** (`char+71` …): HP, PSP, id `0x8300`, the three
  item handles (9999 = none), AC, move, status 1, allegiance 1, THAC0,
  priority 99, flags 10, the **rolled** stats and the name.

The shipped `DSUN.EXE` contains a default template of exactly this pair at
file `0x3E188` (char) + `0x3E1CF` (combat) — a fighter with stats
20/10/10/10/11/10, HP 100/120, PSP 10. The creator copies it and patches
fields in place. At runtime the pair sits at screen-relative RAM addresses
(file offset + `0x2E40`…`0x2EC8`, depending on the DOS load base).

What the four cleric states (14–17) show:

- the char record's stats are still the template's all-10 placeholders;
- the combat record already holds the rolled stats and name;
- the char record's byte at `+0x21` holds the **base class index** in DGROUP
  name order (1 Cleric, 2 Druid, 3 Fighter, 4 Gladiator, 5 Preserver,
  6 Psionic, 7 Ranger, 8 Thief);
- a second copy of the char record (the character pool) holds the
  **creation choice index** (1–17 below): 1 in all four cleric states,
  5 in the druid state, 9 in the fighter states.

The element is not in either record. The four cleric states differ only in a
16-bit sphere mask stored outside the records (observed at heap
representations of `0x501AA`/`0x501D4`): `0x0080` air, `0x0040` earth,
`0x0020` fire, `0x0010` water. That mask is what reaches the character's
spell data.

By the final review step (save/19) the rolled stats and the assigned handle
(`0x8012`) have been copied into the 71-byte record, so the pair is complete.

### The 17 creation choices

`DSUN.EXE` file `0x3E20B`, 34 bytes, 17 × `(element mask, base class)`:

| entry | mask | base class | entry | mask | base class |
| ---: | ---: | --- | ---: | ---: | --- |
| 1 | `0x80` | Cleric | 10 | `0x00` | Gladiator |
| 2 | `0x40` | Cleric | 11 | `0x00` | Preserver |
| 3 | `0x20` | Cleric | 12 | `0x00` | Psionicist |
| 4 | `0x10` | Cleric | 13 | `0x80` | Ranger |
| 5 | `0x80` | Druid | 14 | `0x40` | Ranger |
| 6 | `0x40` | Druid | 15 | `0x20` | Ranger |
| 7 | `0x20` | Druid | 16 | `0x10` | Ranger |
| 8 | `0x10` | Druid | 17 | `0x00` | Thief |
| 9 | `0x00` | Fighter | | | |

The base class is the 1-based index into the DGROUP name table at file
`0x49BED` (`Cleric\0Druid\0Fighter\0Gladiator\0Preserver\0Psionic\0Ranger\0Thief\0`).
The element byte is the same sphere mask the finished game stores.

At completion the creation choice becomes a real class id. Observed final
ids: cleric **1**, druid **8**, fighter **9**, gladiator **10**, preserver
**11**, psionicist **12**, ranger **13-16** (Air, Earth, Fire, Water), thief
**17**. The four elemental clerics all end up class **1** — the element lives
only in the spell mask. Id 13 is also the ranger Air id here; the class-id
table gives it the psionic XP row, which is why the creator's starting XP
must follow the base class instead (see below).

### Ranger spheres map to class ids 13-16 (save/25, save/26, save/93)

Three finished parties pin the four ranger choices:

- save/25 "ranger party": Ulf (human M, Earth) is real class **14**, while
  three multiclass rangers (ranger/thief/preserver, ranger/cleric-id-3/
  psionicist, ranger/psionicist) carry class **15**.
- save/26 "ranger-party 2": four human rangers, one sphere each, in
  Air/Earth/Fire/Water order — classes **13, 14, 15, 16** in slots 0-3.
- save/93 "rang": the same setup in the **reversed** order
  (Water/Fire/Earth/Air) — classes **16, 15, 14, 13** in slots 0-3:
  Caron the Sure 16, Hamonde 15, Kornec 14, Borzak 13.

So the id is attached to the sphere choice, not the party slot:

| sphere | Air | Earth | Fire | Water |
| --- | ---: | ---: | ---: | ---: |
| real class id | **13** | **14** | **15** | **16** |

All members have XP 4500 at level 3, THAC0 18, warrior saves
13/15/14/16/16 and attack rate 3/2.

**Derived values follow the chosen base class, not the stored id.** The
Air ranger (id 13) starts with ranger XP 4500, warrior THAC0 18 and warrior
saves, and levels on the ranger row (live probe below). The creator's
XP/THAC0/saves and the level-up must therefore be computed from the base
class (the eight base classes are the eight XP rows in order); the file
table's id-13 entry is not what the level-up uses.

The character record's legal-class mask (`+0x12`) is decoded: one bit per
base class, `1 << (base_class + 2)` —

| base class | bit | base class | bit |
| --- | ---: | --- | ---: |
| Cleric | `0x0008` | Preserver | `0x0080` |
| Druid | `0x0010` | Psionicist | `0x0100` |
| Fighter | `0x0020` | Ranger | `0x0200` |
| Gladiator | `0x0040` | Thief | `0x0400` |

Confirmed on the pre-made party and all three ranger parties (Killer's
ranger/thief/preserver = `0x0680`, Mt's ranger/cleric-id-3/psionicist =
`0x0304`). The creator writes the matching bit when it finalises a
character.

**Level-up:** the original runs the check when a fight's experience is
awarded (a scripted `award` adds XP but does not trigger it), and it
follows the base class: ids 13-16 all level on the ranger row (4th 9000,
5th 18000, 6th 36000). A live probe on 2026-11-25 set a 5th-level Air
ranger to 30000 XP (the psionic 6th level) and killed monsters: it stayed
5th through 30968 and 32043 XP and became 6th only at 36542 XP, past the
ranger 36000. The engine maps id 13 to the ranger row;
`tests/test_gplworld.c` awards 4500 XP to an Air and an Earth ranger at
4500, so both reach 9000 and both become 4th level.

**HP fields:** `+0x08` is the maximum HP **including** the Constitution
bonus; `+0x0a` is the **hit-die total without it**. Kornec (Con 16, +2 per
level, 3 levels) has 15/9; Zulak (Con 18, +4) 30/18; Cromwell and Anathea
(Con 15, +1) 26/23 and 17/14; Caron (Con 16) 21/15; Ulf (Con 13, +0) 16/16.

**Byte-exact check:** `engine/src/save/creator.c` reproduces all four
save/26 character records, all four save/93 records and the Ulf record from
save/25 byte-for-byte.
The combat records differ only in the party slot (`+0x04`), the status byte
(in-game snapshot 0, builder 1) and stale bytes after the name's NUL.

## Open

- names for class ids 0-7 (except 1) and 13-16,
- race ids 5 and 8,
- how the three psionic kinds are encoded,
- the combat record's status byte (`+0x1c`): 0 in the creator snapshots,
  1 in the static template and the pre-made party,
- why the file table's id-13 entry says psionic although no derived value or
  level-up uses it (possibly a dead entry or an id-space collision).
