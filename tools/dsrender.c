/* dsrender.c — region renderer CLI (M3).
 *   dsrender REGION.GFF RESOURCE.GFF GPLDATA.GFF [vtx vty] [out.ppm]
 * Renders floors (RMAP -> TILE heap), walls (GMAP bits 0-4 ->
 * WALL[region*100+w-1] in GPLDATA, bottom-anchored, centered) into a
 * 320x200 viewport, palette-expanded through the null backend (PPM). */
#include "engine/engine.h"
#include "engine/res.h"
#include "engine/platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VIEW_W 320
#define VIEW_H 200
#define TILE 16

extern engine_platform *engine_platform_null(void);

static int region_number_from_name(const char *path)
{
    const char *base = strrchr(path, '/');
    const char *r = base ? base + 1 : path;
    /* RGN001.GFF / RGN02.GFF / RGN0FF.GFF / RGNFF.GFF */
    if (strncmp(r, "RGN", 3) != 0)
        return -1;
    return (int)strtol(r + 3, NULL, 16);
}

/* overlay with palette-index-0 transparency */
static void blit(uint8_t *frame, int fw, int fh, const res_bitmap *bm,
                 int dst_x, int dst_y)
{
    int x, y;
    for (y = 0; y < bm->h; y++) {
        int dy = dst_y + y;
        if (dy < 0 || dy >= fh)
            continue;
        for (x = 0; x < bm->w; x++) {
            int dx = dst_x + x;
            uint8_t v;
            if (dx < 0 || dx >= fw)
                continue;
            v = bm->px[y * bm->w + x];
            if (v != 0)
                frame[dy * fw + dx] = v;
        }
    }
}

int main(int argc, char **argv)
{
    engine_arena *game = engine_arena_create(256 * 1024 * 1024);
    engine_arena *scratch = engine_arena_create(8 * 1024 * 1024);
    gff_file *rgn, *res, *gpl;
    gff_chunk *rmap, *gmap, *tile;
    res_heap heap;
    engine_platform *plat;
    engine_palette pal;
    uint8_t *frame;
    int vx = 0, vy = 0, region_number, i, rc = 2;
    int32_t pal_id = 300; /* RGN02's family; RGNnn family id may differ */
    int tx, ty;

    if (argc < 4) {
        fprintf(stderr, "usage: dsrender REGION.GFF RESOURCE.GFF GPLDATA.GFF"
                        " [vtx vty] [out.ppm]\n");
        return 2;
    }
    if (argc >= 6) { vx = atoi(argv[4]); vy = atoi(argv[5]); }
    if (argc >= 7)
        setenv("ENGINE_NULL_OUT", argv[6], 1);
    if (argc >= 8)
        pal_id = (int32_t)strtol(argv[7], NULL, 0);

    region_number = region_number_from_name(argv[1]);
    rgn = gff_open(game, argv[1]);
    res = gff_open(game, argv[2]);
    gpl = gff_open(game, argv[3]);
    if (!rgn || !res || !gpl) {
        fprintf(stderr, "gff open failed\n");
        goto out;
    }
    if (gff_index_chunks(rgn) < 0 || gff_index_chunks(res) < 0 ||
        gff_index_chunks(gpl) < 0) {
        fprintf(stderr, "TOC parse failed\n");
        goto out;
    }
    if (res_palette_load_id(rgn, res, "CPAL", pal_id, &pal) != 0) {
        fprintf(stderr, "palette not found\n");
        goto out;
    }
    rmap = (gff_chunk *)gff_find(rgn, "RMAP", region_number);
    gmap = (gff_chunk *)gff_find(rgn, "GMAP", region_number);
    tile = (gff_chunk *)gff_find(rgn, "TILE", 0);
    if (!rmap) {
        fprintf(stderr, "no RMAP (WoTR MAP unsupported in this tool yet)\n");
        goto out;
    }
    if (res_heap_parse(rgn, &heap) != 0) {
        fprintf(stderr, "heap parse failed\n");
        goto out;
    }
    /* GFFI chunk doubles as heap dir + segment table; fine for reads. */
    (void)tile;

    plat = engine_platform_null();
    if (plat->video_init(plat, VIEW_W, VIEW_H, &pal) != 0) {
        fprintf(stderr, "video init failed\n");
        return 2;
    }
    plat->palette_upload(plat, &pal);
    frame = (uint8_t *)engine_arena_alloc(scratch, VIEW_W * VIEW_H, 16);
    if (!frame)
        return 2;
    memset(frame, 0, VIEW_W * VIEW_H);

    /* 1. floors */
    for (ty = 0; ty * TILE < VIEW_H; ty++) {
        for (tx = 0; tx * TILE < VIEW_W; tx++) {
            uint32_t mx = (uint32_t)(vx + tx), my = (uint32_t)(vy + ty);
            uint8_t rec;
            res_bitmap bm;
            if (mx >= RES_MAP_W || my >= RES_MAP_H)
                continue;
            rec = gff_file_bytes(rgn)[rmap->location + my * RES_MAP_W + mx];
            if (getenv("DSRENDER_DEBUG") && mx == 2 && my == 2)
                fprintf(stderr, "dbg tile(2,2): rec=%u entry off=%u size=%u\n",
                        rec, heap.entries[rec].off, heap.entries[rec].size);
            if (rec >= (uint32_t)heap.count)
                continue;
            {
                gff_chunk tmp;
                int drc;
                tmp.location = heap.entries[rec].off;
                tmp.length = heap.entries[rec].size;
                memcpy(tmp.kind, "TILE", 5);
                drc = res_bitmap_decode(rgn, &tmp, &bm);
                if (drc != 0) {
                    if (getenv("DSRENDER_DEBUG") && mx == 2 && my == 2)
                        fprintf(stderr, "dbg decode failed rc=%d\n", drc);
                    continue;
                }
                if (getenv("DSRENDER_DEBUG") && mx == 2 && my == 2)
                    fprintf(stderr, "dbg decoded %ux%u\n", bm.w, bm.h);
            }
            blit(frame, VIEW_W, VIEW_H, &bm, tx * TILE, ty * TILE);
        }
    }

    /* 2. walls: GMAP wall index -> WALL[region*100 + w - 1], bottom-anchored
     * on this tile, horizontally centered (per OpenDS RegionTool) */
    if (gmap && region_number > 0 && getenv("NO_WALLS") == NULL) {
        for (ty = 0; ty * TILE < VIEW_H; ty++) {
            for (tx = 0; tx * TILE < VIEW_W; tx++) {
                uint32_t mx = (uint32_t)(vx + tx), my = (uint32_t)(vy + ty);
                uint8_t g;
                uint8_t widx;
                int32_t wall_id;
                const gff_chunk *wc;
                res_bitmap bm;
                int sx, sy;
                if (mx >= RES_MAP_W || my >= RES_MAP_H)
                    continue;
                g = gff_file_bytes(rgn)[gmap->location + my * RES_MAP_W + mx];
                widx = GMAP_WALL_INDEX(g);
                if (widx == 0)
                    continue;
                wall_id = region_number * 100 + (int32_t)widx - 1;
                wc = gff_find(gpl, "WALL", wall_id);
                if (!wc) {
                    fprintf(stderr, "WALL %d missing\n", wall_id);
                    continue;
                }
                if (res_bitmap_decode(gpl, wc, &bm) != 0) {
                    fprintf(stderr, "WALL %d decode failed\n", wall_id);
                    continue;
                }
                sx = tx * TILE + 8 - bm.w / 2;
                sy = ty * TILE + TILE - bm.h;
                blit(frame, VIEW_W, VIEW_H, &bm, sx, sy);
            }
        }
    }

    /* present twice so the null backend dumps the rendered frame */
    plat->video_present(plat, frame, VIEW_W);
    plat->video_present(plat, frame, VIEW_W);
    plat->shutdown(plat);
    rc = 0;
out:
    engine_arena_destroy(scratch);
    engine_arena_destroy(game);
    return rc;
}
