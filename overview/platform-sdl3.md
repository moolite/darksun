---
title: SDL3 platform (video, renderer, Wayland)
---

# SDL3 platform (video, renderer, Wayland)

The engine links the devshell's SDL3 (`pkgs.sdl3`). The platform layer
(`platform/sdl3/`) and `tools/dsexplore.c` **do not force a video driver**:
SDL picks the session's default (Wayland first in a Plasma Wayland session,
X11 under XWayland). `SDL_VIDEODRIVER=wayland|x11` pins one.

If window or backend creation fails and the user did not pin a driver, the
engine retries once with X11 (XWayland). The chosen stack is printed at
startup:

```
sdl3: SDL 3.4.18, video wayland, gpu vulkan (AMD Radeon ..., SPIR-V)
sdl3: SDL 3.4.18, video wayland, renderer opengl        # fallback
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

## SDL_GPU present path (implemented 2026-11-26)

The desktop present path is **SDL_GPU**: one R8_UNORM 320x200 frame texture
and one RGBA8 256x1 palette texture sampled by `palette.frag` (nearest,
integer scale), drawn into the game rectangle with a static fullscreen
triangle. Palette uploads happen only when the palette changes, so palette
animation costs 1 KB per change instead of a CPU expansion of every frame.
The `SDL_Renderer` path remains as the automatic fallback and as the
pixel-parity comparison; the software rasterizer is still the deterministic
reference for PPM/golden tests.

```
-p sdl3       auto: SDL_GPU first, SDL_Renderer on failure (default)
-p sdl3gpu    force SDL_GPU; video init fails when no device/format exists
ENGINE_SDL_GPU=0|1   pin the automatic choice (0 = renderer)
```

The backend selection lives in `sdl3_platform.c`; `sdl3_common.c` owns the
window, input, ticks and the shared letterbox math, `sdl3_renderer.c` the
CPU palette path and `sdl3_gpu.c` the GPU device/pipeline/uploads. The GPU
path cannot use `SDL_ConvertEventToRenderCoordinates` (renderer-only), so it
maps window points to output pixels by pixel density.

Screenshots use `ENGINE_SDL_SCREENSHOT=out.bmp`; the frame is selected by
`ENGINE_SDL_SCREENSHOT_FRAME=N` (default 3). `--frames N` (or
`ENGINE_FRAMES=N`) exits after N presented frames, which is how the GPU
tests are deterministic. The GPU screenshot renders into an offscreen color
target, downloads it and writes a 32-bit BMP, because the swapchain is
write-only.

Tests (all skip with exit 77 when the machine has no usable GPU/renderer):

- `gpu_shader` — windowless offscreen palette-shader check, byte-exact.
- `gpu_smoke` — forced GPU starts, renders and writes a screenshot.
- `gpu_parity` — GPU and renderer render the same 50 fixed-tick frames;
  the frame-40 screenshots (after palette cycling) must match every pixel.

The shader build uses `shadercross` when available and the committed blobs
otherwise; MSL uses the `main0` entry point, SPIR-V/DXIL use `main`, and
each sampled texture has its own `SamplerState` in `space2`. See the
[SDL_GPU presentation plan](sdl-gpu.md) for the milestones (M2: GPU display
list for the Clay shell; M3: hi-res shell decision).

## Headless video checks

`sdl3_video_init` honours `ENGINE_SDL_HIDDEN=1`: the window is created
unmapped and the game renders offscreen. Together with the startup line this
verifies a backend without putting a window on the desktop:

```sh
ENGINE_SDL_HIDDEN=1 timeout 3 build/dsun -d ~/Games/DOS/DarkSun/SL/data \
    --scene arena --frames 5  # expect: video wayland, gpu vulkan
ENGINE_SDL_GPU=0 ENGINE_SDL_HIDDEN=1 build/dsun -p sdl3 \
    -d ~/Games/DOS/DarkSun/SL/data --scene arena --frames 5
                              # expect: renderer opengl
ENGINE_SDL_HIDDEN=1 SDL_VIDEODRIVER=wayland build/dsexplore DIR \
    --shot /tmp/shot.bmp --select tile:0
```

`ENGINE_SDL_SCREENSHOT=out.bmp` still saves a rendered frame (see
[the debug console](debug-console.md)). `SDL_VIDEODRIVER=dummy` remains the
CI-safe choice for `dsexplore --shot`.

Primary-button presses go through the same integer-scale/letterbox
rectangle as the present path, yielding logical 320x200 coordinates for
dialogue hit-testing (the renderer path uses
`SDL_ConvertEventToRenderCoordinates`; the GPU path scales by pixel
density). Null replays express the same event as
`CLICK@x,y N` (hold for N polls); `tests/scenes/branch_pointer.txt` pins an
actual GPL menu branch through this path.
