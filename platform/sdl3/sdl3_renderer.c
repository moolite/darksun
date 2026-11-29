/* sdl3_renderer.c — the SDL_Renderer fallback present path.
 *
 * The game frame is 8-bit indexed, so this path expands it to XRGB8888 on
 * the CPU, uploads one streaming texture and draws it into the integer-scaled
 * game rectangle. It stays as the fallback for drivers without a usable
 * SDL_GPU backend and for CI/visual comparisons.
 */
#include "sdl3_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int sdl3_renderer_init(engine_platform *p)
{
    sdl3_state *s = (sdl3_state *)p->priv;
    const char *scale_mode;
    int w = p->frame_w, h = p->frame_h;

    /* auto renderer, then explicit software (Wayland w/o EGL case) */
    s->ren = SDL_CreateRenderer(s->win, NULL);
    if (!s->ren) {
        SDL_ClearError();
        s->ren = SDL_CreateRenderer(s->win, "software");
    }
    if (!s->ren)
        return -1;
    {
        int v = SDL_GetVersion();
        fprintf(stderr, "sdl3: SDL %d.%d.%d, video %s, renderer %s\n",
                SDL_VERSIONNUM_MAJOR(v), SDL_VERSIONNUM_MINOR(v),
                SDL_VERSIONNUM_MICRO(v), SDL_GetCurrentVideoDriver(),
                SDL_GetRendererName(s->ren));
    }
    /* No logical presentation: the game texture is drawn into an
     * integer-scaled, centred rectangle. */
    s->tex = SDL_CreateTexture(s->ren, SDL_PIXELFORMAT_XRGB8888,
                               SDL_TEXTUREACCESS_STREAMING, w, h);
    if (!s->tex)
        return -1;
    s->argb = (uint32_t *)malloc((size_t)w * (size_t)h * 4);
    if (!s->argb)
        return -1;
    scale_mode = getenv("ENGINE_GAME_SCALE");
    SDL_SetTextureScaleMode(s->tex,
                            (scale_mode && strcmp(scale_mode, "linear") == 0)
                                ? SDL_SCALEMODE_LINEAR
                                : SDL_SCALEMODE_NEAREST);
    return 0;
}

void sdl3_renderer_shutdown(engine_platform *p)
{
    sdl3_state *s = (sdl3_state *)p->priv;
    if (!s)
        return;
    free(s->argb);
    free(s->wide_argb);
    if (s->tex)
        SDL_DestroyTexture(s->tex);
    if (s->wide_tex)
        SDL_DestroyTexture(s->wide_tex);
    if (s->ren)
        SDL_DestroyRenderer(s->ren);
    s->argb = NULL;
    s->wide_argb = NULL;
    s->tex = NULL;
    s->wide_tex = NULL;
    s->ren = NULL;
}

void sdl3_renderer_present(engine_platform *p, const uint8_t *frame8, int pitch)
{
    sdl3_state *s = (sdl3_state *)p->priv;
    int x, y, w = p->frame_w, h = p->frame_h;
    int out_w = 0, out_h = 0, gx, gy, gw, gh;
    SDL_FRect dst;

    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            uint8_t idx = frame8[y * pitch + x];
            s->argb[y * w + x] = 0xFF000000u | ((uint32_t)s->pal.r[idx] << 16) |
                                 ((uint32_t)s->pal.g[idx] << 8) |
                                 (uint32_t)s->pal.b[idx];
        }
    SDL_UpdateTexture(s->tex, NULL, s->argb,
                      (int)(sizeof(uint32_t) * (size_t)w));
    sdl3_output_size(s, &out_w, &out_h);
    sdl3_game_rect(p, out_w, out_h, &gx, &gy, &gw, &gh);
    dst.x = (float)gx;
    dst.y = (float)gy;
    dst.w = (float)gw;
    dst.h = (float)gh;
    SDL_SetRenderDrawColor(s->ren, 0, 0, 0, 255);
    SDL_RenderClear(s->ren);
    SDL_RenderTexture(s->ren, s->tex, NULL, &dst);
    {
        /* development aid: ENGINE_SDL_SCREENSHOT=out.bmp saves one frame
         * (after the game and its own UI are drawn) */
        if (sdl3_screenshot_due(s)) {
            SDL_Surface *surf = SDL_RenderReadPixels(s->ren, NULL);
            if (surf) {
                SDL_SaveBMP(surf, getenv("ENGINE_SDL_SCREENSHOT"));
                SDL_DestroySurface(surf);
            }
        }
        s->shot_frame++;
    }
    SDL_RenderPresent(s->ren);
}

void sdl3_renderer_present_wide(engine_platform *p, const uint8_t *frame8,
                                int pitch, int w, int h)
{
    sdl3_state *s = (sdl3_state *)p->priv;
    int x, y, out_w = 0, out_h = 0, ux, uy, uw, uh, sc;
    SDL_FRect dst;

    if (!s || !s->ren || w <= 0 || h <= 0)
        return;
    if (!s->wide_tex || s->wide_w != w || s->wide_h != h) {
        if (s->wide_tex)
            SDL_DestroyTexture(s->wide_tex);
        s->wide_tex = SDL_CreateTexture(s->ren, SDL_PIXELFORMAT_XRGB8888,
                                        SDL_TEXTUREACCESS_STREAMING, w, h);
        free(s->wide_argb);
        s->wide_argb = (uint32_t *)malloc((size_t)w * (size_t)h * 4);
        s->wide_w = w;
        s->wide_h = h;
        if (!s->wide_tex || !s->wide_argb)
            return;
        SDL_SetTextureScaleMode(s->wide_tex, SDL_SCALEMODE_NEAREST);
    }
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            uint8_t idx = frame8[y * pitch + x];
            s->wide_argb[y * w + x] =
                0xFF000000u | ((uint32_t)s->pal.r[idx] << 16) |
                ((uint32_t)s->pal.g[idx] << 8) | (uint32_t)s->pal.b[idx];
        }
    SDL_UpdateTexture(s->wide_tex, NULL, s->wide_argb,
                      (int)(sizeof(uint32_t) * (size_t)w));
    sdl3_output_size(s, &out_w, &out_h);
    sdl3_ui_rect(p, out_w, out_h, &ux, &uy, &uw, &uh, &sc);
    dst.x = (float)ux;
    dst.y = (float)uy;
    dst.w = (float)uw;
    dst.h = (float)uh;
    SDL_SetRenderDrawColor(s->ren, 0, 0, 0, 255);
    SDL_RenderClear(s->ren);
    SDL_RenderTexture(s->ren, s->wide_tex, NULL, &dst);
    if (sdl3_screenshot_due(s)) {
        SDL_Surface *surf = SDL_RenderReadPixels(s->ren, NULL);
        if (surf) {
            SDL_SaveBMP(surf, getenv("ENGINE_SDL_SCREENSHOT"));
            SDL_DestroySurface(surf);
        }
    }
    s->shot_frame++;
    SDL_RenderPresent(s->ren);
}
