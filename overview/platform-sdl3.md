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

## Next: SDL_GPU

The presentation path moves to **SDL_GPU**: a palette-LUT shader over the
8-bit frame texture (R8 index texture + 256x1 palette), integer nearest
scaling and, later, layer compositing. `SDL_Renderer` has no custom-shader
hook, which is why the current CPU palette-expansion path cannot be extended
in place. It stays as the automatic fallback for CI and drivers without a
usable GPU backend, and the software rasterizer remains the deterministic
PPM/golden reference.

The full plan — backend selection, build-time `shadercross` with a prebuilt
fallback, the Clay debug-console migration, milestones and tests — is in
[SDL_GPU presentation plan](sdl-gpu.md) (agreed 2026-11-26). Summary of that
decision:

- `-p sdl3` tries SDL_GPU then falls back to `SDL_Renderer`; `-p sdl3gpu`
  forces GPU; `ENGINE_SDL_GPU=0|1` overrides.
- One HLSL source is compiled to SPIR-V + DXIL + MSL at build time and
  embedded; committed blobs are the fallback when `shadercross` is absent.
- The Nuklear overlay was replaced by a Clay display-list debug console
  (frame content, software replay until the M2 GPU layer).
- First milestone is presentation only; the GPU display list follows in M2.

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
