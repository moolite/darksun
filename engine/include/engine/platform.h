/* engine/platform.h — the seam between the portable core and a platform
 * backend (sdl3, null, amiga...). The app picks exactly one at link time. */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#ifndef ENGINE_PLATFORM_H
#define ENGINE_PLATFORM_H

#include <stdint.h>

/* 8-bit-per-channel RGB palette (core stores 6-bit DAC values scaled up). */
typedef struct engine_palette {
    uint8_t r[256], g[256], b[256];
} engine_palette;

enum {
    ENGINE_BTN_UP = 1 << 0,
    ENGINE_BTN_DOWN = 1 << 1,
    ENGINE_BTN_LEFT = 1 << 2,
    ENGINE_BTN_RIGHT = 1 << 3,
    ENGINE_BTN_CONFIRM = 1 << 4,
    ENGINE_BTN_CANCEL = 1 << 5,
    ENGINE_BTN_QUIT = 1 << 6,       /* window close / Esc */
    ENGINE_BTN_FLIP = 1 << 7,       /* F: toggle vertical flip */
    ENGINE_BTN_PAL = 1 << 8,        /* P: cycle palette */
    ENGINE_BTN_DEBUG = 1 << 9,      /* F1 / `: toggle the debug console */
    ENGINE_BTN_INVENTORY = 1 << 10, /* I: toggle the inventory */
    ENGINE_BTN_DROP = 1 << 11,      /* D: drop the selected inventory item */
    ENGINE_BTN_PARTY = 1 << 12,     /* C: toggle the party/character view */
    ENGINE_BTN_PAGE_UP = 1 << 13,   /* PageUp: scroll the active detail page */
    ENGINE_BTN_PAGE_DOWN = 1 << 14, /* PageDown */
    ENGINE_BTN_SPELLS = 1 << 15,    /* S: party sheet/stats page switch */
    ENGINE_BTN_SKILLS = 1 << 16,    /* K: party skills/stats page switch */
};

typedef struct engine_input {
    uint32_t buttons; /* ENGINE_BTN_* */
    uint32_t buttons_prev;
    int mouse_x, mouse_y;       /* game-frame coordinates (320x200) */
    int mouse_ui_x, mouse_ui_y; /* widescreen UI canvas coordinates */
    int mouse_clicked;          /* primary button pressed this poll */
    int mouse_right_clicked;    /* secondary button pressed this poll */
    int wheel; /* notches this poll: +1 away from the user (scroll up) */
} engine_input;

typedef struct engine_platform engine_platform;

/* Forward-declared so the core does not include the UI headers through this
 * seam (ui.h includes platform.h). */
struct ui_cmd_list;
struct gpl_font;

/* The shell layer: a palette-indexed display list plus the text style it was
 * built with. Backends that can draw it natively (SDL_GPU) take it through
 * video_present_ex; the others leave supports_ui_layer at 0 and the app
 * replays it into the indexed frame with ui_cmd_render(). */
typedef struct engine_ui_layer {
    const struct ui_cmd_list *cmds;
    const struct gpl_font *body_font;
    const struct gpl_font *title_font;
    int text_scale_n, text_scale_d;
    int canvas_w, canvas_h; /* UI layout canvas (ui units) */
    int zoom;               /* ui units per game pixel (0 -> 1) */
    int line_height;        /* body line step, for embedded newlines */
    uint8_t text_shade;     /* palette index for the font's 0x14 tone */
    uint8_t text_outline;   /* palette index, or 0xFF for no outline */
} engine_ui_layer;

struct engine_platform {
    const char *name;
    /* video: engine renders an 8-bit paletted frame, platform presents it */
    int (*video_init)(engine_platform *p, int w, int h,
                      const engine_palette *pal);
    void (*video_present)(engine_platform *p, const uint8_t *frame8, int pitch);
    /* Optional: present an already-composed widescreen indexed frame (the
     * game viewport plus the shell side chrome). Used by the renderer/null
     * paths; the GPU path takes video_present_ex instead. */
    void (*video_present_wide)(engine_platform *p, const uint8_t *frame8,
                               int pitch, int w, int h);
    /* Optional: compose the shell layer over the frame in one present.
     * Only called when supports_ui_layer is set. */
    int supports_ui_layer;
    void (*video_present_ex)(engine_platform *p, const uint8_t *frame8,
                             int pitch, const engine_ui_layer *layer);
    /* Optional: integer scale of the game rect in the window (0 = unknown).
     * A UI layer whose canvas is finer than the game frame (ui_zoom) needs
     * a scale divisible by that zoom; the app picks the effective zoom
     * from this on every frame so a window resize cannot hide the UI. */
    int (*video_game_scale)(engine_platform *p);
    void (*palette_upload)(engine_platform *p, const engine_palette *pal);
    /* input */
    void (*input_poll)(engine_platform *p, engine_input *out);
    /* audio: platform pulls samples from a core-owned mixer (later) */
    int (*audio_init)(engine_platform *p, int rate, int channels);
    uint32_t (*ticks_ms)(engine_platform *p);
    void (*shutdown)(engine_platform *p);
    /* internal state of the backend */
    void *priv;
    int frame_w, frame_h;
    /* widescreen UI canvas in game pixels; 0 = the game frame. The app sets
     * these before video_init. The game frame is centered inside it. */
    int canvas_w, canvas_h;
    /* The game display rect inside the canvas, in canvas cells. It may
     * extend past the canvas when the world is cropped (the DOS 4:3 aspect
     * makes the 320x200 frame 320x240). Pointer mapping divides this rect by
     * frame_w/frame_h; 0 size = the frame centered in the canvas. */
    int view_x, view_y, view_w, view_h;
};

/* engine_palette from raw 6-bit DAC triplets (768 bytes, as stored in the
 * data files). */
void engine_palette_from_dac6(engine_palette *out, const uint8_t *dac6);

#endif
