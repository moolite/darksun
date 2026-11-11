/* res.c — heap directory + TILE decode.
 *
 * Heap directory: wiki/formats/rgn.md (verified).
 * TILE codec: DS1 RLE, per OpenDS image-extract (round-trip proven):
 *   rows stored bottom-up; each row = u8 row_num (0xFF terminates), then
 *   spans { u8 startx, u8 flags, u8 unused, u8 clen, clen code bytes }:
 *   flags bit0 = startx += 256, bit7 = last span of the row; codes:
 *   even code = code/2+1 literal palette indices follow, odd code = the
 *   next byte repeated code/2+1 times. */
#include "engine/res.h"

#include <string.h>

static uint32_t rd_u32(const uint8_t *b)
{
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) |
           ((uint32_t)b[3] << 24);
}

const gff_field *res_find_field(const gff_field *fields, int n,
                                const char *label)
{
    int i;
    for (i = 0; i < n; i++)
        if (memcmp(fields[i].label, label, 4) == 0)
            return &fields[i];
    return NULL;
}

int res_heap_parse(const gff_file *f, const gff_field *dir, res_heap *out)
{
    const uint8_t *b = gff_file_bytes(f);
    uint32_t o = dir->off;
    uint32_t count;
    int i;
    if (dir->size < 8)
        return -1;
    count = rd_u32(b + o);
    if (count == 0 || count > 1024)
        return -1;
    out->count = (int)count - 1; /* table holds count-1 entries + tail */
    out->entries = (res_heap_entry *)engine_arena_alloc(
        gff_arena(f), (size_t)out->count * sizeof(res_heap_entry), 8);
    if (!out->entries)
        return -1;
    for (i = 0; i < out->count; i++) {
        const uint8_t *e = b + o + 8 + (uint32_t)i * 8;
        out->entries[i].size = rd_u32(e);
        out->entries[i].off = rd_u32(e + 4);
    }
    return 0;
}

int res_tileset_decode(const gff_file *f, const res_heap_entry *e,
                       uint8_t px[RES_TILE_W * RES_TILE_H])
{
    const uint8_t *seg = gff_file_bytes(f) + e->off;
    uint32_t s = e->size, p = 14; /* 14-byte record header */
    int rows = 0;
    memset(px, 0, RES_TILE_W * RES_TILE_H);
    while (p < s && rows < RES_TILE_H) {
        int row_num = seg[p++];
        int img_row;
        if (row_num == 0xFF)
            break; /* end of image */
        if (row_num >= RES_TILE_H)
            return -1;
        img_row = RES_TILE_H - row_num - 1; /* stored bottom-up */
        /* spans until the last-span flag */
        for (;;) {
            unsigned startx, flags, clen, i;
            if (p + 4 > s)
                return -1;
            startx = seg[p];
            flags = seg[p + 1];
            /* seg[p+2] = unknown byte, libgff reads and ignores it */
            clen = seg[p + 3];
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
                if (code % 2 == 0) { /* literals */
                    unsigned k;
                    for (k = 0; k < run; k++) {
                        if (i >= clen)
                            return -1;
                        if (startx < RES_TILE_W)
                            px[img_row * RES_TILE_W + startx] = seg[p + i];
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
                        if (startx < RES_TILE_W)
                            px[img_row * RES_TILE_W + startx] = repeated;
                        startx++;
                    }
                }
            }
            p += clen;
            if (flags & 0x80)
                break; /* last span of this row */
        }
        rows++;
    }
    return 0;
}
