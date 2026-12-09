/* engine/src/gpl/fieldres.c — resolve complex GPL operands against object records.
 *
 * The original's get_field (oracle fn_838a, file 0x838a, byte-exact) is two
 * layers. A complex operand's object word is an *entity handle*: index into
 * the 3-byte handle table (ctx:0xc36 = {u8 type, u16 index}); the record is
 * the type's pool (0x53dd/0x53df) at `record_size[type] * index`, and the
 * field id goes through fn_1a2d4's type row (file 0x1a2d4; 0xffff = no such
 * field -> value 0, status 0). The status word at DGROUP 0x42d0 carries three
 * distinct values (bytes at file 0xd7be, 0xd860, 0xd864): 0xfffe for a
 * rejected handle (dl >= [0x269c], == 0x270f, or negative), 0 for a field
 * absent from the type row, and 0xffff (=-1) on the generic failure tail.
 * This engine reports "absent" as value 0 and leaves the two error statuses
 * uncarried, since no caller in our tree distinguishes them yet. The handle
 * table is runtime BSS; this engine builds none, so without a bound reader
 * the handle layer answers 0.
 *
 * The RDFF path kept here is the corpus-object convention the GPL scan uses
 * (obj_name & 0x7fff names an RDFF record; the slot scan matches field 0x48
 * of an entity against the id). It is not the oracle's get_field. */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#include "engine/field.h"
#include "engine/fieldmap.h"

#include <string.h>

long dsun_field_resolve(void *ud, unsigned object,
                        const uint8_t *fields, int depth, long pc)
{
    dsun_fields *ctx = (dsun_fields *)ud;
    const gff_chunk *r;
    const uint8_t *p;
    unsigned off;

    (void)pc;
    if (!ctx || !fields || depth <= 0)
        return 0;
    /* Entity-handle path (fn_838a): `object` is the handle index and the
     * type byte lives in the runtime handle table, which the reader
     * carries. */
    if (ctx->entity)
        return dsun_field_entity_read(ctx->entity, (int)object,
                                      (int)ctx->entity->type,
                                      fields[depth - 1]);
    if (!ctx->obj)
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

/* One field of a party/character record through the type tables. Runs the
 * oracle's get_field value part (fn_838a at 0x83fa..0x8463): the type's
 * offset row, then fn_8303's class dispatch. 0 when the type has no row for
 * the field (the original's 0xffff), the record is too short, or the type's
 * row is not carried. */
long dsun_field_entity_read(void *ud, int handle, int type, unsigned field)
{
    const dsun_entity_reader *r = (const dsun_entity_reader *)ud;

    (void)handle;
    if (!r || !r->record || r->type != (unsigned)type)
        return 0;
    return dsun_field_read(r->record, r->len, r->type, field);
}

/* The name sits in a fixed 16-byte string area at offset 50 of every RDFF
 * record (verified across the shipped SEGOBJEX corpus: 1032/1046 records
 * carry a printable name there, 770 of them empty). The area may hold more
 * NUL-separated strings after the name; a name of exactly 16 characters
 * fills the area without a terminator. */
#define RDFF_NAME_OFF 50u
#define RDFF_NAME_LEN 16u

const char *dsun_field_resolve_str(void *ud, unsigned object,
                                   const uint8_t *fields, int depth,
                                   long pc)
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
