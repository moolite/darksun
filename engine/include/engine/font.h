/* engine/font.h — the RESOURCE.GFF bitmap font (FONT id 100).
 *
 * Layout (verified with tools/dsfont against SL RESOURCE.GFF):
 *   +0   u16 glyph_count (256)
 *   +2   u16 height (9)
 *   +4   u16, u16 reserved (0)
 *   +8   glyph_count-byte character map (code -> glyph index; identity)
 *   +8+N N x u16 glyph offsets, relative to the chunk start
 *   glyph: u8 width, u8 leading, width*height bytes of palette indices
 *          (0xFE foreground, 0x14 shadow, 0x00 transparent), one trailer byte.
 *          The advance is width + leading; the shipped FONT has leading 0 for
 *          every glyph, so its cells abut.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#ifndef ENGINE_FONT_H
#define ENGINE_FONT_H

#include <stddef.h>
#include <stdint.h>

#include "engine/gff.h"

typedef struct gpl_font {
    const uint8_t *data;
    size_t len;
    int height;
    int glyph_count;
    const uint8_t *charmap;
    const uint8_t *offsets; /* glyph_count little-endian u16 */
} gpl_font;

/* Load the UI font from RESOURCE.GFF. Returns 0 on success. */
int gpl_font_load(gpl_font *f, gff_file *res);

/* Bind an in-memory font blob in the same layout as the FONT chunk: this is
 * how the baked typefaces in engine/fonts.h are attached. Returns 0 on
 * success; the data must outlive the font. */
int gpl_font_bind(gpl_font *f, const uint8_t *data, size_t len);

/* Resolve one character: width and pointer to width*height pixel indices.
 * Returns 0 on success, -1 for an invalid glyph. */
int gpl_font_glyph(const gpl_font *f, unsigned char ch, int *width,
                   const uint8_t **pixels);

/* Advance of one character: its width plus the per-glyph leading byte.
 * Returns 4 for an unresolved glyph. */
int gpl_font_advance(const gpl_font *f, unsigned char ch);

/* Advance width of a single line (sum of the per-glyph advances). */
int gpl_font_width(const gpl_font *f, const char *text);

/* Draw `text` into an 8-bit framebuffer. 0xFE maps to `fg`, 0x14 to
 * `shadow`, 0x00 is transparent; other source indices are kept. */
void gpl_font_draw(const gpl_font *f, uint8_t *frame, int fw, int fh, int x,
                   int y, const char *text, uint8_t fg, uint8_t shadow);

#endif
