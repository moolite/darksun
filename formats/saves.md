---
title: Save Games
---

# Save Games

**Status: verified against a live save (2026-11-11), cross-checked with
OpenDS** (MIT) — their `tools/save-inspect` + `scripts/ds1-party-edit.py`
decoded our real save correctly. All credit for the schema mapping goes to
OpenDS; we verified it byte-for-byte on our own data.

## The two-file model (DS1)

| file | role |
|---|---|
| `DARKRUN.GFF` | **active party** — combat sub-blocks (SAVE/5) + character sub-blocks (SAVE/6), written together with `SAVE01.SAV` |
| `CHARSAVE.GFF` | **character pool / templates** (not the active party); also rewritten on save |

(DS2 diverges: its `CHARSAVE.GFF` *is* the active party.)

## DARKRUN.GFF (active party) — verified

Party PCs' records live in the GFF chunk tree as RDFF-chained sub-blocks;
`ds1-party-edit.py` resolves abs offsets (e.g. Gerakis combat@25027,
char@27463). Combat record: `i16 hp, i16 psp, char_index, id, ready_item_index,
weapon_index, pack_index, data[8], special_atk, special_def, icon, u8 ac, u8
move, status, allegiance, data, i8 thac0, u8 priority, flags, u8 stats[6]
(str dex con int wis cha), char name[18]`. Character record: `current_xp,
high_xp, base_hp, high_hp, base_psp, id, _data1, legal_class, _data2, race,
gender, alignment, stats[6], real_class[3], level[3], base_ac, base_move,
magic_res, num_blows, num_attacks/dice/sides/bonuses[3], saving_throws[5],
allegiance, size, spell_group, high_level[3], sound_fx, attack_sound,
psi_group, palette…`

Live verification (our save, 2026-11-11): Gerakis HP54/PSP27, K'ratchek 18,
Cermak 45, Cilla 7 — matched the in-game display exactly.

### Character records (SAVE/6) — offsets verified 2026-11-24

71 bytes each; `SAVE/6` holds 17 of them (1207 B in the live save), indexed
by the combat record's `char_index`. The same structure is the pool the sheet
renderer walks through the DGROUP `0x1661` pointer, and it is copied verbatim
into `CHARSAVE.GFF` (chunk payload `+0x4e`, after the 58-byte combat record
and a 10-byte sub-header).

| off | size | field |
| --- | --- | --- |
| `+0x00` | 4 | current XP — **shared by every class** |
| `+0x04` | 4 | high XP (equal to current for single-class and for the shipped party) |
| `+0x08` | 2 | base HP |
| `+0x0a` | 2 | high HP |
| `+0x0c` | 2 | base PSP |
| `+0x10` | 2 | object handle (`0x800a + slot`) |
| `+0x12` | 2 | legal-class bitmask |
| `+0x18` | 1 | race: 1 human, 2 dwarf, 3 elf, 5 ?, 8 ? |
| `+0x19` | 1 | gender: 1 male, 2 female |
| `+0x1a` | 1 | alignment |
| `+0x1b` | 6 | stats: str dex con int wis cha |
| `+0x21` | 3 | `real_class[3]` — class ids, 0 = empty slot |
| `+0x24` | 3 | `level[3]` |
| `+0x27` | 1 | base AC (10) |
| `+0x28` | 1 | base move (12) |
| `+0x2a` | 1 | attacks per round in halves (3 = 3/2) |
| `+0x37` | 5 | saving throws |
| `+0x3f` | 3 | `high_level[3]` (duplicates `level[]` for every character seen) |

XP is not split per class: a fighter/thief at 2120 is 2nd in both, and a
psionicist/preserver/thief at 2522 is 2nd/2nd/3rd, each class checking the
same value against its own table (`ds_rules_class_xp_row`).

### Combat records (SAVE/5) — offsets verified 2026-11-15

The `SAVE` chunk group holds sub-blocks by index: **SAVE/5 = combat
records**, **SAVE/6 = character records**. `SAVE/5` is a flat array of
**58-byte** records (2436 B = 42 records in the live save); `SAVE/6` is
1207 B in the same save and does not contain the party handles.

| off | size | field |
|---:|---:|---|
| 0 | 2 | `i16 hp` (current) |
| 2 | 2 | `i16 psp` (current) |
| 4 | 2 | `i16 char_index` (party slot 0..; 10+ for NPCs, 16 = guard) |
| 6 | 2 | `i16 id` (GPL object handle: party = `-32000 - char_index`) |
| 8 | 2 | `i16 ready_item_index` (9999 = none) |
| 10 | 2 | `i16 weapon_index` (9999 = none) |
| 12 | 2 | `i16 pack_index` (9999 = none) |
| 14 | 8 | `u8 data[8]` |
| 22 | 1 | `u8 special_atk` |
| 23 | 1 | `u8 special_def` |
| 24 | 2 | `u16 icon` |
| 26 | 1 | `u8 ac` |
| 27 | 1 | `u8 move` |
| 28 | 1 | `u8 status` |
| 29 | 1 | `u8 allegiance` |
| 30 | 1 | `u8 data` |
| 31 | 1 | `i8 thac0` |
| 32 | 1 | `u8 priority` |
| 33 | 1 | `u8 flags` |
| 34 | 6 | `u8 stats[6]` str, dex, con, int, wis, cha |
| 40 | 18 | `char name[18]`, NUL-terminated |

The three "item index" fields are **handles into SAVE/3**, not array
indices; `+8` heads the worn-items chain, `+10` the readied weapons (in
character-sheet order) and `+12` the backpack. See
[Item handles](#item-handles-save3-and-item-instances-save7--verified-2026-11-24).

The `icon` field is the **base-figure index**, not a PORT id: the
character-generation race/gender cycler stores `index = (race-1)*2 +
(gender-1)` (0 human male, 1 human female, 2 dwarf male, 3 dwarf female,
4 elf male, 5 elf female, 6 half-elf male, 7 half-elf female, 8 half-giant
male, 9 half-giant female, 10 halfling male, 11 halfling female, 12 mul
male, 13 thri-kreen female). `RESOURCE.GFF` `BMP` 20000+index is the 14-piece
standing-figure portrait set the View Character screen draws. The live
party's icons 8/13/0/7 are therefore half-giant male, thri-kreen female,
human male, half-elf female, matching the preset-party archetypes. The
shipped `CHARSAVE` pool templates carry 0/0/1/0: Garn/Aticus/Deestan are
human males and Seneca a human female (the fifth template, Shandra, is 9 =
half-giant female), so no portrait override is needed; the `--scene` fixture
uses the live save's figures 8/13/0/7. The 112 32x32 `PORT` chunks in
`GPLDATA.GFF` are dialogue/NPC faces, not character portraits.

`CHARSAVE` also carries per-slot `SPST`/`PSST`/`PSIN` chunks keyed by the
same id as the `CHAR` slot. `SPST` is 138 bytes (one per spell id 1-138),
`PSST` 34 bytes (one per psionic id 139-172); a byte `0x08` marks a known
power. `PSIN` is **three 16-bit discipline flags plus an `0xff`
terminator** (`01 00 01 00 01 00 ff` = Kinetics, Metabolic and Telepath).
The default pool has no spells and five wild psionics
(indices 0, 3, 4, 5, 30 -> DETONATE, BALLISTIC ATTACK, CONTROL BODY,
INERTIAL BARRIER, MIND BLANK). The active DARKRUN party's masks are not
decoded by this engine yet; `ds1_party_load` leaves the arrays zero.

### Item handles (SAVE/3) and item instances (SAVE/7) — verified 2026-11-24

The combat record's `+8`/`+10`/`+12` fields are **handles into a per-save
object table**, not indices into an item array. The table is `SAVE/3`:
`u8 type, u16 index` per entry, 524 entries (1572 B).

| type | meaning |
|---:|---|
| 0 | free slot (the `index` word then holds the slot's own ordinal) |
| 1 | item instance — `index` is the record number in `SAVE/7` |
| 2 | combat object — `index` is a record in the 58-byte combat array |
| 3 | rare (one live entry) |

`9999` = no handle.

`SAVE/7` (8400 B) is a flat array of **400 item instances, 21 bytes each**:

| off | size | field |
|---:|---:|---|
| 0 | 2 | `i16 id` — OJFF entry (negative, e.g. -1022); 0 = empty slot |
| 2 | 2 | `u16 quantity` |
| 4 | 2 | `i16 next` — next item of the same chain (array index, 9999 = end) |
| 6 | 2 | `u16 value` |
| 8 | 2 | `i16 contents` — containers: handle of the first item inside (9999 = none) |
| 10 | 2 | `i16 item_index` — into `IT1R` (base stats, dice/sides/attacks) |
| 12 | 2 | `i16 icon` — `OBJBMP` id in the **region** GFF (0 = not cached) |
| 14 | 1 | `u8 charges` (world objects reuse it for state) |
| 15 | 1 | `u8 quantity mirror` (stackables) |
| 16 | 1 | `u8 special` — category/flag byte, values 3..6 seen; not yet decoded |
| 17 | 1 | `u8 slot` — 0..13 equipment, 14..25 backpack, 255 = not carried |
| 18 | 1 | `u8 name_idx` — into `NAME` (322 entries) |
| 19 | 1 | `i8 bonus` (39 on bags) |
| 20 | 1 | `u8 enchantment plus` (0 = mundane; appended to the display name) |

All three tables are fixed-size across saves (SAVE/3 1572 B, SAVE/5 2436 B
= 42 combat records, SAVE/7 8400 B — checked on SAVE01/04/07/08); only the
*live* contents move.

The three combat fields are the **heads of three chains**, each resolved
through SAVE/3 and then walked with `next`:

| combat | chain | Gerakis, `SAVE08.SAV` |
|---:|---|---|
| +8 | worn items | Chest Armor (slot 9) |
| +10 | readied weapons, display order | Sling (2) -> Long Sword (3) -> Club (10) |
| +12 | backpack | 8 items, slots 14..23 |

The `+10` order is literally the order the character screen lists the
attack modes ("Sling 1D4", "Long Sword 1.5x1D8+11", "Club 1.5x1D6+12"),
and the dice come from the instance's `IT1R` record: handle 514 -> item
24 -> IT1R 64 (1d4), 195 -> 81 (1d8), 18 -> 18 (1d6).

Slot numbering matches libgff's enum: 0 arm, 1 ammo, 2 missile, 3 hand0,
4 finger0, 5 waist, 6 legs, 7 head, 8 neck, 9 chest, 10 hand1, 11 finger1,
12 cloak, 13 foot; 14..25 = the 12 backpack slots (`bp[12]`).

Verification: decoding two saves (before/after the loot shuffle) through
this table reproduces the on-screen inventory in both, and the icon ids
resolve to 12-18 px `OBJBMP` sprites in `RGN2A` that match the items
(2385 sling, 2395 sword, 2158 club, 2382 chest armor, 2392 staff, 2381
chatkcha). The live RAM copies sit at DGROUP 0x66bc (items, 21-byte
stride) and a 3-byte handle table matching SAVE/3 byte for byte.

### Main character (party-screen selection) — verified 2026-11-15

Outside combat only the **main character** is on the map and acts; the
party's positions are a combat concept, so the other members exist as party
data without map objects until combat starts. The selection is **SAVE/45**,
a u16 holding the main character's party slot (0..3), not a per-character
flag: the SAVE/5 and SAVE/6 records do not change when the leader changes.

Verified with controlled switches on the live save (party order Gerakis,
K'ratchek, Cermak, Cilla):

| selection | SAVE/45 | where |
|---|---:|---|
| Gerakis | 0 | baseline `DARKRUN.GFF`, slots 1-3 |
| Cilla | 3 | `DARKRUN.GFF` + `SAVE04.SAV` |
| Cermak | 2 | `DARKRUN.GFF` + `SAVE05.SAV` |

The Cermak switch (slot 5) changed only eight chunks between the two saves
— SAVE/45 3 -> 2 with the world barely ticking — and the party order,
SAVE/5 and SAVE/6 stayed identical. (Candidate bytes +48/+54 in SAVE/6 were
a red herring — set for K'ratchek, who was never the leader.)

Cross-checks on the live save: the character block's `base_hp` (+8 = 54)
and `base_psp` (+12 = 39) match the documented Gerakis maxima and the
combat record's psp, and `stats[6]` at +34 (18,15,22,13,15,14) is
byte-identical in both blocks. The four party records are recognisable by
`id == -32000 - char_index` with `char_index` 0..3, `hp > 0` and a
non-empty name; NPC records carry region handles (-29, -90, -326, ...) and
`char_index` 10..16; unused slots are all zero.

## CHARSAVE.GFF (character pool) — verified

Same GFF container; chunk groups per slot (our earlier decode confirmed):
`TEXT` (pool name), `PREF`, and 5 slots × 495 B = `CACT`(2) + `CHAR`(314,
RDFF-chained: combat → character → item[21 B each] → terminator) + `SPST`
(138, spell bitmask) + `PSST` (34, psionics) + `PSIN` (7, sphere selection).

For the shipped `CHAR` chunks, the RDFF wrapper is **10 bytes**: the combat
size word is at `+8`, and the ordinary 58-byte combat record starts at `+10`
(HP at `+10`, name at `+50`). Pool handles (`-32767`…`-32763`) are not active
party handles; `ds1_charsave_load` remaps selected records to `-32000 - slot`
and trims space-padded names. Real-data tests cover Garn, Aticus, Seneca and
Deestan, including Garn's HP/PSP 27.

The 314-B CHAR record's sub-blocks (verified against a real save — party
"Garn/Aticus/Seneca/Deestan/Shandra" decoded with full stats, XP, race,
alignment, inventory chains with `ds1_item` records `id/quantity/next/value/
pack_index/item_index/icon/charges/special/slot/name_idx/bonus`).

A pool **rewritten by the game** (new game, 4 characters) confirms the
container and the append model: the shipped roster is kept and the created
characters are added — **9 slots** per kind instead of 5:

| kind | shipped | runtime-written |
|---|---:|---:|
| `CHAR`, `CACT`, `SPST`, `PSST`, `PSIN` | 5 each | **9 each** |
| `TEXT`, `PREF` | 1 each | 1 each |
| total chunks | 27 | **47** |

The file grows from 2915 to 5011 bytes with the struct table at `0x111b`
(size `0x278`), def `type=0x8` size `0x276`, `PSIN` type=9 count=11
(shipped: `type=5` count=15). The group layout is unchanged; only the number
of character slots grows.

## Misc

- `BACKSAVE.GFF` (69 B): minimal stub — 9-byte party name + one struct def.
- `DARKSAVE.GFF` (991 B): placeholder state (payload of `-` chars at first run).
- Header field 0x14 = file_flags (0 in DS1 files, 8 in DS2 regions/CHARSAVE).
