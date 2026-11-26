---
title: SDL_GPU presentation plan
---

# SDL_GPU presentation plan

Status: **M0, M1, M2, M2.5 and M3 implemented** 2026-11-26 (shader
pipeline, Clay debug console, backend split, SDL_GPU present, palette
display-list renderer, 9-slice chrome, hybrid vector text); the first real
screen (inventory) is also in. Next: widget states/HUD migration, then the
CRT pass. This page supersedes the one-paragraph "Next: SDL_GPU" note in
[SDL3 platform](platform-sdl3.md) and extends the UI direction in
[Engine architecture](engine-architecture.md#ui-direction-decided-2026-11-23).

## Decisions (2026-11-26)

1. **Backend selection: auto with fallback.** `-p sdl3` tries SDL_GPU first
   and falls back to the existing `SDL_Renderer` path at any failure before
   the window is claimed; `-p sdl3gpu` forces GPU (fatal when unavailable);
   `ENGINE_SDL_GPU=0|1` overrides for tests.
2. **Shaders: build-time, with a prebuilt fallback.** HLSL sources are
   translated by `shadercross` (nixpkgs `sdl3-shadercross`, in the devShell)
   to SPIR-V + DXIL + MSL at build time and embedded into the binary.
   Committed prebuilt blobs are used when the tool is absent (macOS/CI), and
   are the reviewable artifact when the sources change.
3. **Debug console: rebuilt with Clay.** No Nuklear-on-GPU port. The F1
   snapshot becomes an `engine_debug` → Clay → `ui_cmd_list` panel, drawn by
   the software replay now and by the GPU display-list renderer in M2.
   Nuklear has left the build.
4. **First milestone is presentation only.** Palette LUT, integer
   scale/letterbox, palette animation, screenshots and the debug console.
   The GPU display list is M2.

## Goal and non-goals

Goal: replace the per-frame CPU palette expansion + `SDL_Renderer` present
with one SDL_GPU render pass: an R8 indexed frame texture and a 256x1 palette
texture sampled by a palette-LUT shader, drawn into an integer-scaled,
centred rectangle. This unblocks a layered, native-resolution shell later.

Non-goals (do not drift into them):

- The game itself stays software-rasterized at 320x200 indexed pixels. Tile,
  sprite and pointer targeting stay pixel-exact; the PPM and null-backend
  tests stay the deterministic oracle.
- No SDL/GPU types in the engine core. The Amiga backend keeps the 8-bit
  frame + palette and the software display-list replay; SDL_GPU is a desktop
  present path, not a requirement.
- No change to gameplay or the GPL VM.
- The CRT shader stays last (M4), presentation-only.

## Layers and ownership

```
core (engine/)                 app (apps/dsun/)              platform (platform/sdl3/)
  game render -> 320x200 index   Clay layout -> ui_cmd_list    renderer: CPU LUT present (fallback)
  palette 256x3                  debug console (Clay)          gpu: palette shader + layers
```

- The app owns the frame, the palette, and the display list.
- The platform owns presentation only. It never inspects game state.
- The display list is the shell interchange: palette indices, `res_bitmap`
  images, pooled strings, clip rects. `ui_cmd_render` is the reference
  rasterizer for null/Amiga and the M2 parity oracle.

## Build and shader delivery

- Devshell adds `sdl3-shadercross`; `shadercross` is a CLI (verified in the
  nixpkgs build: HLSL → `.spv`, `.dxil`, `.msl`; stage inferred from
  `name.vert.hlsl` / `name.frag.hlsl`).
- Sources: `platform/sdl3/shaders/palette.vert.hlsl`,
  `palette.frag.hlsl`.
- `tools/build_shaders.py`:
  - with `--shadercross PATH`: compile all three formats into the build dir;
  - without: copy `platform/sdl3/shaders/prebuilt/*` and verify they exist;
  - then emit `shader_blobs.{c,h}` (name, stage, format, entrypoint, bytes).
  - `--refresh` rewrites the committed prebuilt directory (developer step).
- CMake runs the script as a custom command; the generated C is compiled into
  `platform_sdl3`. Entry point is **`main`** for SPIR-V/DXIL and **`main0`**
  for MSL (verified: shadercross's MSL output names the entry `main0`).
- Runtime picks the first supported format with
  `SDL_GPUSupportsShaderFormats()`: SPIR-V (Vulkan), DXIL (D3D12), MSL
  (Metal). DXBC is not produced (it needs vkd3d-utils on Linux and is not
  needed when DXIL exists).
- No runtime link to `SDL_shadercross` or to dxc/spirv-cross.

The palette shader (the M0/M1 target):

```hlsl
// palette.vert.hlsl -- one fullscreen triangle, top-down UVs
// Vertex input semantics start at TEXCOORD0 (SDL_GPU's D3D12 convention).
struct VSOut { float4 pos : SV_Position; float2 uv : TEXCOORD1; };
VSOut main(float2 pos : TEXCOORD0, float2 uv : TEXCOORD1) {
    VSOut o;
    o.pos = float4(pos, 0.0, 1.0);
    o.uv = uv;
    return o;
}
```

```hlsl
// palette.frag.hlsl -- index texture + 256x1 palette LUT
// Fragment resources live in space2; one sampler per sampled texture.
Texture2D<float>  frame_tex : register(t0, space2);
Texture2D<float4> pal_tex   : register(t1, space2);
SamplerState      frame_smp : register(s0, space2);
SamplerState      pal_smp   : register(s1, space2);
float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD1) : SV_Target {
    uint idx = (uint)(frame_tex.Sample(frame_smp, uv).r * 255.0 + 0.5);
    return float4(pal_tex.Sample(pal_smp, float2((idx + 0.5) / 256.0, 0.5)).rgb, 1.0);
}
```

Triangle vertices are a static 3-vertex buffer (no vertex-input edge case):
`(-1,-1)(0,1)`, `(3,-1)(2,1)`, `(-1,3)(0,-1)`; SDL_GPU's viewport/scissor
clip it to the game rectangle. Sampler: nearest, clamp-to-edge. The 320x200
index texture is R8_UNORM; the palette is RGBA8_UNORM 256x1. SDL_GPU handles
the Vulkan/D3D/Metal clip-space flip itself (documented in `SDL_gpu.h`), so
the shaders do no Y flip.

**Binding rules (verified, easy to get wrong):** SDL_GPU binds textures and
samplers in pairs, so every sampled texture needs its own `SamplerState`
declared at the matching `s` index, even when the settings are identical.
Fragment resources use `space2` (the SPIR-V descriptor set SDL_GPU expects),
vertex resources `space0`, fragment uniforms `space3`. The palette shader
therefore has **2 samplers** (`num_samplers=2`) and binds two
`SDL_GPUTextureSamplerBinding` entries, both using the nearest sampler.
`shadercross -d JSON` reports the counts; M0 should assert them.

## M0 — offscreen shader spike

Purpose: de-risk the two unknowns (SDL_GPU device on this stack, and exact
palette lookup/readback) without touching the app.

1. Add `sdl3-shadercross` to `nix/devShell.nix`; confirm `shadercross` is on
   `PATH`.
2. Write the two shaders; run `tools/build_shaders.py --refresh`; commit
   `prebuilt/`. The build script checks the reflected binding counts
   (`shadercross -d JSON`): vertex 2 inputs, fragment 2 samplers, 0 storage
   textures, correct spaces.
3. `tools/embed_shaders.py` + CMake generation of `shader_blobs.c`.
4. `tests/test_gpu_shader.c`: `SDL_Init(VIDEO)`, create a device with the
   first supported format, no window; render a known 8x1 index pattern with
   known palette entries into an R8G8B8A8_UNORM offscreen texture; download
   and compare RGB bytes exactly. Return 77 (CMake `SKIP_RETURN_CODE`) when
   no GPU device is available, so CI stays green.
5. Verify on the Wayland/RDNA4 box: device driver is `vulkan`, the pattern is
   byte-exact, and the startup log records the driver and device name
   (`SDL_GetGPUDeviceDriver`, `SDL_GetGPUDeviceProperties`).

Acceptance: the test passes locally and skips on machines without a usable
GPU; no app/platform change yet.

## M1 — GPU present path — done

Order matters: the debug console migration lands before GPU becomes the
default, so F1 never disappears.

### M1.1 Clay debug console (all backends) — done

- App-side Clay runtime (`apps/dsun/ui_shell.c`): one arena
  (`Clay_MinMemorySize()`, ~6 MB), `Clay_Initialize` at 320x200,
  `Clay_SetMeasureTextFunction(ui_clay_measure, &ui_ctx)` after `ui_init`.
  One layout pass per frame for all future shell screens.
- `apps/dsun/debug_console.c`: `engine_debug` → Clay root panel (title + up
  to 20 lines, `ENGINE_DEBUG_MAX_LINES`; long lines clipped), colors chosen
  from the current palette with `ui_clay_color` / `ui_clay_palette_index`.
  Convert with `ui_clay_commands()`, replay with `ui_cmd_render()` into the
  320x200 frame.
- Remove Nuklear: `platform/sdl3/nuklear_debug.{c,h}`, the CMake source and
  include dir, `third_party/nuklear/`, and the platform's `debug` field/draw
  path (`engine_platform.debug` is no longer used; the app owns the
  snapshot). Update [Debug console](debug-console.md) and the frontend note
  in [Scene explorer](scene-explorer.md) (Clay replaces the Nuklear overlay).
- Add `--frames N` (and `ENGINE_FRAMES`) to exit after N presented frames,
  plus `ENGINE_SDL_FIXED_TICKS=1` (ticks advance 16 ms per call) so the two
  desktop backends can be compared frame-for-frame. Screenshot frame
  selection (`ENGINE_SDL_SCREENSHOT_FRAME`, default 3) came with it so the
  tests can capture a later, palette-animated frame.

### M1.2 Backend split — done

Replace `platform/sdl3/sdl3_platform.c` with:

- `sdl3_internal.h` — one state struct, a `renderer`/`gpu` discriminator.
- `sdl3_common.c` — `SDL_Init`, window creation (incl. `ENGINE_SDL_HIDDEN`),
  the one-time X11 retry, input polling, ticks, palette storage, shutdown,
  the shared `game_rect(out_w,out_h)` letterbox math.
- `sdl3_renderer.c` — the current CPU-LUT present and
  `SDL_RenderReadPixels` screenshot, unchanged except for the Nuklear
  removal.
- `sdl3_gpu.c` — the GPU device/pipeline/present/screenshot path.
- `sdl3_platform.c` — `engine_platform_sdl3()` (auto) and
  `engine_platform_sdl3gpu()` (forced).

Pointer input must not call `SDL_ConvertEventToRenderCoordinates` on the GPU
path (it is renderer-only). Map window coordinates to output pixels with
`SDL_GetWindowSize` / `SDL_GetWindowSizeInPixels` (or the pixel density),
then through the shared `game_rect`.

### M1.3 GPU present — done

State: device, window claim, static triangle vertex buffer, R8 frame texture
(320x200, `SDL_GPU_TEXTUREUSAGE_SAMPLER`), RGBA paletted texture (256x1),
nearest/clamp sampler, graphics pipeline targeting the swapchain format,
two cycled upload transfer buffers (frame 64 KB, palette 1 KB).

Per present:

1. `SDL_AcquireGPUCommandBuffer`; on NULL (device lost) log once and skip.
2. `SDL_WaitAndAcquireGPUSwapchainTexture`; NULL/false (resize, minimize,
   frames-in-flight) → cancel and skip this frame.
3. Compute the integer scale + centred game rect from the pixel size.
4. If the palette changed, upload its 1 KB; always upload the frame (map the
   transfer buffer, copy rows using `pitch`, unmap) in a copy pass.
5. Render pass: clear to black; set viewport/scissor to the game rect; bind
   pipeline, sampler, frame texture (t0), palette (t1); draw the triangle.
6. End pass and submit.

Palette animation already calls `palette_upload()` on change; the backend
only marks the palette dirty. `ENGINE_SDL_SCREENSHOT` on the GPU path renders
the same pass into an offscreen texture of the swapchain format, copies it to
a download transfer buffer, waits on the submission fence, maps it and writes
a BMP (handle both R8G8B8A8_UNORM and B8G8R8A8_UNORM).

### M1 acceptance — verified

- `ctest` stays green on the null backend (no SDL/GPU dependency there).
- `-p sdl3` logs `gpu vulkan (<device>)` and renders; `ENGINE_SDL_GPU=0`
  logs the renderer path; `-p sdl3gpu` fails cleanly when no GPU exists.
- `--debug` shows the Clay panel; `--debug --transcript` is unchanged.
- Palette cycling, letterbox and screenshots are verified; resize/minimize
  takes the skip-on-acquire-failure path but is still a manual check.
- GPU/renderer parity: the same scene with `--frames 4
  ENGINE_SDL_FIXED_TICKS=1` and `ENGINE_SDL_HIDDEN=1` produces BMPs whose
  game-rect pixels match exactly (letterbox included). Implemented as
  `tests/run_gpu_parity.sh`: 50 frames, screenshot at frame 40 (after
  palette cycling), every pixel compared. Both it and `gpu_smoke` skip with
  exit 77 when the machine has no usable GPU/renderer.
- M0's offscreen test still runs in ctest.
- Result on the RDNA4/Wayland box: GPU and renderer screenshots were
  byte-identical (1024000 pixels), including the animated palette; 50/50
  ctest.

## M2 — display list on the GPU — done

Add the layer seam and the palette-indexed command renderer; the debug
console is the first GPU consumer (the inventory screen follows later).

### M2.1 Platform seam — done

Forward-declare the layer in `engine/platform.h` (no include cycle):

```c
typedef struct engine_ui_layer {
    const struct ui_cmd_list *cmds;
    const struct gpl_font *body_font, *title_font;
    int text_scale_n, text_scale_d; /* ui text scale (1/1 for the GPU path) */
    int line_height;                /* body line step for '\n' */
    uint8_t text_shade, text_outline;
} engine_ui_layer;
```

Add to `engine_platform`:

```c
int supports_ui_layer;          /* 0: app replays the list into the frame */
void (*video_present_ex)(engine_platform *, const uint8_t *frame8, int pitch,
                         const struct engine_ui_layer *ui);
```

The app calls `video_present_ex` when `supports_ui_layer` is set, otherwise
`ui_cmd_render()` into the frame and `video_present()`. Null and Amiga stay
on the software replay; the SDL_Renderer fallback can adopt the layer later
but does not have to.

### M2.2 GPU command renderer (`platform/sdl3/sdl3_ui.c`) — done

- One R8_UNORM atlas (2048x2048) for both `res_bitmap` art and font glyphs;
  shelf packing, upload on first use, keyed by pointer/glyph. Glyphs are
  uploaded once per font from `gpl_font`; images are uploaded from
  `ui_cmd.image` (index 0 transparent). If the atlas fills, report and skip
  new images (no silent corruption) or rebuild next frame.
- One pipeline: vertex `{x,y, u,v, palette index, fg, shadow, mode}` with
  `nointerpolation` on the integer fields; fragment samples the atlas
  (nearest), maps 0 → discard, 0xFE → fg, 0x14 → shade for text, 0xFD →
  outline (or discard when the layer has no outline), otherwise the palette
  LUT; solid rects use the vertex palette index. Alpha blend enabled;
  scissor from `SDL_SetGPUScissor`. Glyph cells are baked with a 1 px
  outline ring so the atlas is style-independent.
- Per frame: emit quads for rects/borders/text/images in list order into one
  vertex buffer (6 verts/quad, no index buffer), upload once, then draw runs
  segmented by scissor changes. Coordinates scale from the 320x200 logical
  grid into the game rect (same integer scale as the game surface).
- Match `ui_cmd_render` semantics exactly: border edge clamping, clip rects,
  image transparency, font scale/shade/outline. Text at 1:1 (the Clay shell
  never uses fractional text); rational scales remain software-only until a
  pre-scaled glyph cache exists.

### M2 acceptance — verified

- The debug console renders through one vertex upload + a handful of draws;
  no per-frame texture creation.
- `gpu_ui_parity` compares the debug console (GPU layer vs software replay)
  at frame 40 after palette cycling: 1024000/1024000 pixels identical.
- `test_gpu_ui` renders a synthetic list with an asymmetric border,
  body/title text, a transparent image and clipped rects/text/images at
  1:1: 64000/64000 pixels identical. This covers the image path.
- The Amiga/null/renderer builds are untouched: they still replay the list.
- 52/52 ctest.

## M2.5 — 9-slice chrome from the recorded art — done

The original window art is already usable for a fluid Clay layout: the
large dialogue rectangle (`WIND 3007`), the `BUTN` frames and `EBOX` text
box can be **9-sliced** — fixed corners, edges tiled/stretched, centre
tiled/stretched — so one recorded bitmap becomes a resizable panel instead
of a fixed-size blit. This is the skinning step the widget layer was waiting
for.

- `UI_CMD_IMAGE9`: `edge_l/t/r/b` are source insets and `tile` repeats the
  edge/centre slices instead of stretching. `ui_nine_slice_regions()` gives
  the 3x3 source/destination rects, clamped like a border.
- Software replay: `uiart_blit_part_scaled()` (nearest, the same
  `(2*local+1)*src/(2*dst)` mapping) for each region; partial tiles crop.
- GPU: one quad per region/tile. The UI shader carries flat integer
  source/destination rects plus the canvas scale (a 5th vertex attribute),
  and quantizes the sample to the canvas grid: `local = (pos - dst) / scale`,
  `dst.wh /= scale`. This matches the 1x software replay texel for texel even
  when a stretch ratio is non-integer (device-space sampling picked a texel
  per device pixel and left seams in the stone art). Device-space quads
  (vector text) pass scale 1 and stay 1:1. Interpolated atlas UVs had the
  earlier half-texel ties, so the flat rects stay.
- Clay: a custom element whose `.customData` is a `ui_nine_slice` descriptor
  becomes the command; the app chooses the art id and insets.
- Verified with the recorded `RESOURCE.GFF` BMP 3007 (stretch and tile) and
  a synthetic bitmap (stretch, tile with partial last tiles, clipped):
  64000/64000 pixels identical, software vs GPU. `test_uicmd` pins the
  Clay custom-element conversion. 52/52 tests.

## M3 — hybrid vector text — done

Chosen variant: **hybrid**. The Clay layout and the bitmap art keep the
320x200 canvas and its integer scale; body/heading text is rasterized from an
embedded vector face at native window resolution and alpha-composited over
the palette panel. The bitmap path stays as the fallback and as the
pixel-parity oracle.

- The faces are Goburinbro's **Sekaiju** pixel fonts (CC0), vendored under
  `platform/sdl3/fonts/`: **Beta** (8 px design) for body text and **Alpha**
  (12 px design) for headings. They are only crisp at integer multiples of
  their design size, so the nominal size (`0.9 * game height * scale`) is
  snapped to the nearest design multiple (headings round up), bounded by the
  layout line height. `DSUN_UI_FONT_BODY` / `DSUN_UI_FONT_TITLE` override the
  files and `DSUN_UI_FONT_BODY_PX` / `DSUN_UI_FONT_TITLE_PX` the design sizes
  (0 = free scaling); `DSUN_UI_FONT` still sets both. At scale 4 the body is
  Beta 32 px and headings Alpha 36 px. `DSUN_GPU_BITMAP_TEXT=1` forces the
  bitmap glyph path (parity tests).
- The vector path activates only at scale >= 2; at 1:1 the baked glyphs are
  already native-resolution and cheaper.
- Glyphs are rasterized on first use into a second 2048x2048 R8 atlas (shelf
  packed, per-frame uploads through their own transfer buffer). The fragment
  shader gained mode 3: the atlas texel is coverage, `meta.x` the palette
  index and the output alpha is the coverage, so text blends over the art.
- **Contrast.** The game font is not a ring-outlined font: its readability
  comes from the baked 0x14 shade tone (the light ink is `0xFE` ->
  `text_color`, the dark body is the shade colour). The vector face has one
  tone, so mode 3 dilates the coverage on two rings at `meta.z` (half the
  window scale, 1..6 px) and fills it with `meta.y`. `meta.y` is
  `layer.text_outline` when set, else `layer.text_shade`; the latter is what
  keeps the light-chrome inventory text (member name, footer hint) readable.
  Glyph cells are padded by two outline radii so every ring sample stays
  inside the uploaded cell.
- Verified: the inventory renders "Gerakis" and the footer with a dark ring
  on the light chrome and light body text on the dark detail panel;
  `gpu_text` pins both (vector vs bitmap renders differ, member/detail regions
  keep their ink), and the GPU UI/inventory parity tests still match the
  software replay exactly when bitmap text is forced.

## M4 — CRT shader (last)

A presentation-only post pass (scanlines/mask), optional via env/option,
never used by tests or the Amiga path. Explicitly deferred until all
gameplay/UI work is done.

## Testing

- **Oracle:** null backend + PPM goldens; `test_uicmd`'s software replay.
- **M0:** `test_gpu_shader` offscreen readback, skippable (CMake
  `SKIP_RETURN_CODE 77`).
- **M1:** `tests/run_gpu_smoke.sh` (hidden window, `--frames`, screenshot,
  startup log, BMP size/pixels) and `tests/run_gpu_parity.sh` (renderer vs
  GPU with fixed ticks). Both gated so CI without a GPU skips.
- **M2/M2.5:** `test_gpu_ui` (synthetic list incl. images, 9-slice stretch/
  tile/clipped and the recorded BMP 3007 when data is installed) and
  `gpu_ui_parity` (debug console, GPU vs software replay). Both skippable.
- **Inventory:** `gpu_inventory_parity` (the 9-sliced inventory screen at
  frame 40, GPU vs software, bitmap text forced), plus `test_inventory` and
  `inventory_scene`.
- **M3 text:** `gpu_text` renders the inventory with and without
  `DSUN_GPU_BITMAP_TEXT=1` and checks the vector path is active (the renders
  differ) and that the member name and detail line keep their contrast. It
  skips when the window scale is below 2.
- **HUD:** `hud` (Clay conversion from a synthetic snapshot) and
  `gpu_hud_parity` (a `--fight` frame with the party strip and action bar,
  GPU vs software replay, pixel-exact, bitmap text forced).
- **VM overlays:** `vmui` (band/EBOX/plaque/menu/prompt/combat/wait
  geometry and opaque images) plus the arena `gpu_parity` frame, which now
  includes the Clay dialogue band.
- **Party roster:** `party_ui` (frame/panel 9-slices from a synthetic world)
  and `gpu_party_parity` (`--party`, GPU vs software replay, pixel-exact with
  the BMP 13001/10003/10000 skin stretched).
- **Resize:** `gpu_resize_parity` repeats the party frame at 1600x1000 (5x
  game scale): the app clamps the UI zoom to the game scale (zoom 1) so the
  layer survives the resize, and both paths still match.
- **UI grid:** `ui_zoom` (2x Clay canvas, doubled HUD boxes, measure and the
  1x replay). The GPU parity tests force `DSUN_UI_ZOOM=1` because the
  renderer cannot reproduce sub-game-pixel positions.
- **Manual:** resize, minimize/restore, palette cycling, multi-monitor DPI,
  vsync/present mode, HDR display (force SDR), long runs for leaks (destroy
  per-frame uploads, reuse textures/buffers).

## Risks and gotchas

- SDL 3.4.10 cannot create renderers on this Wayland stack; the devshell's
  3.4.18+ is required (same trap as the renderer path). Pin/verify the
  startup log.
- `SDL_ConvertEventToRenderCoordinates` only exists for `SDL_Renderer`;
  the GPU path must map pointer coordinates from window to pixel space.
- A resized/minimized window yields no swapchain texture; skip the frame,
  never bind NULL.
- MSL entry point is `main0`; SPIR-V/DXIL use `main`.
- Use nearest sampling and integer indices everywhere: linear filtering
  corrupts palette indices. Recover the index with `round(sample*255)`.
- SDL_GPU wants one sampler per sampled texture, declared in the same order
  as the `t` registers (`register(s0, space2)` pairs with `t0, space2`).
  Sharing one `SamplerState` across two textures makes the second texture
  look like a storage texture and breaks pipeline creation. `num_samplers`
  is the number of texture/sampler pairs.
- The swapchain format can be R8G8B8A8 or B8G8R8A8 and can change with the
  swapchain parameters; recreate the pipeline if it does, and handle both in
  the screenshot writer.
- Upload transfer buffers must cycle (or be per-frame) or the GPU may still
  read them while the CPU overwrites.
- Shadercross is Linux-only in nixpkgs; the prebuilt fallback keeps macOS
  builds working.
- Do not move the UI rasterizer off the CPU as the only path: the null
  backend and Amiga need the software replay, and it is the parity oracle.
- `ui_cmd_list` is fixed-capacity (512 commands, 16 KB text); overflow is
  reported, never silent. The GPU path must handle a full/partial list.
- The GPU display list is drawn at the game's integer scale from the
  320x200 grid; vector text is native-resolution and only active at
  scale >= 2. The software replay remains the oracle and the null/renderer
  path, which is why the parity tests force the bitmap glyph path.

## File map

New:

- `platform/sdl3/sdl3_internal.h`, `sdl3_common.c`, `sdl3_renderer.c`,
  `sdl3_gpu.c`, `sdl3_ui.c/h`
- `platform/sdl3/shaders/palette.vert.hlsl`, `palette.frag.hlsl`,
  `prebuilt/` (SPIR-V/DXIL/MSL)
- `platform/sdl3/shaders/ui.*.hlsl` (M2)
- `tools/build_shaders.py`
- `apps/dsun/ui_shell.c/h`, `apps/dsun/debug_console.c/h`
- `tests/test_gpu_shader.c`, `tests/test_gpu_ui.c`, `tests/bmpcmp.py`,
  `tests/run_gpu_smoke.sh`, `tests/run_gpu_parity.sh`

Changed:

- `engine/include/engine/platform.h` (remove `debug`, add the M2 layer seam)
- `apps/dsun/main.c` (`-p sdl3gpu`, `--frames`, Clay console, fixed ticks,
  M2 layer pass)
- `CMakeLists.txt`, `nix/devShell.nix`
- `wiki/overview/platform-sdl3.md`, `debug-console.md`,
  `scene-explorer.md`, `open-items.md`, `index.md`

Removed:

- `platform/sdl3/nuklear_debug.{c,h}`, `third_party/nuklear/`
