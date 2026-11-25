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
- **Chunk 74 @135 / @171 — the award subroutines.** Engine note: the
  `award` opcode (0x21) now also recomputes the class levels from the
  shipped class-id XP-row table (`gpl_world_party_award`,
  `tests/test_gplworld.c`). "Each party member
  receives `GNUM[16]` experience points!" (`award 32766, GNUM[16]`) and the
  single member variant, which prints `obj[32805].13` — the bound party
  member's name — then `award GNAM[37], GNUM[16]`. Both are plain
  subroutines (`global sub 135|171, 74`), **not** part of the fight flow:
  every caller sets `GNUM[16]` itself first and the entry clears it again
  (`load variable 0, GNUM[16]`). See the xp note below.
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

`GPLDATA.GFF` carries two item tables beside the GPL chunks (layouts below,
cross-checked against [libgff](https://github.com/dsoageofheroes/libgff) and
OpenDS's engine-proven decode). The engine does not load them yet.

### `IT1R` id 1 — 115 base items (20 bytes each)

2300 bytes = 115 x 20-byte records. **Engine-proven** by OpenDS
(2026-09-20 sweep of every `imul r,r,0x14` site) and re-checked here
against every item the live party carries. The record has **no name** —
`IT1R` and `NAME` are independent tables (see below).

| off | size | field |
|---:|---:|---|
| 0 | 2 | equip-class bits: `0x01` melee, `0x02` missile, `0x04` shield, `0x08` ammo, `0x10` thrown |
| 2 | 2 | damage-type bits: `0x08` blunt, `0x10` slash, `0x20` pierce (magic rows OR extra bits) |
| 4 | 2 | **weight, tenths of a pound** (sling 5, long sword 30, chest armor 36, door 3000) |
| 6 | 1 | breakage threshold; never read by the DS1 engine (DS2 uses the same column) |
| 7 | 1 | never read (authoring residue) |
| 8 | 1 | material |
| 9 | 1 | placement: 1 chest, 3 arm, 5 hand/shield, 6 head, 7 neck, 8 cloak, 9 finger, 10 legs, 11 ammo, 12 missile weapon, 0 none |
| 10 | 1 | range in 10-ft map tiles (bows 15/21, sling 9) |
| 11 | 1 | attacks per round (sling 2, bow 4); not used by the engine yet |
| 12 | 1 | die sides |
| 13 | 1 | dice count |
| 14 | 1 | damage/to-hit bonus (i8) |
| 15 | 1 | flags: `0x02` missile, `0x40` two-handed, `0x80` armor |
| 16 | 2 | legal-class bitmask (drives `USEABLE BY:`) |
| 18 | 1 | base AC (i8; armor rows, doors 10) |
| 19 | 1 | never read (authoring residue) |

The engine's ranged attack uses the first missile row (`class_bits & 2`) in
the readied weapon chain: to-hit with the Dexterity missile adjustment,
damage from the IT1R dice/bonus, and Chebyshev distance against the range
column. Ammo and thrown weapons are not tracked.

Note the **placement numbering is not the instance `slot` numbering**:
`IT1R` +9 is 1/3/5/6/11/12 for chest/arm/shield-head/ammo/missile, while
the instance slot byte uses libgff's 0..13 enum (chest 9, hand0 3,
missile 2, ammo 1).

Spot checks against the live party: sling rows read `wt=5, atk=2, 1d4`
and the sheet prints `Sling 1D4`; a long-sword row reads `atk=1, 1d8`
and the sheet prints `1.5x1D8+11`; a club row reads `1d6`.
`IT1R` carries **no icon, name, value or charges** — those are instance
fields (or the OJFF layer).

### `NAME` id 1 — 322 display names

8050 bytes = 322 x 25-byte fixed records. Each record begins with a
NUL-terminated name and indexes the **display name** the instance's +18
byte selects. It is *not* an `IT1R` name column: the same name pairs with a
handful of stat rows (Long Sword -> IT1R 45/63/81) and the ordinal
alignment only holds for the first few rows. Unique/magical entries sit
past 115 (Dag's Dagger, Nagi's Curse, Bloodwrath, Chameleon Gloves) plus
scenery names (Door, Gem, A haystack). The remaining bytes hold an ODA
sprite-path suffix (right-aligned at byte 21, e.g. `te\NAMEIX\*.oda`), a
u16 at +22 (0x00d8, 0x00f3 or 0xffff) and a trailing 0xff.

### Item object ids (`RDFF` / `OJFF`)

The instance's `id` is the **negated object id** shared with `RDFF` and
`OJFF` (`SEGOBJEX.GFF`). `RDFF[id]` is the authored prototype: the same
21-byte instance with `next`/`contents` zeroed. `OJFF[id]` (16 bytes)
gives the ground sprite and animation: `bmp_id` at +12, `script_id` at
+14. The instance's `icon` byte pair is a **cache of `OJFF.bmp_id`** —
matched 20/20 on the live save, so a loader can derive it instead of
trusting the cache.

### Runtime item instances — decoded 2026-11-24

An instance is **21 bytes** in the save (`SAVE/7`, 400 slots) and in RAM
(DGROUP `0x66bc`). Layout and the handle indirection that reaches it are in
[saves.md](saves.md#item-handles-save3-and-item-instances-save7--verified-2026-11-24);
the short version:

```
+0 i16 id (OJFF, negative)      +12 i16 icon (region OBJBMP id)
+2 u16 quantity                 +14 u8  charges (state on world objects)
+4 i16 next (array index)       +15 u8  quantity mirror (stackables)
+6 u16 value                    +16 u8  special class (3..6; semantics partial)
+8 i16 contents (handle)        +17 u8  slot (0..13 worn, 14..25 pack, 255 loose)
+10 i16 item_index (IT1R)       +18 u8  name_idx (NAME)
+                                +19 i8  bonus (39 on bags, 1 on some magic items)
+                                +20 u8  enchantment plus (appended to the name)
```

`name_idx` is the **display name** (`NAME`); `item_index` selects the
**stats** record in `IT1R`, and the two are independent tables — the name
"Long Sword" (NAME 28) pairs with IT1R 45/63/81 depending on the variant.
Dice are IT1R +12 (sides) / +13 (dice), attacks +11; verified against the
character screen's damage lines.

### Runtime layout in the original (EXE-proven 2026-11-24)

Disassembling `DSUN.EXE` confirms the 21-byte stride and the offsets the
game itself uses (`les bx,[0x165d]` + `imul ax,0x15`):

- `+0x00` id, `+0x02` quantity, `+0x04` next, `+0x06` value, `+0x08`
  contents, `+0x0a` item_index, `+0x0c` icon, `+0x0e` charges, `+0x10`
  special, `+0x11` slot, `+0x12` name_idx, `+0x13` bonus, `+0x14` enchant.
- `+0x0f` is **not** a quantity mirror: a normalize routine copies it into
  quantity (non-missile rows) or charges (missile rows), so it is the count
  source used when items are generated (file `0x73176`).
- `+0x14` is formatted into the display name when non-zero (file `0x72904`:
  `name_idx*0x19` into NAME, then the enchant byte is pushed with a
  `"%s +%d"`-style template at DGROUP `0x1d3e`) — the enchantment plus.
- `+0x10` (`special`) is a small **state/class byte**: the item-init
  routine writes 1 (file `0x59f3c`, alongside value/qty/charges/enchant
  zeroing); authored rows carry 2..6 (6 is ~2/3 of them). Two consumers
  are known: a max-scan over an item list (file `0x59380`, the max then
  bounds a random placement offset when an object is spawned, `0x593ba`)
  and an argument to the object spawner (file `0x6a8bf`). It is stable
  per (id, NAME, IT1R) across saves, so it is a row attribute, not a
  per-instance state; it is not needed for name/icon/stats/slot.
- NAME records are only ever used as name strings: the whole EXE has eight
  `imul 0x19` NAME sites and every one hands the record pointer to a text
  formatter. **`NAME` +22 is authoring data, not gameplay.**

DGROUP far pointers (offsets are DGROUP-relative):

| DGROUP | points at |
|---:|---|
| `0x165d` | item instance pool (21 B) |
| `0x1661` | charrec array (71 B) |
| `0x1665` | combat record array (58 B) |
| `0x1669` | `IT1R` (20 B) |
| `0x166d` / `0x166f` | `NAME` offset / segment (25 B) |
| `0x4d76` | item free-list head (allocate pops, free pushes with id = 0) |

The live handle table sits in segment `0x360` at offset `0xc36` — 3-byte
`{u8 type, u16 index}` entries, exactly the SAVE/3 layout. File `0x7286f`
is the "handle → combat record" helper: reject 9999, scale by 3, read the
index, scale by `0x3a` into the combat array.

**Do the combat `+8/+10/+12` handles get read?** A tight scan of every
`les bx,[0x1665] / add bx,ax` site (array base + `index*0x3a`) shows the
immediate field reads are `+0x00/+0x02/+0x04/+0x06/+0x18/+0x1b/+0x1c/
+0x1d/+0x21` — never `+0x08/+0x0a/+0x0c`. OpenDS's engine sweep reached
the same conclusion. They are the **save-side encoding of the inventory**
(written by the save encoder, read by the loader to rebuild the runtime
item lists); gameplay code reaches items through the per-character lists
the loader builds (the 10-byte record arrays the UI walks), which is why
the character sheet still shows the `+0x0a` order.

`icon` is not a `RESOURCE.GFF` id — it is the cached `OJFF.bmp_id` of the
item's object id, i.e. an **`OBJBMP` id in the object file**. All observed
values resolve to 12-18 px sprites that match their items (2385 sling,
2395 long sword, 2158 club, 2382 chest armor, 2392 quarterstaff, 2381
chatkcha), so the inventory grid can draw straight from that family.

The party's items are three chains per member hanging off the combat record
(worn / readied weapons / backpack), plus container contents hanging off an
item's `contents` handle.

**Engine loader (2026-11-24):** `engine/include/engine/items.h` +
`engine/src/save/items.c` — `ds1_items_load(save, gpldata, &items)` reads
SAVE/3 + SAVE/7 and IT1R/NAME, `ds1_items_resolve`/`_chain`/`_container`
walk the links, `ds1_party_inventory` splits a combat record into the three
chains, and `ds1_party_ac` applies the verified AC formula. The app logs
the census at startup and keeps the model for the inventory screen.
`tools/dsitems` prints a save's inventory (with `--dump` for container
contents), and `tests/test_items.c` pins the layouts plus the live save.

## TODO

- [x] Items: `IT1R`/`NAME` layouts confirmed against a live inventory, item
      instances decoded, icon field resolved to the `OJFF.bmp_id` cache.
- [x] `IT1R` field semantics (weight word, class bits, placement, AC) —
      OpenDS engine-proven sweep, re-verified on our carried items.
- [ ] Open item bytes: instance +16 `special` (3..6) and the `NAME` +22 u16
      are authored values whose consumers are not identified. Neither is
      needed for name/icon/stats/placement.
- [x] Item loader: `SAVE/3` + `SAVE/7` + `IT1R`/`NAME` in `engine/items.h`,
      `tools/dsitems` CLI, `tests/test_items.c` (chained, AC, live save).
- [ ] Clay inventory screen on top of the loaded model.
- [x] AC: the sheet prints `base(+26) - sum(IT1R.base_AC of worn items)`.
      Gerakis reads 8 with a chest armor (base 9, IT1R +18 = 1); the older
      save with no armor reads 9. Equipping armor does not rewrite +26.
- [ ] Schema dump (`gffi`).
- [x] `RDFF` field numbering — name (`0x13`) decoded; string area at +50.
- [x] The scripted gladiator fight wired (`--scriptfight`, 2026-11-17) —
      chunk 3 mobilization / chunk 74 wrapper + award decode above.
- [ ] Numeric field ids beyond the party row (`0x47`, `0x56`, `0x5f` for
      other record families, the nested `0x02.*` accesses) and a live check
      of `0x48`'s runtime column (the engine keeps it in the world target
      column; the original's scan at `0x1fdc2` keys slots on it).
- [x] The "xp computation behind `GNUM[16]`" — there is none (2026-11-24).
      `GNUM[16]` is the award *argument*: a caller sets it and then does
      `global sub 135|171, 74`, and the entry awards and clears it. The
      callers are story chunks with authored literals — chunk 5 @0x193
      `750`, chunk 8 @0x9b9 `10` / @0xfd1 `200`, chunk 10 @0x20b `2000`,
      chunk 12 @0x19e `1000` / @0x1a6 `500`, chunk 17 @0x493 `1000` /
      @0x5d0 `3000`, chunk 35 @0x48 `1000`, chunk 38 @0x26c `500`,
      chunk 39 (six values), chunk 58 @0x94c `1000`, chunk 71 @0x1987
      `500` — or a computed local (chunk 33 @0x3a3, `LNUM[1]`).
      **No chunk sets it for the arena bout**: the mobilization (chunk 3),
      the fight wrapper (chunk 74 @89: `clear los`, `fight`, `wait`,
      `return`), the story handlers 94–99 and the object dispatcher chunk 2
      contain no `GNUM[16]` token at all (raw scan for `87 10`), and the
      wrapper never calls an award. The original grants **no scripted xp**
      for winning the beast fight; our scene now primes the slot the way a
      caller does, so the award path stays covered.
      The range "the disassembler cannot walk" turned out to be a
      disassembler gap, not data: `retval` operands were never walked, so
      chunk 3 @0x192 mis-parsed. With that fixed, chunk 3 disassembles
      end to end (0 undecodable bytes) and 0x192 is gladiator banter:
      `LNUM[1] = rand(2)`, then `if (LNUM[1] == 1 && (obj[32807].48 == -87
      || obj[32807].48 == -229))` → `showpic 119` (a portrait), a random
      line index, `request 16, GNAM[39], line, 0` (the voice/MEL arm).
