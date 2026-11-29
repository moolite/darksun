/* sdl3_internal.h — shared state and backend entry points for the SDL3
 * platform. sdl3_common.c owns the window, input and dispatch; the renderer
 * and GPU paths live in sdl3_renderer.c and sdl3_gpu.c and are chosen at
 * video_init time (GPU first in auto mode, with an SDL_Renderer fallback).
 */
#ifndef SDL3_INTERNAL_H
#define SDL3_INTERNAL_H

#include "engine/platform.h"

#include <SDL3/SDL.h>

/* How the backend was requested. ENGINE_SDL_GPU=0|1 forces OFF/FORCE for
 * the automatic "-p sdl3"; "-p sdl3gpu" always forces GPU. */
enum { SDL3_GPU_OFF = -1, SDL3_GPU_AUTO = 0, SDL3_GPU_FORCE = 1 };

typedef enum sdl3_path { SDL3_PATH_RENDERER = 0, SDL3_PATH_GPU = 1 } sdl3_path;

typedef struct sdl3_state {
    SDL_Window *win;
    sdl3_path path;
    int gpu_mode;     /* SDL3_GPU_* requested by the factory */
    int win_w, win_h; /* window size at creation (points) */
    engine_palette pal;
    int have_pal;
    int shot_frame; /* ENGINE_SDL_SCREENSHOT frame counter */

    /* SDL_Renderer fallback path */
    SDL_Renderer *ren;
    SDL_Texture *tex; /* XRGB8888, palette-expanded each present */
    uint32_t *argb;
    SDL_Texture *wide_tex; /* composed widescreen game+UI frame */
    uint32_t *wide_argb;
    int wide_w, wide_h;

    /* SDL_GPU path */
    SDL_GPUDevice *gpu;
    int pal_dirty;
    /* implementation state is private to sdl3_gpu.c through this pointer */
    void *gpu_priv;
} sdl3_state;

/* ---- common (sdl3_common.c) ---- */
int sdl3_video_init(engine_platform *p, int w, int h,
                    const engine_palette *pal);
void sdl3_video_present(engine_platform *p, const uint8_t *frame8, int pitch);
void sdl3_video_present_wide(engine_platform *p, const uint8_t *frame8,
                             int pitch, int w, int h);
void sdl3_palette_upload(engine_platform *p, const engine_palette *pal);
void sdl3_poll(engine_platform *p, engine_input *out);
uint32_t sdl3_ticks(engine_platform *p);
void sdl3_shutdown(engine_platform *p);

/* The integer-scaled, centred widescreen UI canvas for an output size. */
void sdl3_ui_rect(engine_platform *p, int out_w, int out_h, int *x, int *y,
                  int *w, int *h, int *scale);

/* The integer-scaled game viewport centered inside the UI canvas. */
void sdl3_game_rect(engine_platform *p, int out_w, int out_h, int *x, int *y,
                    int *w, int *h);

/* Current output size in pixels (renderer output or window pixels). */
void sdl3_output_size(sdl3_state *s, int *w, int *h);

/* Integer scale of the centred game rect for the current output size. */
int sdl3_video_game_scale(engine_platform *p);

/* True when ENGINE_SDL_SCREENSHOT names a path and this is the requested
 * frame (ENGINE_SDL_SCREENSHOT_FRAME, default 3). */
int sdl3_screenshot_due(sdl3_state *s);

/* ---- renderer path (sdl3_renderer.c) ---- */
int sdl3_renderer_init(engine_platform *p);
void sdl3_renderer_present(engine_platform *p, const uint8_t *frame8,
                           int pitch);
void sdl3_renderer_present_wide(engine_platform *p, const uint8_t *frame8,
                                int pitch, int w, int h);
void sdl3_renderer_shutdown(engine_platform *p);

/* ---- GPU path (sdl3_gpu.c) ---- */
int sdl3_gpu_init(engine_platform *p);
void sdl3_gpu_present(engine_platform *p, const uint8_t *frame8, int pitch);
void sdl3_gpu_present_ex(engine_platform *p, const uint8_t *frame8, int pitch,
                         const engine_ui_layer *layer);
void sdl3_gpu_shutdown(engine_platform *p);

#endif
