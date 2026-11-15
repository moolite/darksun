/* main.c — DarkSun app entry. M3: region viewport with arrow-key scrolling.
 *
 * Usage: dsun [-p null|sdl3] [-d DATADIR] [-r REGION_HEX] [-P PAL_ID]
 *             [-x CHUNK[,ENTRY]] [--ppm OUT]
 * Defaults: -p sdl3, DATADIR=~/Games/DOS/DarkSun/SL/data, region 2, CPAL 300.
 *
 * With -x the app enters a dialogue context and runs that GPL chunk (entry
 * defaults to 1, the usual body offset); text/menu/input panels come from the
 * gpl_ui bridge, requests reach the world arms and their screens, and the
 * context is stepped on the script's result. */
#include "context.h"
#include "engine/engine.h"
#include "engine/field.h"
#include "engine/gplui.h"
#include "engine/gplvm.h"
#include "engine/map.h"
#include "engine/res.h"
#include "engine/save.h"
#include "engine/ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GAME_ARENA_BYTES (256u * 1024u * 1024u)
#define SCRATCH_ARENA_BYTES (8u * 1024u * 1024u)
#define FRAME_W 320
#define FRAME_H 200
#define SCROLL_STEP 2 /* tiles per key press */

/* Request screens: the app's request callback shows the routed screen and
 * then runs the native arm. The bridge is a single instance per process. */
static gpl_ui *APP_UI;
static gpl_world *APP_WORLD;
static long (*APP_ORIG_REQUEST)(void *ud, int code, int32_t object, long a2,
                               long a3);

static long app_request(void *ud, int code, int32_t object, long a2, long a3)
{
    if (APP_UI) {
        int game = (APP_WORLD && APP_WORLD->game == 2) ? GPL_UI_GAME_DS2
                                                       : GPL_UI_GAME_DS1;
        gpl_ui_request_show_code(APP_UI, game, code, object, a2, a3);
    }
    return APP_ORIG_REQUEST ? APP_ORIG_REQUEST(ud, code, object, a2, a3) : 0;
}

/* Field reads are counted so the resolver's use is observable in a run. */
static long field_reads;

static long app_field(void *ud, unsigned object, const uint8_t *fields,
                      int depth, long pc)
{
    field_reads++;
    return dsun_field_resolve(ud, object, fields, depth, pc);
}

/* Start a triggered script in a dialogue context; the main loop runs it. */
static void trigger_start(dsun_context_stack *ctx, long chunk, size_t entry,
                          const char *what)
{
    if (dsun_context_enter(ctx, DSUN_CTX_DIALOGUE, chunk, entry) == 0)
        fprintf(stderr, "dsun: context stack full, %s dropped\n", what);
    else
        fprintf(stderr, "dsun: %s -> chunk %ld entry %zu\n", what, chunk,
                entry);
}

/* Area triggers on the tile the main character just entered: move
 * (0x68/0x6A) and door (0x69/0x6B) variants. */
static void dispatch_area(dsun_context_stack *ctx, gpl_vm *vm, int x, int y)
{
    static const unsigned kinds[] = {0x68, 0x69, 0x6A, 0x6B};
    size_t i;
    for (i = 0; i < sizeof(kinds) / sizeof(kinds[0]); i++) {
        const gpl_trigger *t = gpl_vm_find_area_trigger(vm, kinds[i], x, y);
        if (t) {
            trigger_start(ctx, t->chunk, t->entry, "area trigger");
            return;
        }
    }
}

/* Entity triggers on the object under the main character, tried in the order
 * talk, use, pickup, look. */
static int dispatch_entity(dsun_context_stack *ctx, gpl_vm *vm, gpl_world *w,
                           const gpl_object *mainobj)
{
    static const unsigned kinds[] = {0x6E, 0x6D, 0x6C, 0x66};
    static const char *const names[] = {"talk", "use", "pickup", "look"};
    int32_t target;
    size_t i;
    if (!mainobj || !vm || !w)
        return 0;
    target = gpl_world_object_at(w, mainobj->x, mainobj->y, mainobj->id);
    if (target == 0)
        return 0;
    for (i = 0; i < sizeof(kinds) / sizeof(kinds[0]); i++) {
        const gpl_trigger *t = gpl_vm_find_object_trigger(vm, kinds[i], target);
        if (t) {
            trigger_start(ctx, t->chunk, t->entry, names[i]);
            return 1;
        }
    }
    return 0;
}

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
    gpl_host host;
    gpl_vm *vm = NULL;
    gpl_ui gui;
    ui ui_ctx;
    dsun_fields field_ctx;
    int have_vm = 0;
    long active_script = -1;
    size_t active_entry = 0;
    int script_suspended = 0;
    int script_chunk = -1, script_entry = 1;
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
        else if (strcmp(argv[i], "-x") == 0 && i + 1 < argc) {
            char *spec = argv[++i];
            char *comma = strchr(spec, ',');
            script_chunk = (int)strtol(spec, NULL, 0);
            if (comma)
                script_entry = (int)strtol(comma + 1, NULL, 0);
        }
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
        world = gpl_world_create(game, MAP_W, MAP_H); /* 128x98 map */
        nobjects = world ? region_view_world_fill(view, world) : -1;
        if (nobjects < 0) {
            fprintf(stderr, "world fill failed\n");
            world = NULL;
        } else {
            fprintf(stderr, "dsun: region %d: %d objects\n",
                    view->region_number, nobjects);
            fprintf(stderr, "dsun: assets: %d tiles, %d walls, %d sprites\n",
                    view->ntile, view->nwall, view->nsprites);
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
                gpl_party_member *mainp = gpl_world_main(world);
                fprintf(stderr, "dsun: party: %d members (main: %s)\n",
                        nparty, mainp ? mainp->name : "none");
            }
        }
    }

    /* The save does not (yet) record the party's map position: start on a
     * walkable floor tile near the map centre instead of the corner. */
    if (view && world) {
        gpl_party_member *mp = gpl_world_main(world);
        gpl_object *mo = mp ? gpl_world_find_object(world, mp->object) : NULL;
        int sx, sy;
        if (mo && region_view_find_spawn(view, world, &sx, &sy)) {
            mo->x = sx;
            mo->y = sy;
            fprintf(stderr, "dsun: party spawn: (%d,%d)\n", sx, sy);
        }
    }

    /* the app starts in exploration until a script pushes another context */
    dsun_context_init(&ctx);
    dsun_context_enter(&ctx, DSUN_CTX_EXPLORATION, -1, 0);

    /* palette: region PAL, GPLDATA PAL/<region>, then CPAL[pal_id] */
    if (view && region_view_palette(view, pal_id, &pal) == 0) {
        const char *src = "CPAL";
        if (gff_find(view->rgn, "PAL", 0))
            src = "region PAL";
        else if (view->gpl && gff_find(view->gpl, "PAL", view->region_number))
            src = "GPLDATA PAL/<region>";
        have_region = 1;
        fprintf(stderr, "dsun: palette: %s\n", src);
    }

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

    /* UI + VM: the bridge owns the VM callbacks, the app drives the panels */
    ui_init(&ui_ctx, frame, FRAME_W, FRAME_H, FRAME_W);
    if (view && world) {
        gpl_world_host_init(&host, world);
        world->game = 1; /* DS1 request numbering for the SL data */
        APP_ORIG_REQUEST = host.request;
        host.request = app_request;
        APP_WORLD = world;
        vm = gpl_vm_create(game, view->gpl);
        if (vm) {
            int ntrig;
            gpl_vm_set_host(vm, &host);
            /* a runaway script must not hang the frame loop */
            gpl_vm_set_step_limit(vm, 200000);
            field_ctx.obj = view->obj;
            gpl_vm_set_fields(vm, &field_ctx, app_field);
            ntrig = region_view_triggers(view, vm);
            fprintf(stderr, "dsun: triggers: %d\n",
                    ntrig < 0 ? 0 : ntrig);
            /* console across the bottom third; panels stack above it */
            ui_push(&ui_ctx, UI_PANEL_CONSOLE, 0, FRAME_H - FRAME_H / 3,
                    FRAME_W, FRAME_H / 3, "CONSOLE");
            gpl_ui_attach(&gui, &ui_ctx, vm);
            have_vm = 1;
        }
    }
    if (have_vm && script_chunk >= 0) {
        dsun_context_enter(&ctx, DSUN_CTX_DIALOGUE, script_chunk,
                           (size_t)script_entry);
        fprintf(stderr, "dsun: script %d entry %d queued\n", script_chunk,
                script_entry);
    }

    while (1) {
        engine_input input;
        plat->input_poll(plat, &input);
        if (input.buttons & ENGINE_BTN_QUIT)
            break;
        /* the context stack owns input routing and world ticking */
        {
            int key = 0, consumed = 0;
            if (input.buttons & ENGINE_BTN_UP)
                key = UI_KEY_UP;
            else if (input.buttons & ENGINE_BTN_DOWN)
                key = UI_KEY_DOWN;
            else if (input.buttons & ENGINE_BTN_RIGHT)
                key = UI_KEY_YES;
            else if (input.buttons & ENGINE_BTN_LEFT)
                key = UI_KEY_NO;
            else if (input.buttons & ENGINE_BTN_CONFIRM)
                key = UI_KEY_ENTER;
            else if (input.buttons & ENGINE_BTN_CANCEL)
                key = UI_KEY_ESC;
            if (key)
                consumed = dsun_context_input(&ctx, have_vm ? &gui : NULL, key);
            if (!consumed) {
                /* the camera follows the main character; arrows scroll only
                 * while there is nobody to follow */
                gpl_party_member *mainp = world ? gpl_world_main(world) : NULL;
                gpl_object *mainobj =
                    mainp ? gpl_world_find_object(world, mainp->object)
                          : NULL;
                if (mainobj) {
                    /* 8-way movement: any combination of the arrows */
                    int dx = 0, dy = 0;
                    if (input.buttons & ENGINE_BTN_RIGHT)
                        dx++;
                    if (input.buttons & ENGINE_BTN_LEFT)
                        dx--;
                    if (input.buttons & ENGINE_BTN_DOWN)
                        dy++;
                    if (input.buttons & ENGINE_BTN_UP)
                        dy--;
                    if ((dx || dy) &&
                        dsun_context_kind_of(&ctx) == DSUN_CTX_EXPLORATION) {
                        if (gpl_world_move_step(world, mainobj->id, dx, dy) &&
                            have_vm)
                            dispatch_area(&ctx, vm, mainobj->x, mainobj->y);
                    }
                } else {
                    if (input.buttons & ENGINE_BTN_LEFT)
                        vx = vx > SCROLL_STEP ? vx - SCROLL_STEP : 0;
                    if (input.buttons & ENGINE_BTN_UP)
                        vy = vy > SCROLL_STEP ? vy - SCROLL_STEP : 0;
                    if (input.buttons & ENGINE_BTN_RIGHT)
                        vx += SCROLL_STEP;
                    if (input.buttons & ENGINE_BTN_DOWN)
                        vy += SCROLL_STEP;
                }
                if ((input.buttons & ENGINE_BTN_CONFIRM) &&
                    dsun_context_kind_of(&ctx) == DSUN_CTX_EXPLORATION &&
                    have_vm)
                    dispatch_entity(&ctx, vm, world, mainobj);
            }
        }

        /* run the top context's script; step the context on its result */
        if (have_vm) {
            long script = dsun_context_script(&ctx);
            const dsun_context_frame *top = dsun_context_top_const(&ctx);
            size_t entry = top ? top->entry : 0;
            if (script >= 0 && !script_suspended &&
                (script != active_script || entry != active_entry)) {
                int rc;
                long steps;
                active_script = script;
                active_entry = entry;
                rc = gpl_vm_run(vm, (int32_t)script, entry);
                steps = gpl_vm_steps(vm);
                if (rc == 1) {
                    script_suspended = 1;
                    fprintf(stderr, "dsun: script %ld suspended on input\n",
                            script);
                } else {
                    fprintf(stderr,
                            "dsun: script %ld %s after %ld steps, "
                            "%d signals logged\n",
                            script,
                            rc == 0 ? "exited"
                                    : (steps >= 200000 ? "hit the step guard"
                                                       : "failed"),
                            steps, ui_signal_count(&ui_ctx));
                    active_script = -1;
                    active_entry = 0;
                    dsun_context_leave(&ctx);
                }
            } else if (script_suspended && !gpl_vm_suspended(vm)) {
                /* the answer resumed and finished the run */
                fprintf(stderr, "dsun: script resumed and finished\n");
                script_suspended = 0;
                active_script = -1;
                active_entry = 0;
                dsun_context_leave(&ctx);
            }
            if (gpl_ui_wait_pending(&gui))
                gpl_ui_wait_tick(&gui);
            if (gpl_ui_transition_pending(&gui))
                gpl_ui_transition_tick(&gui);
        }
        dsun_context_tick(&ctx, world);
        /* camera follow: centre the view on the main character */
        if (world) {
            gpl_party_member *mainp = gpl_world_main(world);
            gpl_object *mainobj =
                mainp ? gpl_world_find_object(world, mainp->object) : NULL;
            if (mainobj) {
                vx = mainobj->x - (FRAME_W / TILE) / 2;
                vy = mainobj->y - (FRAME_H / TILE) / 2;
            }
        }
        if (vx > MAP_W - FRAME_W / TILE)
            vx = MAP_W - FRAME_W / TILE;
        if (vy > MAP_H - FRAME_H / TILE)
            vy = MAP_H - FRAME_H / TILE;
        if (vx < 0)
            vx = 0;
        if (vy < 0)
            vy = 0;

        if (have_region) {
            region_view_render(view, frame, FRAME_W, FRAME_H, vx, vy);
            if (world) /* actors and NPCs over the region */
                region_view_render_objects(view, world, frame, FRAME_W,
                                           FRAME_H, vx, vy);
        } else
            frame_pattern(frame, FRAME_W);
        if (have_vm) /* panels overlay the region */
            ui_render(&ui_ctx);
        plat->video_present(plat, frame, FRAME_W);

        /* frame pacing (no sleep hook yet; platforms with real ticks spin) */
        do {
            now = plat->ticks_ms(plat);
        } while (now != last_ticks && now - last_ticks < 16);
        last_ticks = now;
    }

    plat->shutdown(plat);
    if (have_vm)
        fprintf(stderr, "dsun: field reads: %ld\n", field_reads);
    printf("game arena highwater: %zu bytes\n", engine_arena_highwater(game));
    engine_arena_destroy(scratch);
    engine_arena_destroy(game);
    return 0;
}
