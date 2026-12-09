/* gff.c — GFFI v3.0 reader: header, TOC chunk index (indexed + segmented
 * types), and the region "simple field" view (a lens over the same TOC).
 *
 * TOC format per OpenDS gff-edit (round-trip proven):
 *   u32 types_offset (relative to TOC), u32 free_list, u16 num_types,
 *   per type: kind[4], u32 raw_count (bit31 = segmented),
 *     indexed:   raw_count x { i32 id, u32 location, u32 length }
 *     segmented: i32 seg_count, i32 seg_loc_id, u32 num_entries,
 *                num_entries x { i32 first_id, i32 num_chunks }
 *   segmented types resolve through the GFFI chunk whose *id* is seg_loc_id
 *   (GFFI is an indexed type and may appear anywhere in the TOC — GPLDATA
 *   lists it last): u32 entry_count, then { u32 loc, u32 len } entries.
 *   seg_count == sum of run chunks == entry_count.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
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

/* Compare a 4-char kind against a caller string. A short caller string is
 * padded with spaces, so "PAL" matches the stored "PAL ". */
static int kind_eq(const char *a, const char *b)
{
    int i;
    for (i = 0; i < 4; i++) {
        char ca = a[i] ? a[i] : ' ';
        char cb = b[i] ? b[i] : ' ';
        if (ca != cb)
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
    if ((uint64_t)loc + len > f->size)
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

/* Does [off, off+need) fit inside the TOC? */
static int toc_fits(uint32_t off, uint64_t need, uint32_t toc_len)
{
    return (uint64_t)off + need <= (uint64_t)toc_len;
}

/* TOC entry for one segmented type: kind + offset of its 12-byte header. */
typedef struct seg_desc {
    char kind[5];
    uint32_t hdr;
} seg_desc;

/* Locate the GFFI chunk with the given id (seg_loc_id refers to the GFFI
 * entry's id, not to its position in the TOC). */
static const gff_chunk *find_gffi(const gff_chunk *const *tab, uint32_t n,
                                  int32_t id)
{
    uint32_t i;
    for (i = 0; i < n; i++)
        if (tab[i]->id == id)
            return tab[i];
    return NULL;
}

static int index_chunks_impl(gff_file *f)
{
    const uint8_t *toc = f->bytes + f->hdr.table_off;
    uint32_t toc_len = f->hdr.table_size;
    uint32_t types_offset, i;
    uint16_t num_types;
    uint64_t total = 0;
    uint32_t ngffi = 0;
    int nseg = 0, gi;
    seg_desc *seg = NULL;
    const gff_chunk **gffi = NULL;

    if (f->chunks)
        return f->nchunks; /* already indexed */
    if (toc_len < 8)
        return -1;
    types_offset = rd_u32(toc);
    if (types_offset + 2 > toc_len)
        return -1;
    num_types = rd_u16(toc + types_offset);

    /* pass 1: validate the TOC, count chunk slots and segmented types. */
    {
        uint32_t c2 = types_offset + 2;
        uint16_t nt = num_types;
        while (nt--) {
            char kind[5];
            uint32_t raw, count;
            if (!toc_fits(c2, 8, toc_len))
                return -1;
            memcpy(kind, toc + c2, 4);
            kind[4] = '\0';
            raw = rd_u32(toc + c2 + 4);
            count = raw & 0x7FFFFFFFu;
            c2 += 8;
            if (raw & 0x80000000u) {
                uint32_t ne, r, runs = 0;
                if (!toc_fits(c2, 12, toc_len))
                    return -1;
                ne = rd_u32(toc + c2 + 8);
                if (!toc_fits(c2, 12 + (uint64_t)ne * 8, toc_len))
                    return -1;
                for (r = 0; r < ne; r++) {
                    int32_t nch =
                        (int32_t)rd_u32(toc + c2 + 12 + r * 8 + 4);
                    runs += nch > 0 ? (uint32_t)nch : 0;
                }
                /* seg_count is redundant with the run list; they agree in
                 * every reference file and a mismatch means a bad stride. */
                if (rd_u32(toc + c2) != runs)
                    return -1;
                total += runs;
                nseg++;
                c2 += 12 + ne * 8;
            } else {
                if (!toc_fits(c2, (uint64_t)count * 12, toc_len))
                    return -1;
                if (kind_eq(kind, "GFFI"))
                    ngffi += count;
                total += count;
                c2 += count * 12;
            }
            if (total > 0x7FFFFFFFu)
                return -1;
        }
    }

    /* allocate the index once; empty TOCs index to zero chunks */
    if (total == 0)
        return 0;
    f->chunks = (gff_chunk *)engine_arena_alloc(
        f->arena, sizeof(gff_chunk) * (size_t)total, 8);
    if (!f->chunks)
        return -1;
    f->chunk_cap = (int)total;
    f->nchunks = 0;

    if (nseg > 0) {
        seg = (seg_desc *)engine_arena_alloc(
            f->arena, sizeof(*seg) * (size_t)nseg, 8);
        if (!seg)
            return -1;
    }
    if (ngffi > 0) {
        gffi = (const gff_chunk **)engine_arena_alloc(
            f->arena, sizeof(*gffi) * (size_t)ngffi, 8);
        if (!gffi)
            return -1;
    }

    /* pass 2: collect indexed chunks (incl. GFFI) and remember segmented
     * positions. GFFI may appear anywhere in the TOC, so segmented types
     * are resolved only after every indexed chunk is known. */
    {
        uint32_t c2 = types_offset + 2;
        uint32_t ns = 0;
        gi = 0;
        for (i = 0; i < num_types; i++) {
            char kind[5];
            uint32_t raw, count, e;
            memcpy(kind, toc + c2, 4);
            kind[4] = '\0';
            raw = rd_u32(toc + c2 + 4);
            count = raw & 0x7FFFFFFFu;
            c2 += 8;
            if (raw & 0x80000000u) {
                uint32_t ne = rd_u32(toc + c2 + 8);
                memcpy(seg[ns].kind, kind, 5);
                seg[ns].hdr = c2;
                ns++;
                c2 += 12 + ne * 8;
            } else {
                for (e = 0; e < count; e++) {
                    int32_t id = (int32_t)rd_u32(toc + c2);
                    uint32_t loc = rd_u32(toc + c2 + 4);
                    uint32_t len = rd_u32(toc + c2 + 8);
                    c2 += 12;
                    if (chunk_push(f, kind, id, loc, len) != 0)
                        return -1;
                    if (kind_eq(kind, "GFFI"))
                        gffi[gi++] = &f->chunks[f->nchunks - 1];
                }
            }
        }
        if (ns != (uint32_t)nseg || gi != (int)ngffi)
            return -1; /* the two passes disagree */
    }

    /* pass 3: resolve segmented types (TOC order).
     * seg header (12B): u32 seg_count, i32 seg_loc_id, u32 num_entries;
     * run list: num_entries x { i32 first_id, i32 num_chunks };
     * secondary table (GFFI chunk with id seg_loc_id): u32 entry_count,
     * then a flat array of { u32 loc, u32 len } — run (first_id, n)
     * consumes n consecutive flat entries. */
    for (i = 0; i < (uint32_t)nseg; i++) {
        const char *kind = seg[i].kind;
        uint32_t hdr = seg[i].hdr;
        int32_t seg_loc_id;
        uint32_t num_entries, seg_count, entry_count, table_start;
        const gff_chunk *gt;
        uint32_t r, k, entry_index = 0;

        if (!toc_fits(hdr, 12 + (uint64_t)rd_u32(toc + hdr + 8) * 8,
                      toc_len))
            return -1;
        seg_count = rd_u32(toc + hdr);
        seg_loc_id = (int32_t)rd_u32(toc + hdr + 4);
        num_entries = rd_u32(toc + hdr + 8);
        gt = seg_loc_id >= 0 ? find_gffi(gffi, ngffi, seg_loc_id) : NULL;
        if (!gt || gt->length < 4)
            return -1;

        table_start = gt->location;
        entry_count = rd_u32(f->bytes + table_start);
        /* the whole { count, entries } table must lie in the GFFI chunk */
        if ((uint64_t)4 + (uint64_t)entry_count * 8 > gt->length)
            return -1;

        for (r = 0; r < num_entries; r++) {
            int32_t first_id = (int32_t)rd_u32(toc + hdr + 12 + r * 8);
            int32_t nch = (int32_t)rd_u32(toc + hdr + 12 + r * 8 + 4);
            if (nch <= 0)
                continue;
            for (k = 0; k < (uint32_t)nch; k++) {
                uint32_t ep = table_start + 4 + (entry_index + k) * 8;
                uint32_t loc = rd_u32(f->bytes + ep);
                uint32_t len = rd_u32(f->bytes + ep + 4);
                if (chunk_push(f, kind, first_id + (int32_t)k, loc, len) != 0)
                    return -1;
            }
            entry_index += (uint32_t)nch;
        }
        if (entry_index != entry_count || entry_index != seg_count)
            return -1; /* runs disagree with the GFFI table / seg header */
    }
    return f->nchunks;
}

int gff_index_chunks(gff_file *f)
{
    int n = index_chunks_impl(f);
    if (n < 0) { /* leave no partial index behind; a retry re-parses */
        f->chunks = NULL;
        f->nchunks = 0;
        f->chunk_cap = 0;
    }
    return n;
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
        if (kind_eq(f->chunks[i].kind, kind) && f->chunks[i].id == id)
            return &f->chunks[i];
    }
    return NULL;
}

static void wr_u32(uint8_t *b, uint32_t v)
{
    b[0] = (uint8_t)(v & 0xFF);
    b[1] = (uint8_t)((v >> 8) & 0xFF);
    b[2] = (uint8_t)((v >> 16) & 0xFF);
    b[3] = (uint8_t)((v >> 24) & 0xFF);
}

const uint8_t *gff_replace_chunk(engine_arena *arena, gff_file *f,
                                 const char *kind, int32_t id,
                                 const uint8_t *data, size_t len,
                                 size_t *out_len)
{
    const gff_chunk *target;
    size_t s, e, newsize, i;
    long delta;
    uint8_t *nb, *toc;
    uint32_t toc_off, toc_len, types_offset, cur, *gffi_locs, ngffi = 0;
    uint16_t nt;

    *out_len = 0;
    if (!f->chunks && gff_index_chunks(f) < 0)
        return NULL;
    target = gff_find(f, kind, id);
    if (!target || kind_eq(kind, "GFFI"))
        return NULL;
    s = target->location;
    e = s + target->length;
    if (e > f->hdr.table_off)
        return NULL;
    delta = (long)len - (long)target->length;
    if ((long)f->size + delta < 0)
        return NULL;
    newsize = (size_t)((long)f->size + delta);
    nb = (uint8_t *)engine_arena_alloc(arena, newsize ? newsize : 1, 16);
    if (!nb)
        return NULL;
    memcpy(nb, f->bytes, s);
    if (len)
        memcpy(nb + s, data, len);
    memcpy(nb + s + len, f->bytes + e, f->size - e);

    toc_off = rd_u32(nb + 12);
    if (toc_off >= e)
        toc_off = (uint32_t)((long)toc_off + delta);
    wr_u32(nb + 12, toc_off);
    toc_len = rd_u32(nb + 16);
    if ((uint64_t)toc_off + toc_len > newsize)
        return NULL;
    toc = nb + toc_off;
    types_offset = rd_u32(toc);
    if ((uint64_t)types_offset + 2 > toc_len)
        return NULL;
    nt = rd_u16(toc + types_offset);
    cur = types_offset + 2;
    gffi_locs = (uint32_t *)engine_arena_alloc(
        arena, sizeof(*gffi_locs) * (size_t)(f->nchunks ? f->nchunks : 1), 8);
    if (!gffi_locs)
        return NULL;

    /* TOC: shift locations after the edit, update the target's length. */
    while (nt--) {
        char k[5];
        uint32_t raw, count, ent;
        if ((uint64_t)cur + 8 > toc_len)
            return NULL;
        memcpy(k, toc + cur, 4);
        k[4] = '\0';
        raw = rd_u32(toc + cur + 4);
        count = raw & 0x7FFFFFFFu;
        cur += 8;
        if (raw & 0x80000000u) {
            uint32_t ne;
            if ((uint64_t)cur + 12 > toc_len)
                return NULL;
            ne = rd_u32(toc + cur + 8);
            if ((uint64_t)cur + 12 + (uint64_t)ne * 8 > toc_len)
                return NULL;
            cur += 12 + ne * 8;
            continue;
        }
        if ((uint64_t)cur + (uint64_t)count * 12 > toc_len)
            return NULL;
        for (ent = 0; ent < count; ent++) {
            int32_t eid = (int32_t)rd_u32(toc + cur);
            uint32_t loc = rd_u32(toc + cur + 4);
            uint32_t clen = rd_u32(toc + cur + 8);
            uint32_t newloc = loc >= e ? (uint32_t)((long)loc + delta) : loc;
            if (eid == id && kind_eq(k, kind))
                clen = (uint32_t)len;
            if ((uint64_t)newloc + clen > newsize)
                return NULL;
            wr_u32(toc + cur + 4, newloc);
            wr_u32(toc + cur + 8, clen);
            if (kind_eq(k, "GFFI") && ngffi < (uint32_t)f->nchunks)
                gffi_locs[ngffi++] = newloc;
            cur += 12;
        }
    }

    /* GFFI secondary tables (segmented chunks) hold absolute locations. */
    for (i = 0; i < ngffi; i++) {
        uint32_t g = gffi_locs[i], entries, k;
        if ((uint64_t)g + 4 > newsize)
            return NULL;
        entries = rd_u32(nb + g);
        if ((uint64_t)g + 4 + (uint64_t)entries * 8 > newsize)
            return NULL;
        for (k = 0; k < entries; k++) {
            uint32_t ep = g + 4 + k * 8;
            uint32_t loc = rd_u32(nb + ep);
            uint32_t clen = rd_u32(nb + ep + 4);
            uint32_t newloc = loc >= e ? (uint32_t)((long)loc + delta) : loc;
            if (loc == s)
                clen = (uint32_t)len;
            if ((uint64_t)newloc + clen > newsize)
                return NULL;
            wr_u32(nb + ep, newloc);
            wr_u32(nb + ep + 4, clen);
        }
    }
    *out_len = newsize;
    return nb;
}
