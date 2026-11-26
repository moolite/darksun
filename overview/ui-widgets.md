---
title: Widget layer — Clay layout and the palette display list
---

# Widget layer — Clay layout and the palette display list

The game world is untouched: it still renders through the software rasterizer
into a 320x200 indexed frame, and the pointer/tile targeting stays pixel
exact. The **shell** around it (inventory, character sheets, spell books,
menus) uses a real layout engine and a display list that the SDL_GPU path can
consume later.

Status: foundation 2026-11-23 (Clay 0.14, display list, software replay,
`test_uicmd`); the SDL_GPU display-list renderer landed with M2 on
2026-11-26 (`sdl3_ui.c`, atlas shown below). The next step is 9-slice chrome
from the recorded `WIND`/`BUTN`/`EBOX` art, then the first real screen
(items/inventory).

## Pipeline

```
Clay layout (app/test)                 engine/uicmd_clay.h
  CLAY(...) {...}  ──EndLayout──>  Clay_RenderCommandArray
                                         │
                              ui_clay_commands()
                                         │  snap to pixels, palette colors,
                                         │  copy strings, flatten scissor
                                         ▼
                                  ui_cmd_list (engine/uicmd.h)
                                         │
                       ┌─────────────────┴─────────────────┐
               ui_cmd_render()                    sdl3_ui.c (SDL_GPU)
          (software, tests/null)          R8 atlas + palette LUT + clips
```

- **Clay** is vendored in `third_party/clay` (0.14, zlib/libpng). The single
  implementation TU is `engine/src/ui/uicmd_clay.c`. Clay's arena needs
  ~5.8 MB (`Clay_MinMemorySize()`).
- **Coordinates** are whole pixels. The bridge rounds both box edges, so
  adjacent Clay boxes tile without 1-px gaps; there is no fractional UI grid.
- **Colors** are palette indices. Layouts build colors with
  `ui_clay_color(pal, idx)`; the nearest-index conversion maps them back
  exactly (palette duplicates may resolve to the first equal entry, which is
  visually identical). Alpha <= 0 means "do not draw".
- **Text** is the game's bitmap font at 1:1: `fontId` 0 = body (Bitty),
  `fontId` 1 = title (Anvil, the baked heading face). `ui_clay_measure` feeds
  Clay the per-glyph advances so wrapping and sizing match what is drawn;
  `letterSpacing` is honored. Clay strings are not NUL-terminated, so the
  display list copies them into its own pool.
- **Images** are `const res_bitmap *` passed through Clay's `.image.imageData`
  (palette index 0 transparent). No scaling/tinting yet, so an image element
  should be sized to the art (16x16 for ICONs).
- **Clipping**: Clay's `SCISSOR_START`/`SCISSOR_END` become a per-command clip
  rect. `ui_cmd_render` installs it via the new `ui_set_clip`, which the
  rect/text/image primitives honor exactly.

## The command list

`ui_cmd` kinds: `UI_CMD_RECT`, `UI_CMD_BORDER` (four edge widths),
`UI_CMD_TEXT` (pooled string, body/title font, color index) and
`UI_CMD_IMAGE` (indexed `res_bitmap`). Capacity is fixed (`UI_CMD_MAX` 512,
`UI_CMD_TEXT_MAX` 16 KB) and overflow is reported, never silent: the list is
designed to be uploaded to a GPU buffer or replayed in software without
allocation in the frame loop.

Current omissions, deliberate: corner radii, image tint, 9-slice scaling
and overlay colors are still ignored. The GPU renderer draws a plain image
command today; 9-slice is the next step and needs only the command insets
plus nine quads (the atlas already holds the whole bitmap).

## Tests

`test_uicmd` builds a 4x3 inventory grid with a title bar and a detail
column, then asserts:

- the geometry is inside 320x200 and all clips are canvas-clamped;
- two 16x16 image commands (the two items) and the heading text exist;
- the software replay lands the panel, item and text pixels where the
  commands say;
- rect and image clipping cut exactly at the clip rect;
- list overflow is reported;
- every palette index round-trips through `ui_clay_color` /
  `ui_clay_palette_index`.

Set `UICMD_PPM=/tmp/uicmd.ppm` to dump the mock screen (the test uses a
synthetic palette, so it is a structural check, not a style check).

## 9-slice chrome (next)

The original window art is already usable as a fluid Clay skin: the large
dialogue rectangle (`WIND 3007`), `BUTN` frames and the `EBOX` text box can
be 9-sliced — fixed corners, tiled or stretched edges and centre — so one
recorded bitmap becomes a resizable panel. The command list needs slice
insets (reuse `edge_l/t/r/b` or add `UI_CMD_IMAGE9`); the software replay
does nine clipped sub-blits and the GPU renderer emits nine quads with edge
UVs (no shader change). Test at several destination sizes against the
software replay.

## Next

1. 9-slice chrome from the recorded art, then widget states via palette swap.
2. Inventory model and screen (items from the save/object records, slot grid,
   selection, use/drop actions, tooltips).
3. HUD migration where it helps; the action bar/strip can stay hand-positioned.
4. M3: hi-res shell canvas/text decision.
5. CRT shader last.
