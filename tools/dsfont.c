/* dsfont.c — decode/inspect the RESOURCE.GFF FONT chunk.
 *
 * Usage: dsfont RESOURCE.GFF [CHAR]
 *
 * The chunk id is 100 (8299 bytes). Current hypothesis:
 *   +0   8-byte header
 *   +8   256-byte character map (identity in the shipped data)
 *   +264 256 little-endian u16 glyph offsets (relative to chunk start)
 *   glyph data begins at the first offset (0x308)
 */
#include "engine/engine.h"
#include "engine/gff.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned rd16(const uint8_t *b)
{
    return (unsigned)b[0] | ((unsigned)b[1] << 8);
}

static void render_pixels(const uint8_t *p, int w, int h, int col_major)
{
    int x, y;
    for (y = 0; y < h; y++) {
        printf("    ");
        for (x = 0; x < w; x++) {
            uint8_t v = col_major ? p[x * h + y] : p[y * w + x];
            putchar(v == 0xfe ? '#' : v == 0x14 ? '+' : v == 0x00 ? ' ' : '?');
        }
        putchar('\n');
    }
}

int main(int argc, char **argv)
{
    engine_arena *a;
    gff_file *f;
    const gff_chunk *c;
    const uint8_t *b;
    unsigned char ch = 'A';
    unsigned off, next, size;
    int i;

    if (argc < 2) {
        fprintf(stderr, "usage: %s RESOURCE.GFF [CHAR]\n", argv[0]);
        return 2;
    }
    if (argc > 2)
        ch = (unsigned char)argv[2][0];
    a = engine_arena_create(64 * 1024 * 1024);
    f = gff_open(a, argv[1]);
    if (!f || gff_index_chunks(f) < 0) {
        fprintf(stderr, "dsfont: cannot read %s\n", argv[1]);
        return 1;
    }
    c = gff_find(f, "FONT", 100);
    if (!c) {
        fprintf(stderr, "dsfont: FONT id 100 not found\n");
        return 1;
    }
    b = gff_file_bytes(f) + c->location;
    printf("FONT id=%d len=%u\n", c->id, c->length);
    printf("header:");
    for (i = 0; i < 8; i++)
        printf(" %02x", b[i]);
    printf("  (u16 %u %u %u %u)\n", rd16(b), rd16(b + 2), rd16(b + 4),
           rd16(b + 6));
    printf("charmap[0..7]:");
    for (i = 0; i < 8; i++)
        printf(" %u", b[8 + i]);
    printf("... charmap[%d]=%u\n", ch, b[8 + ch]);
    for (i = 32; i < 127; i += 16) {
        int j;
        printf("offsets %3d..%3d:", i, i + 15);
        for (j = 0; j < 16; j++)
            printf(" %04x", rd16(b + 264 + 2 * (i + j)));
        printf("\n");
    }
    off = rd16(b + 264 + 2 * ch);
    next = rd16(b + 264 + 2 * (ch + 1));
    size = next - off;
    printf("glyph '%c' (%u): offset 0x%x size %u\n", ch, ch, off, size);
    if (off + size > c->length) {
        printf("offset out of range\n");
        return 1;
    }
    printf("bytes:");
    for (i = 0; i < (int)size && i < 80; i++)
        printf(" %02x", b[off + i]);
    printf("\n");
    if (size >= 2) {
        int w = b[off];
        printf("width=%u byte1=%u size=%u\n", w, b[off + 1], size);
        if (w > 0 && w <= 32 && size >= 1 + w * 9) {
            printf("off+1 row-major %dx9 (0xfe=#, 0x14=+, 0=space):\n", w);
            render_pixels(b + off + 1, w, 9, 0);
            printf("off+1 column-major %dx9:\n", w);
            render_pixels(b + off + 1, w, 9, 1);
        }
        if (w > 0 && w <= 32 && size >= 2 + w * 9) {
            printf("off+2 row-major %dx9:\n", w);
            render_pixels(b + off + 2, w, 9, 0);
        }
    }
    engine_arena_destroy(a);
    return 0;
}
