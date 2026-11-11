/* gff.c — GFFI v3.0 reader: header, TOC chunk index (indexed + segmented
 * types), and the region "simple field" view (a lens over the same TOC).
 *
 * TOC format per OpenDS gff-edit (round-trip proven):
 *   u32 types_offset (relative to TOC), u32 free_list, u16 num_types,
 *   per type: kind[4], u32 raw_count (bit31 = segmented),
 *     indexed:   raw_count x { i32 id, u32 location, u32 length }
 *     segmented: i32 seg_count, i32 seg_loc_id, u32 num_entries,
 *                num_entries x { i32 first_id, i32 num_chunks }
 *   segmented types resolve through the seg_loc_id-th GFFI chunk's
 *   secondary table: u32 entry_count, then { u32 loc, u32 len } entries.
 */
#include "engine/gff.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct gff_file {
    engine_arena *arena; /* owner of this struct + file bytes */
    uint8_t *bytes;      /* whole file, arena-owned */
    size_t size;
    gff_header hdr;
    gff_chunk *chunks; /* TOC chunk index (NULL until gff_index_chunks) */
    int nchunks, chunk_cap;
};

static uint32_t rd_u32(const uint8_t *b)
{
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) |
           ((uint32_t)b[3] << 24);
}

static uint16_t rd_u16(const uint8_t *b)
{
    return (uint16_t)((uint32_t)b[0] | ((uint32_t)b[1] << 8));
}

static int label_printable(const uint8_t *b)
{
    int i;
    for (i = 0; i < 4; i++) {
        uint8_t c = b[i];
        if (c < 0x20 || c > 0x7E)
            return 0;
    }
    return 1;
}

gff_file *gff_open(engine_arena *arena, const char *path)
{
    FILE *fp = fopen(path, "rb");
    gff_file *f;
    long len;
    if (!fp)
        return NULL;
    fseek(fp, 0, SEEK_END);
    len = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (len < 28) {
        fclose(fp);
        return NULL;
    }
    f = (gff_file *)engine_arena_alloc(arena, sizeof(*f), 8);
    if (!f) {
        fclose(fp);
        return NULL;
    }
    memset(f, 0, sizeof(*f));
    f->arena = arena;
    f->bytes = (uint8_t *)engine_arena_alloc(arena, (size_t)len, 16);
    if (!f->bytes || fread(f->bytes, 1, (size_t)len, fp) != (size_t)len) {
        fclose(fp);
        return NULL;
    }
    fclose(fp);
    f->size = (size_t)len;
    if (memcmp(f->bytes, "GFFI", 4) != 0)
        return NULL;

    f->hdr.version = rd_u32(f->bytes + 4);
    f->hdr.header_size = rd_u32(f->bytes + 8);
    f->hdr.table_off = rd_u32(f->bytes + 12);
    f->hdr.table_size = rd_u32(f->bytes + 16);
    f->hdr.file_flags = rd_u32(f->bytes + 20);
    f->hdr.type_counter = rd_u32(f->bytes + 24);
    f->hdr.payload_off = f->hdr.header_size;
    f->hdr.file_size = f->size;

    if (f->hdr.header_size != 28)
        return NULL;
    if ((size_t)f->hdr.table_off + f->hdr.table_size > f->size)
        return NULL; /* TOC may be followed by extra data (GPLDATA.GFF) */
    return f;
}

void gff_close(gff_file *f)
{
    (void)f; /* memory is arena-owned */
}

const gff_header *gff_get_header(const gff_file *f)
{
    return &f->hdr;
}

/* --- region "simple field" view (first TOC type's entries) --- */

int gff_defs(const gff_file *f, gff_def *out, int max)
{
    gff_def *d;
    if (max < 1 || f->hdr.table_size < 10)
        return 0;
    d = &out[0];
    d->offset = f->hdr.table_off;
    d->type = rd_u32(f->bytes + d->offset);
    d->size = rd_u32(f->bytes + d->offset + 4);
    d->nfields = rd_u16(f->bytes + d->offset + 8);
    if (d->nfields > 4096)
        return -1;
    return 1;
}

int gff_def_fields(const gff_file *f, const gff_def *d, gff_field *out,
                   int max)
{
    uint32_t o = d->offset + 10;
    int n;
    for (n = 0; n < d->nfields && n < max; n++) {
        gff_field *fld = &out[n];
        uint32_t sz;
        if (!label_printable(f->bytes + o))
            return n;
        memcpy(fld->label, f->bytes + o, 4);
        fld->label[4] = '\0';
        fld->type = rd_u32(f->bytes + o + 4);
        fld->count = rd_u32(f->bytes + o + 8);
        fld->off = rd_u32(f->bytes + o + 12);
        sz = rd_u32(f->bytes + o + 16);
        fld->size = sz;
        if (fld->off < f->hdr.payload_off ||
            (size_t)(fld->off + sz) > f->hdr.table_off)
            return n;
        o += 20;
    }
    return n;
}

const uint8_t *gff_file_bytes(const gff_file *f)
{
    return f->bytes;
}

engine_arena *gff_arena(const gff_file *f)
{
    return f->arena;
}

const uint8_t *gff_payload(const gff_file *f)
{
    return f->bytes + f->hdr.payload_off;
}

size_t gff_payload_len(const gff_file *f)
{
    return f->hdr.table_off - f->hdr.payload_off;
}

/* --- TOC chunk index --- */

static int chunk_push(gff_file *f, const char *kind, int32_t id,
                      uint32_t loc, uint32_t len)
{
    gff_chunk *c;
    if ((size_t)loc + len > f->size)
        return -1;
    if (f->nchunks == f->chunk_cap)
        return -1; /* index capacity exhausted (bounds derived from TOC size) */
    c = &f->chunks[f->nchunks++];
    memcpy(c->kind, kind, 4);
    c->kind[4] = '\0';
    c->id = id;
    c->location = loc;
    c->length = len;
    return 0;
}

/* Resolve one segmented type. gffi: GFFI chunks seen so far (indexed).
 * cursor: TOC offset just after the type's FOURCC+count. Advances cursor
 * past the type's TOC data (seg header + seg entries). */
static int resolve_segmented(gff_file *f, const char *kind,
                             const uint8_t *toc, uint32_t *cursor,
                             const gff_chunk *gffi, int ngffi)
{
    int32_t seg_loc_id;
    uint32_t num_entries, entry_count, runs = 0, i, k, c2, table_start;
    int32_t run_first, run_num;
    uint32_t entry_index = 0;

    seg_loc_id = (int32_t)rd_u32(toc + *cursor + 4);
    num_entries = rd_u32(toc + *cursor + 8);
    *cursor += 12;
    if (seg_loc_id < 0 || seg_loc_id >= ngffi)
        return -1;
    table_start = gffi[seg_loc_id].location;
    if (table_start + 4 > f->size)
        return -1;
    entry_count = rd_u32(f->bytes + table_start);

    c2 = *cursor;
    for (i = 0; i < num_entries; i++, c2 += 8) {
        int32_t rn = (int32_t)rd_u32(toc + c2 + 4);
        runs += rn > 0 ? (uint32_t)rn : 0;
    }
    if (runs != entry_count)
        return -1;

    for (i = 0; i < num_entries; i++) {
        run_first = (int32_t)rd_u32(toc + *cursor);
        run_num = (int32_t)rd_u32(toc + *cursor + 4);
        *cursor += 8;
        if (run_num <= 0)
            continue;
        for (k = 0; k < (uint32_t)run_num; k++) {
            uint32_t ep = table_start + 4 +
                          (entry_index + k) * 8;
            uint32_t loc = rd_u32(f->bytes + ep);
            uint32_t len = rd_u32(f->bytes + ep + 4);
            if (chunk_push(f, kind, run_first + (int32_t)k, loc, len) != 0)
                return -1;
        }
        entry_index += (uint32_t)run_num;
    }
    return 0;
}

int gff_index_chunks(gff_file *f)
{
    const uint8_t *toc = f->bytes + f->hdr.table_off;
    uint32_t toc_len = f->hdr.table_size;
    uint32_t types_offset, cursor, i;
    uint16_t num_types;
    gff_chunk gffi[64];
    int ngffi = 0;

    if (toc_len < 8)
        return -1;
    types_offset = rd_u32(toc);
    if (types_offset + 2 > toc_len)
        return -1;
    num_types = rd_u16(toc + types_offset);
    cursor = types_offset + 2;

    /* pass 1: walk types, count total chunks */
    {
        uint32_t c2 = types_offset + 2, total = 0;
        uint16_t nt = num_types;
        while (nt--) {
            uint32_t raw = rd_u32(toc + c2 + 4);
            uint32_t cc = raw & 0x7FFFFFFFu;
            c2 += 8;
            if (raw & 0x80000000u) {
                uint32_t ne = rd_u32(toc + c2 + 8), e2;
                c2 += 12;
                for (e2 = 0; e2 < ne; e2++, c2 += 8) {
                    int32_t rn = (int32_t)rd_u32(toc + c2 + 4);
                    total += rn > 0 ? (uint32_t)rn : 0;
                }
            } else {
                total += cc;
                c2 += cc * 12;
            }
        }
        if (!f->chunks) {
            f->chunks = (gff_chunk *)engine_arena_alloc(
                f->arena, sizeof(gff_chunk) * total, 8);
            if (!f->chunks)
                return -1;
            f->chunk_cap = (int)total;
            f->nchunks = 0;
        }
    }

    /* pass 2 structure: segmented types reference the seg_loc_id-th GFFI
     * chunk via a secondary table; GFFI may appear anywhere in the TOC
     * (GPLDATA has it LAST), so all indexed chunks (incl. GFFI) are
     * collected in loop 1 and segmented types resolve in loop 2. */
    struct { char kind[5]; uint32_t hdr; } seg[64];
    int nseg = 0;

    for (i = 0; i < num_types; i++) {
        char kind[5];
        uint32_t raw_count, chunk_count, e;
        if ((uint64_t)cursor + 8 > (uint64_t)toc_len)
            { fprintf(stderr, "gff: -1 B (type hdr)\n"); return -1; }
        memcpy(kind, toc + cursor, 4);
        kind[4] = '\0';
        raw_count = rd_u32(toc + cursor + 4);
        cursor += 8;
        chunk_count = raw_count & 0x7FFFFFFFu;
        if (raw_count & 0x80000000u) {
            if (nseg < 64) {
                memcpy(seg[nseg].kind, kind, 5);
                seg[nseg].hdr = cursor;
                nseg++;
            }
            /* skip seg header (12) + ne seg entries (8 each) */
            {
                uint64_t ne = rd_u32(toc + cursor + 8);
                if ((uint64_t)cursor + 12 + ne * 8 > (uint64_t)toc_len)
                    { fprintf(stderr, "gff: -1 A (seg skip) type=%.4s\n", kind); return -1; }
                cursor = (uint32_t)(cursor + 12 + ne * 8);
            }
        } else {
            if ((uint64_t)cursor + (uint64_t)chunk_count * 12 >
                (uint64_t)toc_len)
                return -1;
            for (e = 0; e < chunk_count; e++) {
                int32_t id = (int32_t)rd_u32(toc + cursor);
                uint32_t loc = rd_u32(toc + cursor + 4);
                uint32_t len = rd_u32(toc + cursor + 8);
                cursor += 12;
                if (chunk_push(f, kind, id, loc, len) != 0)
                    return -1;
                if (strcmp(kind, "GFFI") == 0 && ngffi < 64) {
                    gffi[ngffi] = f->chunks[f->nchunks - 1];
                    ngffi++;
                }
            }
        }
    }

    /* pass 2: resolve segmented types (TOC order) */
    for (i = 0; i < nseg; i++) {
        const char *kind = seg[i].kind;
        uint32_t scursor = seg[i].hdr;
        int32_t seg_loc_id;
        uint32_t num_entries, entry_index = 0, k, runs = 0, e2;
        uint32_t entry_count, table_start;
        int32_t run_first, run_num;

        if ((uint64_t)scursor + 12 > (uint64_t)toc_len)
            { fprintf(stderr, "gff: -1 D (pass2 hdr) %s\n", kind); return -1; }
        seg_loc_id = (int32_t)rd_u32(toc + scursor + 4);
        num_entries = rd_u32(toc + scursor + 8);
        if (seg_loc_id < 0 || seg_loc_id >= ngffi)
            { fprintf(stderr, "gff: -1 E (seg_loc_id=%d ngffi=%d) %s\n", seg_loc_id, ngffi, kind); return -1; }
        table_start = gffi[seg_loc_id].location;
        if ((uint64_t)table_start + 4 > (uint64_t)f->size)
            { fprintf(stderr, "gff: -1 F (table_start)\n"); return -1; }
        entry_count = rd_u32(f->bytes + table_start);

        scursor += 12; /* skip seg header (seg_count, seg_loc_id, num_entries) */
        for (e2 = 0; e2 < num_entries; e2++, scursor += 8) {
            int32_t rn;
            if ((uint64_t)scursor + 8 > (uint64_t)toc_len)
                return -1;
            rn = (int32_t)rd_u32(toc + scursor + 4);
            runs += rn > 0 ? (uint32_t)rn : 0;
        }
        if (runs != entry_count)
            { fprintf(stderr, "gff: -1 G (runs=%u entry_count=%u) %s\n", runs, entry_count, kind); return -1; }

        for (e2 = 0; e2 < num_entries; e2++) {
            if ((uint64_t)scursor + 8 > (uint64_t)toc_len)
                { fprintf(stderr, "gff: -1 H (run hdr)\n"); return -1; }
            run_first = (int32_t)rd_u32(toc + scursor);
            run_num = (int32_t)rd_u32(toc + scursor + 4);
            scursor += 8;
            if (run_num <= 0)
                continue;
            for (k = 0; k < (uint32_t)run_num; k++) {
                uint64_t ep = (uint64_t)table_start + 4 +
                              (uint64_t)(entry_index + k) * 8;
                uint32_t loc, len;
                if (ep + 8 > (uint64_t)f->size)
                    { fprintf(stderr, "gff: -1 I (entry)\n"); return -1; }
                loc = rd_u32(f->bytes + (size_t)ep);
                len = rd_u32(f->bytes + (size_t)ep + 4);
                if (chunk_push(f, kind, run_first + (int32_t)k, loc, len) != 0)
                    { fprintf(stderr, "gff: -1 J (push) %s id=%d loc=%u len=%u fsize=%zu entry_index=%u k=%u\n", kind, (int)(run_first + (int32_t)k), loc, len, f->size, entry_index, k); return -1; }
            }
            entry_index += (uint32_t)run_num;
        }
    }
    return f->nchunks;
}

int gff_chunk_count(const gff_file *f)
{
    return f->chunks ? f->nchunks : 0;
}

const gff_chunk *gff_chunk_at(const gff_file *f, int i)
{
    if (i < 0 || i >= f->nchunks)
        return NULL;
    return &f->chunks[i];
}

const gff_chunk *gff_find(gff_file *f, const char *kind, int32_t id)
{
    int i;
    if (!f->chunks && gff_index_chunks(f) < 0)
        return NULL;
    for (i = 0; i < f->nchunks; i++) {
        if (memcmp(f->chunks[i].kind, kind, 4) == 0 && f->chunks[i].id == id)
            return &f->chunks[i];
    }
    return NULL;
}
