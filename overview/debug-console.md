---
title: Debug console
---

# Debug console

The SDL3 build has a live debug console drawn with Nuklear over the game
frame. It is passive: it observes the engine, it does not change it.

> **Planned change (2026-11-26).** Nuklear is being replaced by a Clay
> display-list panel (`engine_debug` → `ui_cmd_list`), drawn by the software
> replay first and by the SDL_GPU layer later. The snapshot content, keys and
> `--debug --transcript` output stay as documented below. See
> [SDL_GPU presentation plan](sdl-gpu.md).

## Open it

- `F1` or the backquote key toggles the overlay.
- `--debug` opens it at startup:

  ```
  build/dsun -p sdl3 --scene arena --debug
  ```

- Headless builds have no overlay, but `--debug --transcript FILE` writes
  the same snapshot as `DEBUG` lines. `tests/run_debug_snapshot.sh`
  (`ctest` name `debug_snapshot`) checks those lines.

## High-resolution split

The window is independent of the game's 320x200 framebuffer:

- **Window:** 1280x800 by default (4x the game), clamped to 90% of the
  desktop and resizable.
- **Game:** the paletted 320x200 frame is uploaded to a texture and drawn
  into an integer-scaled, centred rectangle (letterboxed). Nearest scaling by
  default; `ENGINE_GAME_SCALE=linear` selects linear filtering.
- **Debug UI:** Nuklear draws in native window pixels. The font is baked at
  `window_height / 45` (12–24 px) and the panel uses 72% of the window width
  (full width on small windows). It is not stretched by the game scale, so
  text stays crisp at 4x/5x.
- **Screenshot:** `ENGINE_SDL_SCREENSHOT=out.bmp` saves one rendered frame
  after the game and the debug overlay, for checking layout without an
  external capture tool.

The game's own paletted UI (console, dialogue panels) is part of the game
surface and is upscaled with it; only the debug/extra UI is native. Rendering
the in-game UI separately at native resolution would be a further step.

## What it shows

The snapshot is filled every frame in `apps/dsun/main.c` (`debug_fill`) and
drawn by `platform/sdl3/nuklear_debug.c`.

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
- `engine_platform.debug` — the app fills it; platforms may draw it.
- `platform/sdl3/nuklear_debug.c` — Nuklear (single header, MIT,
  `third_party/nuklear/`) rendered through `SDL_RenderGeometry`.
- `apps/dsun/main.c` — `debug_fill()` plus the F1/backquote and `--debug`
  wiring.
- `tests/run_debug_snapshot.sh` — headless assertion of the snapshot lines.

The overlay is SDL3-only by design; the null backend ignores it, and the
snapshot remains available in the transcript for tests.
