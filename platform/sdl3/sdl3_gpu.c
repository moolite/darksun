/* sdl3_gpu.c — SDL_GPU present path (M1.3).
 *
 * The window keeps its SDL_Renderer fallback; this file owns the GPU device,
 * the palette-LUT pipeline and the per-frame uploads. Until the present path
 * lands, init returns a clear error so the automatic backend falls back to
 * SDL_Renderer.
 */
#include "sdl3_internal.h"

#include <stdio.h>

int sdl3_gpu_init(engine_platform *p)
{
    (void)p;
    SDL_SetError("SDL_GPU present path not implemented yet");
    return -1;
}

void sdl3_gpu_present(engine_platform *p, const uint8_t *frame8, int pitch)
{
    (void)p;
    (void)frame8;
    (void)pitch;
}

void sdl3_gpu_shutdown(engine_platform *p)
{
    (void)p;
}
