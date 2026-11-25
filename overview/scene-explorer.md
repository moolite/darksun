---
title: Scene explorer (F1 debugger plan)
---

# Scene explorer

A tabbed debugger on the F1 panel: tab 1 keeps today's snapshot; the other
tabs are a scene resource browser — a tree/list on the left, a preview on
the right, with tabs splitting images from scripts/data. This page is the
plan (2026-11-17); status updates land here as milestones close.

> **Frontend change (2026-11-26).** The Nuklear overlay was removed. The F1
> console is now a Clay display-list panel drawn into the 320x200 frame; the
> same list moves to the SDL_GPU layer in M2, and native-resolution shell
> rendering is deferred to M3. Read the "Nuklear overlay" frontend below as
> "the Clay/GPU display-list frontend". See
> [SDL_GPU presentation plan](sdl-gpu.md).

## Decisions

1. **The model is separate from the frontends.** The tree, the filters and
   the preview generation live in one place (`apps/dsun/explorer.[ch]`) and
   are backend-agnostic. Two frontends consume it:
   - **Clay display list** (all backends): the real interactive debugger —
     tab/tree/split widgets laid out with Clay, with keyboard input feeding
     the display-list frontend (today the console is passive).
   - **In-frame renderer** (all backends): the same model drawn as a game
     panel (list + preview) for headless tests — replay-driven via the
     `DEBUG` button the null backend already injects, asserted through
     `--transcript` and PPM frames.
2. **Decode on selection.** ~4,000 resources live behind one scene (230
   tiles, ~2.8k sprites, 105 BMP, 292 ICON, ~140 GPL chunks, 1k RDFF
   templates, …). The tree enumerates ids cheaply from the GFF indexes;
   the preview decodes only the selected entry into a dedicated small
   arena, `engine_arena_reset` on every selection change (the scratch
   arena is off-limits: the frame buffer lives there).
3. **The explorer pauses the world.** While open, the app skips
   `dsun_context_tick` (movement orders, timers) so the scene does not run
   away under the debugger. Scripts keep their suspended state.
4. **Previews are palette-index blits.** The frame is indexed; image
   previews blit indices and inherit the uploaded palette. The GPU
   display-list frontend uploads the same indices to its atlas (M2) instead
   of expanding them on the CPU.

## Tabs

| tab | content |
|---|---|
| Snapshot | today's `debug_fill` lines (scene/context/script/vm/world/combat) |
| Scene tree | everything below, grouped; left list, right preview |
| Images | the same browser pre-filtered to image kinds |
| Scripts & data | pre-filtered to scripts and data records |

Keys (button set unchanged): `F1`/`` ` `` toggle (push/pop a debug
context on the context stack so the game never sees the keys), Up/Down
select, Left/Right collapse/expand groups, Enter expand/open,
`P` (ENGINE_BTN_PAL) cycles tabs while the explorer is open, Esc closes.

## The tree (sources → groups)

- **Region** (`RGN2A` via `dsun_region_view`): Tiles (`view->tiles[i]`,
  16x16, region palette), Walls, Sprites (`view->sprites` + ETAB
  placements; `region_view_sprite` resolves an OJFF id to frames),
  Palettes, Map (GMAP walkability grid rendered small, RMAP index view),
  Triggers (the MAS list: kind, object, chunk, entry, aux).
- **Scripts** (`GPLDATA.GFF`): every `GPL ` chunk with its entry points;
  preview = the `gpl_disasm_insn` listing (moved into the engine as
  `gpl_chunk_disasm` so `tools/gpldis` and the explorer share it) with
  trigger-armed and `fight`-opcode lines flagged.
- **Palettes / Portraits** (`GPLDATA`): `PAL/<region>` as a swatch strip,
  `PORT` portraits as images.
- **Interface art** (`RESOURCE.GFF`): BMP, ICON, WIND, BUTN, EBOX, APFM,
  FONT (via `res_heap_parse` + `uiart`); previews through PAL 41 for the
  arena (the verified dialogue palette) unless the region supplies its own.
- **Objects** (`SEGOBJEX.GFF`): RDFF templates (name, sprite id, stats via
  the `dsfield` resolve path), the GFF struct table dump.
- **Runtime** (live): world objects (id, position, sprite, order/target),
  VM state (GNUM/GNAM/GSTR/GFLG tables, the trigger table with armed/fired
  flags, the context stack), combat state.

Entry kinds map to preview kinds: `image` (bitmap + palette), `text`
(disassembly, hex dump, property list), `grid` (GMAP), `swatches`
(palette).

## Milestones

A standalone explorer shipped first (2026-11-17, `tools/dsexplore.c`): the
scene's *resources* only — no live state, no engine changes. Headless
subcommands (`--list`, `--info KIND:ID`, `--export KIND:ID [--palette N]
--out FILE.ppm`, and for scripts `--info/--export gpl:N
[--script-format basic|sexp|disasm]`) are CI-tested (`explore_tool`); the
interactive browser (WITH_SDL3) browses the same catalog.

The browser is three Miller columns in the art's own 640x400 space:
**regions | groups+entries | preview** (140/180/320). Column 1 lists every
`RGN??.GFF` in DATADIR — launching without `--region` starts unloaded on
the selector, `--region HEX` preloads (the headless paths still default to
2A). Choosing a region swaps in a staging catalog (`catalog_reload`:
`catalog_load` memsets its target and must never see the live struct), so
a failed load leaves the old one intact. Column 2 is a tree: one row per
group with a right-aligned count, entries indented when expanded
(`+`/`-`, Left/Right collapse/expand); the preview target follows the
cursor onto entry rows. Column 3 shows the image preview or — for `GPL `
selections — the script listing (`v` cycles basic → sexp → disasm; sexp is
byte-equal to `gplast dump`, disasm to `gpldis`). Keys: `h/l` column
focus, `j/k` (and arrows, PgUp/PgDn) move, `g/G` ends, Ctrl-d/u half
pages, `y`/`Enter` select + advance (toggles a group row), `Esc` backs one
column, `q`/Shift+Q quit, `+/-` zoom (auto-fit per selection), `,/.` cycle
the palette, `S` saves the image as PPM or the listing verbatim. Clicks
set focus; the wheel scrolls the focused column. `--shot FILE
[--select KIND:ID] [--palette N]` renders one settled frame headlessly
(`SDL_VIDEODRIVER=dummy` is the CI-safe choice; the current SDL also
renders on Wayland and on Xvfb/X11) — without `--region` it is the
selector view. Key injection for behaviour checks: Xvfb + XTEST (see
[SDL3 platform](platform-sdl3.md)).

The browser's UI is hand-rolled SDL3. Its canvas follows the
window: the logical size is the window's pixel size divided by
`PIXEL_SCALE` (2), applied with
`SDL_SetRenderLogicalPresentation(..., SDL_LOGICAL_PRESENTATION_INTEGER_SCALE)`
so the scaling stays exactly 2x — crisp, no letterbox — and a bigger
window shows more rows and a wider preview instead of bigger pixels
(minimum canvas 640x400, the art's own pixel sizes; the default window is
3/4 of the desktop when that is at least 2560x1600, else 1280x800).
`SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED` re-derives the canvas, and mouse
events go through `SDL_ConvertEventToRenderCoordinates`, so the drawn
rows and the click targets are the same rectangles. The glyph atlas bakes
codes 32..95 into a 64x4 cell grid: allocate all cells, size the surface
`cell_w x (cell_h * rows)` and scale it `NEAREST`. Missing the full grid
makes the glyph rows past the allocation read heap (the "garbled font"
bug). `atlas_text` uppercases automatically, so listings draw as caps
while exports keep the exact bytes. One `browser_draw` serves both
`--shot` and the interactive loop; the selection and its preview are
settled before the first frame (shots run at the 1280x800 default window,
hence the 1280x800 canvas).

Catalog for RGN2A: 230 tiles, 9 walls, 2417 object BMPs, 2773 sprites,
105 RESOURCE BMPs, 292 ICONs, 112 portraits, 217 GPL scripts, 48 palettes
(the region arm, GPLDATA `PAL `, RESOURCE `CPAL`).

The in-frame and Clay milestones below fold into the F1 plan and stay
deferred until the live-state tabs are wanted again.

- **M1 — model + tests (headless).** `explorer.[ch]`: build the tree from
  the loaded scene, filters, selection, text previews. Unit test asserts
  the real counts (230 tiles, 105 BMP, the GPL chunk list) and that GPL 2's
  preview equals `gpldis` output; RDFF 37 previews "Templar".
- **M2 — in-frame frontend.** The debug context + panel: tabs, list,
  preview; replay-driven walkthrough test (`DEBUG`, arrows, `P`) asserting
  transcript lines and a PPM frame probe.
- **M3 — Clay/GPU frontend.** Feed key events while open; render tabs, the
  split tree/preview; pause-on-open; screenshot path
  (`ENGINE_SDL_SCREENSHOT`) for layout, then the M2 GPU layer.
- **M4 — image previews.** Tiles, sprites (animated frames), RESOURCE art,
  portraits; zoom 1x–4x; the atlas/RGBA upload path for the GPU layer.
- **M5 — runtime views.** Live VM globals/triggers/contexts, object
  inspector (click a world object → its template + sprite), search
  (id/name jump).

## Risks / notes

- The only genuinely new input code is feeding keyboard events to the
  Clay/display-list frontend while the console is open; keep it a small
  pump from SDL_KeyboardEvent.
- Palette correctness for previews: region art uses the region palette,
  RESOURCE art the dialogue palette; both are already loaded — the
  explorer just picks per group.
- The in-frame frontend shares fonts with the game (Bitty 8px): list rows
  are 10px; a 56-row list pane fits beside a preview in 320x200.
- `ENGINE_DEBUG_MAX_LINES` and the transcript format stay as they are;
  tab 1 keeps filling the same snapshot the tests read.
