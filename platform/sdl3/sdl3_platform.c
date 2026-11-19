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
#include "nuklear_debug.h"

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
    sdl3_debug *debug;     /* Nuklear overlay, NULL when unavailable */
    int shot_frame;        /* ENGINE_SDL_SCREENSHOT frame counter */
} sdl3_state;

static int sdl3_window_init(engine_platform *p, int w, int h)
{
    sdl3_state *s = (sdl3_state *)p->priv;
    const SDL_DisplayMode *mode;
    const char *scale_mode;
    int win_w = w * 4, win_h = h * 4; /* 1280x800 default */

    /* Pick a high-resolution window that fits the display. The game stays a
     * 320x200 texture scaled into it; the debug UI uses native pixels. */
    mode = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay());
    if (mode) {
        int max_w = mode->w * 9 / 10;
        int max_h = mode->h * 9 / 10;
        if (win_w > max_w || win_h > max_h) {
            int scale = 2;
            while (scale < 6 && w * (scale + 1) <= max_w &&
                   h * (scale + 1) <= max_h)
                scale++;
            win_w = w * scale;
            win_h = h * scale;
        }
    }
    {
        Uint32 flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
        /* ENGINE_SDL_HIDDEN: create the window unmapped (CI and video-driver
         * checks; the game still runs and renders offscreen) */
        if (getenv("ENGINE_SDL_HIDDEN"))
            flags |= SDL_WINDOW_HIDDEN;
        s->win = SDL_CreateWindow("DarkSun", win_w, win_h, flags);
    }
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
    {
        int v = SDL_GetVersion();
        fprintf(stderr, "sdl3: SDL %d.%d.%d, video %s, renderer %s\n",
                SDL_VERSIONNUM_MAJOR(v), SDL_VERSIONNUM_MINOR(v),
                SDL_VERSIONNUM_MICRO(v), SDL_GetCurrentVideoDriver(),
                SDL_GetRendererName(s->ren));
    }
    /* No logical presentation: that would scale the debug font and blur it.
     * The game texture is drawn into an integer-scaled, centred rectangle;
     * Nuklear draws in the window's native output pixels. */
    s->tex = SDL_CreateTexture(s->ren, SDL_PIXELFORMAT_XRGB8888,
                               SDL_TEXTUREACCESS_STREAMING, w, h);
    if (!s->tex)
        return -1;
    /* the game draws its own software cursor (the original's arrow/sword/eye
     * sprites), so hide the OS pointer over the play field */
    SDL_HideCursor();
    scale_mode = getenv("ENGINE_GAME_SCALE");
    SDL_SetTextureScaleMode(s->tex,
                            (scale_mode && strcmp(scale_mode, "linear") == 0)
                                ? SDL_SCALEMODE_LINEAR
                                : SDL_SCALEMODE_NEAREST);
    s->argb = (uint32_t *)malloc((size_t)w * (size_t)h * 4);
    if (!s->argb)
        return -1;
    s->debug = sdl3_debug_create(s->ren, win_w, win_h);
    if (!s->debug)
        fprintf(stderr, "sdl3: debug overlay unavailable (Nuklear)\n");
    return 0;
}

static void sdl3_window_teardown(engine_platform *p)
{
    sdl3_state *s = (sdl3_state *)p->priv;
    if (!s)
        return;
    if (s->debug) {
        sdl3_debug_destroy(s->debug);
        s->debug = NULL;
    }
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
    /* Let SDL pick the session's driver (Wayland first, X11 under XWayland).
     * SDL before 3.4.18 could not create any renderer on this Wayland/Mesa
     * stack (EGL "Could not get EGL display", Vulkan init failure, and its
     * software renderer has no Wayland window support), which is why the
     * old default was x11. A build that is still linked to the stale SDL
     * keeps that behaviour; from 3.4.18 the Wayland renderers work. If the
     * window or renderer still fails, sdl3_window_init's error path below
     * retries once with X11 (unless the user pinned SDL_VIDEODRIVER). */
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
    int out_w = w, out_h = h, scale, dst_w, dst_h;
    SDL_FRect dst;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            uint8_t idx = frame8[y * pitch + x];
            s->argb[y * w + x] =
                0xFF000000u | ((uint32_t)s->pal.r[idx] << 16) |
                ((uint32_t)s->pal.g[idx] << 8) | (uint32_t)s->pal.b[idx];
        }
    SDL_UpdateTexture(s->tex, NULL, s->argb, (int)(sizeof(uint32_t) * (size_t)w));
    SDL_GetRenderOutputSize(s->ren, &out_w, &out_h);
    if (out_w <= 0)
        out_w = w;
    if (out_h <= 0)
        out_h = h;
    /* integer nearest scaling keeps the 320x200 game crisp; the remaining
     * area stays black (letterbox) */
    scale = out_w / w;
    if (out_h / h < scale)
        scale = out_h / h;
    if (scale < 1)
        scale = 1;
    dst_w = w * scale;
    dst_h = h * scale;
    dst.x = (float)(out_w - dst_w) / 2.0f;
    dst.y = (float)(out_h - dst_h) / 2.0f;
    dst.w = (float)dst_w;
    dst.h = (float)dst_h;
    SDL_SetRenderDrawColor(s->ren, 0, 0, 0, 255);
    SDL_RenderClear(s->ren);
    SDL_RenderTexture(s->ren, s->tex, NULL, &dst);
    if (p->debug && p->debug->open && s->debug)
        sdl3_debug_draw(s->debug, p->debug, out_w, out_h);
    {
        /* development aid: ENGINE_SDL_SCREENSHOT=out.bmp saves one frame
         * (after the game and the debug overlay are drawn) */
        const char *shot = getenv("ENGINE_SDL_SCREENSHOT");
        if (shot && s->shot_frame == 3) {
            SDL_Surface *surf = SDL_RenderReadPixels(s->ren, NULL);
            if (surf) {
                SDL_SaveBMP(surf, shot);
                SDL_DestroySurface(surf);
            }
        }
        s->shot_frame++;
    }
    SDL_RenderPresent(s->ren);
}

static void sdl3_palette(engine_platform *p, const engine_palette *pal)
{
    sdl3_state *s = (sdl3_state *)p->priv;
    s->pal = *pal;
}

/* Map a window-space pointer position into the game's logical framebuffer.
 * Returns 0 when the pointer is outside the integer-scaled game rectangle. */
static int sdl3_map_pointer(engine_platform *p, float x, float y, int *mx,
                            int *my)
{
    sdl3_state *s = (sdl3_state *)p->priv;
    int out_w, out_h, scale, dst_w, dst_h;
    float ox, oy;
    SDL_GetRenderOutputSize(s->ren, &out_w, &out_h);
    scale = out_w / p->frame_w;
    if (out_h / p->frame_h < scale)
        scale = out_h / p->frame_h;
    if (scale < 1)
        scale = 1;
    dst_w = p->frame_w * scale;
    dst_h = p->frame_h * scale;
    ox = (float)(out_w - dst_w) / 2.0f;
    oy = (float)(out_h - dst_h) / 2.0f;
    if (x < ox || x >= ox + dst_w || y < oy || y >= oy + dst_h)
        return 0;
    *mx = (int)(x - ox) / scale;
    *my = (int)(y - oy) / scale;
    if (*mx < 0)
        *mx = 0;
    if (*my < 0)
        *my = 0;
    if (*mx >= p->frame_w)
        *mx = p->frame_w - 1;
    if (*my >= p->frame_h)
        *my = p->frame_h - 1;
    return 1;
}

static void sdl3_poll(engine_platform *p, engine_input *out)
{
    SDL_Event ev;
    sdl3_state *s = (sdl3_state *)p->priv;
    uint32_t b = out->buttons & ENGINE_BTN_QUIT;
    int have_mouse = out->mouse_x || out->mouse_y;
    out->mouse_clicked = 0;
    out->mouse_right_clicked = 0;
    if (!have_mouse) {
        out->mouse_x = p->frame_w / 2;
        out->mouse_y = p->frame_h / 2;
    }
    while (SDL_PollEvent(&ev)) {
        if (ev.type == SDL_EVENT_QUIT)
            b |= ENGINE_BTN_QUIT;
        else if (ev.type == SDL_EVENT_MOUSE_MOTION) {
            int mx, my;
            SDL_ConvertEventToRenderCoordinates(s->ren, &ev);
            if (sdl3_map_pointer(p, ev.motion.x, ev.motion.y, &mx, &my)) {
                out->mouse_x = mx;
                out->mouse_y = my;
            }
        } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                   (ev.button.button == SDL_BUTTON_LEFT ||
                    ev.button.button == SDL_BUTTON_RIGHT)) {
            int mx, my;
            SDL_ConvertEventToRenderCoordinates(s->ren, &ev);
            if (sdl3_map_pointer(p, ev.button.x, ev.button.y, &mx, &my)) {
                out->mouse_x = mx;
                out->mouse_y = my;
                if (ev.button.button == SDL_BUTTON_LEFT)
                    out->mouse_clicked = 1;
                else
                    out->mouse_right_clicked = 1;
            }
        }
        else if (ev.type == SDL_EVENT_KEY_DOWN) {
            if (ev.key.key == SDLK_ESCAPE)
                b |= ENGINE_BTN_CANCEL; /* window close is the quit path */
            else if (ev.key.key == SDLK_UP)
                b |= ENGINE_BTN_UP;
            else if (ev.key.key == SDLK_DOWN)
                b |= ENGINE_BTN_DOWN;
            else if (ev.key.key == SDLK_LEFT)
                b |= ENGINE_BTN_LEFT;
            else if (ev.key.key == SDLK_RIGHT)
                b |= ENGINE_BTN_RIGHT;
            else if (ev.key.key == SDLK_RETURN ||
                     ev.key.key == SDLK_KP_ENTER ||
                     ev.key.key == SDLK_SPACE)
                b |= ENGINE_BTN_CONFIRM;
            else if (ev.key.key == SDLK_F)
                b |= ENGINE_BTN_FLIP;
            else if (ev.key.key == SDLK_P)
                b |= ENGINE_BTN_PAL;
            else if (ev.key.key == SDLK_F1 || ev.key.key == SDLK_GRAVE)
                b |= ENGINE_BTN_DEBUG;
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
    if (s->debug) {
        sdl3_debug_destroy(s->debug);
        s->debug = NULL;
    }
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
