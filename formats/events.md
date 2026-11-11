---
title: Event Tables (ETAB)
---

# Event Tables (ETAB)

There is **no Gold-Box-style ECL/ELOBLF bytecode** in DarkSun: no `ECL`/`ELOBLF`
magic anywhere in either install, no script-VM strings in the exes (exes are
packed/overlaid — see [DSUN.EXE](../exe/dsun.md), strings need unpacking or
DOSBox debugging to confirm).

Instead, regions carry an `ETAB` block (see [RGN](rgn.md)) that is an **event
table** of fixed 8-byte records (RGN02.GFF, SL, 444 records = 0x1170/8):

| off | type | observation |
|----:|------|-------------|
| +0 | u16 | id / parameter (e.g. 0x073a, 0x05a5 …) |
| +2 | u16 | ascending: tile index or coordinate on the map (0x0c, 0x19, 0x1a, 0x21, 0x47 … 0xb6) |
| +4 | u8 | event type / opcode — values seen: 0x08, 0x09, 0x0a, 0x0b, 0x0d, 0x0e |
| +5 | u8 | 0x00 (padding?) |
| +6 | u16 | reference into a second table that grows **downward** from the ETAB end (0xdcxx values descending in lockstep with +2 ascending) |

The paired descending table (between TILE end and ETAB) likely holds the
per-event payload or the continuation of each record.

## TODO

- [ ] Confirm +2 is a tile index against the TILE array dimensions.
- [ ] Decode the second (payload) table layout.
- [ ] Event-type table (0x08–0x0e so far); WoTR regions likely have more.
- [ ] Check whether WoTR ETAB records have the same 8-byte stride.
