/* sdl3_platform.c — modern desktop backend: SDL3 window + renderer,
 * keyboard input, audio stub.
 *
 * Video init resilience (ported from the ChampionsRemakeC fix): when the
 * first SDL/video/renderer attempt fails — the classic Wayland setup with
 * no working EGL/Vulkan where the software renderer cannot attach to a
 * Wayland window — retry on X11 (XWayland) if the user didn't pin a
 * driver and DISPLAY exists. The renderer itself also falls back to
 * software explicitly before giving up. */
#include "engine/platform.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct sdl3_state {
    SDL_Window *win;
    SDL_Renderer *ren;
    SDL_Texture *tex;      /* ARGB8888, palette-expanded each present */
    uint32_t *argb;        /* conversion buffer */
    engine_palette pal;
} sdl3_state;

static int sdl3_window_init(engine_platform *p, int w, int h)
{
    sdl3_state *s = (sdl3_state *)p->priv;
    s->win = SDL_CreateWindow("DarkSun", w * 3, h * 3,
                              SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!s->win)
        return -1;
    /* auto renderer, then explicit software (Wayland w/o EGL case) */
    s->ren = SDL_CreateRenderer(s->win, NULL);
    if (!s->ren) {
        SDL_ClearError();
        s->ren = SDL_CreateRenderer(s->win, "software");
    }
    if (!s->ren)
        return -1;
    SDL_SetRenderLogicalPresentation(s->ren, w, h,
                                     SDL_LOGICAL_PRESENTATION_INTEGER_SCALE);
    s->tex = SDL_CreateTexture(s->ren, SDL_PIXELFORMAT_XRGB8888,
                               SDL_TEXTUREACCESS_STREAMING, w, h);
    if (!s->tex)
        return -1;
    s->argb = (uint32_t *)malloc((size_t)w * (size_t)h * 4);
    if (!s->argb)
        return -1;
    return 0;
}

static void sdl3_window_teardown(engine_platform *p)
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
    s->argb = NULL;
    s->tex = NULL;
    s->ren = NULL;
    s->win = NULL;
}

static int sdl3_video_init(engine_platform *p, int w, int h,
                           const engine_palette *pal)
{
    const char *forced_driver = getenv("SDL_VIDEODRIVER");
    char reason[256];
    int can_retry_x11;
    sdl3_state *s = (sdl3_state *)calloc(1, sizeof(*s));
    if (!s)
        return -1;
    /* This system's Wayland has no working EGL/Vulkan renderer and the
     * software renderer cannot attach to Wayland windows; XWayland is
     * always available. Default to x11 unless the user pins a driver. */
    if (!forced_driver)
        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "x11");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO)) {
        fprintf(stderr, "sdl3: SDL_Init failed: %s\n", SDL_GetError());
        free(s);
        return -1;
    }
    p->priv = s;
    p->frame_w = w;
    p->frame_h = h;

    if (sdl3_window_init(p, w, h) == 0) {
        if (pal)
            s->pal = *pal;
        return 0;
    }
    snprintf(reason, sizeof(reason), "%s", SDL_GetError());
    can_retry_x11 = (forced_driver == NULL) &&
                    SDL_GetCurrentVideoDriver() != NULL &&
                    strcmp(SDL_GetCurrentVideoDriver(), "x11") != 0 &&
                    getenv("DISPLAY") != NULL;
    sdl3_window_teardown(p);
    SDL_Quit();

    if (!can_retry_x11) {
        fprintf(stderr, "sdl3: video init failed: %s\n", reason);
        free(s);
        p->priv = NULL;
        return -1;
    }
    /* Wayland renderer unavailable; XWayland is usually there */
    fprintf(stderr, "sdl3: video init failed (%s); retrying with X11\n",
            reason);
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "x11");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO)) {
        fprintf(stderr, "sdl3: SDL_Init(X11) failed: %s\n", SDL_GetError());
        free(s);
        p->priv = NULL;
        return -1;
    }
    if (sdl3_window_init(p, w, h) != 0) {
        fprintf(stderr, "sdl3: video init failed on X11: %s\n",
                SDL_GetError());
        sdl3_window_teardown(p);
        SDL_Quit();
        free(s);
        p->priv = NULL;
        return -1;
    }
    if (pal)
        s->pal = *pal;
    return 0;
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
    SDL_Event ev;
    uint32_t b = out->buttons & ENGINE_BTN_QUIT;
    (void)p;
    while (SDL_PollEvent(&ev)) {
        if (ev.type == SDL_EVENT_QUIT)
            b |= ENGINE_BTN_QUIT;
        else if (ev.type == SDL_EVENT_KEY_DOWN) {
            if (ev.key.key == SDLK_ESCAPE)
                b |= ENGINE_BTN_QUIT;
            else if (ev.key.key == SDLK_F)
                b |= ENGINE_BTN_FLIP;
            else if (ev.key.key == SDLK_P)
                b |= ENGINE_BTN_PAL;
        }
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
