---
title: GFF Container
---

# GFF Container

Every major data file in both games is a `GFF` file (`GFFI` magic): maps,
objects, saves, resources, cinematics. All observations below hold for **both**
SL and WoTR (same magic, same version).

Inspector: `tools/gff.py` (`info|dump|hex|scan` subcommands; run via `nix develop -c python3 tools/gff.py ...`).

## Header (28 bytes, confirmed)

| Offset | Type | Field |
|-------:|------|-------|
| 0x00 | char[4] | magic `GFFI` |
| 0x04 | u32 | version `0x00030000` (3.0) |
| 0x08 | u32 | header size = 28 |
| 0x0C | u32 | struct-definition table offset (points near end of file) |
| 0x10 | u32 | struct-definition table size |
| 0x14 | u32 | unknown: 0 in most files; **8** in CHARSAVE (both games) and all WoTR region files |
| 0x18 | u32 | **running struct-type-id counter** — NOT a count of defs in this file. WoTR regions read 3,4,5,…22 in region order (RGN001=3, RGN032=4, … RGN0FF=22); all SL regions read 3. Struct type ids appear to be assigned sequentially as files are loaded/compiled, i.e. a global type registry order. |

Payload starts at 0x1C and runs to the struct table. `stoff + stsize == file size`
(exact in every file checked).

## Struct-definition table (partially decoded)

Each definition begins:

| | | |
|---|---|---|
| +0 | u32 | struct type id (8 for the root struct in every file seen) |
| +4 | u32 | struct size in bytes (record size?) |
| +8 | u16 | field count |

Followed by per-field entries. Fields carry a 4-char label, and — for simple
cases — look like `{label:4s, type:u32, count:u32, off:u32, size:u32}` where
`off` is payload-absolute and regions **tile contiguously**.

### RGN02 (SL) top level — decoded

| label | values | notes |
|-------|--------|-------|
| `GFFI` | t1, c0, off `0x1d758`, size `0x7f4` | region ends at struct table |
| `ETAB` | t1, c2, off `0x1c5e8`, size `0x1170` | ends at GFFI |
| `GMAP` | t1, c2, off `0x194e8`, size `0x3100` | ends at ETAB |
| `RMAP` | t1, c2, off `0x163e8`, size `0x3100` | ends at GMAP |
| `TILE` | tail parse ambiguous | presumably off `0x1c` (payload start), size ~`0x163cc` |

So a region file = `TILE` (map tiles) + `RMAP` + `GMAP` (two map layers? 12,544
bytes each = ?) + `ETAB` (entity placements) + `GFFI` (region metadata), described by
a field directory at the end.

### CHARSAVE (SL) — ambiguous, key test case

Root struct type 8, size 0x186, 7 fields. Field stream starts `PSIN` then
triples `{0x9d4, 7, 0x10}, {0x7e5, 7, 0x11}, ...` (descending offsets, step
0x1ef), then `PSST` with the same shape (type 0x22). Looks like 7 party
characters × 495 bytes referenced from two field groups — field format differs
from the RGN simple case. **This is the file to decode next.**

## TOC chunk index (verified)

The struct table doubles as a chunk directory. Header: `u32 types_offset`
(relative to TOC start), `u32 free_list`, `u16 num_types`. Each type is
`kind[4]` + `u32 raw_count`; bit 31 of `raw_count` marks a **segmented**
type.

- **indexed** (`raw_count = count`): `count x { i32 id, u32 location,
  u32 length }`.
- **segmented**: header `{ u32 seg_count, i32 seg_loc_id, u32 num_entries }`,
  then `num_entries x { i32 first_id, i32 num_chunks }` runs. The chunks
  themselves live in a secondary table inside the **GFFI chunk whose id is
  `seg_loc_id`** (not its position in the TOC): `u32 entry_count` followed by
  `entry_count x { u32 location, u32 length }`. Runs consume that table in
  order.
- `seg_count == sum(run.num_chunks) == entry_count` in every reference file;
  a mismatch means a bad stride.

**GFFI may appear anywhere in the type list** — `GPLDATA.GFF` lists it last
— so an inline single-pass resolver fails for every type before it. Index
all indexed chunks first, then resolve segmented types.

Verified census (engine index == independent Python parser, chunk-for-chunk,
and no overlapping `[location, location+length)` intervals):

| file | chunks |
|---|---:|
| SL `GPLDATA.GFF` | 1084 |
| SL `RESOURCE.GFF` | 1205 |
| SL `SEGOBJEX.GFF` | 6500 |
| WoTR `GPLDATA.GFF` | 535 |
| WoTR `OBJEX.GFF` | 10532 |
| WoTR `RESOURCE.GFF` | 1858 |

SL `GPLDATA.GFF` per kind: GPLI 1, GPLX 1, NAME 1, IT1R 1, PORT 112, PAL 45,
WALL 664, MAS 33, GPL 217, GFFI 9 (the secondary tables are indexed chunks
too). Regression: `tests/test_toc.c` (synthetic fixture + this census).

Kind lookup treats a short caller string as space-padded, so `gff_find(...,
"PAL", 1000)` matches the stored kind `"PAL "`.

## Open questions

1. Exact per-field encoding (label + type/count/off/size — but GFFI/CHARSAVE
   show extra u32s; maybe nested/inline sub-definitions).
2. Header 0x14: 0 in most files, **8** in CHARSAVE and WoTR regions. Confirmed
   on a runtime-written pool (4 characters) that still reads 8 — so it is a bit
   flag, not an instance count.
3. Field *type* value table (1 = data block? 5, 7, 0x22, 0xfe…).
4. Are string fields NUL-terminated? (`Deestan\r\n` in BACKSAVE has no length
   prefix, no NUL — length must come from the field def.)
