/* engine/fieldmap.h — decoded per-type object-field tables (complex operands).
 *
 * The original engine resolves obj[name].field through engine-side tables
 * (wiki/exe/gpl-field-resolver.md): a per-entity-type table of field-id ->
 * record offsets (DGROUP 0x4CB4, stride 0xC6, built at runtime), a per-field
 * type code (DGROUP 0x537A) and a size-class table (DGROUP 0x1C2) that
 * selects the load width. Nothing of this lives in the game data.
 *
 * Only the party record family is carried here: type 2 = the 58-byte combat
 * records (the same bytes as SAVE/5, see wiki/formats/saves.md). Its row was
 * extracted from the running game and verified field-for-field against the
 * save schema (0x49 -> +2 psp = 27, 0x4a -> +0xC pack = 9999, ...).
 */
#ifndef ENGINE_FIELDMAP_H
#define ENGINE_FIELDMAP_H

#include <stdint.h>

/* The record family used for party combat records in the original engine. */
#define DSUN_FIELD_TYPE_COMBAT 2u

/* Record offset for `field` in `type`'s records, or -1 when the type has no
 * such field (the original's 0xFFFF). Only type 2 is decoded. */
long dsun_field_offset(unsigned type, unsigned field);

/* Load width in bytes for `field` per the original's type/size tables:
 * 1 = signed byte, 2 = signed word, 4 = dword (fields typed as far pointers
 * carry 0x80+ codes and read as dwords). 0 for field ids beyond the decoded
 * 0x00..0x5F range. */
int dsun_field_width(unsigned field);

/* Read one field from a type-2 record (the original's get_field value part).
 * Returns the sign-extended value, or 0 for an unknown field, a field the
 * type does not carry, or a record too short for it. */
long dsun_field_read(const uint8_t *record, unsigned len, unsigned type,
                     unsigned field);

#endif
