---
title: Event Tables (ETAB)
---

# Event Tables (ETAB)

There is **no Gold-Box-style ECL/ELOBLF bytecode** in DarkSun: no `ECL`/`ELOBLF`
magic anywhere in either install, no script-VM strings in the exes (exes are
packed/overlaid — see [DSUN.EXE](../exe/dsun.md), strings need unpacking or
DOSBox debugging to confirm).

Instead, regions carry an `ETAB` block (see [RGN](rgn.md)) that is an **event
table** of fixed 8-byte records (RGN02.GFF, SL, 558 records = 0x1170/8):

| off | type | observation (RGN02, SL) |
|----:|------|-------------|
| +0 | u16 | id / parameter (e.g. 0x073a, 0x05a5 …) |
| +2 | u16 | ascending: tile index or coordinate on the map (0x0c, 0x19, 0x1a, 0x21, 0x47 … 0xb6) |
| +4 | u8 | 0x00 |
| +5 | u8 | event type / opcode — SL values seen: 0x08–0x0e **and 0x88–0x8d** (RGN1C) |
| +6 | u8 | parameter (low byte of the old "ref") |
| +7 | u8 | varies per region (0xd9, 0xda, 0xdc, 0xf7, 0xfb, 0xff…): meaning unknown |

 Corrections to earlier guesses:

- There is no second descending table. The old "descending ref" reading was
  byte-order confusion; byte 7 is a per-event/region constant-ish value, and
  byte 6 indexes the **tileset heap** (see [RGN](rgn.md)) — i.e. events are
  bound to a graphic record, consistent with door/wall state changes.
- +2 (ascending across the file) is a map position: max values fit a
  112×112 = 12,544-cell map.
- +0 (`id`) ranges 0x24–0x7dd, 482 unique of 558 in RGN02 — event instance ids.

## TODO

- [ ] Confirm +2 is a tile index against the TILE array dimensions.
- [ ] Decode the second (payload) table layout.
- [ ] Event-type table (0x08–0x0e so far); WoTR regions likely have more.
- [ ] Check whether WoTR ETAB records have the same 8-byte stride.
