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

    /* type-2 offsets are the save schema's combat-record fields */
    assert(dsun_field_offset(DSUN_FIELD_TYPE_COMBAT, 0x49) == 0x02); /* psp */
    assert(dsun_field_offset(DSUN_FIELD_TYPE_COMBAT, 0x46) == 0x08); /* ready */
    assert(dsun_field_offset(DSUN_FIELD_TYPE_COMBAT, 0x4a) == 0x0c); /* pack */
    assert(dsun_field_offset(DSUN_FIELD_TYPE_COMBAT, 0x5f) == 0x20); /* prio */
    assert(dsun_field_offset(DSUN_FIELD_TYPE_COMBAT, 0x13) == -1);
    assert(dsun_field_offset(3, 0x49) == -1); /* only type 2 is decoded */

    /* widths mirror the original's field type codes + size classes */
    assert(dsun_field_width(0x48) == 2); /* object-id field: word */
    assert(dsun_field_width(0x49) == 1); /* code 0x10 -> byte class */
    assert(dsun_field_width(0x4d) == 2); /* code 0x15 -> word */
    assert(dsun_field_width(0x47) == 2); /* code 0x04 -> word class */
    assert(dsun_field_width(0x29) == 4); /* code 0x14 -> dword class */
    assert(dsun_field_width(0x13) == 4); /* code 0x90 -> far pointer */
    assert(dsun_field_width(0x60) == 0); /* beyond the decoded id range */

    /* live-verified party values: psp 27, ready 518, pack 9999 */
    memset(rec, 0, sizeof(rec));
    rec[0] = 54;                      /* hp */
    rec[2] = 27;                      /* psp */
    rec[8] = 0x06;
    rec[9] = 0x02;                    /* ready item 518 */
    rec[0xc] = 0x0f;
    rec[0xd] = 0x27;                  /* pack 9999 */
    assert(dsun_field_read(rec, sizeof(rec), DSUN_FIELD_TYPE_COMBAT, 0x49) ==
           27);
    /* the original loads byte-class fields as a signed byte: low byte only */
    assert(dsun_field_read(rec, sizeof(rec), DSUN_FIELD_TYPE_COMBAT, 0x4a) ==
           0x0f);
    assert(dsun_field_read(rec, sizeof(rec), DSUN_FIELD_TYPE_COMBAT, 0x46) ==
           0x06);
    /* bounds: a 4-byte record cannot serve a field at +0xC */
    assert(dsun_field_read(rec, 4, DSUN_FIELD_TYPE_COMBAT, 0x4a) == 0);
    assert(dsun_field_read(rec, sizeof(rec), DSUN_FIELD_TYPE_COMBAT, 0x13) ==
           0);
    assert(dsun_field_read(NULL, sizeof(rec), DSUN_FIELD_TYPE_COMBAT,
                           0x49) == 0);

    printf("test_fieldmap: OK\n");
    return 0;
}
