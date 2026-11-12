/* engine/res.h — resource layer: region chunks, TILE/WALL bitmaps, palettes.
 * Layouts verified in wiki/formats/rgn.md and against OpenDS. */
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

/* Decode frame 0 of a TILE/WALL/BMP chunk (bitmap container:
 * { u32 size, u16 frame_count, u32 frame_offsets[], frames } with each
 * frame { u16 w, u16 h, DS1-RLE rows }. Returns 0 on success. */
int res_bitmap_decode(gff_file *f, const gff_chunk *c, res_bitmap *out);

/* Same, with explicit row order: bottom_up != 0 flips rows (TILE/WALL/BMP
 * store rows bottom-up; DS1 PORT portraits store them top-down). */
int res_bitmap_decode_ex(gff_file *f, const gff_chunk *c, res_bitmap *out,
                         int bottom_up);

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

/* Palette: region's own PAL chunk (DS2), else RESOURCE.GFF's CPAL 200 /
 * lowest PAL (DS1). res_f may be the region or RESOURCE; pass both when
 * unsure: region first, then res. Returns 0 on success. */
int res_palette_load(gff_file *region, gff_file *res, engine_palette *out);

/* Load a specific palette chunk (e.g. CPAL 300 = DS1 "deep red" family)
 * from `res`, falling back to the region's own PAL. */
int res_palette_load_id(gff_file *region, gff_file *res, const char *kind,
                        int32_t id, engine_palette *out);

/* GMAP fields. */
#define GMAP_WALL_INDEX(b) ((b) & 0x1F)
#define GMAP_BLOCKED(b) (((b) & 0x40) != 0)
#define GMAP_LOS(b) (((b) & 0x80) != 0)

#endif
