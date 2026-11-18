---
title: SDL3 platform (video, renderer, Wayland)
---

# SDL3 platform (video, renderer, Wayland)

The engine links the devshell's SDL3 (`pkgs.sdl3`). The platform layer
(`platform/sdl3/sdl3_platform.c`) and `tools/dsexplore.c` **do not force a
video driver**: SDL picks the session's default (Wayland first in a Plasma
Wayland session, X11 under XWayland). `SDL_VIDEODRIVER=wayland|x11` pins one.

If window or renderer creation fails and the user did not pin a driver, the
engine retries once with X11 (XWayland). The chosen stack is printed at
startup:

```
sdl3: SDL 3.4.18, video wayland, renderer opengl
```

## The SDL-version trap (2026-11-18)

The build originally linked **SDL 3.4.10** from a stale CMake cache while the
devshell already provided 3.4.18. In this Wayland/Mesa stack 3.4.10 cannot
create *any* renderer: EGL reports `Could not get EGL display`, Vulkan
`VK_ERROR_INITIALIZATION_FAILED`, the GPU driver `vulkan unsupported`, and its
software renderer has no Wayland window support - `SDL_CreateRenderer` ends
with `Couldn't find matching render driver`. That is why the old code defaulted
to X11.

With 3.4.18 every driver works (tested on an RDNA4 box, Mesa 26.2.6, Wayland
1.26): `opengl`, `opengles2`, `vulkan`, `gpu`, `software`; the auto-pick is
`opengl`.

CMake caches `SDL3_DIR`. After a devshell/nixpkgs update, reconfigure so the
build picks the current SDL:

```sh
rm build/CMakeCache.txt
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
ldd build/dsun | grep SDL3     # expect the current sdl3-3.4.x-lib
```

## Headless video checks

`sdl3_video_init` honours `ENGINE_SDL_HIDDEN=1`: the window is created
unmapped and the game renders offscreen. Together with the startup line this
verifies a backend without putting a window on the desktop:

```sh
ENGINE_SDL_HIDDEN=1 timeout 3 build/dsun -d ~/Games/DOS/DarkSun/SL/data \
    --scene arena            # expect: video wayland, renderer opengl
ENGINE_SDL_HIDDEN=1 SDL_VIDEODRIVER=wayland build/dsexplore DIR \
    --shot /tmp/shot.bmp --select tile:0
```

`ENGINE_SDL_SCREENSHOT=out.bmp` still saves a rendered frame (see
[the debug console](debug-console.md)). `SDL_VIDEODRIVER=dummy` remains the
CI-safe choice for `dsexplore --shot`.

Primary-button presses use `SDL_ConvertEventToRenderCoordinates` and the same
integer-scale/letterbox rectangle as `sdl3_present`, yielding logical 320x200
coordinates for dialogue hit-testing. Null replays express the same event as
`CLICK@x,y N` (hold for N polls); `tests/scenes/branch_pointer.txt` pins an
actual GPL menu branch through this path.
