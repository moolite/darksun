/* engine/src/gpl/fieldres.c — resolve complex GPL operands against RDFF. */
#include "engine/field.h"

#include <string.h>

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

/* The name sits in a fixed 16-byte string area at offset 50 of every RDFF
 * record (verified across the shipped SEGOBJEX corpus: 1032/1046 records
 * carry a printable name there, 770 of them empty). The area may hold more
 * NUL-separated strings after the name; a name of exactly 16 characters
 * fills the area without a terminator. */
#define RDFF_NAME_OFF 50u
#define RDFF_NAME_LEN 16u

const char *dsun_field_resolve_str(void *ud, unsigned object,
                                   const uint8_t *fields, int depth, long pc)
{
    static char empty[1] = "";
    dsun_fields *ctx = (dsun_fields *)ud;
    const gff_chunk *r;
    const uint8_t *p;
    unsigned i;

    (void)pc;
    if (!ctx || !ctx->obj || !fields || depth != 1 || fields[0] != 0x13)
        return empty;
    r = gff_find(ctx->obj, "RDFF", (int32_t)(object & 0x7fffu));
    if (!r || r->length <= RDFF_NAME_OFF)
        return empty;
    p = gff_file_bytes(ctx->obj) + r->location + RDFF_NAME_OFF;
    /* stop at the NUL, or at the area's end when the name fills it */
    for (i = 0; i < RDFF_NAME_LEN && RDFF_NAME_OFF + i < r->length; i++)
        if (p[i] == 0)
            break;
    if (i == 0)
        return empty;
    if (i == RDFF_NAME_LEN) {
        /* no terminator: copy out with one added */
        static char capped[RDFF_NAME_LEN + 1];
        memcpy(capped, p, RDFF_NAME_LEN);
        capped[RDFF_NAME_LEN] = '\0';
        return capped;
    }
    return (const char *)p;
}
