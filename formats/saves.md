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

## CHARSAVE.GFF (character pool) — verified

Same GFF container; chunk groups per slot (our earlier decode confirmed):
`TEXT` (pool name), `PREF`, and 5 slots × 495 B = `CACT`(2) + `CHAR`(314,
RDFF-chained: combat → character → item[21 B each] → terminator) + `SPST`
(138, spell bitmask) + `PSST` (34, psionics) + `PSIN` (7, sphere selection).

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
