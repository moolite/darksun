---
title: Objects & Items
---

# Objects & Items

- `OBJEX.GFF` — object templates.
- `SEGOBJEX.GFF` (SL only) — segment objects?
- `ITEMS.BIN` (WoTR) — item table, plain binary?

## `RDFF` — the per-object field record

`SEGOBJEX.GFF` carries one `RDFF` chunk per object id (SL: 1046 records,
41–1383 bytes). It holds the object's *fields*, and it is what a complex
operand reads:

```
print string 115, obj[0x8025].0x13      (dispatch 0xB1: u16 object, u8 depth,
                                         then depth field ids)
```

**Layout (decoded 2026-11-16):**

| offset | size | content |
|---:|---:|---|
| 0x00 | 36 | 18-word header; word 8 is `-record_id` (self-reference), most others vary per object |
| 0x24 | 14 | data bytes (stats-like small values) |
| 0x32 | 16 | **string area**: the object's name, NUL-terminated; further NUL-separated strings may follow (sprite paths like `AT\`, `.oda`). A name of exactly 16 characters fills the area with **no terminator** (`RDFF 40` = "Cheee-smak-tunk!") |
| 0x42 | … | binary tail — the same structure as the runtime party records observed in RAM (six stat bytes, class, level words, …) |

Verified across the whole corpus: 1032/1046 records carry a printable name at
+50 (770 of them empty); the 14 "odd" ones are the full 16-character names
above. `tools/dsfield DATADIR --object N --string` prints it.

**Field numbering (partially decoded):** field id `0x13` (depth 1) is *the
name* — used 133× in print-string contexts across the shipped scripts (always
dispatch `0xB1`, always followed by more print fragments). `obj[X].0x02.0x5e`
(depth 2) is another string access used 3×. The frequent numeric ids on the
combatant slots: `0x49` = psp (record +2, live-verified), `0x4a` = pack
(+0xC), `0x46` = ready item (+8), and **`0x48` = the engagement target** —
see [gpl-field-resolver](../exe/gpl-field-resolver.md) for the decoded map.

**Field 0x48 is engine-side, like the name.** The decoded type-2 offset row
has no `0x48` entry, but the fight scripts use it purely in object contexts:
`hunt obj[32806].48`, `wait obj[32806].48`, `clear los obj[32806].48`,
`noorderstrigger 100, 74, obj[32808].48`, and comparisons against beast
handles (`obj[32807].48 == -87`, `!= 2`) and against each other
(`obj[32806].48 == obj[32805].48` — "did both fighters engage the same
beast"). The original engine's own entity scan keys slots on this field
(file `0x1fdc2`). The engine keeps it in the world's movement-order target
column — the same one `hunt`/`follow` write — read through `app_field`
before the record map.

**Runtime binding (live-verified):** the arena intro's `obj[0x8025].13` does
*not* print the template name "Templar" — the original prints **"Gerakis"**,
the main party member. Objects `0x8025..0x8028` are the arena's combatant
slots (templates 37–40) that the party binds to when it enters as gladiators;
the fight scripts then read stats via fields `0x49`/`0x4a`/`0x48` from those
same objects. The engine's app layer implements the binding: party member
*i* overrides template `37+i`.

Consequence for the engine: `obj[…].field` string operands now resolve
(`gpl_vm_set_strfields` + `dsun_field_resolve_str`); the arena transcript
reads "Do not worry, Gerakis." like the original.

## The scripted gladiator fight (chunks 3, 74, 94–99)

Decoded 2026-11-17 from GPLDATA.GFF (all offsets are entry points inside
the named global chunks; the beast handles -87/-229 are the region's show
fighters and are **not ETAB placements** — the original stages them off
grid, e.g. chunk 74's `tport GNAM[38], 255, 99, 99`, and walks them in):

- **Chunk 3 @374 — the attacktrigger mobilization.** The region ETAB arms
  `attacktrigger 374, 3, -87` / `-229`; every gladiator strike on a beast
  runs this handler. Gate (both must hold, else it exits): the party
  psionic's psp `obj[32807].49 > 2` **and** the two front-liners engaged on
  one target (`obj[32806].48 == obj[32805].48`). Branch on the mage's
  engagement `obj[32807].48 == -87`: prints "This makes " + `obj[32806].13`
  + " king of the pens!" and sets `GFLG[19]`; the arming tail (`(t2 == -87)
  || (t2 == -229)`) then makes both beasts hostile (`request 18 … 2`),
  hunts them, and arms `noorderstrigger 100, 74, <beast>` (re-hunt) plus
  **`inlostrigger 89, 74, <beast>, 5`** — the fight starters.
- **Chunk 74 @89 — the fight wrapper.** `clear los GNAM[38]`; `fight`
  (opcode 0x35, the hand-off to the combat engine); `wait obj[32806].48`.
- **Chunk 74 @100 — re-hunt.** `hunt obj[32806].48` (a noorders handler:
  when a beast runs out of orders it chases the party member's target
  again).
- **Chunk 74 @135 / @171 — the award entries.** "Each party member receives
  `GNUM[16]` experience points!" (`award 32766, GNUM[16]`) and the single
  member variant, which prints `obj[32805].13` — the bound party member's
  name — then `award GNAM[37], GNUM[16]`. The amounts read 0 in the engine
  because the xp computation sits in chunk 3's operand range the
  disassembler cannot walk yet (see the TODO below).
- **Chunks 94–99** are the surrounding story handlers (the slave pen,
  guards, the sacrifice scenes); they read the same fields and register
  the same trigger shapes.

Engine wiring: `--scriptfight` reproduces the player-side causes in order —
the gladiators step onto the floor, three strikes run the attacktrigger
handler (the third passes the gate and mobilizes), `dispatch_los` fires the
armed inlos trigger when a party member is within `aux` tiles (Chebyshev;
the original ray-casts), the `fight` opcode's callback resolves the hostile
set through the native sim, and the award entries print. The runtime
trigger-registration statements (0x65/0x66/0x6C/0x6D/0x6E/0x6F/0x70/0x1B/
0x1C and the area forms) arm real triggers now; `gpl_vm_trigger_register`
is the shared tail of the MAS loader and the statement handlers.

## The GFF struct table is the *runtime* object model

The per-type tables at the end of `SEGOBJEX.GFF` (after the `GFFI`
self-descriptor) are `{tag, count|0x80000000, count, ?, nfields, {off,size}…}`
— `RDFF` has 138 fields with offsets 5..317, 1010..1652, 2002..2646, 8900,
13000, 30000…32000. These describe a ~32 KB *runtime* object struct (with
sub-record pages at 30000+ = combat/character/item blocks), not the file
record: offsets run far past any record length. `/tmp/schema.c` in the
2026-11-16 session parsed it; the parser belongs in `gffi` if it is needed
again.

## Item tables (SL) — located 2026-11-23

`GPLDATA.GFF` carries two item tables beside the GPL chunks. They are not
loaded by the engine yet; the layouts below are the current best decode,
cross-checked against [libgff](https://github.com/dsoageofheroes/libgff)
(`include/gff/item.h`, `src/item.c`).

### `IT1R` id 1 — 115 item definitions

2300 bytes = 115 x 20-byte fixed records, in name order. The first 115 names
in `NAME` line up exactly (Sling, Staff Sling, Bow, Great Axe, Quarterstaff,
Shield, Helm, Chest Armor, ... Steam tank). Tentative record layout (packed,
libgff's `ds_item1r_t`):

| off | size | field |
|---:|---:|---|
| 0 | 1 | weapon_type / flags (melee, missile, shield, ammo, thrown) |
| 1 | 1 | `data0` (always 0 so far) |
| 2 | 2 | damage_type |
| 4 | 1 | weight (or value; field order unconfirmed) |
| 5 | 2 | `data1` |
| 7 | 1 | base_hp |
| 8 | 1 | material |
| 9 | 1 | placement / body slot |
| 10 | 1 | range |
| 11 | 1 | num_attacks |
| 12 | 1 | sides |
| 13 | 1 | dice |
| 14 | 1 | mod |
| 15 | 1 | flags |
| 16 | 2 | legal-class bitmask |
| 18 | 1 | base_AC |
| 19 | 1 | `data2` / padding |

The dice/AC/legal-class readings are plausible (Sling 1d4, Bow 1d10, Mace
1d10, Long Sword 2d4, Ring Leg Armor AC 2), but weight/value and the exact
bit meanings still need a live comparison.

### `NAME` id 1 — 322 item names

8050 bytes = 322 x 25-byte fixed records. Each record begins with a
NUL-terminated name; the first 115 align with `IT1R`, the rest are unique or
magical items (Dag's Dagger, Nagi's Curse, Chameleon Gloves, ...) plus a few
spell/plant names (Synaptic Static, Seedpod). The remaining bytes hold an ODA
sprite-path suffix (right-aligned at byte 21, e.g. `te\NAMEIX\*.oda`), a
u16 at +22 (0x00d8, 0x00f3 or 0xffff) and a trailing 0xff. That u16 is *not*
an OJFF id (216/243 resolve to creature sprites), so the item-icon mapping
is still open.

### Runtime item instances

The original's item instance (libgff `ds1_item_t`, ~23-24 bytes) carries
`id` (OJFF entry), `quantity`, `value`, `pack_index`, `item_index` (into
IT1R), `name_idx` (into NAME), `icon`, `charges`, `slot`, `bonus` and a
`next` link. Instances live in the RDFF item pages; the party combat record
exposes only the indices (`ready_item_index`, `weapon_index`, `pack_index`,
9999 = none, wiki/formats/saves.md).

The engine currently has **no item loader**: `gpl_inv_slot` only stores
script-driven quantities, and the party fixture writes 9999 for all three
item indices. Open: verify `IT1R` field semantics, decode a real item
instance from a save/container, and resolve `icon` (or the item `id`) to the
inventory art.

## TODO

- [ ] Items: verify the `IT1R`/`NAME` layouts against a live inventory,
      decode an item instance, and resolve the icon field.
- [ ] Schema dump (`gffi`).
- [x] `RDFF` field numbering — name (`0x13`) decoded; string area at +50.
- [x] The scripted gladiator fight wired (`--scriptfight`, 2026-11-17) —
      chunk 3 mobilization / chunk 74 wrapper + award decode above.
- [ ] Numeric field ids beyond the party row (`0x47`, `0x56`, `0x5f` for
      other record families, the nested `0x02.*` accesses) and a live check
      of `0x48`'s runtime column (the engine keeps it in the world target
      column; the original's scan at `0x1fdc2` keys slots on it).
- [ ] The xp computation behind `GNUM[16]` (chunk 3 @0x192 operand range
      the disassembler cannot walk: `retval(52)` chains, `?<dat>` stores).
