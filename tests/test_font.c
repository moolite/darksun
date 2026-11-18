/* test_font.c — the UI font format: glyph lookup, advance and drawing.
 *
 * A hand-built 256-glyph font with two real glyphs: 'A' (2x2, leading 1) and
 * 'B' (1x2, leading 0). The advance must be width + the per-glyph leading
 * byte — the game's FONT abuts (leading 0), the baked faces carry their gap
 * in the width. */
#include "engine/font.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

#define HEADER (8 + 256 + 256 * 2)
#define GLYPH_A HEADER
#define GLYPH_B (HEADER + 6)

int main(void)
{
    uint8_t blob[GLYPH_B + 4];
    gpl_font f;
    int w, x;
    const uint8_t *px;
    uint8_t frame[8 * 4];

    memset(blob, 0, sizeof(blob));
    blob[0] = 0x00; /* glyph count 256 */
    blob[1] = 0x01;
    blob[2] = 2; /* height 2 */
    for (x = 0; x < 256; x++)
        blob[8 + x] = (uint8_t)x; /* identity char map */
    for (x = 0; x < 256; x++) {
        uint16_t off = x == 'A' ? GLYPH_A : x == 'B' ? GLYPH_B : 0xFFFF;
        blob[8 + 256 + x * 2] = (uint8_t)(off & 0xFF);
        blob[8 + 256 + x * 2 + 1] = (uint8_t)(off >> 8);
    }
    /* glyph: width, leading, width*height palette indices */
    blob[GLYPH_A + 0] = 2;
    blob[GLYPH_A + 1] = 1; /* leading: advance 3 */
    blob[GLYPH_A + 2] = 0xFE;
    blob[GLYPH_A + 3] = 0x00;
    blob[GLYPH_A + 4] = 0x00;
    blob[GLYPH_A + 5] = 0xFE;
    blob[GLYPH_B + 0] = 1;
    blob[GLYPH_B + 1] = 0; /* leading: advance 1 */
    blob[GLYPH_B + 2] = 0xFE;
    blob[GLYPH_B + 3] = 0xFE;

    assert(gpl_font_bind(&f, blob, sizeof(blob)) == 0);
    assert(f.height == 2 && f.glyph_count == 256);

    assert(gpl_font_glyph(&f, 'A', &w, &px) == 0 && w == 2);
    assert(px[0] == 0xFE && px[3] == 0xFE);
    assert(gpl_font_glyph(&f, 'C', &w, &px) != 0);

    /* advance = width + leading; unresolved characters advance 4 */
    assert(gpl_font_advance(&f, 'A') == 3);
    assert(gpl_font_advance(&f, 'B') == 1);
    assert(gpl_font_advance(&f, 'C') == 4);
    assert(gpl_font_width(&f, "AB") == 4);

    /* drawing uses the advance: B lands at x + 3, not x + 3 + a gap */
    memset(frame, 0, sizeof(frame));
    gpl_font_draw(&f, frame, 8, 4, 1, 1, "AB", 7, 0);
    assert(frame[1 * 8 + 1] == 7); /* A */
    assert(frame[2 * 8 + 2] == 7);
    assert(frame[1 * 8 + 4] == 7); /* B at 1 + advance(A) */
    assert(frame[2 * 8 + 4] == 7);
    assert(frame[1 * 8 + 3] == 0);

    printf("test_font: ok\n");
    return 0;
}
