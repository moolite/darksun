/* engine/fieldmap.c — decoded per-type object-field tables (complex operands).
 *
 * Sources: the original engine's get_field at file 0xd669 and the tables it
 * indexes (wiki/exe/gpl-field-resolver.md). The field type codes and the
 * type-2 offset row below were read from the running game (DGROUP 0x537A /
 * 0x4CB4) and are reproduced verbatim.
 */
#include "engine/fieldmap.h"

/* Per-field type codes, ids 0x00..0x5F (original DGROUP 0x537A). The code
 * selects the load width through the size-class table below; codes with the
 * 0x80 bit set are 32-bit values (far pointers in the record). */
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

/* Size classes by type code (original DGROUP 0x1C2): 2 = signed word,
 * 4 = dword; every other class (including the zero fill past this table)
 * loads a signed byte. */
static const uint8_t size_class[0x18] = {
    2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2,
    1, 1, 2, 2, 4, 2, 2, 0,
};

/* Type-2 offsets (original DGROUP 0x4CB4 + 2*0xC6). Verified live against
 * the party records: 0x49 -> +2 = psp, 0x4a -> +0xC = pack, 0x46 -> +8 =
 * ready item (wiki/exe/gpl-field-resolver.md). */
static const struct {
    uint8_t field, off;
} combat_fields[] = {
    {0x06, 0x14}, /* data[6] */
    {0x46, 0x08}, /* ready item index */
    {0x49, 0x02}, /* psp */
    {0x4a, 0x0c}, /* pack index */
    {0x4c, 0x11}, /* data[3] */
    {0x4d, 0x0e}, /* data[0] */
    {0x5f, 0x20}, /* priority */
};

long dsun_field_offset(unsigned type, unsigned field)
{
    unsigned i;
    if (type != DSUN_FIELD_TYPE_COMBAT)
        return -1; /* other families are runtime-built; see the wiki */
    for (i = 0; i < sizeof(combat_fields) / sizeof(combat_fields[0]); i++)
        if (combat_fields[i].field == field)
            return combat_fields[i].off;
    return -1;
}

int dsun_field_width(unsigned field)
{
    uint8_t code;
    if (field >= 0x60)
        return 0;
    code = field_code[field];
    if (code & 0x80)
        return 4; /* 32-bit value (a far pointer in the record) */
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
    off = dsun_field_offset(type, field);
    width = dsun_field_width(field);
    if (off < 0 || width == 0)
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
