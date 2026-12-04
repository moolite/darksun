---
title: DarkSun Engine Wiki
---

# DarkSun Engine Wiki

Reimplementation notes for the SSI DarkSun series (*Shattered Lands*, *Wake of
the Ravager*). This wiki documents the **original DOS implementation** — file
formats, executable internals, engine behaviour — as reverse-engineered from the
GOG releases. It is the reference the modern C/SDL3 engine is built against.

Sources: `~/Games/DOS/DarkSun/SL` (Shattered Lands) and `~/Games/DOS/DarkSun/DSWotR`
(Wake of the Ravager).

## Part I — Overview

1. [Games](overview/games.md) — the two titles, versions, what differs between them.
2. [Methodology](overview/methodology.md) — how we reverse: tools, workflow, evidence standards.
3. [Open items and runtime status](overview/open-items.md) — what is runtime-verified, what is still static inference, and the next probes.
4. [Engine architecture and next features](overview/engine-architecture.md) — call-surface coverage, UI placeholders, and the roadmap.
5. [MVP — the arena scene](overview/mvp.md) — the first playable slice: scene, scope, acceptance tests and work items.
6. [Debug console](overview/debug-console.md) — live scene/script/UI/world snapshot as a Clay panel in the frame.
7. [Scene explorer](overview/scene-explorer.md) — the F1 debugger plan: tabbed resource browser (tree/list + image and script previews).
8. [SDL3 platform](overview/platform-sdl3.md) — video driver/renderer choice, Wayland vs X11, the SDL 3.4.10 trap, headless checks.
9. [Widget layer](overview/ui-widgets.md) — Clay layout, the palette display list and the software replay.
10. [SDL_GPU presentation plan](overview/sdl-gpu.md) — palette-LUT present path, backend auto/fallback, shader build, milestones and tests.

## Part II — Data Formats

1. [GFF container](formats/gff.md) — the general resource file used by nearly everything (`RESOURCE.GFF`, `OBJEX.GFF`, `RGN*.GFF`, …).
2. [Region files](formats/rgn.md) — `RGN*.GFF` map/region layout.
3. [Palettes](formats/palettes.md) — raw 6-bit DAC palettes; where they live.
4. [Objects & items](formats/objects.md) — `OBJEX.GFF`, `ITEMS.BIN`, `SEGOBJEX.GFF`.
5. [Save games](formats/saves.md) — DARKRUN (active party) + CHARSAVE (pool), RDFF schemas verified.
6. [Graphics](formats/graphics.md) — FLI animations (`*.FLI`), tileset heap.
7. [Audio](formats/audio.md) — `GM1/GM2.BNK`, `CINE.GFF`, MIDI/DIGPAK notes.
5. [Entity placements](formats/events.md) — the ETAB entity table (x/y/z, flags, signed OJFF id).

## Part III — Executable

1. [DSUN.EXE](exe/dsun.md) — DOS MZ layout, segments, memory model.
2. [Engine subsystems](exe/subsystems.md) — the major modules as they emerge.
3. [GPL host API](exe/gpl-host-api.md) — request-code dispatch tables and the VM↔engine service boundary.
4. [GPL field resolver](exe/gpl-field-resolver.md) — the complex-operand field numbering: engine-side per-type tables, decoded.
5. [SL vs WoTR deltas](exe/deltas.md) — how the second game's binary diverges.
6. [Static engine map](exe/static-engine-map.md) — chunk census, executable anchors, and the missing-information register.
7. [Map cross-links](exe/crosslink.md) — generated: request handlers, resource anchors and dispatch edges joined to the byte-exact DSUN unit map.

Appendix: [Address index](appendix/address-index.md) — every executable address this wiki cites, resolved to its unit (generated).

## Appendix

- [Game data inventory](appendix/inventory.md) — full listing of both installs with observations.
