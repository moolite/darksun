/* engine/fieldmap.h — decoded per-type object-field tables (complex operands).
 *
 * The original engine resolves obj[name].field through engine-side tables
 * (wiki/exe/gpl-field-resolver.md): a per-entity-type table of field-id ->
 * record offsets (DGROUP 0x4CB4, stride 0xC6, built at runtime), a per-field
 * type code (DGROUP 0x537A) and a size-class table (DGROUP 0x1C2) that
 * selects the load width. Nothing of this lives in the game data.
 *
 * Three rows are carried, all read from the running engine in the
 * mid-combat checkpoint (save/7, 2026-11-24) and verified against live
 * records: type 1 = 21-byte item instances, type 2 = 58-byte combat
 * objects, type 4 = 71-byte character records. The type-2 row is the
 * authoritative numbering: 0x44 -> +2 psp, 0x48 -> +6 object id,
 * 0x49 -> +0x1C status, 0x13 -> +0x28 name, 0x4d/0x4e/0x4f -> the three
 * item handles. (An earlier revision carried 0x49 -> +2 psp and
 * 0x46 -> +8 ready; that numbering came from the wrong table.)
 */
#ifndef ENGINE_FIELDMAP_H
#define ENGINE_FIELDMAP_H

#include <stdint.h>

/* Record families decoded from the runtime table (DGROUP 0x4CB4). The type
 * is the handle-table type (ctx:0xC36): 1 = item instances (21 B),
 * 2 = combat objects (58 B), 4 = character records (71 B). Types 0, 3 and
 * 5-7 are runtime rows we have not carried. */
#define DSUN_FIELD_TYPE_ITEM 1u
#define DSUN_FIELD_TYPE_COMBAT 2u
#define DSUN_FIELD_TYPE_CHAR 4u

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
