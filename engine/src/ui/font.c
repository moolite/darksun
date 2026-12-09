/* engine/src/ui/font.c — decode and draw the RESOURCE.GFF bitmap font. */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#include "engine/font.h"

#include <string.h>

static uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static const gff_chunk *find_font(gff_file *res)
{
    const gff_chunk *c;
    int i, n;
    if (!res)
        return NULL;
    c = gff_find(res, "FONT", 100);
    if (c)
        return c;
    n = gff_chunk_count(res);
    for (i = 0; i < n; i++) {
        c = gff_chunk_at(res, i);
        if (c && memcmp(c->kind, "FONT", 4) == 0)
            return c;
    }
    return NULL;
}

int gpl_font_bind(gpl_font *f, const uint8_t *data, size_t len)
{
    uint16_t count, height;
    if (!f || !data || len < 8)
        return -1;
    count = rd16(data);
    height = rd16(data + 2);
    if (count == 0 || count > 256 || height == 0 || height > 32)
        return -1;
    if (8 + (size_t)count + (size_t)count * 2 > len)
        return -1;
    f->data = data;
    f->len = len;
    f->height = height;
    f->glyph_count = count;
    f->charmap = data + 8;
    f->offsets = data + 8 + count;
    return 0;
}

int gpl_font_load(gpl_font *f, gff_file *res)
{
    const gff_chunk *c;
    if (!f || !res)
        return -1;
    if (gff_index_chunks(res) < 0)
        return -1;
    c = find_font(res);
    if (!c)
        return -1;
    return gpl_font_bind(f, gff_file_bytes(res) + c->location, c->length);
}

/* Resolve a character to its glyph header offset and width. */
static int glyph_at(const gpl_font *f, unsigned char ch, unsigned *off,
                    unsigned *w)
{
    unsigned idx;
    if (!f || !off || !w)
        return -1;
    idx = f->charmap[ch];
    if (idx >= (unsigned)f->glyph_count)
        return -1;
    *off = rd16(f->offsets + idx * 2);
    if ((size_t)*off + 2 > f->len)
        return -1;
    *w = f->data[*off];
    if (*w > 64 || (size_t)*off + 2 + *w * (unsigned)f->height > f->len)
        return -1;
    return 0;
}

int gpl_font_glyph(const gpl_font *f, unsigned char ch, int *width,
                   const uint8_t **pixels)
{
    unsigned off, w;
    if (!width || !pixels || glyph_at(f, ch, &off, &w) != 0)
        return -1;
    *width = (int)w;
    *pixels = f->data + off + 2;
    return 0;
}

int gpl_font_advance(const gpl_font *f, unsigned char ch)
{
    unsigned off, w;
    if (glyph_at(f, ch, &off, &w) != 0)
        return 4;
    return (int)w + (int)f->data[off + 1];
}

int gpl_font_width(const gpl_font *f, const char *text)
{
    int total = 0;
    if (!f || !text)
        return 0;
    while (*text) {
        total += gpl_font_advance(f, (unsigned char)*text);
        text++;
    }
    return total;
}

void gpl_font_draw(const gpl_font *f, uint8_t *frame, int fw, int fh, int x,
                   int y, const char *text, uint8_t fg, uint8_t shadow)
{
    const uint8_t *pixels;
    int width, gx, gy;
    int cx = x, cy = y;
    if (!f || !frame || !text)
        return;
    while (*text) {
        if (*text == '\n') {
            cx = x;
            cy += f->height + 1;
            text++;
            continue;
        }
        if (gpl_font_glyph(f, (unsigned char)*text, &width, &pixels) != 0) {
            cx += 4;
            text++;
            continue;
        }
        for (gy = 0; gy < f->height; gy++) {
            int dy = cy + gy;
            if (dy < 0 || dy >= fh)
                continue;
            for (gx = 0; gx < width; gx++) {
                uint8_t v = pixels[gy * width + gx];
                int dx = cx + gx;
                uint8_t color;
                if (v == 0x00 || dx < 0 || dx >= fw)
                    continue;
                color = v == 0xFE ? fg : v == 0x14 ? shadow : v;
                frame[dy * fw + dx] = color;
            }
        }
        cx += gpl_font_advance(f, (unsigned char)*text);
        text++;
    }
}
