/* dsworld.c — headless world renderer: region + actors to a PPM.
 *
 * Usage: dsworld DATADIR [-r REGION_HEX] [-P PAL_ID] [-s SAVEDIR]
 *                        [-o OUT.ppm] [--no-actors] [--list]
 *                        [--place X,Y] [--dx N] [--dy N] [--steps N]
 *
 * Loads a region into a gpl_world, optionally the active party from
 * SAVEDIR/DARKRUN.GFF, optionally places/moves the main character, and
 * renders the region with its objects (actors/NPCs) to a PPM. --list prints
 * the world state instead of rendering. Actor drawing is skipped with
 * --no-actors, so the actor layer can be diffed against the bare region.
 */
#include "engine/engine.h"
#include "engine/gff.h"
#include "engine/gplworld.h"
#include "engine/map.h"
#include "engine/platform.h"
#include "engine/res.h"
#include "engine/save.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define OUT_W 320
#define OUT_H 200

static int write_ppm(const char *path, const uint8_t *frame, int w, int h,
                     const engine_palette *pal)
{
    FILE *f = fopen(path, "wb");
    int i;
    if (!f) {
        fprintf(stderr, "dsworld: cannot write %s\n", path);
        return -1;
    }
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (i = 0; i < w * h; i++) {
        uint8_t rgb[3];
        if (pal) {
            rgb[0] = pal->r[frame[i]];
            rgb[1] = pal->g[frame[i]];
            rgb[2] = pal->b[frame[i]];
        } else {
            rgb[0] = rgb[1] = rgb[2] = frame[i];
        }
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
    return 0;
}

int main(int argc, char **argv)
{
    const char *datadir = NULL, *savedir = NULL, *out = "world.ppm";
    int region = 2, pal_id = 300, i, have_pal = 0, no_actors = 0, list = 0;
    int dx = 0, dy = 0, steps = 0, have_place = 0, px = 0, py = 0;
    char rgn[512], res[512], gpl[512], obj[512], savep[512];
    engine_arena *arena;
    dsun_region_view *view;
    engine_palette pal;
    gpl_world *world;
    gpl_party_member *mainp;
    gpl_object *mainobj;
    uint8_t *frame;
    int nobjects, nparty = 0, vx, vy;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-r") == 0 && i + 1 < argc)
            region = (int)strtol(argv[++i], NULL, 16);
        else if (strcmp(argv[i], "-P") == 0 && i + 1 < argc)
            pal_id = (int)strtol(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "-s") == 0 && i + 1 < argc)
            savedir = argv[++i];
        else if (strcmp(argv[i], "-o") == 0 && i + 1 < argc)
            out = argv[++i];
        else if (strcmp(argv[i], "--no-actors") == 0)
            no_actors = 1;
        else if (strcmp(argv[i], "--list") == 0)
            list = 1;
        else if (strcmp(argv[i], "--place") == 0 && i + 1 < argc) {
            have_place = sscanf(argv[++i], "%d,%d", &px, &py) == 2;
        } else if (strcmp(argv[i], "--dx") == 0 && i + 1 < argc)
            dx = (int)strtol(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--dy") == 0 && i + 1 < argc)
            dy = (int)strtol(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--steps") == 0 && i + 1 < argc)
            steps = (int)strtol(argv[++i], NULL, 0);
        else if (argv[i][0] != '-')
            datadir = argv[i];
        else {
            fprintf(stderr, "dsworld: unknown option %s\n", argv[i]);
            return 2;
        }
    }
    if (!datadir) {
        fprintf(stderr, "usage: dsworld DATADIR [-r HEX] [-s SAVEDIR] "
                        "[-o OUT.ppm] [--list] [--no-actors] "
                        "[--place X,Y] [--dx N] [--dy N] [--steps N]\n");
        return 2;
    }

    snprintf(rgn, sizeof(rgn), "%s/RGN%02X.GFF", datadir, (unsigned)region);
    snprintf(res, sizeof(res), "%s/RESOURCE.GFF", datadir);
    snprintf(gpl, sizeof(gpl), "%s/GPLDATA.GFF", datadir);
    snprintf(obj, sizeof(obj), "%s/SEGOBJEX.GFF", datadir);

    arena = engine_arena_create(256 * 1024 * 1024);
    if (!arena)
        return 2;
    view = (dsun_region_view *)engine_arena_alloc(arena, sizeof(*view), 8);
    if (!view || region_view_init(view, arena, rgn, res, gpl, obj) != 0) {
        fprintf(stderr, "dsworld: cannot load region %d from %s\n", region,
                datadir);
        return 2;
    }
    if (region_view_palette(view, pal_id, &pal) == 0)
        have_pal = 1;

    world = gpl_world_create(arena, MAP_W, MAP_H);
    if (!world)
        return 2;
    nobjects = region_view_world_fill(view, world);
    if (nobjects < 0) {
        fprintf(stderr, "dsworld: world fill failed\n");
        return 2;
    }
    fprintf(stderr, "dsworld: assets: %d tiles, %d walls, %d sprites\n",
            view->ntile, view->nwall, view->nsprites);

    if (savedir) {
        gff_file *save;
        snprintf(savep, sizeof(savep), "%s/DARKRUN.GFF", savedir);
        save = gff_open(arena, savep);
        if (save && gff_index_chunks(save) >= 0) {
            nparty = ds1_party_load(save, world);
            if (nparty < 0)
                nparty = 0;
        }
    }

    mainp = gpl_world_main(world);
    mainobj = mainp ? gpl_world_find_object(world, mainp->object) : NULL;
    if (mainobj && !have_place) {
        int sx, sy;
        if (region_view_find_spawn(view, world, &sx, &sy)) {
            mainobj->x = sx;
            mainobj->y = sy;
        }
    }
    if (mainobj && have_place) {
        mainobj->x = px;
        mainobj->y = py;
    }
    if (mainobj)
        for (i = 0; i < steps; i++)
            gpl_world_move_step(world, mainobj->id, dx, dy);

    if (list) {
        printf("region %d: %d objects, %d party, main: %s (%d,%d)\n", region,
               nobjects, nparty, mainp ? mainp->name : "none",
               mainobj ? mainobj->x : -1, mainobj ? mainobj->y : -1);
        for (i = 0; i < world->nparty; i++)
            printf("  party %-10s handle=%d hp=%d%s\n", world->party[i].name,
                   (int)world->party[i].object, world->party[i].hp,
                   world->party[i].main ? " (main)" : "");
        printf("  objects with sprites: %d\n", world->nobjects);
        return 0;
    }

    /* camera follows the main character, like the app */
    vx = mainobj ? mainobj->x - (OUT_W / TILE) / 2 : 0;
    vy = mainobj ? mainobj->y - (OUT_H / TILE) / 2 : 0;
    if (vx > MAP_W - OUT_W / TILE)
        vx = MAP_W - OUT_W / TILE;
    if (vy > MAP_H - OUT_H / TILE)
        vy = MAP_H - OUT_H / TILE;
    if (vx < 0)
        vx = 0;
    if (vy < 0)
        vy = 0;

    frame = (uint8_t *)engine_arena_alloc(arena, (size_t)OUT_W * OUT_H, 16);
    if (!frame)
        return 2;
    region_view_render(view, frame, OUT_W, OUT_H, vx, vy);
    if (!no_actors)
        region_view_render_objects(view, world, frame, OUT_W, OUT_H, vx, vy);

    if (write_ppm(out, frame, OUT_W, OUT_H, have_pal ? &pal : NULL) != 0)
        return 2;
    printf("dsworld: region %d at (%d,%d), %d objects, %d party%s -> %s\n",
           region, vx, vy, nobjects, nparty,
           no_actors ? " (no actors)" : "", out);
    return 0;
}
