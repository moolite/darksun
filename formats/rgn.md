---
title: Region Files
---

# Region Files (RGN*.GFF)

One per region/map. Decode tool: `tools/rgn.py FILE [record-index]`.

## Confirmed layout (SL)

Payload is five blocks in ascending order, described by labeled fields in the
struct table at end of file:

| order | block | content |
|---|---|---|
| 1 | heap ("TILE" field) | variable-length **records** (127–366 B, ~253 in RGN02, 60 in RGN1C) |
| 2 | `RMAP` | 12,544 B = **112×112 u8** — floor tile indices into heap records (values seen 1,2,3…) |
| 3 | `GMAP` | 12,544 B — second layer, values 0x40 / 0xc0 (empty/wall markers?) |
| 4 | `ETAB` | event table, 8-byte records — see [Events](events.md) |
| 5 | `GFFI` | **directory** of the heap |

### Heap directory (GFFI block)

```
u32 count        (entries actually count-1; one 4-byte tail)
u32 base = 0x1c  (payload start)
per entry: { u32 size, u32 offset }   -- offsets chain: off[i] = off[i-1]+size[i-1]
```

Chain verified: last record ends exactly at RMAP start in RGN02 and RGN1C.

### Heap records = tilesets (mostly confirmed)

Every record: 16 rows, header 14 bytes:

```
u32 next_record_size
u16 1            u16 10 (?)
u16 0            u16 16 (width)  u16 16 (height)
```

Rows (variable length!):

```
u16 row_index (0..15)
u8 0x80  u8 0x10
u8  len          -- bytes of pixel data that follow
u8  param        -- varies per row (0x00..0x1e); meaning UNKNOWN
u8  pixels[len-1]
```

Pixels are palette indices; rows decode cleanly as **literal pixels** and the
textures render as coherent dithered stone/door patterns
(`rgn.py FILE N` renders a record as ASCII). Remaining uncertainty: some rows
contain bytes < 0x10 mid-row — either legit dark palette entries or an RLE
op we haven't pinned down (run-length hypotheses tested and rejected at
<5% fit; literals are the best model so far). Bottom rows occasionally shorter
(<16 px) — possibly perspective edges.

### RMAP / GMAP (confirmed by rendering)

- `RMAP`: 112×112 **u8**, each cell = heap record index. Rendering the map as
  characters produces coherent rooms/walls; consecutive indices (N, N+1, …)
  appear in runs — wall facings/variants are stored in adjacent heap records.
- `GMAP`: 112×112, values 0x40 (empty, ~50%), 0x00 (~43%), 0xc0, small values —
  second layer (walls/overlays), semantics TBD.

## ETAB refs point into the heap

Event record bytes 6–7 (`0xdcD8` etc.) = low byte indexes a heap record
(all indices < record count ✓). The high byte varies per region
(0xd9, 0xda, 0xfb, 0xf7, 0xff…): meaning unknown — flag layer? Events that
reference tilesets suggest door/wall state changes triggered by events.

## WoTR regions differ

- Extra `PAL` block: 768 B = full VGA palette **per region** (SL keeps one
  global palette).
- `MAP` block replaces SL's `RMAP` (same 12,544 B); GMAP also present.
- More fields per struct def (root size 0x9a vs 0x76); an unlabeled field
  (type=49) sits in the table — parse edge case, TODO.
- Bigger/different event opcode set (see events.md).

## TODO

- [ ] Per-row `param` byte in heap records (0x00–0x1e).
- [ ] Bytes < 0x10 inside pixel data: dark palette or RLE?
- [ ] GMAP value semantics (0x40/0x00/0xc0).
- [ ] ETAB ref high-byte meaning.
- [ ] WoTR: full field list + PAL role.
