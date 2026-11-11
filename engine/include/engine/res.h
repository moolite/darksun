/* engine/res.h — resource layer: region heap directory and tileset decode.
 * See wiki/formats/rgn.md. All decoding verified against SL RGN02/RGN1C. */
#ifndef ENGINE_RES_H
#define ENGINE_RES_H

#include "engine/gff.h"

#define RES_TILE_W 16
#define RES_TILE_H 16

typedef struct res_heap_entry {
    uint32_t off; /* payload-absolute */
    uint32_t size;
} res_heap_entry;

typedef struct res_heap {
    res_heap_entry *entries;
    int count;
} res_heap;

/* Parse the region's GFFI directory block (the labeled "GFFI" field).
 * Returns 0 on success. */
int res_heap_parse(const gff_file *f, const gff_field *dir, res_heap *out);

/* Convenience: find a labeled field among parsed fields. */
const gff_field *res_find_field(const gff_field *fields, int n,
                                const char *label);

/* engine arena that owns the gff_file's memory (for sub-allocations). */
engine_arena *gff_arena(const gff_file *f);

/* Decode a tileset record (heap entry) into 256 palette indices.
 * Rows shorter than 16 px are zero-padded. Returns 0 on success. */
int res_tileset_decode(const gff_file *f, const res_heap_entry *e,
                       uint8_t px[RES_TILE_W * RES_TILE_H]);

#endif
