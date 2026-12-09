/* engine/src/gpl/fieldmap.c — decoded per-type object-field tables (complex operands).
 *
 * Sources: the original engine get_field core (`fn_838a` at file 0x838a),
 * the value loader (`fn_8303` at file 0x8303) and the tables they index
 * (wiki/exe/gpl-field-resolver.md). The field type codes and the type-2
 * offset row below were read from the running game (DGROUP 0x537a /
 * 0x4cb4) and are reproduced verbatim. */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#include "engine/fieldmap.h"

/* Per-field type codes, ids 0x00..0x5F (original DGROUP 0x537a). The code
 * selects the load width through the size-class table below; codes with the
 * 0x80 bit set are 32-bit values (far pointers in the record). Code 0x16 is
 * the original's "this id is not a record field" marker: the table walkers
 * (`fn_1bacd` at file 0x1bacd) emit "complete" for a type whose field
 * carries it and never enter the walk. */
static const uint8_t field_code[0x60] = {
    0x10, 0x16, 0x03, 0x03, 0x05, 0x10, 0x13, 0x13,
    0x10, 0x10, 0x13, 0x10, 0x10, 0x10, 0x10, 0x10,
    0x10, 0x13, 0x10, 0x90, 0x10, 0x10, 0x10, 0x10,
    0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10,
    0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10,
    0x10, 0x14, 0x14, 0x13, 0x13, 0x13, 0x10, 0x10,
    0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10,
    0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10,
    0x10, 0x10, 0x10, 0x13, 0x13, 0x10, 0x10, 0x04,
    0x12, 0x10, 0x10, 0x10, 0x10, 0x15, 0x15, 0x15,
    0x15, 0x15, 0x13, 0x13, 0x13, 0x10, 0x10, 0x10,
    0x14, 0x13, 0x10, 0x10, 0x10, 0x10, 0x99, 0x13,
};

#define FIELD_CODE_NOT_A_FIELD 0x16u

/* Size classes by type code (original DGROUP 0x1c2): 2 = signed word,
 * 4 = dword; every other class (including the zero fill past this table)
 * loads a signed byte — that is fn_8303's dispatch at file 0x8303:
 * `cmp ax,2 / jz word; cmp ax,4 / jz dword; else cbw`. */
static const uint8_t size_class[0x18] = {
    2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2,
    1, 1, 2, 2, 4, 2, 2, 0,
};

/* Offset rows read from the running engine (DGROUP 0x4cb4, stride 0xc6)
 * in the mid-combat checkpoint (save/7, 2026-11-24) and verified field by
 * field against the live party records. Pool sizes at DGROUP 0x53f5:
 * 1 = 21 (item instances), 2 = 58 (combat objects), 3 = 25, 4 = 71
 * (character records), 5 = 20 (IT1R). The table has eight rows; ids past
 * 7 are not field tables. */
static const struct {
    uint8_t field, off;
} item_fields[] = {
    /* type 1: 21-byte item instance */
    {0x00, 0x0f}, {0x01, 0x04}, {0x02, 0x12}, {0x04, 0x0a}, {0x05, 0x10},
    {0x07, 0x06}, {0x0f, 0x14}, {0x4f, 0x08}, {0x52, 0x02}, {0x53, 0x0c},
    {0x55, 0x11}, {0x56, 0x0e},
}, combat_fields[] = {
    /* type 2: 58-byte combat object */
    {0x05, 0x20}, /* priority */
    {0x10, 0x21}, /* flags */
    {0x13, 0x28}, /* name (inline) */
    {0x17, 0x22}, {0x18, 0x23}, {0x19, 0x24}, /* stats str/dex/con */
    {0x1a, 0x25}, {0x1b, 0x26}, {0x1c, 0x27}, /* stats int/wis/cha */
    {0x44, 0x02}, /* psp */
    {0x45, 0x1a}, /* ac */
    {0x46, 0x1b}, /* move */
    {0x47, 0x04}, /* char_index */
    {0x48, 0x06}, /* object id */
    {0x49, 0x1c}, /* status */
    {0x4a, 0x1d}, /* allegiance */
    {0x4b, 0x1e}, /* data */
    {0x4c, 0x1f}, /* thac0 */
    {0x4d, 0x08}, /* worn item handle */
    {0x4e, 0x0a}, /* weapons handle */
    {0x4f, 0x0c}, /* pack handle */
    {0x50, 0x0e}, {0x51, 0x10}, /* data */
    {0x53, 0x18}, /* icon */
    {0x58, 0x12}, {0x59, 0x16}, /* data */
    {0x5f, 0x38}, /* tail word */
}, char_fields[] = {
    /* type 4: 71-byte character record */
    {0x06, 0x0e}, {0x11, 0x12},
    {0x14, 0x18}, {0x15, 0x19}, {0x16, 0x1a},
    {0x1d, 0x1b}, {0x1e, 0x1c}, {0x1f, 0x1d}, {0x20, 0x1e},
    {0x21, 0x1f}, {0x22, 0x20}, {0x23, 0x21}, {0x24, 0x22},
    {0x25, 0x23}, {0x26, 0x24}, {0x27, 0x25}, {0x28, 0x26},
    {0x2a, 0x04}, {0x2b, 0x08}, {0x2c, 0x0a}, {0x2d, 0x0c},
    {0x2e, 0x27}, {0x2f, 0x28}, {0x30, 0x29}, {0x31, 0x2a},
    {0x32, 0x2b}, {0x33, 0x2c}, {0x34, 0x2d}, {0x35, 0x2e},
    {0x36, 0x2f}, {0x37, 0x30}, {0x38, 0x31}, {0x39, 0x32},
    {0x3a, 0x33}, {0x3b, 0x34}, {0x3c, 0x35}, {0x3d, 0x36},
    {0x3e, 0x37}, {0x3f, 0x38}, {0x40, 0x39}, {0x41, 0x3a},
    {0x42, 0x3b}, {0x48, 0x10}, {0x4a, 0x3c}, {0x57, 0x3d},
    {0x58, 0x14}, {0x5a, 0x3e}, {0x5b, 0x3f}, {0x5c, 0x40},
    {0x5d, 0x41}, {0x60, 0x42}, {0x61, 0x44}, {0x62, 0x46},
};

/* Field ids per 0x4cb4 row: the lookup is `word[0x4cb4 + type*0xc6 +
 * field*2]`, so each row holds 0xc6/2 = 0x63 ids. */
#define FIELD_ROW_IDS 0x63u

static long lookup(const void *rows, unsigned n, unsigned field)
{
    const struct { uint8_t field, off; } *r = (const void *)rows;
    unsigned i;
    for (i = 0; i < n; i++)
        if (r[i].field == field)
            return r[i].off;
    return DSUN_FIELD_NONE;
}

long dsun_field_lookup(unsigned type, unsigned field)
{
    /* fn_1a2d4 takes both arguments as bytes; an id past the row is a read
     * into the neighbouring DGROUP table, which we do not model. */
    if (field >= FIELD_ROW_IDS)
        return DSUN_FIELD_UNRESOLVED;
    switch (type) {
    case DSUN_FIELD_TYPE_ITEM:
    case DSUN_FIELD_TYPE_COMBAT:
    case DSUN_FIELD_TYPE_CHAR:
        break;
    default:
        return DSUN_FIELD_UNRESOLVED; /* rows 0, 3, 5-7 not carried */
    }
    return dsun_field_offset(type, field);
}

long dsun_field_offset(unsigned type, unsigned field)
{
    switch (type) {
    case DSUN_FIELD_TYPE_ITEM:
        return lookup(item_fields, sizeof(item_fields) / sizeof(item_fields[0]),
                      field);
    case DSUN_FIELD_TYPE_COMBAT:
        return lookup(combat_fields,
                      sizeof(combat_fields) / sizeof(combat_fields[0]), field);
    case DSUN_FIELD_TYPE_CHAR:
        return lookup(char_fields, sizeof(char_fields) / sizeof(char_fields[0]),
                      field);
    default:
        return DSUN_FIELD_UNRESOLVED; /* the other rows are runtime-built */
    }
}

/* The value loader (`fn_8303` at file 0x8303): a tcode >= 0x80 loads a
 * dword (the class pushed at file 0x8302 is tcode-0x80); otherwise the
 * class comes from 0x1c2. */
int dsun_field_width(unsigned field)
{
    uint8_t code;
    if (field >= 0x60)
        return 0;
    code = field_code[field];
    if (code & 0x80)
        return 4;
    switch (code < sizeof(size_class) ? size_class[code] : 0) {
    case 2:
        return 2;
    case 4:
        return 4;
    default:
        return 1;
    }
}

long dsun_field_read(const uint8_t *record, unsigned len, unsigned type,
                     unsigned field)
{
    long off;
    int width;

    if (!record)
        return 0;
    off = dsun_field_lookup(type, field);
    width = dsun_field_width(field);
    if (off < 0 || off == DSUN_FIELD_NONE || width == 0)
        return 0;
    if (field < 0x60 && field_code[field] == FIELD_CODE_NOT_A_FIELD)
        return 0;
    if ((unsigned long)off + (unsigned)width > len)
        return 0;
    switch (width) {
    case 1:
        return (int8_t)record[off];
    case 2:
        return (int16_t)((unsigned)record[off] |
                         ((unsigned)record[off + 1] << 8));
    default:
        return (int32_t)((uint32_t)record[off] |
                         ((uint32_t)record[off + 1] << 8) |
                         ((uint32_t)record[off + 2] << 16) |
                         ((uint32_t)record[off + 3] << 24));
    }
}
