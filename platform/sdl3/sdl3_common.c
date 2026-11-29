/* sdl3_common.c — SDL initialisation, window, input and backend dispatch.
 *
 * video_init tries the requested path (SDLY_GPU_AUTO starts with the GPU and
 * falls back to SDL_Renderer), and retries once on X11 when the session's
 * driver cannot create a window/backend. The backend modules only own their
 * own resources; the window and palette live here.
 */
#include "sdl3_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int sdl3_window_create(engine_platform *p)
{
    sdl3_state *s = (sdl3_state *)p->priv;
    const SDL_DisplayMode *mode;
    const char *size = getenv("ENGINE_SDL_SIZE");
    int cw = p->canvas_w > 0 ? p->canvas_w : p->frame_w;
    int ch = p->canvas_h > 0 ? p->canvas_h : p->frame_h;
    int win_w = cw * 4, win_h = ch * 4; /* widescreen canvas, 4x */
    int forced = 0;

    /* A forced size is used verbatim (and without the high-DPI flag) so
     * headless resize tests get an exact drawable size. */
    if (size && sscanf(size, "%dx%d", &win_w, &win_h) == 2 && win_w > 0 &&
        win_h > 0) {
        forced = 1;
    } else {
        win_w = cw * 4;
        win_h = ch * 4;
    }

    /* Pick a high-resolution window that fits the display. The UI canvas is
     * integer-scaled into it; the game viewport is centered inside. */
    mode = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay());
    if (!forced && mode) {
        int max_w = mode->w * 9 / 10;
        int max_h = mode->h * 9 / 10;
        if (win_w > max_w || win_h > max_h) {
            int scale = 2;
            while (scale < 4 && cw * (scale + 1) <= max_w &&
                   ch * (scale + 1) <= max_h)
                scale++;
            win_w = cw * scale;
            win_h = ch * scale;
        }
    }
    {
        Uint32 flags = SDL_WINDOW_RESIZABLE;
        if (!forced)
            flags |= SDL_WINDOW_HIGH_PIXEL_DENSITY;
        if (getenv("ENGINE_SDL_HIDDEN"))
            flags |= SDL_WINDOW_HIDDEN;
        s->win = SDL_CreateWindow("DarkSun", win_w, win_h, flags);
    }
    if (!s->win)
        return -1;
    s->win_w = win_w;
    s->win_h = win_h;
    SDL_HideCursor();
    return 0;
}

static int sdl3_try_session(engine_platform *p, char *reason,
                            size_t reason_size)
{
    sdl3_state *s = (sdl3_state *)p->priv;
    int gpu_mode = s->gpu_mode;

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO)) {
        snprintf(reason, reason_size, "SDL_Init failed: %s", SDL_GetError());
        return -1;
    }
    if (sdl3_window_create(p) != 0) {
        snprintf(reason, reason_size, "window: %s", SDL_GetError());
        SDL_Quit();
        return -1;
    }

    if (gpu_mode != SDL3_GPU_OFF) {
        if (sdl3_gpu_init(p) == 0) {
            s->path = SDL3_PATH_GPU;
            return 0;
        }
        snprintf(reason, reason_size, "%s", SDL_GetError());
        sdl3_gpu_shutdown(p);
        SDL_DestroyWindow(s->win);
        s->win = NULL;
        if (gpu_mode == SDL3_GPU_FORCE) {
            SDL_Quit();
            return -1;
        }
        fprintf(stderr, "sdl3: gpu init failed (%s); using the renderer\n",
                reason);
        if (sdl3_window_create(p) != 0) {
            snprintf(reason, reason_size, "window: %s", SDL_GetError());
            SDL_Quit();
            return -1;
        }
    }

    if (sdl3_renderer_init(p) == 0) {
        s->path = SDL3_PATH_RENDERER;
        return 0;
    }
    snprintf(reason, reason_size, "renderer: %s", SDL_GetError());
    sdl3_renderer_shutdown(p);
    SDL_DestroyWindow(s->win);
    s->win = NULL;
    SDL_Quit();
    return -1;
}

int sdl3_video_init(engine_platform *p, int w, int h, const engine_palette *pal)
{
    sdl3_state *s = (sdl3_state *)p->priv;
    const char *forced_driver = getenv("SDL_VIDEODRIVER");
    char reason[256] = "";
    int can_retry_x11;

    if (!s)
        return -1;
    p->frame_w = w;
    p->frame_h = h;
    if (pal) {
        s->pal = *pal;
        s->have_pal = 1;
    }
    if (sdl3_try_session(p, reason, sizeof(reason)) == 0)
        return 0;

    can_retry_x11 = (forced_driver == NULL) &&
                    SDL_GetCurrentVideoDriver() != NULL &&
                    strcmp(SDL_GetCurrentVideoDriver(), "x11") != 0 &&
                    getenv("DISPLAY") != NULL;
    if (!can_retry_x11) {
        fprintf(stderr, "sdl3: video init failed: %s\n", reason);
        return -1;
    }
    fprintf(stderr, "sdl3: video init failed (%s); retrying with X11\n",
            reason);
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "x11");
    if (sdl3_try_session(p, reason, sizeof(reason)) != 0) {
        fprintf(stderr, "sdl3: video init failed on X11: %s\n", reason);
        return -1;
    }
    return 0;
}

void sdl3_video_present(engine_platform *p, const uint8_t *frame8, int pitch)
{
    sdl3_state *s = (sdl3_state *)p->priv;
    if (!s)
        return;
    if (s->path == SDL3_PATH_GPU)
        sdl3_gpu_present(p, frame8, pitch);
    else
        sdl3_renderer_present(p, frame8, pitch);
}

void sdl3_video_present_wide(engine_platform *p, const uint8_t *frame8,
                             int pitch, int w, int h)
{
    sdl3_state *s = (sdl3_state *)p->priv;
    if (!s)
        return;
    if (s->path == SDL3_PATH_RENDERER)
        sdl3_renderer_present_wide(p, frame8, pitch, w, h);
}

void sdl3_palette_upload(engine_platform *p, const engine_palette *pal)
{
    sdl3_state *s = (sdl3_state *)p->priv;
    if (!s || !pal)
        return;
    s->pal = *pal;
    s->have_pal = 1;
    s->pal_dirty = 1;
}

void sdl3_output_size(sdl3_state *s, int *w, int *h)
{
    *w = 0;
    *h = 0;
    if (!s)
        return;
    if (s->ren) {
        SDL_GetRenderOutputSize(s->ren, w, h);
    } else if (s->win) {
        SDL_GetWindowSizeInPixels(s->win, w, h);
    }
}

int sdl3_video_game_scale(engine_platform *p)
{
    sdl3_state *s;
    int out_w, out_h, ux, uy, uw, uh, sc;
    if (!p || !(s = p->priv) || p->frame_w <= 0)
        return 0;
    sdl3_output_size(s, &out_w, &out_h);
    if (out_w <= 0 || out_h <= 0)
        return 0;
    sdl3_ui_rect(p, out_w, out_h, &ux, &uy, &uw, &uh, &sc);
    return sc;
}

int sdl3_screenshot_due(sdl3_state *s)
{
    const char *shot;
    const char *frame;
    unsigned want = 3;

    if (!s)
        return 0;
    shot = getenv("ENGINE_SDL_SCREENSHOT");
    if (!shot)
        return 0;
    frame = getenv("ENGINE_SDL_SCREENSHOT_FRAME");
    if (frame)
        want = (unsigned)strtoul(frame, NULL, 0);
    return (unsigned)s->shot_frame == want;
}

void sdl3_ui_rect(engine_platform *p, int out_w, int out_h, int *x, int *y,
                  int *w, int *h, int *scale)
{
    int cw = p->canvas_w > 0 ? p->canvas_w : p->frame_w;
    int ch = p->canvas_h > 0 ? p->canvas_h : p->frame_h;
    int sc;
    if (out_w <= 0)
        out_w = cw;
    if (out_h <= 0)
        out_h = ch;
    sc = out_w / cw;
    if (out_h / ch < sc)
        sc = out_h / ch;
    if (sc < 1)
        sc = 1;
    *w = cw * sc;
    *h = ch * sc;
    *x = (out_w - *w) / 2;
    *y = (out_h - *h) / 2;
    if (scale)
        *scale = sc;
}

void sdl3_game_rect(engine_platform *p, int out_w, int out_h, int *x, int *y,
                    int *w, int *h)
{
    int ux, uy, uw, uh, sc;
    int cw = p->canvas_w > 0 ? p->canvas_w : p->frame_w;
    int ch = p->canvas_h > 0 ? p->canvas_h : p->frame_h;
    sdl3_ui_rect(p, out_w, out_h, &ux, &uy, &uw, &uh, &sc);
    *w = p->frame_w * sc;
    *h = p->frame_h * sc;
    *x = ux + ((cw - p->frame_w) / 2) * sc;
    *y = uy + ((ch - p->frame_h) / 2) * sc;
}

/* Window-space event coordinates -> output pixels. The renderer path uses
 * SDL_ConvertEventToRenderCoordinates (which also handles logical
 * presentation); the GPU path has no renderer, so it scales window points by
 * the pixel density. */
static void event_output_pos(sdl3_state *s, SDL_Event *ev, float *x, float *y)
{
    int is_button = ev->type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
                    ev->type == SDL_EVENT_MOUSE_BUTTON_UP;
    if (s->ren) {
        SDL_ConvertEventToRenderCoordinates(s->ren, ev);
        *x = is_button ? ev->button.x : ev->motion.x;
        *y = is_button ? ev->button.y : ev->motion.y;
    } else if (s->win) {
        int ww = 0, wh = 0, pw = 0, ph = 0;
        SDL_GetWindowSize(s->win, &ww, &wh);
        SDL_GetWindowSizeInPixels(s->win, &pw, &ph);
        if (ww <= 0)
            ww = pw > 0 ? pw : 1;
        if (wh <= 0)
            wh = ph > 0 ? ph : 1;
        *x = (is_button ? ev->button.x : ev->motion.x) * (float)pw / (float)ww;
        *y = (is_button ? ev->button.y : ev->motion.y) * (float)ph / (float)wh;
    } else {
        *x = 0;
        *y = 0;
    }
}

static int sdl3_map_pointer(engine_platform *p, float x, float y, int *mx,
                            int *my, int *uix, int *uiy)
{
    sdl3_state *s = (sdl3_state *)p->priv;
    int out_w, out_h, ux, uy, uw, uh, sc, cw, ch;
    int vx, vy, vw, vh;
    sdl3_output_size(s, &out_w, &out_h);
    sdl3_ui_rect(p, out_w, out_h, &ux, &uy, &uw, &uh, &sc);
    if (x < ux || x >= ux + uw || y < uy || y >= uy + uh)
        return 0;
    *uix = (int)(x - ux) / sc;
    *uiy = (int)(y - uy) / sc;
    cw = p->canvas_w > 0 ? p->canvas_w : p->frame_w;
    ch = p->canvas_h > 0 ? p->canvas_h : p->frame_h;
    /* the game display rect may be taller than the canvas (4:3 crop) */
    vx = p->view_w > 0 ? p->view_x : (cw - p->frame_w) / 2;
    vy = p->view_h > 0 ? p->view_y : (ch - p->frame_h) / 2;
    vw = p->view_w > 0 ? p->view_w : p->frame_w;
    vh = p->view_h > 0 ? p->view_h : p->frame_h;
    *mx = (*uix - vx) * p->frame_w / vw;
    *my = (*uiy - vy) * p->frame_h / vh;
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

void sdl3_poll(engine_platform *p, engine_input *out)
{
    SDL_Event ev;
    uint32_t b = out->buttons & ENGINE_BTN_QUIT;
    int have_mouse = out->mouse_x || out->mouse_y;
    int cw = p->canvas_w > 0 ? p->canvas_w : p->frame_w;
    int ch = p->canvas_h > 0 ? p->canvas_h : p->frame_h;
    out->mouse_clicked = 0;
    out->mouse_right_clicked = 0;
    out->wheel = 0;
    if (!have_mouse) {
        out->mouse_x = p->frame_w / 2;
        out->mouse_y = p->frame_h / 2;
        out->mouse_ui_x = cw / 2;
        out->mouse_ui_y = ch / 2;
    }
    while (SDL_PollEvent(&ev)) {
        if (ev.type == SDL_EVENT_QUIT)
            b |= ENGINE_BTN_QUIT;
        else if (ev.type == SDL_EVENT_MOUSE_MOTION) {
            int mx, my, uix, uiy;
            float x, y;
            event_output_pos((sdl3_state *)p->priv, &ev, &x, &y);
            if (sdl3_map_pointer(p, x, y, &mx, &my, &uix, &uiy)) {
                out->mouse_x = mx;
                out->mouse_y = my;
                out->mouse_ui_x = uix;
                out->mouse_ui_y = uiy;
            }
        } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                   (ev.button.button == SDL_BUTTON_LEFT ||
                    ev.button.button == SDL_BUTTON_RIGHT)) {
            int mx, my, uix, uiy;
            float x, y;
            event_output_pos((sdl3_state *)p->priv, &ev, &x, &y);
            if (sdl3_map_pointer(p, x, y, &mx, &my, &uix, &uiy)) {
                out->mouse_x = mx;
                out->mouse_y = my;
                out->mouse_ui_x = uix;
                out->mouse_ui_y = uiy;
                if (ev.button.button == SDL_BUTTON_LEFT)
                    out->mouse_clicked = 1;
                else
                    out->mouse_right_clicked = 1;
            }
        } else if (ev.type == SDL_EVENT_MOUSE_WHEEL) {
            if (ev.wheel.y > 0.0f)
                out->wheel += 1;
            else if (ev.wheel.y < 0.0f)
                out->wheel -= 1;
        } else if (ev.type == SDL_EVENT_KEY_DOWN) {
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
            else if (ev.key.key == SDLK_RETURN || ev.key.key == SDLK_KP_ENTER ||
                     ev.key.key == SDLK_SPACE)
                b |= ENGINE_BTN_CONFIRM;
            else if (ev.key.key == SDLK_F)
                b |= ENGINE_BTN_FLIP;
            else if (ev.key.key == SDLK_P)
                b |= ENGINE_BTN_PAL;
            else if (ev.key.key == SDLK_F1 || ev.key.key == SDLK_GRAVE)
                b |= ENGINE_BTN_DEBUG;
            else if (ev.key.key == SDLK_I)
                b |= ENGINE_BTN_INVENTORY;
            else if (ev.key.key == SDLK_D)
                b |= ENGINE_BTN_DROP;
            else if (ev.key.key == SDLK_C)
                b |= ENGINE_BTN_PARTY;
            else if (ev.key.key == SDLK_S)
                b |= ENGINE_BTN_SPELLS;
            else if (ev.key.key == SDLK_K)
                b |= ENGINE_BTN_SKILLS;
            else if (ev.key.key == SDLK_PAGEUP)
                b |= ENGINE_BTN_PAGE_UP;
            else if (ev.key.key == SDLK_PAGEDOWN)
                b |= ENGINE_BTN_PAGE_DOWN;
        }
    }
    out->buttons_prev = out->buttons;
    out->buttons = b;
}

uint32_t sdl3_ticks(engine_platform *p)
{
    static uint32_t fixed;
    static int fixed_mode = -1;
    if (fixed_mode < 0)
        fixed_mode = getenv("ENGINE_SDL_FIXED_TICKS") != NULL;
    if (fixed_mode)
        return fixed += 16;
    (void)p;
    return SDL_GetTicks();
}

void sdl3_shutdown(engine_platform *p)
{
    sdl3_state *s = (sdl3_state *)p->priv;
    if (!s)
        return;
    if (s->path == SDL3_PATH_GPU)
        sdl3_gpu_shutdown(p);
    else
        sdl3_renderer_shutdown(p);
    if (s->win)
        SDL_DestroyWindow(s->win);
    free(s);
    p->priv = NULL;
    SDL_Quit();
}
