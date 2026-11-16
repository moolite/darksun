---
title: Objects & Items
---

# Objects & Items

- `OBJEX.GFF` — object templates.
- `SEGOBJEX.GFF` (SL only) — segment objects?
- `ITEMS.BIN` (WoTR) — item table, plain binary?

## `RDFF` — the per-object field record

`SEGOBJEX.GFF` carries one `RDFF` chunk per object id (SL: 1643, 41–1383 bytes;
the object id in a script is masked with `0x7fff` to index it). It holds the
object's *fields*, and it is what a complex operand reads:

```
print string 115, obj[0x8025].0x13      (dispatch 0xB1: u16 object, u8 depth,
                                         then depth field ids)
```

The record certainly contains the name as plain ASCII — `RDFF 37` (the object
0x8025 above) has `"Templa…"` at +50, `RDFF 38` `"Click-…"`, `RDFF 39`
`"Outcas…"`, `RDFF 40` `"Cheee-…"`.

**The field numbering is not decoded.** Field id `0x13` lands on zero bytes, and
the leading words are not a field-offset table (`RDFF 37` starts
`1, 2, 186, 71, 58, 32, 0, 105, −37, …`; only the word at index 4 points at
printable data, and that is not the name). So a field read returns a number,
and a *string* field read yields nothing.

Consequence in the engine: `obj[…].field` string operands print empty, which is
why the arena's "Do not worry, `<name>`." comes out as "Do not worry, .". The
fix is to decode the field numbering, then resolve the text at that offset.

## TODO

- [ ] Schema dump.
- [ ] `RDFF` field numbering (see above) — needed for names in dialogue.
