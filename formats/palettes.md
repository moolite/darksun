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

## WoTR

Per-region `PAL` block (0x300 B) inside every `RGN*.GFF` — confirmed raw-DAC
(RGN0FF: max 63, 181 unique colours). SL regions carry no palette (global).

## TODO

- [ ] Identify the RESOURCE.GFF field label for the main palette.
- [ ] GPLDATA bank: count exact palettes, correlate with locations.
- [ ] DAC write timing (game sets DAC entries directly).
