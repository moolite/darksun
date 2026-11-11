---
title: DarkSun Engine Wiki
---

# DarkSun Engine Wiki

Reimplementation notes for the SSI DarkSun series (*Shattered Lands*, *Wake of
the Ravager*). This wiki documents the **original DOS implementation** — file
formats, executable internals, engine behaviour — as reverse-engineered from the
GOG releases. It is the reference the modern C/SDL3 engine is built against.

Sources: `~/Games/DarkSun/SL` (Shattered Lands) and `~/Games/DarkSun/DSWotR`
(Wake of the Ravager).

## Part I — Overview

1. [Games](overview/games.md) — the two titles, versions, what differs between them.
2. [Methodology](overview/methodology.md) — how we reverse: tools, workflow, evidence standards.

## Part II — Data Formats

1. [GFF container](formats/gff.md) — the general resource file used by nearly everything (`RESOURCE.GFF`, `OBJEX.GFF`, `RGN*.GFF`, …).
2. [Region files](formats/rgn.md) — `RGN*.GFF` map/region layout.
3. [Objects & items](formats/objects.md) — `OBJEX.GFF`, `ITEMS.BIN`, `SEGOBJEX.GFF`.
4. [Save games](formats/saves.md) — `CHARSAVE.GFF`, `BACKSAVE.GFF`, `DARKSAVE.GFF`.
5. [Graphics](formats/graphics.md) — FLI animations (`*.FLI`), embedded sprite data.
6. [Audio](formats/audio.md) — `GM1/GM2.BNK`, `CINE.GFF`, MIDI/DIGPAK notes.

## Part III — Executable

1. [DSUN.EXE](exe/dsun.md) — DOS MZ layout, segments, memory model.
2. [Engine subsystems](exe/subsystems.md) — the major modules as they emerge.
3. [SL vs WoTR deltas](exe/deltas.md) — how the second game's binary diverges.

## Appendix

- [Game data inventory](appendix/inventory.md) — full listing of both installs with observations.
