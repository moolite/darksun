/* res.c — heap directory + tileset decode. Layouts documented in
 * wiki/formats/rgn.md and verified in tests against SL data. */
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
    uint32_t count, base;
    int i;
    if (dir->size < 8)
        return -1;
    count = rd_u32(b + o);
    base = rd_u32(b + o + 4);
    (void)base;
    if (count == 0 || count > 1024)
        return -1;
    /* the table fits count-1 entries of {u32 size, u32 off} */
    out->count = (int)count - 1;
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
    int row = 0;
    memset(px, 0, RES_TILE_W * RES_TILE_H);
    while (p + 5 <= s && row < RES_TILE_H) {
        uint8_t len = seg[p + 4]; /* bytes of pixel data that follow */
        uint32_t avail = s - (p + 5);
        uint32_t n = len ? (uint32_t)len - 1 : 0;
        uint32_t i;
        if (seg[p + 2] != 0x80 || seg[p + 3] != 0x10)
            break; /* not a row marker */
        if (n > avail)
            n = avail;
        if (n > RES_TILE_W)
            n = RES_TILE_W;
        for (i = 0; i < n; i++)
            px[row * RES_TILE_W + i] = seg[p + 5 + i];
        p += 5 + len;
        row++;
    }
    return 0;
}
