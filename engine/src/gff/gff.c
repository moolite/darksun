/* gff.c — GFFI v3.0 reader. See engine/gff.h for the layout notes. */
#include "engine/gff.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct gff_file {
    engine_arena *arena; /* owner of this struct + file bytes */
    uint8_t *bytes;      /* whole file, arena-owned */
    size_t size;
    gff_header hdr;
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

    /* hard invariants we have verified on every sample */
    if (f->hdr.header_size != 28)
        return NULL;
    if ((size_t)f->hdr.table_off + f->hdr.table_size != f->size)
        return NULL;
    return f;
}

void gff_close(gff_file *f)
{
    (void)f; /* memory is arena-owned; nothing to release */
}

const gff_header *gff_get_header(const gff_file *f)
{
    return &f->hdr;
}

int gff_defs(const gff_file *f, gff_def *out, int max)
{
    /* Every observed file has exactly one root def at the table start;
     * advancing past it requires parsing its (format-dependent) fields,
     * which callers do via gff_def_fields(). */
    gff_def *d;
    if (max < 1 || f->hdr.table_off + 10 > f->hdr.table_off + f->hdr.table_size)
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
            return n; /* ran into the group-format variant; caller decides */
        memcpy(fld->label, f->bytes + o, 4);
        fld->label[4] = '\0';
        fld->type = rd_u32(f->bytes + o + 4);
        fld->count = rd_u32(f->bytes + o + 8);
        fld->off = rd_u32(f->bytes + o + 12);
        sz = rd_u32(f->bytes + o + 16);
        fld->size = sz;
        /* sanity: offsets point into the payload */
        if (fld->off < f->hdr.payload_off ||
            (size_t)(fld->off + sz) > f->hdr.table_off)
            return n;
        o += 20;
    }
    return n;
}

engine_arena *gff_arena(const gff_file *f)
{
    return f->arena;
}

const uint8_t *gff_file_bytes(const gff_file *f)
{
    return f->bytes;
}

const uint8_t *gff_payload(const gff_file *f)
{
    return f->bytes + f->hdr.payload_off;
}

size_t gff_payload_len(const gff_file *f)
{
    return f->hdr.table_off - f->hdr.payload_off;
}
