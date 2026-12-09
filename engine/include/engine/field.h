/* engine/field.h — object field resolution for complex GPL operands (B1-BF).
 *
 * The VM hands the field resolver an object name plus a chain of field ids and
 * expects the field's value. The original's get_field (oracle fn_838a, file
 * 0x838a) reads `object` as an entity handle: a 3-byte entry in a runtime
 * handle table gives a record type and index, the type's row at DGROUP 0x4cb4
 * (fn_1a2d4, file 0x1a2d4) maps the field id to a record offset, and the size
 * class selects the load. When no handle table is supplied the object word is
 * an RDFF record name (`obj_name & 0x7fff`), as in the GPL corpus.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#ifndef ENGINE_FIELD_H
#define ENGINE_FIELD_H

#include <stdint.h>

#include "engine/gff.h"

/* Entity-handle layer: read `field` of handle `handle`, which the original
 * carries as type `type` (the ctx:0xc36 byte). `record` is the handle's
 * record; NULL says the handle names no record (the original's type-0
 * handle: status -2, value 0). */
typedef struct dsun_entity_reader {
    long (*read)(void *ud, int handle, int type, unsigned field);
    void *ud;
    const uint8_t *record;
    unsigned len;
    unsigned type;
} dsun_entity_reader;

typedef struct dsun_fields {
    gff_file *obj;               /* SEGOBJEX.GFF / OBJEX.GFF (RDFF records) */
    dsun_entity_reader *entity;  /* entity handles; NULL = RDFF path */
} dsun_fields;

/* gpl_vm_field_fn: resolve `object`. With entities bound the object is an
 * entity handle (fn_838a); otherwise it names an RDFF record and the last
 * field id is the record offset. Returns 0 when unresolved (and for bad
 * arguments). */
long dsun_field_resolve(void *ud, unsigned object, const uint8_t *fields,
                        int depth, long pc);

/* The get_field value part for one record (fn_838a at 0x83fa..0x8463 over
 * the type tables): `ud` is a dsun_entity_reader. 0 when the type's row is
 * not carried, has no entry for the field, or the record is too short. */
long dsun_field_entity_read(void *ud, int handle, int type, unsigned field);

/* String counterpart for complex string operands: field 0x13 (depth 1) is the
 * object's name, stored in a fixed 16-byte area at RDFF offset 50 (the area
 * holds the NUL-terminated name first; a 16-character name fills it with no
 * terminator). Returns "" when unresolved — a dialogue must not print garbage
 * for a name it cannot find. */
const char *dsun_field_resolve_str(void *ud, unsigned object,
                                   const uint8_t *fields, int depth, long pc);

#endif
