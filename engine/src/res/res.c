/* res.c — bitmaps (DS1 RLE codec), heap directory, palettes.
 *
 * DS1 RLE (per OpenDS image-extract, round-trip proven):
 * bitmap container { u32 size, u16 frame_count, u32 frame_offsets[] },
 * frame { u16 w, u16 h } + rows stored TOP-DOWN (row_num = y):
 *   row: u8 row_num (0xFF = end; img_y = row_num)
 *   span: u8 startx, u8 flags (bit0 startx+=256, bit7 last span),
 *         u8 unused, u8 clen, clen code bytes
 *   codes: even -> code/2+1 literals; odd -> next byte x code/2+1. */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#include "engine/res.h"

#include <string.h>

static uint32_t rd_u32(const uint8_t *b)
{
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) |
           ((uint32_t)b[3] << 24);
}

static uint16_t rd_u16(const uint8_t *b)
{
    return (uint16_t)((uint32_t)b[0] | ((uint32_t)b[1] << 8));
}

static const gff_chunk *lowest_chunk(gff_file *f, const char *kind)
{
    const gff_chunk *best = NULL;
    int i, n = gff_chunk_count(f);
    for (i = 0; i < n; i++) {
        const gff_chunk *c = gff_chunk_at(f, i);
        if (memcmp(c->kind, kind, 4) == 0 &&
            (!best || c->id < best->id))
            best = c;
    }
    return best;
}

int res_bitmap_decode(gff_file *f, const gff_chunk *c, res_bitmap *out)
{
    return res_bitmap_decode_ex(f, c, out, 0);
}

int res_bitmap_frame_count(gff_file *f, const gff_chunk *c)
{
    const uint8_t *seg;
    if (!f || !c || c->length < 6)
        return 0;
    seg = gff_file_bytes(f) + c->location;
    return (int)rd_u16(seg + 4);
}

int res_bitmap_decode_ex(gff_file *f, const gff_chunk *c, res_bitmap *out,
                         int bottom_up)
{
    return res_bitmap_decode_frame(f, c, 0, out, bottom_up);
}

int res_bitmap_decode_frame(gff_file *f, const gff_chunk *c, int frame,
                            res_bitmap *out, int bottom_up)
{
    const uint8_t *seg = gff_file_bytes(f) + c->location;
    uint32_t s = c->length;
    uint16_t frame_count;
    uint32_t frame_off;
    uint32_t fp;
    uint16_t w, h;
    uint32_t p;
    int rows = 0;
    if (s < 10 || !out)
        return -1;
    frame_count = rd_u16(seg + 4);
    if (frame_count == 0 || frame < 0 || frame >= (int)frame_count)
        return -1;
    if (6 + (uint32_t)frame * 4 + 4 > s)
        return -1;
    frame_off = rd_u32(seg + 6 + (uint32_t)frame * 4);
    if (frame_off + 4 > s)
        return -1;
    fp = c->location + frame_off;
    w = rd_u16(gff_file_bytes(f) + fp);
    h = rd_u16(gff_file_bytes(f) + fp + 2);
    if (w == 0 || h == 0 || w > 4096 || h > 4096)
        return -1;
    p = frame_off + 4;

    out->w = w;
    out->h = h;
    out->px = (uint8_t *)engine_arena_alloc(
        gff_arena(f), (size_t)w * (size_t)h, 16);
    if (!out->px)
        return -1;
    memset(out->px, 0, (size_t)w * (size_t)h);

    while (p + 6 <= s && rows < h) {
        int row_num = seg[p++];
        int img_row;
        if (row_num == 0xFF)
            break;
        if (row_num >= h)
            return -1;
        img_row = bottom_up ? h - row_num - 1 : row_num;
        for (;;) { /* spans until last-span flag */
            unsigned startx, flags, clen, i;
            if (p + 4 > s)
                return -1;
            startx = seg[p];
            flags = seg[p + 1];
            clen = seg[p + 3]; /* seg[p+2] = unused */
            p += 4;
            if (flags & 0x01)
                startx += 256;
            if (p + clen > s)
                return -1;
            i = 0;
            while (i < clen) {
                unsigned code = seg[p + i];
                unsigned run = code / 2 + 1;
                i++;
                if (code % 2 == 0) { /* literal run */
                    unsigned k;
                    for (k = 0; k < run; k++) {
                        if (i >= clen)
                            return -1;
                        if (startx < w)
                            out->px[img_row * w + startx] = seg[p + i];
                        i++;
                        startx++;
                    }
                } else { /* repeated index */
                    uint8_t repeated;
                    unsigned k;
                    if (i >= clen)
                        return -1;
                    repeated = seg[p + i];
                    i++;
                    for (k = 0; k < run; k++) {
                        if (startx < w)
                            out->px[img_row * w + startx] = repeated;
                        startx++;
                    }
                }
            }
            p += clen;
            if (flags & 0x80)
                break; /* last span of row */
        }
        rows++;
    }
    return 0;
}

int res_portrait_load(gff_file *f, int32_t id, res_bitmap *out)
{
    const gff_chunk *c;
    if (!f || !out)
        return -1;
    if (gff_index_chunks(f) < 0)
        return -1;
    c = gff_find(f, "PORT", id);
    if (!c)
        return -1;
    /* portraits use the same top-down DS1-RLE rows as every other bitmap */
    return res_bitmap_decode_ex(f, c, out, 0);
}

int res_heap_parse(gff_file *f, res_heap *out)
{
    const gff_chunk *c = gff_find(f, "GFFI", 0);
    const uint8_t *b;
    uint32_t count, base, prev_end;
    int i;
    if (!c || c->length < 8)
        return -1;
    b = gff_file_bytes(f) + c->location;
    count = rd_u32(b);
    base = rd_u32(b + 4);
    if (count == 0 || count > 1024)
        return -1;
    /* The directory is a list of *end* offsets: entry i is
     * { u32 size, u32 end } for record i, whose start is the previous entry's
     * end (record 0 starts at `base`). Only count-1 pairs are stored — the
     * last record's size is the trailing word. Verified on RGN1C: base 0x1c +
     * 127 = 0x9b (entry 0's end), and the final end + trailing size lands
     * exactly on RMAP. Reading {size, start} instead shifts every record by
     * one and loses the last, which is what this used to do. */
    if (c->length < 8 + (uint32_t)(count - 1) * 8 + 4)
        return -1;
    out->count = (int)count;
    out->entries = (res_heap_entry *)engine_arena_alloc(
        gff_arena(f), (size_t)out->count * sizeof(res_heap_entry), 8);
    if (!out->entries)
        return -1;
    prev_end = base;
    for (i = 0; i < (int)count - 1; i++) {
        const uint8_t *e = b + 8 + (uint32_t)i * 8;
        out->entries[i].size = rd_u32(e);
        out->entries[i].off = prev_end;
        prev_end = rd_u32(e + 4);
    }
    out->entries[count - 1].off = prev_end;
    out->entries[count - 1].size = rd_u32(b + 8 + (uint32_t)(count - 1) * 8);
    return 0;
}

int res_palette_load_id(gff_file *region, gff_file *res, const char *kind,
                        int32_t id, engine_palette *out)
{
    const gff_chunk *c = NULL;
    const gff_file *src;
    int i;
    if (region) {
        c = gff_find(region, "PAL", 0);
        src = region;
    }
    if (!c && res) {
        c = gff_find(res, kind, id);
        src = res;
    }
    if (!c)
        return res_palette_load(region, res, out);
    if (c->length < 768)
        return -1;
    {
        const uint8_t *d = gff_file_bytes(src) + c->location;
        for (i = 0; i < 256; i++) {
            out->r[i] = res_dac8(d[i * 3 + 0]);
            out->g[i] = res_dac8(d[i * 3 + 1]);
            out->b[i] = res_dac8(d[i * 3 + 2]);
        }
    }
    return 0;
}

int res_palette_load(gff_file *region, gff_file *res, engine_palette *out)
{
    const gff_chunk *c = NULL;
    int i, n;
    if (region) {
        c = gff_find(region, "PAL", 0);
    }
    if (!c && res) {
        /* engine default per DSUN.EXE RE: CPAL[region_family_id], most
         * commonly CPAL 200 ("ds1-rust"); PAL 1000 is the legacy fallback */
        c = gff_find(res, "CPAL", 200);
        if (!c)
            c = gff_find(res, "PAL", 1000);
        if (!c)
            c = lowest_chunk(res, "PAL");
    }
    if (!c)
        return -1;
    if (c->length < 768)
        return -1;
    {
        const uint8_t *d = gff_file_bytes(region ? region : res) + c->location;
        for (i = 0; i < 256; i++) {
            out->r[i] = res_dac8(d[i * 3 + 0]);
            out->g[i] = res_dac8(d[i * 3 + 1]);
            out->b[i] = res_dac8(d[i * 3 + 2]);
        }
    }
    n = 0; (void)n;
    return 0;
}
