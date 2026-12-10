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

## Which palette an area uses — the region number IS the `PAL ` id (verified 2026-12-10)

GPLDATA ships 45 raw-DAC blocks (`PAL ` ids 1..45, 768 B each, one per
region, `0x1229b7 + (id-1)*0x300`).

**The selector is `fn_31ADB`** — file `0x26EDB`, code.bin `0x21ADB` (crash
unit `0x31ADB`). It takes the region number and loads `PAL `/<region>:

```
26ee3  mov si,[bp+6]               ; arg0 = region number
26f69  movsx eax,si
26f6f  pushd 'PAL ' / push 0 / push eax / call 0x2460:0x4a4
                                   ; GffGetChunk("PAL ", 0, region)
26f8b  call 0x22f8:0x514           ; hand 0x1000000 bytes to the DAC writer
26fa9  pushd 'RMAP' ...            ; same rule for the map record
```

No table lookup, no remap. `or di,di; je` (0x26fbf) only skips the RMAP step
when the caller asks for no map; a region with no chunk leaves the DAC alone.

**Correction to earlier captures.** Two of the old pairs were read off the
wrong block:

| region | area | PAL id | note |
|---|---|---:|---|
| `0x1A` | outside desert | **0x1A = 26** | was 42 |
| `0x1C` | prison | **0x1C = 28** | was 41 |
| `0x2A` | arena | **0x2A = 42** | was 41 |
| `0x02`..`0x08` | early outdoor | **2..8** | was 39 |

The palette capture method (exact entry correspondence on matched screen
indices) stays valid; the mapping from region to block does not. PAL 42 vs 41
differ in 72 of 256 entries, 2 vs 41 in 74 — the "about 70" the author
remembered. The old 0x2A→41 guess showed the arena with the prison palette.

### The table at `DSUN.EXE:0x4ca20` is dead code

The 46-byte table at `0x4ca20` (index = region, value = `PAL ` id) sits in
the all-zero block between the start-up code and the FBOV tables. No
instruction reaches it, its zeros are not "keep the boot palette", and its
entry for `0x1A` is 2 — which is not the desert the screen shows. Same for
`sl_region_palette_id()`'s old C copy of it: removed.

`SL_DEFAULT_PALETTE_ID` existed only for that dead table and is gone;
regions outside 1..45 simply skip the region step and fall through to
CPAL/boot (`res_palette_load`: CPAL 200 → PAL 1000 → lowest PAL).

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
- [ ] Spot-check a few more areas live now that the rule is region → PAL id
      (e.g. region 0x2B, 0x26) against `region_view_palette`.
- [ ] Verify the palette-cycle record table (`flags`/`reload`) live and the
      exact pump pass rate; the engine approximates both.
- [ ] DAC write timing (game sets DAC entries directly).
