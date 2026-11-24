/* test_fieldmap.c — decoded per-type object-field tables (complex operands).
 *
 * The tables were extracted from the original engine
 * (wiki/exe/gpl-field-resolver.md); the cases pin the type-2 (party combat
 * record) map and the size-class dispatch mirrored from get_field at file
 * 0xd669. No game data needed. */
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
    assert(dsun_field_offset(DSUN_FIELD_TYPE_COMBAT, 0x06) == -1);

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

    assert(dsun_field_offset(3, 0x44) == -1); /* row 3 not carried */
    assert(dsun_field_offset(9, 0x00) == -1); /* past the eight rows */

    /* widths mirror the original's field type codes + size classes */
    assert(dsun_field_width(0x48) == 2); /* object id: word */
    assert(dsun_field_width(0x49) == 1); /* code 0x10 -> byte class */
    assert(dsun_field_width(0x4d) == 2); /* code 0x15 -> word */
    assert(dsun_field_width(0x47) == 2); /* code 0x04 -> word class */
    assert(dsun_field_width(0x29) == 4); /* code 0x14 -> dword class */
    assert(dsun_field_width(0x13) == 4); /* code 0x90 -> far pointer */
    assert(dsun_field_width(0x60) == 0); /* beyond the decoded id range */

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

    printf("test_fieldmap: OK\n");
    return 0;
}
