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
| 1 | heap ("TILE" field) | variable-length **records** (127–366 B, 254 in RGN02, 61 in RGN1C) |
| 2 | `RMAP` | 12,544 B = **128×98 u8** — floor tile indices into heap records (values seen 1,2,3…) |
| 3 | `GMAP` | 12,544 B = **128×98 u8** — second layer, values 0x40 / 0xc0 (empty/wall markers?) |
| 4 | `ETAB` | entity placements, 8-byte records — see [Entity placements](events.md) |
| 5 | `GFFI` | **directory** of the heap |

### Heap directory (GFFI block)

```
u32 count         number of records (RGN1C: 61)
u32 base          start of record 0 (payload start, e.g. 0x1c)
then count-1 pairs
     { u32 size, u32 end }   -- entry i: record i's size and END offset
u32 size          size of the last record (no offset pair for it)
```

The pairs are **end** offsets, not start offsets: record 0 runs
`base .. end[0]`, record i runs `end[i-1] .. end[i]`. Only `count-1` pairs are
stored; the final `u32` after them is the last record's size. Verified on
RGN1C (61 records):

| step | value |
|---|---|
| `base + size[0]` | `0x1c + 127 = 0x9b = end[0]` ✓ |
| `end[58] + size[59]` | `0x49d4 + 341 = 0x4b29 = end[59]` ✓ |
| `end[59] + trailing size` | `0x4c8e + 348 = 0x4dea` = **RMAP start** ✓ |

Reading the pairs as `{size, start}` (the earlier reading, kept in the code
until 2026-11-15) shifted every record by one and dropped the last: RGN1C
loaded 60 tiles instead of 61, and every floor cell drew `rmap+2` — which is
why the prison floor came out as brick instead of sand.

### RMAP is 1-based (verified 2026-11-15)

`RMAP` cells hold **1-based** heap record ids: 0 never occurs in any shipped
region, and the maximum equals the record count (`RGN1C`: max 61, 61 records;
`RGN02`: max 252 of 254). So the renderer must use `record = value - 1`; the
engine does this through `RES_RMAP_RECORD()` (`engine/include/engine/res.h`).

### Heap records = TILE resources (RLE codec, confirmed via OpenDS)

Records are 16x16 TILE images in the DS1 RLE codec (per OpenDS
`image-extract`, round-trip proven; our C decoder reproduces it):

```
record: 14-byte header, then rows in stored order:
row:    u8 row_num (0xFF = end of image; img_y = row_num, see below)
span:   u8 startx, u8 flags, u8 unused, u8 clen, clen code-bytes
        flags bit0: startx += 256;  bit7: last span of this row
codes:  even code -> code/2+1 literal palette indices follow
        odd  code -> next byte repeated code/2+1 times
```

Our earlier "literal rows + mystery param byte" reading was wrong: the
byte we called `param` (mostly 0x1e) is the RLE length code for a 16-pixel
literal run. Verified by rendering RGN02 through both the C engine and an
independent python implementation — byte-identical PPMs, coherent textures.

### Row order: every DS1-RLE family is top-down (verified 2026-11-15 / 2026-11-18)

`row_num` **is** the on-screen row (`img_y = row_num`) — the RLE stores the
first row of the image first. Decoding with the generic `bottom_up` flip
draws every floor tile upside down, which reads as "vaguely right bricks,
wrong texture".

Verified against a live game screen (the prison area, save 5): rendering
RGN1C with the rows flipped matched the screen at **2155** exact 16×16
palette-invariant windows, at a single map offset (+56,+64) — and **0**
windows without it. The same order holds for the other families: `BMP `
4002 (the dialogue face) matches `capture/dsun_007.png` at `(58,6)` with
`bottom_up = 0` and **0.0** mean difference (2026-11-18), and the `ICON`
bevels/pager arrows agree. `region_view_preload` decodes heap tiles with
`bottom_up = 0`, and since the 2026-11-18 finding so do `WALL`, `BMP ` and
`ICON` (`res_bitmap_decode`'s default is top-down too).

How the check works (repeatable): take a screenshot of the running game,
halve it to 320×200 (DOSBox doubles the VGA image), then compare every 16×16
window of the screen with every 16×16 window of a full-map render by
canonicalising each window's pixels in first-occurrence order. That is
invariant to the palette but sensitive to layout, so a window match proves
the tile decode, and the winning offset gives the party's map position.

### Heap record sizes (verified 2026-11-15)

The heap directory's record size can be a few bytes **short** of the record
itself: a `TILE` bitmap starts with its own `u32 size` (e.g. 367) while the
heap entry says 364. Decoding with the heap size truncates the frame and the
RLE decode fails, leaving those cells empty — on RGN02 that silently dropped
48% of the floor. Use the larger of the two (bounded by the file size): with
that, all 254 RGN02 records decode and the scene covers the whole map. The
static scene renderer (`dsscene --stats`) reports this as `N missing` tiles.

### RMAP / GMAP (confirmed by rendering)

- `RMAP`: **128×98 u8**, each cell = heap record index. Rendering the map as
  characters produces coherent rooms/walls; consecutive indices (N, N+1, …)
  appear in runs — wall facings/variants are stored in adjacent heap records.
- `GMAP`: **128×98 u8**, bit-packed:
  | bits | field |
  |---:|---|
  | 0–4 (`0x1F`) | DS1 wall/overlay sprite index (0 = none) |
  | 5 (`0x20`) | runtime actor occupancy (one stray tile on disk) |
  | 6 (`0x40`) | **MAP_BLOCK** — impassable |
  | 7 (`0x80`) | script "special" flag (OpenDS calls it LOS) |

  The low five bits are render-only: the `WALL[region*100 + index - 1]`
  sprite is bottom-anchored on the tile *in front of* the solid geometry,
  so wall presence does **not** imply collision. Collision and
  script-toggled state are the two high bits: the DS1 GPL arm exposes
  OR/AND-NOT on `0x40` and `0x80` (host codes 10–13) and the original
  line test stops on `0x40` (`wiki/exe/gpl-host-api.md`). Engine:
  `region_view_world_fill` forwards `src & 0xC0` verbatim, and
  `gpl_world_walkable` tests `0x40`. Verified on the corpus: every region
  borders with `0x40`/`0xC0` except Limbo's staging void, and ETAB
  placements split by the flags (props/stands sit on blocked cells).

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
- Different placement/trigger coverage; the region `ETAB` layout is the same
  entity table (see [Entity placements](events.md)).

## TODO

- [ ] Per-row `param` byte in heap records (0x00–0x1e).
- [ ] Bytes < 0x10 inside pixel data: dark palette or RLE?
- [x] GMAP value semantics (0x40 = blocked, 0x80 = script special; wall
      index is render-only) — see above.
- [ ] ETAB draw-priority flags (bits 0-2) against captures.
- [ ] WoTR: full field list + PAL role.
