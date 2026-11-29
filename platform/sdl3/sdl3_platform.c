/* sdl3_platform.c — SDL3 backend factories.
 *
 * "-p sdl3" is the automatic desktop backend: SDL_GPU first, SDL_Renderer
 * fallback (ENGINE_SDL_GPU=0|1 pins the choice). "-p sdl3gpu" forces the GPU
 * path and fails when no usable device exists.
 */
#include "sdl3_internal.h"

#include <stdlib.h>
#include <string.h>

static engine_platform *sdl3_make(int gpu_mode, const char *name)
{
    engine_platform *p = (engine_platform *)calloc(1, sizeof(*p));
    sdl3_state *s = (sdl3_state *)calloc(1, sizeof(*s));
    const char *env;

    if (!p || !s) {
        free(p);
        free(s);
        return NULL;
    }
    env = getenv("ENGINE_SDL_GPU");
    if (env && gpu_mode == SDL3_GPU_AUTO) {
        if (strcmp(env, "0") == 0)
            gpu_mode = SDL3_GPU_OFF;
        else if (strcmp(env, "1") == 0)
            gpu_mode = SDL3_GPU_FORCE;
    }
    s->gpu_mode = gpu_mode;
    s->path = SDL3_PATH_RENDERER;
    p->priv = s;
    p->name = name;
    p->video_init = sdl3_video_init;
    p->video_present = sdl3_video_present;
    p->video_present_wide = sdl3_video_present_wide;
    p->video_game_scale = sdl3_video_game_scale;
    p->palette_upload = sdl3_palette_upload;
    p->input_poll = sdl3_poll;
    p->audio_init = NULL;
    p->ticks_ms = sdl3_ticks;
    p->shutdown = sdl3_shutdown;
    return p;
}

engine_platform *engine_platform_sdl3(void)
{
    return sdl3_make(SDL3_GPU_AUTO, "sdl3");
}

engine_platform *engine_platform_sdl3gpu(void)
{
    return sdl3_make(SDL3_GPU_FORCE, "sdl3gpu");
}
