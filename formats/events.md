---
title: Entity placements (ETAB)
---

# Entity placements (ETAB)

The region `ETAB` chunk is the **entity placement table**, not an
event/door table. Layout verified against OpenDS `docs/region-formats.md`
and the shipped data (RGN2A: 103 records; RGN02: 558, of which 93 are
off-grid staging placements):

| off | type | field |
|---:|---|---|
| 0 | s16 | x position in pixels (0..2047) |
| 2 | s16 | y position in pixels (0..1567) |
| 4 | s8 | z offset (subtracted from y when drawing) |
| 5 | u8 | flags: bits 0-2 draw priority, bit 3 OBJECT_EXISTS (set on every DS1 record), bit 7 x-mirror |
| 6 | s16 | object id: negative in DS1, positive in DS2; abs(id) = OJFF/RDFF id |

- Tile = `x / 16`, `y / 16` on the 128x98 grid. Records outside the grid are
  staging/off-map data and are skipped.
- Several records may share one OJFF id (arena spectators, gargoyles). The
  first instance keeps the ETAB id as its GPL handle — which triggers bind
  to — and duplicate instances get synthetic handles.
- Resolution: `abs(id)` → OJFF (`xoffset`, `yoffset`, `bmp_id` at 0x0C,
  `script_id` at 0x0E) → BMP sprite / SCMD animation. Draw position is
  `(x - xoffset, y - yoffset - z)`; placements are pixel-exact, so the engine
  keeps the sub-tile remainder (`x%16`, `y%16`) and uses only `x/16`, `y/16`
  for collision/occupancy. The app's painter pass draws each tile row's walls
  before its entities, so a wall occludes entities behind it.
- Triggers (in the region's MAS chunk) reference these ids. Objects may also
  be script-spawned (`request 7 spawn`, `clone` 0x25) or moved
  (`request 17 place`).

The engine loads the placements in `region_view_world_fill`
(`engine/src/map/region.c`), which seeds the world objects on scene load.
RGN2A yields 103 objects and RGN02 465 on-grid objects; the scene's trigger
targets (`-1203` Announcer, `-2059` Door, `-318` Prisoner, `-1202`
Ragged-looking Man, `-2600` Staff Sling) all resolve.

## Correction

The old “event table” reading on this page was wrong: the “opcode” byte was
the flags field, the ascending tile value was the y pixel coordinate, and
the last byte was the low byte of a **negative object id**. There is no
separate event payload table in `ETAB`; events are the MAS trigger
registrations.

## Open

- [ ] Confirm the draw-priority semantics (flags bits 0-2) against captures.
- [ ] Run the same loader over WoTR regions (OpenDS reports the same layout).
