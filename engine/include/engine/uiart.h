/* engine/uiart.h — UI art from RESOURCE.GFF: the BMP and ICON chunks.
 *
 * The game's interface art is chunk data, not engine tables: `BMP ` holds the
 * larger frames/sprites and `ICON` the small widget icons, both in the same
 * bitmap container the map renderer already decodes
 * ({ u32 size, u16 frame_count, u32 frame_offsets[], frame { u16 w, u16 h,
 * DS1-RLE rows } }, rows top-down: row_num = y).
 *
 * What is *not* in the data is the screen layout: which window/button sits
 * where, in what order, belongs to the original engine. These records are the
 * art only — `WIND`/`BUTN`/`EBOX`/`APFM` (frame geometry and the ids each
 * widget points at) are not decoded here yet.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#ifndef ENGINE_UIART_H
#define ENGINE_UIART_H

#include "engine/res.h"
#include "engine/ui.h"

/* Art families. Both are indexed by the chunk id used in the data. */
enum {
    UIART_BMP = 0, /* RESOURCE.GFF "BMP " */
    UIART_ICON     /* RESOURCE.GFF "ICON" */
};

typedef struct uiart_sprite {
    int ok;     /* decode succeeded */
    int frames; /* frames in the container (only frame 0 is decoded) */
    res_bitmap bm;
} uiart_sprite;

typedef struct uiart {
    gff_file *res;
    uiart_sprite *bmp; /* [max bmp id + 1], NULL when RESOURCE has none */
    int nbmp;
    uiart_sprite *icon; /* [max icon id + 1] */
    int nicon;
} uiart;

/* Decode every BMP/ICON chunk in RESOURCE.GFF into `arena`. Decoding is done
 * once, up front, like the map's assets: drawing never decodes. Chunks that
 * fail to decode are left `ok == 0`. Returns the number of sprites decoded,
 * or -1 when there is nothing to read. */
int uiart_load(uiart *a, engine_arena *arena, gff_file *res);

/* Sprite for one id, or NULL when the id is out of range / failed. */
const uiart_sprite *uiart_get(const uiart *a, int kind, int id);

/* Number of ids in a family (0 when the data has none). */
int uiart_count(const uiart *a, int kind);

/* Draw a decoded bitmap at (x,y). `transparent` is the palette index to skip
 * (pass -1 to draw every pixel); clipped to the ui framebuffer. */
void uiart_blit(ui *u, const res_bitmap *bm, int x, int y, int transparent);
/* Blit clipped to a rect (panel-local tiles must not bleed past their panel).
 */
void uiart_blit_clip(ui *u, const res_bitmap *bm, int x, int y, int transparent,
                     int cx, int cy, int cw, int ch);

/* Blit a source sub-rect scaled to the destination with nearest sampling
 * (the same mapping the GPU display-list renderer uses). `transparent` is
 * the skipped source index; pass -1 to draw every pixel. */
void uiart_blit_part_scaled(ui *u, const res_bitmap *bm, int sx, int sy, int sw,
                            int sh, int dx, int dy, int dw, int dh,
                            int transparent);

#endif
