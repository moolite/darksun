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
2026-11-26 (`sdl3_ui.c`, atlas shown below), 9-slice chrome with M2.5, the
first real screen — the **inventory** — with the recorded band skin, and
hybrid vector text with M3. Next: palette-swapped widget states and HUD
migration, then the CRT pass.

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
- **Text** uses the game's bitmap font as the metric source: `fontId` 0 =
  body (the RESOURCE.GFF font when installed, else Bitty), `fontId` 1 =
  title (Anvil, the baked heading face). `ui_clay_measure` feeds Clay the
  per-glyph advances so wrapping and sizing match what is drawn;
  `letterSpacing` is honored. Clay strings are not NUL-terminated, so the
  display list copies them into its own pool. On the SDL_GPU desktop path
  the same strings are drawn from an embedded vector face at native window
  resolution when the integer scale is at least 2; see
  [Hybrid vector text](#hybrid-vector-text-m3) below.
- **Images** are `const res_bitmap *` passed through Clay's `.image.imageData`
  (palette index 0 transparent). No scaling/tinting yet, so an image element
  should be sized to the art (16x16 for ICONs).
- **Clipping**: Clay's `SCISSOR_START`/`SCISSOR_END` become a per-command clip
  rect. `ui_cmd_render` installs it via the new `ui_set_clip`, which the
  rect/text/image primitives honor exactly.

## Layout grid and zoom (implemented 2026-11-26)

The shell has its own layout grid, finer than the game's pixel grid. The
Clay canvas is the game frame multiplied by `ui.ui_zoom` (default **2**):
the app's UI uses half-game-pixel units, i.e. with the game at 4x one UI
unit is 2 native pixels (the user's "8 px game pixel / 4 px UI pixel" idea).

- `ui_clay_measure` returns the game-font metrics multiplied by the zoom;
  the display list stores UI units and each consumed list carries `zoom`
  (`ui_cmd_list.zoom`).
- Art and bitmap-font metrics stay in **game pixels**: the GPU layer carries
  `canvas_w/canvas_h/zoom` and multiplies images, bitmap glyph cells,
  advances and 9-slice destination edges by the zoom; the vector face is
  sized from `game_scale = native-per-UI-unit * zoom`, so its physical size
  is unchanged.
- The software replay (`ui_cmd_render`) divides UI units back to game pixels
  (rounding), so the renderer/null path keeps a 1x UI. Sub-game-pixel
  layouts therefore cannot be pixel-identical between the two paths; the
  parity tests force `DSUN_UI_ZOOM=1`.
- Screens keep their design values in game pixels and scale them through a
  local zoom helper (`hud_z`, `vm_z`, `party_z`, the inventory `z`). New UI
  work can place at 1/zoom game-pixel steps (half pixels at 2).
- `CLAY_BORDER_ALL(w)` also sets `betweenChildren`, which draws separator
  lines between every child (it showed as stripes in the debug console).
  Use explicit `(Clay_BorderWidth){l, r, t, b, 0}` widths.
- `test_ui_zoom` pins the 2x HUD boxes, the measure and the scaled replay;
  `DSUN_UI_ZOOM` (1..4) overrides the app's grid.
- The effective zoom is **clamped to the window's integer game scale** every
  frame: the UI canvas is game pixels * zoom and the backend draws it at
  game_scale / zoom, so an odd game scale (5x, 3x) would make the layer
  prepare fail and hide the whole UI. `dsun_shell_fit_zoom(want, scale)`
  returns the largest divisor <= want; `dsun_shell_set_zoom` updates the
  Canvas dimensions and `ui.ui_zoom` before the pass. `video_game_scale`
  is a platform callback (SDL3 GPU and renderer), and the app logs
  `dsun: ui zoom N (game scale M)` on a change. A resize to 1600x1000
  therefore falls back to zoom 1 instead of vanishing.
- Vector text quads are **device-space** (1:1) while art/bitmap text are
  canvas-space: `push_quad_at` marks them scale 1 and `push_quad` marks its
  six vertices with the canvas scale. Without that split the GPU divides the
  vector glyph cells by the window scale and leaves only their outline
  fragments.

## The command list

`ui_cmd` kinds: `UI_CMD_RECT`, `UI_CMD_BORDER` (four edge widths),
`UI_CMD_TEXT` (pooled string, body/title font, color index) and
`UI_CMD_IMAGE` (indexed `res_bitmap`). Capacity is fixed (`UI_CMD_MAX` 512,
`UI_CMD_TEXT_MAX` 16 KB) and overflow is reported, never silent: the list is
designed to be uploaded to a GPU buffer or replayed in software without
allocation in the frame loop.

Current omissions, deliberate: corner radii, image tint and overlay colors
are still ignored. 9-slice images are implemented (`UI_CMD_IMAGE9`); the
software replay and the GPU emit the same nine regions, and both quantize
the source texel to the **canvas grid**. The GPU derives it from the device
pixel divided by the layer scale, so a stretched slice picks the same texel
per canvas pixel as the 1x replay; parity runs at UI zoom 1 and is exact.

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

## 9-slice chrome (implemented)

The original window art is usable as a fluid Clay skin: the large dialogue
rectangle (`WIND 3007`), `BUTN` frames and the `EBOX` text box are
9-sliced — fixed corners, tiled or stretched edges and centre — so one
recorded bitmap becomes a resizable panel.

- `UI_CMD_IMAGE9`: `edge_l/t/r/b` are source insets, `tile` selects repeat
  vs stretch. `ui_nine_slice_regions()` clamps source/destination slices.
- Software: nine nearest-scaled sub-blits, partial tiles cropped.
- GPU: one quad per region/tile, with the flat integer src/dst attributes
  plus the canvas scale (5th vertex attribute).
- Clay: a custom element with a `ui_nine_slice` descriptor.

Verified against the recorded BMP 3007 and a synthetic bitmap (stretch,
tile with partial tiles, clipped): 64000/64000 pixels identical.

### Hand-sliced skin kit (implemented 2026-11-26)

The screens no longer stretch whole interface bitmaps. `apps/dsun/ui_skin.{c,h}`
slices the recorded art into native-size corner pieces and clean edge strips,
then composes the frame/panel from those pieces plus Clay cards:

- BMP **13001** (320x200 stone backdrop) behind both screens, opaque.
- BMP **10003** screen frame: 40x20 corner bosses from the four corners; the
  straight runs tile 40x20 strips (top/bottom from source x=60..99, sides
  from y=40..79), so the centre peaks are never smeared. Drawn at 316x196.
- BMP **10000** panel: 26x22 top and 26x30 bottom corners (the bottom ones
  carry the plaque ends), 30x22/30x30 tiled top/bottom strips and 26x30 side
  strips. The interior is a flat dark Clay card; the bottom band keeps the
  original plaque for the name. 156x145 (party) / 128x145 (inventory).
- BMP **12000** (48x47) still backs the 4x4 inventory slots at 24 px (whole
  plaque, transparent centre for the icon).

`ui_skin_frame` / `ui_skin_panel` draw each piece as a zero-inset
`ui_nine_slice`; the runs set `tile=1` and the corners stay native, so the
layout chooses the box and only the straight edges repeat. `ui_skin_panel`
also draws the flat interior fill under the relief. The corners keep their
native pixels instead of being resampled with the stretched edges.

## In-world HUD (implemented 2026-11-26)

`apps/dsun/hud.{c,h}` moves the persistent chrome — the party strip and the
action bar — into the same Clay pass. The geometry is deliberately unchanged
(36x38 portrait slots at (2,16); 18x18 buttons at y=182, step 19) so the
existing click routing and the game cursor still line up; the composition can
change later.

The snapshot is filled from the live models every frame:

- party slots: name, hp/max_hp, leader and dead flags from `gpl_world`'s
  party; the standing portrait (`RESOURCE` BMP 20000+figure) is cropped into
  the slot with a zero-inset 9-slice source sub-rect;
- action buttons: the current actor's pointer commands and known powers from
  the retained action list (`action_bar_sync`), each with its catalogue ICON
  and full name;
- states are palette swaps, not extra art: leader = 2 px accent left border,
  hover = accent border, armed = accent, label fallback when an icon is
  missing, and the overflow "More" button. The hover tooltip is the same
  measured box as before.
- the bar itself has no backing plate: the icon buttons float over the world
  (the old full-width black strip is gone).
- two screen buttons sit top-right while the strip is visible: **PARTY**
  opens the party roster, **ITEMS** the inventory. The game cursor is drawn
  over them like everywhere else (the pointer is no longer suppressed over
  the bar); the hover border and tooltip are additional feedback.

On SDL_GPU the HUD is a `engine_ui_layer` composited over the game frame; on
renderer/null it is replayed into the 320x200 frame with `ui_cmd_render`.
`test_hud` pins the Clay conversion (portrait crops, leader/hover borders,
15 icons, tooltip) and `gpu_hud_parity` compares a combat frame (strip + bar
visible) between the two paths, pixel-exact.

## Party screen (implemented 2026-11-26, reskinned 2026-11-26)

`apps/dsun/party.{c,h}` is a master-detail character page fed by the live
`gpl_world` party. The left column lists up to six members (16x16 face
crop, name, HP bar; the selection scrolls the window) and the right
character sheet shows the standing portrait (BMP 20000+figure), HP, AC,
LV, PSP and the six stats, with the name on the BMP 10000 plaque. Up/Down,
the mouse or a click move the selection; C/Esc close. It opens from the HUD
PARTY button or the C key, and the HUD ITEMS button / I key open the
inventory (the two screens are mutually exclusive). `party_ui_refresh` runs
every frame while open, so HP changes (combat, script damage) show live.

The skin is the hand-sliced kit: BMP 13001 backdrop, the BMP 10003 frame at
316x196 and the BMP 10000 sheet at 156x145 with a flat dark interior and the
original plaque carrying the name. `chrome` (the dialogue band) remains the
fallback when the art is absent.

`test_party_ui` pins the sliced frame/panel kit (8 pieces each, four tiled
runs), four roster rows, the individual HP/AC/LV/stat lines, the level-0
omission, selected palette state, cursor, keyboard and click selection; `gpu_party_parity` compares
the real arena roster between GPU and software replay (pixel-exact, bitmap
text forced).

## GPL VM overlays (implemented 2026-11-26)

`apps/dsun/vmui.{c,h}` renders the VM's screen state from the existing `ui`
panels. The composition is the **modern one**: dialogue, menus and prompts
are flat dark cards (palette 17) with a thin grey frame and an amber top
edge; the recorded art supplies the portrait plaque/face and the scroll/pager
icons, not the whole band skin. The band keeps the portrait column only
while a picture is up — otherwise the text uses the full width (the wrap in
`gpl_ui` follows the same rule). Menus get an amber heading and a separator,
and the selected row an amber left bar + amber text (the response menu used
to render no selection at all). YES-NO prompts accent the chosen option;
requests are the same card; wait/transition draw a real two-rect progress bar
instead of the `#`/`-` character rows.

Geometry for menu/prompt clicks is unchanged (response rows at `+13` step 8,
compact rows at `+10` step `lh`, pickers at `+304`), so the data/input wiring
(`ui_menu_click`, `ui_input_click`, paging and gating) is untouched.

Why it moved as one screen: the GPU UI layer composites after the whole game
frame, so a Clay band would cover engine-drawn menus. With every overlay in
the one list, `ui_render` is only used when the Clay shell is unavailable.
The game cursor is picked by the app and drawn *inside* the list (highest
zIndex), so it stays visible over the band; over the action bar it is still
suppressed in favour of the button highlight.

Images gained an **opaque** flag (`ui_cmd.opaque` / `ui_nine_slice.opaque`,
shader mode 1 `meta.x`): the EBOX text face and portrait art were blitted
over index 0 by the engine, while the window art and icons treat index 0 as
transparent. The vector face therefore now applies to dialogue and menus as
well.

`test_vmui` pins band/EBOX/plaque geometry, opaque flags, line and pager
positions, response-menu and prompt rows, the combat card and the wait bar;
the `gpu_parity` arena frame exercises the real band end to end
(1,024,000/1,024,000 pixels against the software replay with bitmap text
forced).

## Hybrid vector text (M3)

The shell keeps the 320x200 layout grid and the recorded bitmap art; only
text is re-rasterized natively so headings and body copy stay crisp on a
1280x800+ window.

- The SDL_GPU layer (`sdl3_ui.c`) loads the CC0 **Sekaiju** pixel fonts
  (SDL_ttf): Beta (8 px design) for body, Alpha (12 px) for headings. The
  nominal size `0.9 * game_font_height * scale` is snapped to an integer
  multiple of the face's design size (headings round up) and capped by the
  layout line, so the pixel grid stays crisp; both faces and their glyph
  caches are rebuilt when the window scale changes.
- Glyphs are baked on first use into a second 2048x2048 R8 atlas, shelf
  packed, and uploaded through their own transfer buffer in the same copy
  pass as the art atlas.
- `UI_CMD_TEXT` mode 3 in `ui.frag`: the texel is coverage and the alpha
  output blends it over the panel. Ring samples at `meta.z` cover the
  outline; `meta.y` is `text_outline` when the layer sets one, otherwise
  `text_shade`. The latter matters because the game font's contrast comes
  from its baked 0x14 shade tone, not from a generated outline.
- Glyph placement uses the **rasterized ink origin**: `TTF_RenderGlyph_Blended`
  returns a line-box sized surface whose ink sits at a different offset per
  glyph (and the surface height changes with the ascent). Positioning by
  `TTF_GetGlyphMetrics` maxy made lowercase letters, dots and commas drift
  vertically; the atlas now records the surface origin relative to the
  pen/baseline measured from the ink while copying the coverage, so every
  glyph lands at (minx, -maxy) exactly.
- The bitmap glyph path remains for the Amiga/null/renderer targets and for
  pixel parity; `DSUN_GPU_BITMAP_TEXT=1` forces it, and both GPU parity
  tests use that so the display list is compared apples-to-apples.

## Next

The 2x layout grid is in place; the party and inventory screens are now
skinned with the original art. Remaining shell work: the character-sheet
sub-pages (skills/spells), then the CRT shader last.

## Inventory screen (implemented 2026-11-26, reskinned 2026-11-26)

`apps/dsun/inventory.c` is the first real shell screen:

- Hand-sliced skin: BMP 13001 backdrop, the BMP 10003 frame kit, BMP 12000
  plaques as the 4x4 slots (24 px cells, 16 px icons over the transparent
  centre) and the BMP 10000 relief with a flat dark detail card; the item
  name sits on the original plaque.
- Item grid from `region_view_bmp` (OJFF.bmp_id / object BMP); the detail
  card shows weight, value, damage/AC, slot, quantity and enchant.
- Up/down/left/right selection, mouse slot selection + hover, page window
  (`ITEMS a-b OF n`), D drop (`ds1_items_unlink` for real chains; demo
  entries leave the display), Esc close.
- Opens with I in exploration/dialogue, pauses the world; the main party
  member is shown. The fixture party has no item chains, so the screen
  shows the live equipment pool as demo data; a saved party uses
  `ds1_party_inventory`.
- Same display list as the shell: software replay on null/renderer,
  `sdl3_ui` on the GPU path. `gpu_inventory_parity` compares both at frame
  40; `test_inventory` pins the sliced frame/panel kit, the 12000 slots, icons,
  detail, selection and drop.
