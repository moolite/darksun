/* dsrender.c — region renderer CLI (M3).
 *   dsrender REGION.GFF RESOURCE.GFF GPLDATA.GFF SEGOBJEX.GFF
 *           [vtx vty] [pal_id] [out.ppm]
 * Layers: RMAP floors (TILE heap), GMAP walls (WALL[region*100+w-1] from
 * GPLDATA), ETAB entities (OJFF anchor -> BMP sprite from SEGOBJEX).
 * Region grid: 128x98 tiles of 16px (world 2048x1568). */
#include "engine/engine.h"
#include "engine/res.h"
#include "engine/platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VIEW_W 320
#define VIEW_H 200
#define TILE 16
#define MAP_W 128
#define MAP_H 98

extern engine_platform *engine_platform_null(void);

static int32_t rd16(const uint8_t *b)
{
    return (int16_t)((uint32_t)b[0] | ((uint32_t)b[1] << 8));
}

static int region_number_from_name(const char *path)
{
    const char *base = strrchr(path, '/');
    const char *r = base ? base + 1 : path;
    if (strncmp(r, "RGN", 3) != 0)
        return -1;
    return (int)strtol(r + 3, NULL, 16);
}

/* overlay with palette-index-0 transparency; optional x-mirror */
static void blit(uint8_t *frame, int fw, int fh, const res_bitmap *bm,
                 int dst_x, int dst_y, int mirror)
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
            v = mirror ? bm->px[y * bm->w + (bm->w - 1 - x)]
                       : bm->px[y * bm->w + x];
            if (v != 0)
                frame[dy * fw + dx] = v;
        }
    }
}

int main(int argc, char **argv)
{
    engine_arena *game = engine_arena_create(256 * 1024 * 1024);
    engine_arena *scratch = engine_arena_create(8 * 1024 * 1024);
    gff_file *rgn, *res, *gpl, *obj;
    gff_chunk *rmap, *gmap;
    res_heap heap;
    engine_platform *plat;
    engine_palette pal;
    uint8_t *frame;
    int vx = 0, vy = 0, region_number, rc = 2;
    int tx, ty;
    int32_t pal_id = 300;
    const gff_chunk *etab = NULL;

    if (argc < 5) {
        fprintf(stderr, "usage: dsrender REGION.GFF RESOURCE.GFF GPLDATA.GFF"
                        " SEGOBJEX.GFF [vtx vty] [pal_id] [out.ppm]\n");
        return 2;
    }
    if (argc >= 6) { vx = atoi(argv[5]); vy = atoi(argv[6]); }
    if (argc >= 7)
        pal_id = (int32_t)strtol(argv[7], NULL, 0);
    if (argc >= 8)
        setenv("ENGINE_NULL_OUT", argv[8], 1);

    region_number = region_number_from_name(argv[1]);
    rgn = gff_open(game, argv[1]);
    res = gff_open(game, argv[2]);
    gpl = gff_open(game, argv[3]);
    obj = gff_open(game, argv[4]);
    if (!rgn || !res || !gpl || !obj) {
        fprintf(stderr, "gff open failed\n");
        goto out;
    }
    if (gff_index_chunks(rgn) < 0 || gff_index_chunks(res) < 0 ||
        gff_index_chunks(gpl) < 0 || gff_index_chunks(obj) < 0) {
        fprintf(stderr, "TOC parse failed\n");
        goto out;
    }
    if (res_palette_load_id(rgn, res, "CPAL", pal_id, &pal) != 0 &&
        res_palette_load(rgn, res, &pal) != 0) {
        fprintf(stderr, "palette not found\n");
        goto out;
    }
    rmap = (gff_chunk *)gff_find(rgn, "RMAP", region_number);
    gmap = (gff_chunk *)gff_find(rgn, "GMAP", region_number);
    etab = gff_find(rgn, "ETAB", region_number);
    if (!rmap) {
        fprintf(stderr, "no RMAP (WoTR MAP unsupported in this tool yet)\n");
        goto out;
    }
    if (res_heap_parse(rgn, &heap) != 0) {
        fprintf(stderr, "heap parse failed\n");
        goto out;
    }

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
            gff_chunk tmp;
            res_bitmap bm;
            if (mx >= MAP_W || my >= MAP_H)
                continue;
            rec = RES_RMAP_RECORD(
                gff_file_bytes(rgn)[rmap->location + my * MAP_W + mx]);
            if (rec < 0 || rec >= (int)heap.count)
                continue;
            tmp.location = heap.entries[rec].off;
            tmp.length = heap.entries[rec].size;
            memcpy(tmp.kind, "TILE", 5);
            if (res_bitmap_decode(rgn, &tmp, &bm) != 0)
                continue;
            blit(frame, VIEW_W, VIEW_H, &bm, tx * TILE, ty * TILE, 0);
        }
    }

    /* 2. walls */
    if (gmap && region_number > 0) {
        for (ty = 0; ty * TILE < VIEW_H; ty++) {
            for (tx = 0; tx * TILE < VIEW_W; tx++) {
                uint32_t mx = (uint32_t)(vx + tx), my = (uint32_t)(vy + ty);
                uint8_t g, widx;
                int32_t wall_id;
                const gff_chunk *wc;
                res_bitmap bm;
                int sx, sy;
                if (mx >= MAP_W || my >= MAP_H)
                    continue;
                g = gff_file_bytes(rgn)[gmap->location + my * MAP_W + mx];
                widx = GMAP_WALL_INDEX(g);
                if (widx == 0)
                    continue;
                wall_id = region_number * 100 + (int32_t)widx - 1;
                wc = gff_find(gpl, "WALL", wall_id);
                if (!wc)
                    continue;
                if (res_bitmap_decode(gpl, wc, &bm) != 0)
                    continue;
                sx = tx * TILE + 8 - bm.w / 2;
                sy = ty * TILE + TILE - bm.h;
                blit(frame, VIEW_W, VIEW_H, &bm, sx, sy, 0);
            }
        }
    }

    /* 3. ETAB entities: object_id -> OJFF[id] (anchor + bmp_id) -> BMP */
    if (etab) {
        const uint8_t *e = gff_file_bytes(rgn) + etab->location;
        uint32_t n = etab->length / 8, k;
        for (k = 0; k < n; k++) {
            int32_t ex = (int16_t)rd16(e + k * 8);
            int32_t ey = (int16_t)rd16(e + k * 8 + 2);
            int32_t zoff = (int8_t)e[k * 8 + 4];
            int mirror = (e[k * 8 + 5] & 0x80) != 0;
            int32_t ojff_id = (int16_t)rd16(e + k * 8 + 6);
            const gff_chunk *oc, *bc;
            const uint8_t *ob;
            int32_t bmp_id, xoff, yoff;
            res_bitmap bm;
            if (ojff_id < 0)
                ojff_id = -ojff_id;
            oc = gff_find(obj, "OJFF", ojff_id);
            if (!oc || oc->length < 0x0E)
                continue;
            ob = gff_file_bytes(rgn) + 0; /* silence; real bytes below */
            ob = gff_file_bytes(obj) + oc->location;
            xoff = (int16_t)(ob[0x02] | (ob[0x03] << 8));
            yoff = (int16_t)(ob[0x04] | (ob[0x05] << 8));
            bmp_id = (int32_t)(ob[0x0C] | (ob[0x0D] << 8));
            bc = gff_find(obj, "BMP ", bmp_id);
            if (!bc)
                continue;
            if (res_bitmap_decode(obj, bc, &bm) != 0)
                continue;
            blit(frame, VIEW_W, VIEW_H, &bm,
                 ex - xoff - vx * TILE, ey - yoff - zoff - vy * TILE, mirror);
        }
    }

    plat->video_present(plat, frame, VIEW_W);
    plat->video_present(plat, frame, VIEW_W);
    plat->shutdown(plat);
    rc = 0;
out:
    engine_arena_destroy(scratch);
    engine_arena_destroy(game);
    return rc;
}
