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
| 2 | `RMAP` | 12,544 B = **128×98 u8** — floor tile indices into heap records (values seen 1,2,3…) |
| 3 | `GMAP` | 12,544 B = **128×98 u8** — second layer, values 0x40 / 0xc0 (empty/wall markers?) |
| 4 | `ETAB` | event table, 8-byte records — see [Events](events.md) |
| 5 | `GFFI` | **directory** of the heap |

### Heap directory (GFFI block)

```
u32 count        (entries actually count-1; one 4-byte tail)
u32 base = 0x1c  (payload start)
per entry: { u32 size, u32 offset }   -- offsets chain: off[i] = off[i-1]+size[i-1]
```

Chain verified: last record ends exactly at RMAP start in RGN02 and RGN1C.

### Heap records = TILE resources (RLE codec, confirmed via OpenDS)

Records are 16x16 TILE images in the DS1 RLE codec (per OpenDS
`image-extract`, round-trip proven; our C decoder reproduces it):

```
record: 14-byte header, then rows BOTTOM-UP:
row:    u8 row_num (0xFF = end of image; img_y = 15 - row_num)
span:   u8 startx, u8 flags, u8 unused, u8 clen, clen code-bytes
        flags bit0: startx += 256;  bit7: last span of this row
codes:  even code -> code/2+1 literal palette indices follow
        odd  code -> next byte repeated code/2+1 times
```

Our earlier "literal rows + mystery param byte" reading was wrong: the
byte we called `param` (mostly 0x1e) is the RLE length code for a 16-pixel
literal run. Verified by rendering RGN02 through both the C engine and an
independent python implementation — byte-identical PPMs, coherent textures.

### Heap record sizes (verified 2026-11-15)

The heap directory's record size can be a few bytes **short** of the record
itself: a `TILE` bitmap starts with its own `u32 size` (e.g. 367) while the
heap entry says 364. Decoding with the heap size truncates the frame and the
RLE decode fails, leaving those cells empty — on RGN02 that silently dropped
48% of the floor. Use the larger of the two (bounded by the file size): with
that, all 253 RGN02 records decode and the scene covers the whole map. The
static scene renderer (`dsscene --stats`) reports this as `N missing` tiles.

### RMAP / GMAP (confirmed by rendering)

- `RMAP`: **128×98 u8**, each cell = heap record index. Rendering the map as
  characters produces coherent rooms/walls; consecutive indices (N, N+1, …)
  appear in runs — wall facings/variants are stored in adjacent heap records.
- `GMAP`: **128×98 u8**, values 0x40 (empty, ~50%), 0x00 (~43%), 0xc0, small
  values — second layer (walls/overlays), semantics TBD.

**Stride (verified 2026-11-15):** both grids are 12,544 bytes, which factorises
as 112×112 *or* 128×98. The stride is **128×98**: the mean absolute difference
between vertically adjacent cells is 19.3 at a 128-byte stride versus 48.8 at
112 (RMAP), and 13.2 versus 34.2 (GMAP) — rows only line up at 128. An earlier
reading of this page said 112×112; the renderer and the world grid now use
128×98.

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
