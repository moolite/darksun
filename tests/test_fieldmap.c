/* test_fieldmap.c — decoded per-type object-field tables (complex operands).
 *
 * The tables were extracted from the original engine
 * (wiki/exe/gpl-field-resolver.md); the cases pin the type-2 (party combat
 * record) map and the size-class dispatch mirrored from get_field (oracle
 * fn_838a, file 0x838a), its key-table read (fn_1a2d4, file 0x1a2d4) and
 * the value loader (fn_8303, file 0x8303). No game data needed. */
#include "engine/fieldmap.h"
#include "engine/gplworld.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    uint8_t rec[GPL_COMBAT_RECORD_LEN];

    /* type-2 offsets: the runtime row (save/7 dump, verified against the
     * live party records). Gerakis read hp=54 psp=47 char_index=0
     * id=-32000 worn=9999 weapons=515 pack=9999 ac=9 move=12 status=1
     * allegiance=1. */
    assert(dsun_field_offset(DSUN_FIELD_TYPE_COMBAT, 0x44) == 0x02); /* psp */
    assert(dsun_field_offset(DSUN_FIELD_TYPE_COMBAT, 0x45) == 0x1a); /* ac */
    assert(dsun_field_offset(DSUN_FIELD_TYPE_COMBAT, 0x46) == 0x1b); /* move */
    assert(dsun_field_offset(DSUN_FIELD_TYPE_COMBAT, 0x47) == 0x04); /* idx */
    assert(dsun_field_offset(DSUN_FIELD_TYPE_COMBAT, 0x48) == 0x06); /* id */
    assert(dsun_field_offset(DSUN_FIELD_TYPE_COMBAT, 0x49) == 0x1c); /* status */
    assert(dsun_field_offset(DSUN_FIELD_TYPE_COMBAT, 0x4a) == 0x1d); /* alleg */
    assert(dsun_field_offset(DSUN_FIELD_TYPE_COMBAT, 0x4d) == 0x08); /* worn */
    assert(dsun_field_offset(DSUN_FIELD_TYPE_COMBAT, 0x4e) == 0x0a); /* weap */
    assert(dsun_field_offset(DSUN_FIELD_TYPE_COMBAT, 0x4f) == 0x0c); /* pack */
    assert(dsun_field_offset(DSUN_FIELD_TYPE_COMBAT, 0x13) == 0x28); /* name */
    assert(dsun_field_offset(DSUN_FIELD_TYPE_COMBAT, 0x5f) == 0x38);
    /* a field the type has no row for is the original's 0xffff, not an
     * offset (fn_838a at file 0x841a compares the lookup result to 0xffff
     * and preserves it; fn_8303 never loads) */
    assert(dsun_field_offset(DSUN_FIELD_TYPE_COMBAT, 0x06) ==
           DSUN_FIELD_NONE);
    assert(dsun_field_lookup(DSUN_FIELD_TYPE_COMBAT, 0x06) ==
           DSUN_FIELD_NONE);
    assert(dsun_field_lookup(DSUN_FIELD_TYPE_COMBAT, 0x48) == 0x06);
    /* offset 0 is a live row, distinct from "no row" */
    assert(dsun_field_lookup(DSUN_FIELD_TYPE_COMBAT, 0x44) == 0x02);
    assert(dsun_field_lookup(DSUN_FIELD_TYPE_COMBAT, 0x00) ==
           DSUN_FIELD_NONE);

    /* type 1, 21-byte item: the item's own fields */
    assert(dsun_field_offset(DSUN_FIELD_TYPE_ITEM, 0x52) == 0x02); /* qty */
    assert(dsun_field_offset(DSUN_FIELD_TYPE_ITEM, 0x53) == 0x0c); /* icon */
    assert(dsun_field_offset(DSUN_FIELD_TYPE_ITEM, 0x55) == 0x11); /* slot */
    assert(dsun_field_offset(DSUN_FIELD_TYPE_ITEM, 0x56) == 0x0e); /* charges */
    assert(dsun_field_offset(DSUN_FIELD_TYPE_ITEM, 0x4f) == 0x08); /* contents */
    assert(dsun_field_offset(DSUN_FIELD_TYPE_ITEM, 0x04) == 0x0a); /* it1r */
    assert(dsun_field_offset(DSUN_FIELD_TYPE_ITEM, 0x02) == 0x12); /* name */
    assert(dsun_field_offset(DSUN_FIELD_TYPE_ITEM, 0x07) == 0x06); /* value */

    /* type 4, 71-byte character record: the .47:NN chain targets */
    assert(dsun_field_offset(DSUN_FIELD_TYPE_CHAR, 0x2b) == 0x08); /* base hp */
    assert(dsun_field_offset(DSUN_FIELD_TYPE_CHAR, 0x2a) == 0x04); /* hi xp */
    assert(dsun_field_offset(DSUN_FIELD_TYPE_CHAR, 0x15) == 0x19);
    assert(dsun_field_offset(DSUN_FIELD_TYPE_CHAR, 0x11) == 0x12);

    assert(dsun_field_offset(3, 0x44) == DSUN_FIELD_UNRESOLVED);
    assert(dsun_field_offset(9, 0x00) == DSUN_FIELD_UNRESOLVED);
    assert(dsun_field_lookup(3, 0x44) == DSUN_FIELD_UNRESOLVED);
    assert(dsun_field_lookup(9, 0x00) == DSUN_FIELD_UNRESOLVED);

    /* widths mirror the original's field type codes + size classes */
    assert(dsun_field_width(0x48) == 2); /* object id: word */
    assert(dsun_field_width(0x49) == 1); /* code 0x10 -> byte class */
    assert(dsun_field_width(0x4d) == 2); /* code 0x15 -> word */
    assert(dsun_field_width(0x47) == 2); /* code 0x04 -> word class */
    assert(dsun_field_width(0x29) == 4); /* code 0x14 -> dword class */
    assert(dsun_field_width(0x13) == 4); /* code 0x90 -> far pointer */
    assert(dsun_field_width(0x60) == 0); /* beyond the decoded id range */
    /* size classes from 0x1c2: codes 0x03/0x05 -> class 2 (word), 0x10 ->
     * class 1 (byte), 0x13 -> class 2, 0x14 -> class 4, 0x15 -> class 2 */
    assert(dsun_field_width(0x02) == 2); /* code 0x03 */
    assert(dsun_field_width(0x04) == 2); /* code 0x05 */
    assert(dsun_field_width(0x44) == 2); /* code 0x13 -> class 2 */
    assert(dsun_field_width(0x45) == 1); /* code 0x10 -> class 1 */
    assert(dsun_field_width(0x13) == 4); /* code 0x90: >= 0x80, dword */
    assert(dsun_field_width(0x5e) == 4); /* code 0x99: >= 0x80, dword */

    /* fn_1a2d4 takes both arguments as bytes; a field id past the
     * 0xc6-byte row (0x63 ids) is pointer arithmetic into the neighbouring
     * DGROUP table, which we do not model */
    assert(dsun_field_lookup(DSUN_FIELD_TYPE_COMBAT, 0x63) ==
           DSUN_FIELD_UNRESOLVED);
    assert(dsun_field_lookup(DSUN_FIELD_TYPE_COMBAT, 0x1ff) ==
           DSUN_FIELD_UNRESOLVED);

    /* the same field reads, against the live record's layout */
    memset(rec, 0, sizeof(rec));
    rec[0] = 54;                      /* hp */
    rec[2] = 47;                      /* psp (field 0x44) */
    rec[4] = 0;                       /* char_index (field 0x47) */
    rec[6] = 0x00;
    rec[7] = 0x83;                    /* id -32000 (field 0x48) */
    rec[8] = 0x0f;
    rec[9] = 0x27;                    /* worn 9999 (field 0x4d) */
    rec[0xa] = 0x03;
    rec[0xb] = 0x02;                  /* weapons 515 (field 0x4e) */
    rec[0x1a] = 9;                    /* ac (field 0x45) */
    rec[0x1b] = 12;                   /* move (field 0x46) */
    rec[0x1c] = 1;                    /* status (field 0x49) */
    memcpy(rec + 0x28, "Gerakis", 7); /* name (field 0x13) */
    assert(dsun_field_read(rec, sizeof(rec), DSUN_FIELD_TYPE_COMBAT, 0x44) ==
           47);
    assert(dsun_field_read(rec, sizeof(rec), DSUN_FIELD_TYPE_COMBAT, 0x48) ==
           -32000);
    assert(dsun_field_read(rec, sizeof(rec), DSUN_FIELD_TYPE_COMBAT, 0x49) ==
           1);
    assert(dsun_field_read(rec, sizeof(rec), DSUN_FIELD_TYPE_COMBAT, 0x4d) ==
           9999);
    assert(dsun_field_read(rec, sizeof(rec), DSUN_FIELD_TYPE_COMBAT, 0x45) ==
           9);
    /* width rules: byte-class signed, word-class 16-bit */
    assert(dsun_field_read(rec, sizeof(rec), DSUN_FIELD_TYPE_COMBAT, 0x46) ==
           12);
    /* bound: a 4-byte record cannot serve a field at +0x1C */
    assert(dsun_field_read(rec, 4, DSUN_FIELD_TYPE_COMBAT, 0x49) == 0);
    assert(dsun_field_read(NULL, sizeof(rec), DSUN_FIELD_TYPE_COMBAT,
                           0x44) == 0);

    /* a type whose row is not carried, and an id past the row, read 0 */
    assert(dsun_field_read(rec, sizeof(rec), 3, 0x44) == 0);
    assert(dsun_field_read(rec, sizeof(rec), DSUN_FIELD_TYPE_COMBAT, 0x63) ==
           0);
    /* byte-class "no row" versus byte-class offset 0 (field 0x00 has no
     * type-2 row; field 0x44's +2 is a live row) */
    assert(dsun_field_read(rec, sizeof(rec), DSUN_FIELD_TYPE_COMBAT, 0x00) ==
           0);
    /* fn_1bacd at file 0x1bacd (0x1bb30) reads the type code: a field typed
     * 0x16 (field 0x01) marks the type as "not a record field" */
    assert(dsun_field_read(rec, sizeof(rec), DSUN_FIELD_TYPE_ITEM, 0x01) ==
           0);
    assert(dsun_field_read(rec, sizeof(rec), DSUN_FIELD_TYPE_ITEM, 0x00) ==
           0); /* +0x0f, inside the 58-byte buffer */

    /* the dword load (class 4): field 0x29 is code 0x14 and the type-4 row
     * maps 0x4a -> +0x3c; field 0x11 is code 0x13 (class 2, word) */
    assert(dsun_field_width(0x29) == 4);
    assert(dsun_field_width(0x4a) == 1); /* code 0x10 */
    assert(dsun_field_offset(DSUN_FIELD_TYPE_CHAR, 0x11) == 0x12);
    rec[0x12] = 0xfe;
    rec[0x13] = 0xff;
    assert(dsun_field_read(rec, sizeof(rec), DSUN_FIELD_TYPE_CHAR, 0x11) ==
           -2);
    /* a word past the record's end reads 0, not a partial value */
    assert(dsun_field_read(rec, 0x13, DSUN_FIELD_TYPE_CHAR, 0x11) == 0);

    printf("test_fieldmap: OK\n");
    return 0;
}
