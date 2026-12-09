/* engine/src/ui/uiart.c — decode RESOURCE.GFF BMP/ICON chunks for the UI.
 *
 * The interface art is chunk data with no engine-side table: every BMP/ICON
 * chunk is a bitmap container the resource layer already knows (see
 * engine/res.h). These are decoded once, up front, so drawing never allocates
 * or decompresses. Allocation is by id, sparse like the map's BMP table, so a
 * lookup is an array index.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#include "engine/uiart.h"

#include <string.h>

#define UIART_MAX_ID 65535

static int kind_is(const gff_chunk *c, const char *kind)
{
    return c && memcmp(c->kind, kind, 4) == 0;
}

static int frames_of(const gff_file *f, const gff_chunk *c)
{
    const uint8_t *b = gff_file_bytes(f) + c->location;
    if (c->length < 6)
        return 0;
    return (int)b[4] | ((int)b[5] << 8);
}

/* Highest id in a family, or -1 when the data has none. */
static int32_t max_id(gff_file *res, const char *kind)
{
    int32_t max = -1;
    int i, n = gff_chunk_count(res);
    for (i = 0; i < n; i++) {
        const gff_chunk *c = gff_chunk_at(res, i);
        if (kind_is(c, kind) && c->id >= 0 && c->id < UIART_MAX_ID &&
            c->id > max)
            max = c->id;
    }
    return max;
}

/* Decode one family into a fresh table. Returns the number decoded. */
static int load_family(gff_file *res, engine_arena *arena, const char *kind,
                       uiart_sprite **table, int *count)
{
    int32_t max = max_id(res, kind);
    int i, n, decoded = 0;
    uiart_sprite *t;

    *table = NULL;
    *count = 0;
    if (max < 0)
        return 0;
    t = (uiart_sprite *)engine_arena_alloc(
        arena, sizeof(uiart_sprite) * (size_t)(max + 1), 8);
    if (!t)
        return -1;
    memset(t, 0, sizeof(uiart_sprite) * (size_t)(max + 1));

    n = gff_chunk_count(res);
    for (i = 0; i < n; i++) {
        const gff_chunk *c = gff_chunk_at(res, i);
        uiart_sprite *sp;
        if (!kind_is(c, kind) || c->id < 0 || c->id > max)
            continue;
        sp = &t[c->id];
        sp->frames = frames_of(res, c);
        if (res_bitmap_decode(res, c, &sp->bm) == 0)
            sp->ok = 1, decoded++;
    }
    *table = t;
    *count = (int)max + 1;
    return decoded;
}

int uiart_load(uiart *a, engine_arena *arena, gff_file *res)
{
    int nbmp, nicon;
    if (!a || !arena || !res)
        return -1;
    memset(a, 0, sizeof(*a));
    if (gff_index_chunks(res) < 0)
        return -1;
    a->res = res;
    nbmp = load_family(res, arena, "BMP ", &a->bmp, &a->nbmp);
    nicon = load_family(res, arena, "ICON", &a->icon, &a->nicon);
    if (nbmp < 0 || nicon < 0)
        return -1;
    return nbmp + nicon;
}

const uiart_sprite *uiart_get(const uiart *a, int kind, int id)
{
    const uiart_sprite *t;
    int n;
    if (!a || id < 0)
        return NULL;
    if (kind == UIART_ICON) {
        t = a->icon;
        n = a->nicon;
    } else {
        t = a->bmp;
        n = a->nbmp;
    }
    if (!t || id >= n)
        return NULL;
    return t[id].ok ? &t[id] : NULL;
}

int uiart_count(const uiart *a, int kind)
{
    if (!a)
        return 0;
    return kind == UIART_ICON ? a->nicon : a->nbmp;
}

void uiart_blit(ui *u, const res_bitmap *bm, int x, int y, int transparent)
{
    uiart_blit_clip(u, bm, x, y, transparent, 0, 0, u->w, u->h);
}

/* Blit clipped to a rectangle (the dialogue band's tiles must not paint
 * past the panel rect — uiart_blit only clips to the frame). */
void uiart_blit_clip(ui *u, const res_bitmap *bm, int x, int y, int transparent,
                     int cx, int cy, int cw, int ch)
{
    int gx, gy;
    if (!u || !bm || !bm->px)
        return;
    /* the widget display list's scissor lives on the ui as well */
    if (u->clip_on) {
        if (cx < u->clip_x) {
            cw -= u->clip_x - cx;
            cx = u->clip_x;
        }
        if (cy < u->clip_y) {
            ch -= u->clip_y - cy;
            cy = u->clip_y;
        }
        if (cx + cw > u->clip_x + u->clip_w)
            cw = u->clip_x + u->clip_w - cx;
        if (cy + ch > u->clip_y + u->clip_h)
            ch = u->clip_y + u->clip_h - cy;
    }
    for (gy = 0; gy < bm->h; gy++) {
        int dy = y + gy;
        if (dy < cy || dy >= cy + ch || dy < 0 || dy >= u->h)
            continue;
        for (gx = 0; gx < bm->w; gx++) {
            int dx = x + gx;
            uint8_t v;
            if (dx < cx || dx >= cx + cw || dx < 0 || dx >= u->w)
                continue;
            v = bm->px[gy * bm->w + gx];
            if (transparent >= 0 && v == (uint8_t)transparent)
                continue;
            u->frame[(size_t)dy * (size_t)u->pitch + (size_t)dx] = v;
        }
    }
}

/* Nearest-neighbour sub-rect blit. The source coordinate uses the pixel
 * centre, (2*x+1) * sw / (2*dw), which is what a GPU quad with edge UVs and
 * nearest sampling produces. */
void uiart_blit_part_scaled(ui *u, const res_bitmap *bm, int sx, int sy, int sw,
                            int sh, int dx, int dy, int dw, int dh,
                            int transparent)
{
    int x, y;
    if (!u || !bm || !bm->px || sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0)
        return;
    for (y = 0; y < dh; y++) {
        int py = dy + y;
        int syy;
        if (py < 0 || py >= u->h)
            continue;
        if (u->clip_on && (py < u->clip_y || py >= u->clip_y + u->clip_h))
            continue;
        syy = sy + (int)(((long long)(2 * y + 1) * sh) / (2 * dh));
        if (syy < 0 || syy >= bm->h)
            continue;
        for (x = 0; x < dw; x++) {
            int px = dx + x;
            int sxx;
            uint8_t v;
            if (px < 0 || px >= u->w)
                continue;
            if (u->clip_on && (px < u->clip_x || px >= u->clip_x + u->clip_w))
                continue;
            sxx = sx + (int)(((long long)(2 * x + 1) * sw) / (2 * dw));
            if (sxx < 0 || sxx >= bm->w)
                continue;
            v = bm->px[syy * bm->w + sxx];
            if (transparent >= 0 && v == (uint8_t)transparent)
                continue;
            u->frame[(size_t)py * (size_t)u->pitch + (size_t)px] = v;
        }
    }
}
