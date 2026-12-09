/* engine/gff.h — GFFI v3.0 container reader.
 *
 * Verified layout (see wiki/formats/gff.md):
 *   u32 magic 'GFFI', u32 version (3.0), u32 header size (28),
 *   u32 struct-table offset (near EOF), u32 struct-table size,
 *   u32 file_flags (0x14: 8 on DS2 regions/CHARSAVE), u32 type counter (0x18).
 * Payload starts at 0x1C; stoff+stsize == file size.
 *
 * Struct definition head: { u32 type, u32 size, u16 nfields }.
 * Field encodings vary per file family; this API exposes the common
 * "simple" field format { label:4s, u32 type, u32 count, u32 off, u32 size }
 * (regions) plus raw table access for the labeled-group variant (CHARSAVE). */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#ifndef ENGINE_GFF_H
#define ENGINE_GFF_H

#include <stdint.h>

#include "engine/arena.h"

#define GFF_FIELD_MAX 32

typedef struct gff_header {
    uint32_t version;      /* 0x00030000 = 3.0 */
    uint32_t header_size;  /* 28 */
    uint32_t table_off;    /* struct-definition table offset */
    uint32_t table_size;
    uint32_t file_flags;   /* header 0x14 */
    uint32_t type_counter; /* header 0x18 */
    uint32_t payload_off;  /* 0x1C */
    size_t   file_size;
} gff_header;

typedef struct gff_def {
    uint32_t type;
    uint32_t size;
    uint16_t nfields;
    uint32_t offset; /* abs offset of the def within the file */
} gff_def;

typedef struct gff_field {
    char label[5];   /* 4 chars + NUL */
    uint32_t type;
    uint32_t count;
    uint32_t off;    /* payload-absolute */
    uint32_t size;
} gff_field;

typedef struct gff_file gff_file;

/* Load the whole file into `arena` and parse the header. */
gff_file *gff_open(engine_arena *arena, const char *path);
void gff_close(gff_file *f);

const gff_header *gff_get_header(const gff_file *f);

/* Walk struct definitions. Returns the number of defs found; fills up to
 * `max` entries. Returns <0 on malformed table. */
int gff_defs(const gff_file *f, gff_def *out, int max);

/* Parse defs using the simple field format. Returns the number of fields
 * parsed (0 if the def doesn't use this format), or -1 if it would exceed
 * `max`. Heuristic: labels must be printable ASCII. */
int gff_def_fields(const gff_file *f, const gff_def *d, gff_field *out,
                   int max);

/* --- TOC chunk index (the "struct table" region is the TOC) ---
 *
 * TOC layout (verified against OpenDS gff-edit):
 *   u32 types_offset (relative to TOC start), u32 free_list,
 *   u16 num_types,
 *   per type: kind[4], u32 raw_count (bit31 = segmented),
 *     indexed:  raw_count entries of { i32 id, u32 location, u32 length }
 *     segmented: i32 seg_count, i32 seg_loc_id, u32 num_entries,
 *                num_entries x { i32 first_id, i32 num_chunks },
 *                resolved via the seg_loc_id-th GFFI chunk's secondary
 *                table: u32 entry_count + entries { u32 loc, u32 len }.
 */
typedef struct gff_chunk {
    char kind[5];
    int32_t id;
    uint32_t location, length;
} gff_chunk;

/* Build the chunk index (indexed + segmented types). Returns the number
 * of chunks, or -1 on malformed TOC. */
int gff_index_chunks(gff_file *f);

/* Find a chunk by kind + id (kind is 4 chars, NUL-padded). */
const gff_chunk *gff_find(gff_file *f, const char *kind, int32_t id);
int gff_chunk_count(const gff_file *f);
const gff_chunk *gff_chunk_at(const gff_file *f, int i);

/* Replace one chunk's bytes in a copy of the file. A length change is
 * allowed: the returned buffer (arena-owned) has the chunk resized, every
 * chunk location after it shifted, the header's table offset moved, and
 * the chunk's length updated in the TOC (indexed) or its GFFI secondary
 * table (segmented). Returns NULL if the chunk is not found/has no room.
 * Replacing a GFFI chunk itself is not supported. */
const uint8_t *gff_replace_chunk(engine_arena *arena, gff_file *f,
                                 const char *kind, int32_t id,
                                 const uint8_t *data, size_t len,
                                 size_t *out_len);

/* Pointer into the loaded file (payload-relative helpers included). */
engine_arena *gff_arena(const gff_file *f);
const uint8_t *gff_file_bytes(const gff_file *f);
const uint8_t *gff_payload(const gff_file *f);
size_t gff_payload_len(const gff_file *f);

#endif
