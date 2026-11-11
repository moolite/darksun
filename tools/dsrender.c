/* dsrender.c — region renderer CLI (M2).
 *   dsrender REGION.GFF RESOURCE.GFF [vx vy] [ENGINE_NULL_OUT]
 * Renders a 320x200 viewport of the region's RMAP tile grid (tiles at 16px,
 * viewport origin in tile coords) into the palette-expanded framebuffer and
 * presents it through the null backend (PPM out).
 * The main palette is read from RESOURCE.GFF at the known offset 0x3408ec. */
#include "engine/engine.h"
#include "engine/res.h"
#include "engine/platform.h"

#include <stdio.h>
#include <stdlib.h>

#define PAL_OFF_IN_RESOURCE 0x3408ec
#define PAL_SIZE 768

#define VIEW_W 320
#define VIEW_H 200
#define TILE 16

extern engine_platform *engine_platform_null(void);

int main(int argc, char **argv)
{
    engine_arena *game = engine_arena_create(64 * 1024 * 1024);
    engine_arena *scratch = engine_arena_create(4 * 1024 * 1024);
    gff_file *rgn, *res;
    gff_def defs[4];
    gff_field fields[8];
    const gff_field *dirf, *rmapf;
    res_heap heap;
    engine_platform *plat;
    engine_palette pal;
    uint8_t *frame;
    int nf, vx = 0, vy = 0, tx, ty, x, y;

    if (argc < 3) {
        fprintf(stderr,
                "usage: dsrender REGION.GFF RESOURCE.GFF [vtx vty] [out.ppm]\n");
        return 2;
    }
    if (argc >= 5) { vx = atoi(argv[3]); vy = atoi(argv[4]); }
    if (argc >= 6)
        setenv("ENGINE_NULL_OUT", argv[5], 1);

    rgn = gff_open(game, argv[1]);
    res = gff_open(game, argv[2]);
    if (!rgn || !res) {
        fprintf(stderr, "gff open failed\n");
        return 2;
    }
    if (gff_defs(rgn, defs, 4) != 1) {
        fprintf(stderr, "bad region\n");
        return 2;
    }
    nf = gff_def_fields(rgn, &defs[0], fields, 8);
    dirf = res_find_field(fields, nf, "GFFI");
    rmapf = res_find_field(fields, nf, "RMAP");
    if (!dirf || !rmapf) {
        fprintf(stderr, "region lacks GFFI/RMAP fields (WoTR MAP unsupported yet)\n");
        return 2;
    }
    if (res_heap_parse(rgn, dirf, &heap) != 0) {
        fprintf(stderr, "heap parse failed\n");
        return 2;
    }

    /* palette from RESOURCE.GFF (raw 6-bit DAC, 768 bytes) */
    {
        const uint8_t *p = gff_file_bytes(res) + PAL_OFF_IN_RESOURCE;
        engine_palette_from_dac6(&pal, p);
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

    /* blit the visible tiles */
    for (ty = 0; ty * TILE < VIEW_H; ty++) {
        for (tx = 0; tx * TILE < VIEW_W; tx++) {
            uint32_t mx = (uint32_t)(vx + tx), my = (uint32_t)(vy + ty);
            uint8_t rec;
            res_heap_entry *e;
            uint8_t px[TILE * TILE];
            int i, j;
            if (mx >= 112 || my >= 112)
                continue;
            rec = gff_file_bytes(rgn)[rmapf->off + my * 112 + mx];
            if (rec >= (uint32_t)heap.count)
                continue;
            e = &heap.entries[rec];
            if (res_tileset_decode(rgn, e, px) != 0)
                continue;
            for (j = 0; j < TILE; j++) {
                int dy = ty * TILE + j;
                if (dy >= VIEW_H)
                    break;
                for (i = 0; i < TILE; i++) {
                    int dx = tx * TILE + i;
                    if (dx >= VIEW_W)
                        break;
                    frame[dy * VIEW_W + dx] = px[j * TILE + i];
                }
            }
        }
    }

    /* present twice so the null backend's dump frame is the rendered one */
    plat->video_present(plat, frame, VIEW_W);
    plat->video_present(plat, frame, VIEW_W);
    plat->shutdown(plat);

    engine_arena_destroy(scratch);
    engine_arena_destroy(game);
    return 0;
}
