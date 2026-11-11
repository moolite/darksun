/* main.c — DarkSun app entry: picks a platform backend, owns the two arenas,
 * runs the frame loop. M0: renders a test pattern, quits on QUIT. */
#include "engine/engine.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GAME_ARENA_BYTES (32u * 1024u * 1024u)
#define SCRATCH_ARENA_BYTES (8u * 1024u * 1024u)
#define FRAME_W 320
#define FRAME_H 200

extern engine_platform *engine_platform_null(void);
#ifdef WITH_SDL3
extern engine_platform *engine_platform_sdl3(void);
#endif

static int frame_render(uint8_t *frame, int pitch, uint32_t tick,
                        const engine_palette *pal)
{
    /* M0 test pattern: palette stripes + a moving band. Real rendering
     * arrives with the GFF/region modules. */
    int x, y;
    for (y = 0; y < FRAME_H; y++)
        for (x = 0; x < FRAME_W; x++) {
            uint8_t idx;
            if (y < 8)
                idx = (uint8_t)x;              /* palette ramp row */
            else
                idx = (uint8_t)(((x / 8) + (y / 8) + (tick / 100)) & 0xFF);
            frame[y * pitch + x] = idx;
        }
    (void)pal;
    return 0;
}

int main(int argc, char **argv)
{
    engine_platform *plat = NULL;
    engine_arena *game, *scratch;
    engine_palette pal;
    uint8_t *frame;
    int i, rc = 1;
    const char *backend = "sdl3";

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-p") == 0 && i + 1 < argc)
            backend = argv[++i];
    }

    if (strcmp(backend, "null") == 0)
        plat = engine_platform_null();
#ifdef WITH_SDL3
    else if (strcmp(backend, "sdl3") == 0)
        plat = engine_platform_sdl3();
#endif
    if (!plat) {
        fprintf(stderr, "unknown platform '%s'\n", backend);
        return 2;
    }

    game = engine_arena_create(GAME_ARENA_BYTES);
    scratch = engine_arena_create(SCRATCH_ARENA_BYTES);
    if (!game || !scratch) {
        fprintf(stderr, "arena creation failed\n");
        return 2;
    }

    memset(&pal, 0, sizeof(pal));
    /* default gray ramp so the test pattern is visible */
    for (i = 0; i < 256; i++)
        pal.r[i] = pal.g[i] = pal.b[i] = (uint8_t)i;

    if (plat->video_init(plat, FRAME_W, FRAME_H, &pal) != 0) {
        fprintf(stderr, "video init failed\n");
        return 2;
    }

    frame = (uint8_t *)engine_arena_alloc(scratch, (size_t)FRAME_W * FRAME_H,
                                          16);
    if (!frame) {
        fprintf(stderr, "frame alloc failed\n");
        return 2;
    }

    while (1) {
        engine_input input;
        uint32_t tick;
        plat->input_poll(plat, &input);
        if (input.buttons & ENGINE_BTN_QUIT)
            break;
        tick = plat->ticks_ms(plat);
        frame_render(frame, FRAME_W, tick, &pal);
        plat->video_present(plat, frame, FRAME_W);
        /* pacing: null backend has no real ticks, don't spin forever */
        if (plat->ticks_ms(plat) - tick < 16) {
            /* busy wait is fine for M0; platform sleep hook comes later */
        }
    }

    plat->shutdown(plat);
    printf("game arena highwater: %zu bytes\n",
           engine_arena_highwater(game));
    engine_arena_destroy(scratch);
    engine_arena_destroy(game);
    rc = 0;
    return rc;
}
