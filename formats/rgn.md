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

### Heap records = 16×16 tilesets

Every record examined (first, middle, last, 3 regions) has the header:

```
u32 next_record_size   (linked-list flavour)
u16  1                 (version/type?)
u16  frame count (10)
u16  0
u16  width  = 16
u16  height = 16
u16  0
```

followed by frames: `{ u16 frame_index, 80 10 11 <len> <pixel bytes…> }` —
bytes are VGA palette indices; encoding is RLE-ish (bytes < 0x10 look like
run counts), **exact codec TBD**.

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

- [ ] Tile pixel codec (exact RLE rules).
- [ ] GMAP value semantics (0x40/0xc0).
- [ ] ETAB ref high-byte meaning.
- [ ] RMAP: confirm u8-per-cell indexing (112×112 grid).
- [ ] WoTR: full field list + PAL role.
