/* engine/field.h — object field resolution for complex GPL operands (B1-BF).
 *
 * The VM hands the field resolver an object name plus a chain of field ids and
 * expects the field's value. The object corpus stores one RDFF record per
 * object id (`obj_name & 0x7fff`); gplrun's debug resolver prints the candidate
 * byte/word at each id, and this engine version returns the word at the last id
 * (byte when the record ends there). The numbering is still being recovered —
 * treat the returned value as probable, not confirmed.
 */
#ifndef ENGINE_FIELD_H
#define ENGINE_FIELD_H

#include "engine/gff.h"

typedef struct dsun_fields {
    gff_file *obj; /* SEGOBJEX.GFF / OBJEX.GFF (RDFF records) */
} dsun_fields;

/* gpl_vm_field_fn over a dsun_fields: resolve `object` to its RDFF record and
 * return the value at the last field id. Returns 0 when the record or field is
 * missing (and for bad arguments). */
long dsun_field_resolve(void *ud, unsigned object, const uint8_t *fields,
                        int depth, long pc);

/* String counterpart for complex string operands: field 0x13 (depth 1) is the
 * object's name, stored in a fixed 16-byte area at RDFF offset 50 (the area
 * holds the NUL-terminated name first; a 16-character name fills it with no
 * terminator). Returns "" when unresolved — a dialogue must not print garbage
 * for a name it cannot find. */
const char *dsun_field_resolve_str(void *ud, unsigned object,
                                   const uint8_t *fields, int depth, long pc);

#endif
