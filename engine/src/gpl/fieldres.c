/* engine/src/gpl/fieldres.c — resolve complex GPL operands against RDFF. */
#include "engine/field.h"

long dsun_field_resolve(void *ud, unsigned object, const uint8_t *fields,
                        int depth, long pc)
{
    dsun_fields *ctx = (dsun_fields *)ud;
    const gff_chunk *r;
    const uint8_t *p;
    unsigned off;

    (void)pc;
    if (!ctx || !ctx->obj || !fields || depth <= 0)
        return 0;
    r = gff_find(ctx->obj, "RDFF", (int32_t)(object & 0x7fffu));
    if (!r)
        return 0;
    p = gff_file_bytes(ctx->obj) + r->location;
    off = fields[depth - 1];
    if (off >= r->length)
        return 0;
    if (off + 1 < r->length)
        return (long)((unsigned)p[off] | ((unsigned)p[off + 1] << 8));
    return (long)p[off];
}
