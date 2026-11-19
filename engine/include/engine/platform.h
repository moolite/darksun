/* engine/platform.h — the seam between the portable core and a platform
 * backend (sdl3, null, amiga...). The app picks exactly one at link time. */
#ifndef ENGINE_PLATFORM_H
#define ENGINE_PLATFORM_H

#include <stdint.h>

#include "engine/debug.h"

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
    ENGINE_BTN_QUIT = 1 << 6, /* window close / Esc */
    ENGINE_BTN_FLIP = 1 << 7, /* F: toggle vertical flip */
    ENGINE_BTN_PAL = 1 << 8,  /* P: cycle palette */
    ENGINE_BTN_DEBUG = 1 << 9, /* F1 / `: toggle the debug console */
};

typedef struct engine_input {
    uint32_t buttons;     /* ENGINE_BTN_* */
    uint32_t buttons_prev;
    int mouse_x, mouse_y; /* logical framebuffer coordinates */
    int mouse_clicked;    /* primary button pressed this poll */
    int mouse_right_clicked; /* secondary button pressed this poll */
} engine_input;

typedef struct engine_platform engine_platform;

struct engine_platform {
    const char *name;
    /* video: engine renders an 8-bit paletted frame, platform presents it */
    int (*video_init)(engine_platform *p, int w, int h,
                      const engine_palette *pal);
    void (*video_present)(engine_platform *p, const uint8_t *frame8,
                          int pitch);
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
    /* app-filled debug snapshot; platforms may draw it (SDL3/Nuklear) */
    const engine_debug *debug;
};

/* engine_palette from raw 6-bit DAC triplets (768 bytes, as stored in the
 * data files). */
void engine_palette_from_dac6(engine_palette *out, const uint8_t *dac6);

#endif
