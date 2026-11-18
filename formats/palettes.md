---
title: Palettes
---

# Palettes

Format: **raw 6-bit DAC values** (bytes 0–63), 768 B = 256 × RGB. NOT scaled to
8-bit (a scaled-value scan found nothing; this is why).

Detector: `tools/palscan.py` (raw-DAC heuristic).

## Locations found (SL)

| file | offset(s) | notes |
|---|---|---|
| `RESOURCE.GFF` | `0x3408ec` | main game palette (labelled field, size `0x300`, in the struct table) |
| `RESOURCE.GFF` | `0x27a23f…0x27a63f` | small bank (~2 palettes) |
| `GPLDATA.GFF` | `0x1229b7…0x12ae00` | **bank of ~27 palettes packed consecutively** (fade variants / per-location?) |
| `CINE.GFF` | `0x199f05`, `0x299114`, … | cutscene palettes |

## The map-view palette lives in the GPLDATA bank (verified 2026-11-15)

The screen the game draws a region with is one of the raw-DAC blocks in the
GPLDATA bank, not `RESOURCE.GFF`'s main palette and not a `CPAL` table. For
the prison area (RGN1C, save 5) it is **`GPLDATA.GFF@0x12a1b7`** — the
last full-brightness entry of the bank (0x300 stride from 0x1229b7, so entry
40 of 44).

Verified by positional correspondence rather than by colour counting: with
the region rendered to palette indices and the 16×16 window match giving the
exact screen→map offset, every matched pixel provides one (index → RGB)
pair. The five indices the floor ramp uses there (101–105) agree **5/5**
with that block and **0/5** with every other palette in GPLDATA and
RESOURCE.GFF.

### DAC → 8-bit scaling is `(v << 2) | (v >> 4)`

Observed: index 58 (DAC 36,33,26) draws as (146,134,105); index 104 (DAC
37,35,27) as (150,142,109). Plain `v << 2` gives (144,132,104) and
(148,140,108) — two levels dark. The value the VGA (and DOSBox) actually
produces is `(v << 2) | (v >> 4)`, i.e. the 6-bit value replicated into the
top bits. The engine's palette loaders now go through `res_dac8()`
(`engine/include/engine/res.h`), which applies exactly that.

## Which palette an area uses — verified per area, selector still unknown

GPLDATA ships 45 raw-DAC blocks (`PAL ` ids 1..45, 768 B each, 0x300 apart
from `0x1229b7`), and the palettes are **per-area variants of the same art**:
each area's floor ramp sits at different entries. Which block an area uses is
established from screen captures by exact entry correspondence — for every
index the aligned screen uses, the block must hold exactly the colour the game
showed. That is much stricter than comparing dominant colours.

| region | area | PAL id | evidence |
|---|---|---:|---|
| `0x1C` | prison | **41** | floor ramp 101..105 agrees, uniquely among all 45 blocks + RESOURCE `CPAL 200/300`, `PAL 1000/1001` |
| `0x1A` | outside | **42** | sand ramp 105..111 `(190,130,109)…(255,227,203)` agrees, uniquely |
| `0x2A` | arena | **41** | the dialogue band: ink `(255,166,0)`, shade `(32,32,56)`, panel face `(125,125,150)` and shadow `(113,113,138)` are exactly PAL 41 entries 45, 17, 26 and 25 |
| `0x02`..`0x08` | early outdoor | **39** (default) | renders sand `(154,138,121)`; every other candidate is orange, lavender or magenta |

`engine/src/map/region.c` holds the verified entries in
`sl_region_palette_id()`; anything not verified falls back to
`SL_DEFAULT_PALETTE_ID` (39). Add an entry whenever a capture of a new area
turns up.

### The DSUN.EXE table at 0x4ca20 is a lead, not the selector

A 46-byte table at `DSUN.EXE:0x4ca20` (index = region number, value = `PAL `
id) is right for region `0x1C` (41) but **wrong for `0x1A`**, where it says 2 —
and PAL 2 renders that desert bright yellow `(255,207,77)`, not sand. PAL 42,
the block the capture actually matches, never appears in the table at all, so
the table cannot be the palette selector. No other byte table in `DSUN.EXE` or
`GPLDATA.GFF` satisfies both known pairs either. The code keeps the table only
as a fallback hint for regions with no capture yet.

### Table entry 0 = "keep the current palette" = PAL 39

Regions 2–8 have a 0 in that table, which reads as "leave the DAC alone" — the
game keeps the palette it started with. That is **`PAL 39`**
(`GPLDATA.GFF@0x129bb7`): regions 2, 3 and 5 render **sand**,
`(154,138,121)` / `(150,138,117)`, while every other candidate turns them
orange or lavender. Falling through to `PAL/<region number>` instead is what
made the arena background lavender — `PAL/2` is not a map palette at all.




## Palette-cycle pump (the engine's global faux-animation)

The original engine animates water/lava/torch-like ranges by rotating palette
entries, not by drawing frames. OpenDS §4.5.5 describes the pump: 16 records
of 8 bytes each, `{flags:u16, reload:u16, counter:u16, first:u8, count:u8}`,
advanced once per scheduler pass (~12 Hz). A record fires only when
`flags & 0b11 == 0b11`; on fire it rotates the range toward higher indices
(`colour[first]` receives the old `colour[last]`, the rest shift up) and
resets `counter` to `reload`. DS1 registers four ranges at boot, all with
reload 2: **1–5, 6–10, 11–15, 240–248**.

The reimplementation (`apps/dsun/main.c`) keeps the same four active ranges.
Instead of counting CPU/scheduler passes it pumps on wall-clock time in
83 ms steps (the ~12 Hz pass rate) inside the frame loop, and uploads the
rotated RGB palette only when a range changed, so the animation is time-based
and frame-rate independent. It is reset whenever a region palette is loaded.
`flags` is not modeled because all four shipped records are active; the boot
registrations and the 12 Hz rate are from OpenDS/disassembly and were not
re-verified live.

## WoTR

Per-region `PAL` block (0x300 B) inside every `RGN*.GFF` — confirmed raw-DAC
(RGN0FF: max 63, 181 unique colours). SL regions carry no palette in the RGN.

## TODO

- [ ] Identify the RESOURCE.GFF field label for the main palette.
- [ ] Confirm the DSUN.EXE area→palette table entries other than region 0x1C
      against clean captures of other areas.
- [ ] Verify the palette-cycle record table (`flags`/`reload`) live and the
      exact pump pass rate; the engine approximates both.
- [ ] DAC write timing (game sets DAC entries directly).
