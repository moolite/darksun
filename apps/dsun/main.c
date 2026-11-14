/* main.c — DarkSun app entry. M3: region viewport with arrow-key scrolling.
 *
 * Usage: dsun [-p null|sdl3] [-d DATADIR] [-r REGION_HEX] [-P PAL_ID]
 *             [--ppm OUT]
 * Defaults: -p sdl3, DATADIR=~/Games/DOS/DarkSun/SL/data, region 2, CPAL 300. */
#include "context.h"
#include "engine/engine.h"
#include "engine/map.h"
#include "engine/res.h"
#include "engine/save.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GAME_ARENA_BYTES (256u * 1024u * 1024u)
#define SCRATCH_ARENA_BYTES (8u * 1024u * 1024u)
#define FRAME_W 320
#define FRAME_H 200
#define SCROLL_STEP 2 /* tiles per key press */

extern engine_platform *engine_platform_null(void);
#ifdef WITH_SDL3
extern engine_platform *engine_platform_sdl3(void);
#endif

static void frame_pattern(uint8_t *frame, int pitch)
{
    int x, y;
    for (y = 0; y < FRAME_H; y++)
        for (x = 0; x < FRAME_W; x++)
            frame[y * pitch + x] = (uint8_t)((x / 8 + y / 8) & 0xFF);
}

int main(int argc, char **argv)
{
    engine_platform *plat = NULL;
    engine_arena *game, *scratch;
    dsun_region_view *view = NULL;
    gpl_world *world = NULL;
    dsun_context_stack ctx;
    engine_palette pal;
    uint8_t *frame;
    char datadir[512];
    const char *backend = "sdl3";
    const char *datadir_in = "~/Games/DOS/DarkSun/SL/data";
    int region = 2, pal_id = 300, i, have_region = 0;
    int vx = 0, vy = 0;
    uint32_t last_ticks = 0, now;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-p") == 0 && i + 1 < argc)
            backend = argv[++i];
        else if (strcmp(argv[i], "-d") == 0 && i + 1 < argc)
            datadir_in = argv[++i];
        else if (strcmp(argv[i], "-r") == 0 && i + 1 < argc) {
            region = (int)strtol(argv[++i], NULL, 16);
        }
        else if (strcmp(argv[i], "-P") == 0 && i + 1 < argc)
            pal_id = (int)strtol(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--ppm") == 0 && i + 1 < argc)
            setenv("ENGINE_NULL_OUT", argv[++i], 1);
    }

    if (datadir_in[0] == '~') {
        const char *home = getenv("HOME");
        snprintf(datadir, sizeof(datadir), "%s%s", home ? home : "",
                 datadir_in + 1);
    } else {
        snprintf(datadir, sizeof(datadir), "%s", datadir_in);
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

    /* region */
    {
        char rgnp[512], resp[512], gplp[512], objp[512];
        view = (dsun_region_view *)engine_arena_alloc(game, sizeof(*view), 8);
        snprintf(rgnp, sizeof(rgnp), "%s/RGN%02X.GFF", datadir,
                 (unsigned)region);
        snprintf(resp, sizeof(resp), "%s/RESOURCE.GFF", datadir);
        snprintf(gplp, sizeof(gplp), "%s/GPLDATA.GFF", datadir);
        snprintf(objp, sizeof(objp), "%s/SEGOBJEX.GFF", datadir);
        if (!view || region_view_init(view, game, rgnp, resp, gplp, objp) != 0) {
            fprintf(stderr, "region load failed; showing test pattern\n");
            view = NULL;
        }
    }

    /* world: region -> gpl_world (GMAP grid, ETAB objects, party) */
    if (view) {
        int nobjects;
        world = gpl_world_create(game, 112, 112); /* GMAP grid */
        nobjects = world ? region_view_world_fill(view, world) : -1;
        if (nobjects < 0) {
            fprintf(stderr, "world fill failed\n");
            world = NULL;
        } else {
            fprintf(stderr, "dsun: region %d: %d objects\n",
                    view->region_number, nobjects);
        }
    }

    /* active party from the save (DARKRUN.GFF); the pre-save placeholder has
     * no SAVE/5 block and yields 0 */
    if (world) {
        char savep[512];
        gff_file *save;
        int nparty;
        snprintf(savep, sizeof(savep), "%s/DARKRUN.GFF", datadir);
        save = gff_open(game, savep);
        if (save && gff_index_chunks(save) >= 0) {
            nparty = ds1_party_load(save, world);
            if (nparty < 0) {
                fprintf(stderr, "dsun: party load failed\n");
            } else {
                fprintf(stderr, "dsun: party: %d members\n", nparty);
            }
        }
    }

    /* the app starts in exploration until a script pushes another context */
    dsun_context_init(&ctx);
    dsun_context_enter(&ctx, DSUN_CTX_EXPLORATION, -1, 0);

    /* palette: region PAL (DS2) else RESOURCE CPAL[pal_id] (DS1) */
    if (view && res_palette_load_id(view->rgn, view->res, "CPAL", pal_id,
                                    &pal) == 0)
        have_region = 1;
    else if (view && res_palette_load(view->rgn, view->res, &pal) == 0)
        have_region = 1;

    if (plat->video_init(plat, FRAME_W, FRAME_H, have_region ? &pal : NULL) != 0) {
        fprintf(stderr, "video init failed\n");
        return 2;
    }
    if (have_region)
        plat->palette_upload(plat, &pal);

    frame = (uint8_t *)engine_arena_alloc(scratch, (size_t)FRAME_W * FRAME_H, 16);
    if (!frame)
        return 2;
    memset(frame, 0, (size_t)FRAME_W * FRAME_H);

    while (1) {
        engine_input input;
        plat->input_poll(plat, &input);
        if (input.buttons & ENGINE_BTN_QUIT)
            break;
        /* the context stack owns input routing and world ticking */
        if (input.buttons & ENGINE_BTN_CONFIRM)
            dsun_context_input(&ctx, NULL, UI_KEY_ENTER);
        else if (input.buttons & ENGINE_BTN_CANCEL)
            dsun_context_input(&ctx, NULL, UI_KEY_ESC);
        dsun_context_tick(&ctx, world);
        if (input.buttons & ENGINE_BTN_LEFT)
            vx = vx > SCROLL_STEP ? vx - SCROLL_STEP : 0;
        if (input.buttons & ENGINE_BTN_UP)
            vy = vy > SCROLL_STEP ? vy - SCROLL_STEP : 0;
        if (input.buttons & ENGINE_BTN_RIGHT)
            vx += SCROLL_STEP;
        if (input.buttons & ENGINE_BTN_DOWN)
            vy += SCROLL_STEP;
        if (vx > MAP_W - FRAME_W / TILE)
            vx = MAP_W - FRAME_W / TILE;
        if (vy > MAP_H - FRAME_H / TILE)
            vy = MAP_H - FRAME_H / TILE;
        if (vx < 0)
            vx = 0;
        if (vy < 0)
            vy = 0;

        if (have_region)
            region_view_render(view, frame, FRAME_W, FRAME_H, vx, vy);
        else
            frame_pattern(frame, FRAME_W);
        plat->video_present(plat, frame, FRAME_W);

        /* frame pacing (no sleep hook yet; platforms with real ticks spin) */
        do {
            now = plat->ticks_ms(plat);
        } while (now != last_ticks && now - last_ticks < 16);
        last_ticks = now;
    }

    plat->shutdown(plat);
    printf("game arena highwater: %zu bytes\n", engine_arena_highwater(game));
    engine_arena_destroy(scratch);
    engine_arena_destroy(game);
    return 0;
}
