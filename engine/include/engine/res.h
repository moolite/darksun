/* engine/res.h — resource layer: region chunks, TILE/WALL bitmaps, palettes.
 * Layouts verified in wiki/formats/rgn.md and against OpenDS. */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#ifndef ENGINE_RES_H
#define ENGINE_RES_H

#include "engine/gff.h"
#include "engine/platform.h"

#define RES_TILE_W 16
#define RES_TILE_H 16
#define TILE RES_TILE_W
#define RES_MAP_W 128
#define RES_MAP_H 98
#define MAP_W RES_MAP_W
#define MAP_H RES_MAP_H

typedef struct res_bitmap {
    uint16_t w, h;
    uint8_t *px; /* palette indices, top-down, arena-owned */
} res_bitmap;

/* VGA 6-bit DAC value -> the 8-bit value the hardware shows. The DAC's 6 bits
 * become the top 6, with the top 2 bits repeated at the bottom, which is what
 * the game's screen really looks like (plain `<< 2` is up to 3 levels dark —
 * verified against a game screen, see wiki/formats/palettes.md). */
static inline uint8_t res_dac8(uint8_t v)
{
    return (uint8_t)((v << 2) | (v >> 4));
}

/* Decode frame 0 of a TILE/WALL/BMP chunk (bitmap container:
 * { u32 size, u16 frame_count, u32 frame_offsets[], frames } with each
 * frame { u16 w, u16 h, DS1-RLE rows, top-down: row_num = y }). Returns 0 on
 * success. */
int res_bitmap_decode(gff_file *f, const gff_chunk *c, res_bitmap *out);

/* Same, with an explicit row order: bottom_up != 0 reverses the rows. The
 * DS1 RLE stores rows top-down (row_num is the on-screen y), so decode with
 * 0 — which is what res_bitmap_decode does. The parameter is kept for
 * callers that may carry the other order. */
int res_bitmap_decode_ex(gff_file *f, const gff_chunk *c, res_bitmap *out,
                         int bottom_up);

/* Frames in a bitmap container (0 when the chunk is not one). The containers
 * really are animations: RESOURCE.GFF BMP 5014 (the combat blood splat) has
 * five frames, 13007 has 23. */
int res_bitmap_frame_count(gff_file *f, const gff_chunk *c);

/* Decode one frame of a bitmap container. Same result and row order as
 * res_bitmap_decode_ex; `frame` 0 is the still all older callers use. */
int res_bitmap_decode_frame(gff_file *f, const gff_chunk *c, int frame,
                            res_bitmap *out, int bottom_up);

/* DS1 portraits: GPLDATA.GFF `PORT` chunks, 32x32, top-down like the other
 * DS1-RLE bitmaps. A script's `showpic <id>` names `PORT <id>` directly — the
 * arena intro asks for 118 and 119 and those chunks are the speakers' faces.
 * Returns 0 on success. */
int res_portrait_load(gff_file *f, int32_t id, res_bitmap *out);

/* Region heap directory from the GFFI chunk:
 * { u32 count, u32 base, (count-1) x { u32 off, u32 size } }. */
typedef struct res_heap_entry {
    uint32_t off, size;
} res_heap_entry;
typedef struct res_heap {
    res_heap_entry *entries;
    int count;
} res_heap;
int res_heap_parse(gff_file *f, res_heap *out);

/* RMAP floor cells hold *1-based* record ids (0 never occurs in the shipped
 * data, and the maximum equals the record count), so the heap index is
 * value - 1. Verified against a game screen: with the 0-based reading the
 * prison floor drew record+2 and looked like brick instead of sand. */
#define RES_RMAP_RECORD(v) ((int)(v) - 1)

/* Palette: region's own PAL chunk (DS2), else RESOURCE.GFF's CPAL 200 /
 * lowest PAL (DS1). res_f may be the region or RESOURCE; pass both when
 * unsure: region first, then res. Returns 0 on success. */
int res_palette_load(gff_file *region, gff_file *res, engine_palette *out);

/* Load a specific palette chunk (e.g. CPAL 300 = DS1 "deep red" family)
 * from `res`, falling back to the region's own PAL. */
int res_palette_load_id(gff_file *region, gff_file *res, const char *kind,
                        int32_t id, engine_palette *out);

/* GMAP fields (the region grid is copied into gpl_world verbatim).
 * 0x40 is MAP_BLOCK (movement and the original get_los line test);
 * 0x80 is the script-settable special flag (OpenDS names it LOS).
 * The low five bits are a DS1 render-only wall sprite index. */
#define GMAP_WALL_INDEX(b) ((b) & 0x1F)
#define GMAP_BLOCKED(b) (((b) & 0x40) != 0)
#define GMAP_LOS(b) (((b) & 0x80) != 0)

#endif
