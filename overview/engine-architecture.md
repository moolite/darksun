---
title: Engine architecture and next features
---

# Engine architecture and next features

## Direction (agreed)

- **Keep the bytecode VM** for script bodies (dialogue, quests, triggers). It
  decodes GPL chunks and calls the engine; it must never be the per-frame hot
  path.
- **Engine services are native.** The request arms, queries and movement
  orders already live in `gplhost.c` / `gplworld.c`; extend them instead of
  routing through the VM.
- **Contexts + orders.** Exploration, dialogue, combat and menu each own an
  active handler/script; switching context swaps it. Scripts set object
  *orders* and flags that a fixed-step native tick consumes.
- **Scripts run on events**, with a step budget: trigger, interaction,
  dialogue advance, timer. No chunk re-execution per frame.
- Heavy computation (movement, LOS, combat rounds) becomes native over time;
  the VM remains the compatibility fallback.

## The call surface (“signals”)

Everything a script can ask the engine to do, and what the UI layer must
cover. VM callbacks: `text_fn`, `menu_fn`, `input_fn`, `effects`,
`host->request` / `host->service`, typed queries, `field_fn`.

| category | signal | placeholder target |
|---|---|---|
| text | `LOG 0x2C`, `print string 0x4F`, `print number 0x50`, `printnl 0x51` | console/dialogue panel (scrollback) |
| choice | `menu 0x48` | selectable list panel, title + up to 24 entries |
| input | `input string 0x42`, `input number 0x43`, `input money 0x44`, `getyn 0x38` | prompt line / yes-no panel |
| flow | `wait 0x62` | engine-tick yield, no UI (see [subsystems](../exe/subsystems.md)) |
| picture | `showpic 0x54`, `clearpic 0x2A` | picture card (ID + placeholder art) |
| media | `sound 0x5D`, `music 0x5F`, `tport 0x5E` | status/log stub, transition card for tport |
| effects | `damage 0x2D`, `p damage 0x0B`, `award 0x21`, `shop 0x24`, `fight 0x35`, `give 0x39`, `drop 0x2F`, `take 0x5C`, `skillroll 0x58`, `statroll 0x59` | message toast / panel placeholder |
| requests | `request 0x22` codes 1..20 (DS1), 1..53 (DS2) | native arms; screens for rest, encounter, combat, party, inventory |
| queries | `getstatus 0x0F`, `getlos 0x10`, `nextto 0x1A`, `getparty 0x34`, `readorders 0x3D`, `get range 0x80`, `search 0x33`, `setrecord 0x40`, field `0xB1..0xBF` | world only (no UI), debug entries in the signal log |
| movement | `hunt 0x08`, `fetch 0x32`, `flee 0x35*`, `follow 0x36`, `go 0x37`, `goxy 0x3C` | native orders; debug overlay |
| unknown | any unhandled opcode/code | “unhandled signal” card + log entry |

\* opcode numbers from the mnemonic table; verify against `gpl.c` when wiring.

## UI layer

`engine/ui` — a small, palette-aware UI on the engine framebuffer:

- **Frame + font**: 8-bit indexed framebuffer, built-in 3×5 placeholder font
  (4 px advance, 6 px line, so 80 columns fit the 320-px frame; replace with
  the RESOURCE font later), palette upload via `platform`.
- **Panel stack** (modal): console, menu, input, picture, status, signal log.
  Each panel has `enter / tick(input) / render(frame)`.
- **Signal log**: ring buffer of every call (kind, opcode/request code, args,
  pc, chunk). Toggle overlay in the app; always fed by the bridge.
- **Placeholders**: text lines, list rows, input prompt, picture rectangle
  with the picture ID, media status, transition card. No real media yet.
- **Recorded dialogue widgets**: `WIND 3007` is the top speech band; `WIND
  3008` is the bottom response window (318x58 at (1,140)). Menus and Yes/No
  prompts share its five option slots and pager art. Mouse coordinates are
  converted back to the 320x200 framebuffer before row hit-testing.

`gpl_ui` bridge (`engine/src/ui/gpl_ui.c`) implements/installs:

- `text_fn` → console lines (done: LOG 0x2C, print string 0x4F, print
  number 0x50, printnl 0x51, with wrapping, line splitting and a signal-log
  entry per call); `menu_fn` → list selection; `input_fn` → prompt;
  `effects` → toast/panel + log; `field_fn` → world query + log.
- `host->request` / `host->service` → native `gpl_request_ds1/ds2` and world
  operations, with a placeholder screen for the UI-producing codes.
- Unknown calls → placeholder card, never silent.

## UI direction (decided 2026-11-23)

The game view stays as it is: software-rasterized 320x200 indexed pixels,
pixel-accurate tile/enemy targeting, and the contextual pointer are out of
scope for the UI pivot. The shell around it can be more advanced than the
original engine.

- **Layout: Clay** (<https://github.com/nicbarker/clay>, 0.14, single-header
  zlib/libpng). Vendored in `third_party/clay`; the implementation TU is
  `engine/src/ui/uicmd_clay.c`.
  It lays out a retained box tree with measure callbacks and emits an array
  of render commands (rect, text, image, custom), which maps cleanly onto
  this engine's 8-bit palette art and bitmap font. The first real consumer
  is the items/inventory work; the HUD (action bar, party strip, combat
  card) can move over incrementally or stay hand-positioned where its fixed
  pixel grid is simpler. The layout has its own grid, finer than the game
  pixel: the Clay canvas is 2x the 320x200 frame (`ui_zoom`), so UI elements
  can sit at half-pixel steps while art and text metrics stay game-pixel
  based. Text metrics come from the bitmap font; on SDL_GPU the strings
  themselves are drawn from an embedded vector face at native window
  resolution (M3 hybrid), while the Amiga/null/renderer paths keep the
  bitmap glyphs and a 1x replay.
- **Presentation: SDL_GPU**, not `SDL_Renderer`. `SDL_Renderer` cannot take
  custom shaders; `SDL_GPU` can, and one HLSL source cross-compiled at build
  time with **SDL_shadercross** emits SPIR-V/DXBC/MSL, so the shader is
  written once. The first shader is the palette LUT (indexed frame texture +
  256x1 palette texture, nearest sampling, integer scale), which also makes
  palette animation and palette-swapped widget states cheap and adds
  layer/alpha compositing for tooltips and fades. Keep the current
  `SDL_Renderer` + CPU palette expansion path as the fallback for CI and
  drivers without a usable GPU backend. Present and display-list paths are
  implemented (M0/M1/M2, 2026-11-26): `sdl3` auto-selects GPU with
  fallback, shaders are built offline with a prebuilt blob fallback, the
  debug console is a Clay display list (Nuklear removed), and the GPU draws
  that list through an R8 atlas + palette LUT. The in-world HUD and the GPL
  VM overlays (dialogue band, menus, prompts, portrait card, combat card)
  are Clay too; the engine's panel renderers remain as the reference for
  tests/tools. `gpu_parity` and `gpu_ui_parity` compare GPU and renderer
  frames pixel-for-pixel. See [SDL_GPU presentation plan](sdl-gpu.md).
- **Determinism**: the software rasterizer stays the reference. Clay's
  command list has a software replay (`ui_cmd_render`) so the null backend
  and the PPM/golden tests keep working; the present path and the display
  list are additionally byte-compared against the renderer/software replay
  at fixed ticks (`gpu_parity`, `gpu_ui_parity`, `test_gpu_ui`), while
  gameplay frames remain the software oracle. See
  [Widget layer](ui-widgets.md).
- **Order of work**: 9-slice chrome (M2.5), the inventory screen and hybrid
  vector text (M3) are implemented; palette-swapped widget states and HUD
  migration are next; the **CRT shader last**, after everything else, as a
  presentation-only effect.

## Coverage rule

Every VM callback is installed; anything not implemented lands in the
placeholder + signal log. A **mock UI** in tests records calls, and a corpus
run over the GPL chunks asserts that no call is dropped silently. This is the
“cover all the calls” acceptance test.

## Phases

1. **UI core**: framebuffer panels + placeholder font + signal log; wire
   `LOG`/`print*` to the console.
2. **Choice/input**: `menu`, `input *`, `getyn`, `wait`.
3. **Media placeholders**: `showpic`/`clearpic`, `sound`/`music`/`tport`.
4. **Request screens**: rest, encounter, combat, shop, effect, transition,
   party/inventory — wired to the existing native arms.
5. **App + coverage**: region → `gpl_world`, context stack in `apps/dsun`,
   mock-UI coverage test over the corpus.

Each phase keeps the VM event-driven and the native services underneath.
