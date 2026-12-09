/* engine/fieldmap.h — decoded per-type object-field tables (complex operands).
 *
 * Transcribed (byte-exact) from the original get_field core (`fn_838a` at
 * file 0x838a) and the tables it indexes (wiki/exe/gpl-field-resolver.md):
 *
 *   fn_82ee (file 0x82ee) / fn_8303 (file 0x8303)  the value loader:
 *     tcode >= 0x80 -> class = tcode - 0x80 (pushed at file 0x8302)
 *     else class = byte[0x1c2 + tcode]    ; DGROUP size classes
 *     class 2 -> movsx word, class 4 -> dword, else cbw (signed byte)
 *   fn_838a (file 0x838a)  offset = lookup(handle type, field); lookup
 *     returning 0xffff is "no such field" (value 0, status 0)
 *   fn_1a2d4 (file 0x1a2d4) offset = word[0x4cb4 + type*0xc6 + field*2]
 *     (byte function args; out-of-table reads are pointer arithmetic into
 *     DGROUP, which we do not model -> DSUN_FIELD_UNRESOLVED)
 *
 * The offset rows below are the runtime tables (0x4cb4 / 0x1c2 / 0x537a):
 * BSS, built at load — read from the running engine, not from the EXE
 * image. Type rows: 1 = 21-byte item, 2 = 58-byte combat object,
 * 4 = 71-byte character record (save/7, 2026-11-24, checked field by field
 * against the live records); see the wiki for the type-2 numbering.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#ifndef ENGINE_FIELDMAP_H
#define ENGINE_FIELDMAP_H

#include <stdint.h>

#define DSUN_FIELD_TYPE_ITEM 1u
#define DSUN_FIELD_TYPE_COMBAT 2u
#define DSUN_FIELD_TYPE_CHAR 4u

#define DSUN_FIELD_NONE 0xFFFFu

/* The original's "no row" return from fn_1a2d4. */
#define DSUN_FIELD_UNRESOLVED (-1L)

/* Record offset for `field` in `type`'s records, or DSUN_FIELD_UNRESOLVED
 * when the type has no such field (the original's 0xffff). */
long dsun_field_offset(unsigned type, unsigned field);

/* The key table (the original's 0x4cb4 word read, fn_1a2d4 at 0x1a2d4):
 * the raw offset word, DSUN_FIELD_NONE for a field without a row, and
 * DSUN_FIELD_UNRESOLVED for a field id past the 0x00..0xC5 row and for the
 * types whose rows are not carried. */
long dsun_field_lookup(unsigned type, unsigned field);

/* Load width in bytes for `field` per the original's type/size tables
 * (fn_8303's dispatch): 1 = signed byte, 2 = signed word, 4 = dword.
 * Fields with the 0x80 bit set read as dwords. */
int dsun_field_width(unsigned field);

/* Read one field from a record (the original's get_field value part).
 * Returns the sign-extended value, or 0 for an unknown field, a field the
 * type does not carry, or a record too short for it. */
long dsun_field_read(const uint8_t *record, unsigned len, unsigned type,
                     unsigned field);

#endif
