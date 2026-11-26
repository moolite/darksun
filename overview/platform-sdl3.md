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
- `gpu_ui` — windowless display-list test (border, body/title text, image,
  clipped commands) against the software replay at 1:1, 64000 pixels.
- `gpu_smoke` — forced GPU starts, renders and writes a screenshot.
- `gpu_parity` — GPU and renderer render the same 50 fixed-tick frames;
  the frame-40 screenshots (after palette cycling) must match every pixel.
- `gpu_ui_parity` — the same comparison with the debug console open, so
  the GPU display-list layer is checked against the software replay.
- `gpu_inventory_parity` — the same with the original-art inventory open
  (`--inventory`): BMP 13001/10003/10000/12000 stretched through 9-slice
  descriptors, so the art texel mapping is compared too.
- `gpu_text` — hybrid vector text: renders the inventory with and without
  `DSUN_GPU_BITMAP_TEXT=1` and checks the vector render is active and keeps
  its contrast. Skips below window scale 2.
- `gpu_hud_parity` — the in-world HUD (party strip + action bar, `--fight`)
  drawn by the GPU layer vs the software replay; `hud` pins the Clay
  conversion headlessly.
- `vmui` — the GPL VM overlays (dialogue band with the opaque EBOX face,
  portrait plaque, response menu, prompt, combat card, wait bar) converted to
  the display list; the arena `gpu_parity` frame draws the real band.
- `party_ui` / `gpu_party_parity` — the party character page (HUD PARTY
  button / C key), headless (frame + BMP 10000 panel 9-slices) and
  GPU-vs-software at frame 40 with the stretched original art.
- `gpu_resize_parity` — the same party frame in a 1600x1000 window (an odd
  5x game scale). The shell must fall back to UI zoom 1 (asserted by the
  `dsun: ui zoom 1 (game scale 5)` log line) and the GPU/renderer pixels
  must still match. `ENGINE_SDL_SIZE=WxH` creates the test window at an
  exact drawable size (and skips the high-DPI flag).
- `ui_zoom` — the 2x shell layout (HUD boxes, measure, scaled 1x replay)
  plus `dsun_shell_fit_zoom` (2->2 at scale 4, 2->1 at scale 5, 4->3 at
  scale 6); `DSUN_UI_ZOOM` overrides, and the parity tests force 1 unless
  they deliberately exercise the fallback.

The Clay shell display list is drawn by the same GPU path: one R8 atlas
holds images and baked glyph cells, flat per-vertex palette indices select
solids/text shades/outlines, and each clip range becomes a scissor + draw.
Each vertex also carries the canvas scale: the fragment quantizes stretched
9-slice sampling to the canvas pixel grid, which is what keeps the GPU and
the 1x software replay pixel-identical for the original-art skins. Vector
text quads are device-space (scale 1); only canvas-space quads get the
window scale.

**Hybrid vector text (M3).** Body/heading strings are rasterized by SDL_ttf
(`SDL3_ttf::SDL3_ttf`, devShell `sdl3-ttf`) from the vendored **Sekaiju**
pixel fonts (`platform/sdl3/fonts/`, CC0 by Goburinbro) into a second R8
coverage atlas at window scale; the fragment shader's mode 3 composites the
coverage over the panel with a dilated ring in the shade tone for contrast.
Beta (8 px design) is the body face and Alpha (12 px) the heading face;
sizes are snapped to integer design multiples so the pixel grid stays crisp.
It is active only at scale >= 2. `DSUN_UI_FONT_BODY`/`_TITLE` override the
files, `..._PX` the design sizes and `DSUN_UI_FONT` both faces;
`DSUN_GPU_BITMAP_TEXT=1` forces the baked bitmap glyphs (the parity tests
use this because vector text is native-resolution by design).
The app hands `engine_ui_layer` to `video_present_ex` when
`supports_ui_layer` is set; the null/renderer paths keep the software
replay. See [Widget layer](ui-widgets.md).

The shader build uses `shadercross` when available and the committed blobs
otherwise; MSL uses the `main0` entry point, SPIR-V/DXIL use `main`, and
each sampled texture has its own `SamplerState` in `space2`. See the
[SDL_GPU presentation plan](sdl-gpu.md) for the milestones (M2 display list,
M2.5 9-slice chrome and M3 hybrid text done; next widget states, then the
CRT pass).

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
