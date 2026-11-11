/* sdl3_platform.c — modern desktop backend: SDL3 window + renderer,
 * keyboard input, audio stub. */
#include "engine/platform.h"

#include <SDL3/SDL.h>
#include <stdlib.h>
#include <string.h>

typedef struct sdl3_state {
    SDL_Window *win;
    SDL_Renderer *ren;
    SDL_Texture *tex;      /* ARGB8888, palette-expanded each present */
    uint32_t *argb;        /* conversion buffer */
    engine_palette pal;
} sdl3_state;

static int sdl3_video_init(engine_platform *p, int w, int h,
                           const engine_palette *pal)
{
    sdl3_state *s = (sdl3_state *)calloc(1, sizeof(*s));
    if (!s)
        return -1;
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO)) {
        free(s);
        return -1;
    }
    s->win = SDL_CreateWindow("DarkSun", w * 3, h * 3,
                              SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!s->win)
        goto fail;
    s->ren = SDL_CreateRenderer(s->win, NULL);
    if (!s->ren)
        goto fail;
    SDL_SetRenderLogicalPresentation(s->ren, w, h,
                                     SDL_LOGICAL_PRESENTATION_INTEGER_SCALE);
    s->tex = SDL_CreateTexture(s->ren, SDL_PIXELFORMAT_XRGB8888,
                               SDL_TEXTUREACCESS_STREAMING, w, h);
    if (!s->tex)
        goto fail;
    s->argb = (uint32_t *)malloc((size_t)w * (size_t)h * 4);
    if (!s->argb)
        goto fail;
    if (pal)
        s->pal = *pal;
    p->priv = s;
    p->frame_w = w;
    p->frame_h = h;
    return 0;
fail:
    if (s->tex)
        SDL_DestroyTexture(s->tex);
    if (s->ren)
        SDL_DestroyRenderer(s->ren);
    if (s->win)
        SDL_DestroyWindow(s->win);
    free(s);
    return -1;
}

static void sdl3_present(engine_platform *p, const uint8_t *frame8, int pitch)
{
    sdl3_state *s = (sdl3_state *)p->priv;
    int x, y, w = p->frame_w, h = p->frame_h;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            uint8_t idx = frame8[y * pitch + x];
            s->argb[y * w + x] =
                0xFF000000u | ((uint32_t)s->pal.r[idx] << 16) |
                ((uint32_t)s->pal.g[idx] << 8) | (uint32_t)s->pal.b[idx];
        }
    SDL_UpdateTexture(s->tex, NULL, s->argb, (int)(sizeof(uint32_t) * (size_t)w));
    SDL_RenderClear(s->ren);
    SDL_RenderTexture(s->ren, s->tex, NULL, NULL);
    SDL_RenderPresent(s->ren);
}

static void sdl3_palette(engine_platform *p, const engine_palette *pal)
{
    sdl3_state *s = (sdl3_state *)p->priv;
    s->pal = *pal;
}

static void sdl3_poll(engine_platform *p, engine_input *out)
{
    sdl3_state *s = (sdl3_state *)p->priv;
    SDL_Event ev;
    uint32_t b = out->buttons & ENGINE_BTN_QUIT;
    (void)s;
    while (SDL_PollEvent(&ev)) {
        if (ev.type == SDL_EVENT_QUIT)
            b |= ENGINE_BTN_QUIT;
        else if (ev.type == SDL_EVENT_KEY_DOWN &&
                 ev.key.key == SDLK_ESCAPE)
            b |= ENGINE_BTN_QUIT;
    }
    out->buttons_prev = out->buttons;
    out->buttons = b;
}

static uint32_t sdl3_ticks(engine_platform *p)
{
    (void)p;
    return SDL_GetTicks();
}

static void sdl3_shutdown(engine_platform *p)
{
    sdl3_state *s = (sdl3_state *)p->priv;
    if (!s)
        return;
    free(s->argb);
    if (s->tex)
        SDL_DestroyTexture(s->tex);
    if (s->ren)
        SDL_DestroyRenderer(s->ren);
    if (s->win)
        SDL_DestroyWindow(s->win);
    free(s);
    p->priv = NULL;
    SDL_Quit();
}

engine_platform *engine_platform_sdl3(void)
{
    engine_platform *p = (engine_platform *)calloc(1, sizeof(*p));
    if (!p)
        return NULL;
    p->name = "sdl3";
    p->video_init = sdl3_video_init;
    p->video_present = sdl3_present;
    p->palette_upload = sdl3_palette;
    p->input_poll = sdl3_poll;
    p->audio_init = NULL;
    p->ticks_ms = sdl3_ticks;
    p->shutdown = sdl3_shutdown;
    return p;
}
