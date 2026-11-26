---
title: Debug console
---

# Debug console

The F1 debug console is a Clay panel drawn into the game's 320x200
framebuffer. It is passive: it observes the engine, it does not change it.

## Open it

- `F1` or the backquote key toggles the console.
- `--debug` opens it at startup:

  ```
  build/dsun -p sdl3 --scene arena --debug
  ```

- The console is frame content, so every backend shows it. The headless
  backend can dump it as a still:

  ```
  build/dsun -p null --scene arena --debug --ppm /tmp/console.ppm
  ```

- `--debug --transcript FILE` still writes the snapshot as `DEBUG` lines
  without a video backend. `tests/run_debug_snapshot.sh` (`ctest` name
  `debug_snapshot`) checks those lines.

## Presentation

The window is independent of the game's 320x200 framebuffer:

- **Window:** 1280x800 by default (4x the game), clamped to 90% of the
  desktop and resizable.
- **Game:** the paletted 320x200 frame is uploaded to a texture and drawn
  into an integer-scaled, centred rectangle (letterboxed). Nearest scaling by
  default; `ENGINE_GAME_SCALE=linear` selects linear filtering.
- **Console:** `engine_debug` → Clay panel → `ui_cmd_list`. On the GPU path
  the app passes the layer to `sdl3_ui` (R8 atlas, palette LUT, clip
  batches) inside the game's render pass; the null and renderer paths
  replay the same list into the 320x200 frame with `ui_cmd_render`. Both
  were byte-identical at frame 40 in `gpu_ui_parity`. The layer uses the
  game's integer scale; native-resolution shell text is an M3 decision.
- **Screenshot:** `ENGINE_SDL_SCREENSHOT=out.bmp` saves one rendered frame
  after the game and the console, for checking layout without an external
  capture tool. `ENGINE_SDL_SCREENSHOT_FRAME=N` selects the frame (default
  3) and `--frames N` exits after N presents.

The game's own paletted UI (console, dialogue panels) and the debug panel are
part of the game surface and share the same integer scale.

## What it shows

The snapshot is filled every frame in `apps/dsun/main.c` (`debug_fill`) and
built as a Clay panel in `apps/dsun/debug_console.c`.

| line | meaning |
|---|---|
| `scene:` | scene name, region number, entry tile |
| `view:` | camera tile and frame counter |
| `context:` | top context kind (exploration/dialogue/combat/menu), depth, ticks |
| `script:` | active GPL chunk, entry, VM PC, steps, `SUSPENDED` while waiting on the UI |
| `vm:` | accumulator and game clock |
| `ui:` | top panel kind and title — what the engine is currently showing |
| `panels:` | pending menu/input/getyn/wait/request/picture flags |
| `world:` | object count, party size, money, combat flag |
| `party HP:` | party members and current HP |
| `combat:` | round, active combatant, HP, or VICTORY/DEFEAT |
| `signals:` | last six signal-log entries (text/menu/request/effect/media/picture) |

Example, with the arena master's menu open:

```
scene: arena region=0x2A entry=(31,20)
view: camera=(21,14) frame=24
context: dialogue depth=2 ticks=7
script: chunk=4 entry=1 pc=0x3bc steps=33 SUSPENDED
vm: accum=0 clock=0
ui: top=MENU "MENU"
panels: menu=1 input=0 yn=0 wait=0 req=0 pic=1
world: objects=104 party=4 money=0 combat=0
party HP: Gerakis54 K'ratchek18 Cermak45 Cilla7
combat: none
signals: 5 (last)
PICTURE k8 c119 119 0 0 1 showpic
REQUEST k1 c16 0 0 0 0 native arm
TEXT    ... What do you have to say for yourself, gladiator?
MENU    ...
```

## Implementation

- `engine/include/engine/debug.h` — portable snapshot (`engine_debug`).
- `apps/dsun/debug_console.c` — the Clay panel: title, up to
  `ENGINE_DEBUG_MAX_LINES` body lines, clipped at the panel edge.
- `apps/dsun/ui_shell.c` — one Clay arena/context, the frame's display list,
  and the software replay; the debug console is its first consumer.
- `apps/dsun/main.c` — `debug_fill()` plus the F1/backquote and `--debug`
  wiring; the panel is drawn after the game and before present.
- `tests/run_debug_snapshot.sh` — headless assertion of the snapshot lines.

There is no platform-specific debug drawing: the panel is a display list.
The GPU backend draws it as its own layer; every other backend replays it
into the frame, so the null, renderer, SDL3-GPU and future Amiga backends
show the same pixels.
