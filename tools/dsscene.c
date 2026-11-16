/* dsscene.c — static scene renderer: region tiles and walls, no game logic.
 *
 * Usage: dsscene DATADIR [-r REGION_HEX] [-o OUT.ppm]
 *                        [--layers floors|walls|both]
 *                        [--view X,Y,W,H]   viewport in tiles (default: all)
 *                        [--scale N]        integer nearest-neighbour scale
 *                        [--stats]
 *
 * No party, no objects, no camera: this renders exactly what the engine's
 * scene layers produce, so tile/wall placement can be checked on its own.
 * The whole map is 128x98 tiles (2048x1568 px).
 */
#include "engine/engine.h"
#include "engine/gff.h"
#include "engine/map.h"
#include "engine/platform.h"
#include "engine/res.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int write_ppm(const char *path, const uint8_t *frame, int w, int h,
                     int scale, const engine_palette *pal)
{
    FILE *f = fopen(path, "wb");
    int x, y, sx, sy;
    if (!f) {
        fprintf(stderr, "dsscene: cannot write %s\n", path);
        return -1;
    }
    fprintf(f, "P6\n%d %d\n255\n", w * scale, h * scale);
    for (y = 0; y < h; y++)
        for (sy = 0; sy < scale; sy++)
            for (x = 0; x < w; x++) {
                uint8_t idx = frame[y * w + x];
                uint8_t rgb[3];
                int k;
                if (pal) {
                    rgb[0] = pal->r[idx];
                    rgb[1] = pal->g[idx];
                    rgb[2] = pal->b[idx];
                } else {
                    rgb[0] = rgb[1] = rgb[2] = idx;
                }
                for (k = 0; k < scale; k++)
                    fwrite(rgb, 1, 3, f);
            }
    fclose(f);
    return 0;
}

static void scene_stats(const dsun_region_view *v, int vx, int vy, int vw,
                        int vh)
{
    const uint8_t *rmap = gff_file_bytes(v->rgn) + v->rmap->location;
    const uint8_t *gmap = v->gmap ? gff_file_bytes(v->rgn) + v->gmap->location
                                  : NULL;
    int seen_tile[4096] = {0}, seen_wall[32] = {0};
    int x, y, floors = 0, walls = 0, missing_tiles = 0, missing_walls = 0;

    for (y = vy; y < vy + vh && y < MAP_H; y++)
        for (x = vx; x < vx + vw && x < MAP_W; x++) {
            int rec = RES_RMAP_RECORD(rmap[y * MAP_W + x]);
            if (rec >= 0 && rec < v->heap.count) {
                floors++;
                if (rec < sizeof(seen_tile) / sizeof(seen_tile[0]))
                    seen_tile[rec] = 1;
                if (!v->tile_ok[rec])
                    missing_tiles++;
            }
            if (gmap) {
                unsigned w = GMAP_WALL_INDEX(gmap[y * MAP_W + x]);
                if (w) {
                    walls++;
                    if (w < 32) {
                        seen_wall[w] = 1;
                        if (!v->wall_ok[w])
                            missing_walls++;
                    }
                }
            }
        }
    {
        int i, nt = 0, nw = 0;
        for (i = 0; i < (int)(sizeof(seen_tile) / sizeof(seen_tile[0])); i++)
            nt += seen_tile[i];
        for (i = 0; i < 32; i++)
            nw += seen_wall[i];
        printf("map %dx%d, view (%d,%d %dx%d)\n", MAP_W, MAP_H, vx, vy, vw, vh);
        printf("floor cells %d, wall cells %d\n", floors, walls);
        printf("distinct tile records %d, wall indices %d\n", nt, nw);
        printf("assets: %d tiles (%d missing), %d walls (%d missing)\n",
               v->ntile, missing_tiles, v->nwall, missing_walls);
        printf("preloaded: %d sprites, %d BMPs\n", v->nsprites, v->nbmp);
    }
}

int main(int argc, char **argv)
{
    const char *datadir = NULL, *out = "scene.ppm", *layer_name = "both";
    int region = 2, i, layers = REGION_RENDER_ALL, scale = 1, stats = 0;
    int vx = 0, vy = 0, vw = MAP_W, vh = MAP_H, have_view = 0;
    char rgn[512], res[512], gpl[512], obj[512];
    engine_arena *arena;
    dsun_region_view *view;
    engine_palette pal;
    int have_pal;
    uint8_t *frame;
    int fw, fh;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-r") == 0 && i + 1 < argc)
            region = (int)strtol(argv[++i], NULL, 16);
        else if (strcmp(argv[i], "-o") == 0 && i + 1 < argc)
            out = argv[++i];
        else if (strcmp(argv[i], "--layers") == 0 && i + 1 < argc)
            layer_name = argv[++i];
        else if (strcmp(argv[i], "--view") == 0 && i + 1 < argc) {
            have_view = sscanf(argv[++i], "%d,%d,%d,%d", &vx, &vy, &vw,
                               &vh) == 4;
        } else if (strcmp(argv[i], "--scale") == 0 && i + 1 < argc)
            scale = (int)strtol(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--stats") == 0)
            stats = 1;
        else if (argv[i][0] != '-')
            datadir = argv[i];
        else {
            fprintf(stderr, "dsscene: unknown option %s\n", argv[i]);
            return 2;
        }
    }
    if (!datadir) {
        fprintf(stderr, "usage: dsscene DATADIR [-r HEX] [-o OUT.ppm] "
                        "[--layers floors|walls|both] [--view X,Y,W,H] "
                        "[--scale N] [--stats]\n");
        return 2;
    }
    if (strcmp(layer_name, "floors") == 0)
        layers = REGION_RENDER_FLOORS;
    else if (strcmp(layer_name, "walls") == 0)
        layers = REGION_RENDER_WALLS;
    else if (strcmp(layer_name, "both") != 0) {
        fprintf(stderr, "dsscene: bad --layers %s\n", layer_name);
        return 2;
    }
    if (scale < 1)
        scale = 1;
    if (scale > 8)
        scale = 8;
    if (!have_view) {
        vx = vy = 0;
        vw = MAP_W;
        vh = MAP_H;
    }
    if (vw <= 0 || vh <= 0 || vx < 0 || vy < 0) {
        fprintf(stderr, "dsscene: bad --view\n");
        return 2;
    }
    if (vx + vw > MAP_W)
        vw = MAP_W - vx;
    if (vy + vh > MAP_H)
        vh = MAP_H - vy;
    if (vw <= 0 || vh <= 0) {
        fprintf(stderr, "dsscene: view is outside the map\n");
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
        fprintf(stderr, "dsscene: cannot load region %d from %s\n", region,
                datadir);
        return 2;
    }
    have_pal = (region_view_palette(view, 200, &pal) == 0);

    fw = vw * TILE;
    fh = vh * TILE;
    frame = (uint8_t *)engine_arena_alloc(arena, (size_t)fw * (size_t)fh, 16);
    if (!frame)
        return 2;
    region_view_render_layers(view, frame, fw, fh, vx, vy, layers);

    if (stats)
        scene_stats(view, vx, vy, vw, vh);
    if (write_ppm(out, frame, fw, fh, scale, have_pal ? &pal : NULL) != 0)
        return 2;
    printf("dsscene: region %d %s %dx%d px%s -> %s\n", region,
           layers == REGION_RENDER_FLOORS  ? "floors"
           : layers == REGION_RENDER_WALLS ? "walls"
                                           : "scene",
           fw * scale, fh * scale, have_pal ? "" : " (no palette)", out);
    return 0;
}
