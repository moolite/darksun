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
(depth 2) is another string access used 3×. The frequent numeric ids are
`0x48`/`0x49`/`0x4a`/`0x47` (the arena fight scripts read them off the
combatant objects); their offsets are not yet decoded.

**Runtime binding (live-verified):** the arena intro's `obj[0x8025].13` does
*not* print the template name "Templar" — the original prints **"Gerakis"**,
the main party member. Objects `0x8025..0x8028` are the arena's combatant
slots (templates 37–40) that the party binds to when it enters as gladiators;
the fight scripts (GPL chunks 94–99) then read stats via fields
`0x48`/`0x49`/`0x4a` from those same objects. The engine's app layer
implements the binding: party member *i* overrides template `37+i`.

Consequence for the engine: `obj[…].field` string operands now resolve
(`gpl_vm_set_strfields` + `dsun_field_resolve_str`); the arena transcript
reads "Do not worry, Gerakis." like the original.

## The GFF struct table is the *runtime* object model

The per-type tables at the end of `SEGOBJEX.GFF` (after the `GFFI`
self-descriptor) are `{tag, count|0x80000000, count, ?, nfields, {off,size}…}`
— `RDFF` has 138 fields with offsets 5..317, 1010..1652, 2002..2646, 8900,
13000, 30000…32000. These describe a ~32 KB *runtime* object struct (with
sub-record pages at 30000+ = combat/character/item blocks), not the file
record: offsets run far past any record length. `/tmp/schema.c` in the
2026-11-16 session parsed it; the parser belongs in `gffi` if it is needed
again.

## TODO

- [ ] Schema dump (`gffi`).
- [x] `RDFF` field numbering — name (`0x13`) decoded; string area at +50.
- [ ] Numeric field ids (`0x47`/`0x48`/`0x49`/`0x4a`, `0x56`, `0x5f`, …) and
      the nested `0x02.*` accesses.
