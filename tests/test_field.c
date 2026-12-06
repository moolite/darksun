/* test_field.c — complex-operand field resolution against SEGOBJEX RDFF and
 * the entity-handle layer (oracle fn_838a, file 0x838a).
 * Skips when the game data is not available (DARKSUN_SL). */
#include "engine/field.h"
#include "engine/fieldmap.h"
#include "engine/gplworld.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void)
{
    const char *dir = getenv("DARKSUN_SL");
    char path[512];
    engine_arena *arena;
    gff_file *f;
    dsun_fields ctx;
    const gff_chunk *r, *rs;
    const uint8_t *b;
    uint8_t one[1], chain[2], last[1], far[1];

    if (!dir) {
        printf("test_field: SKIP (DARKSUN_SL unset)\n");
        return 0;
    }
    snprintf(path, sizeof(path), "%s/SEGOBJEX.GFF", dir);
    arena = engine_arena_create(32 * 1024 * 1024);
    assert(arena);
    f = gff_open(arena, path);
    if (!f || gff_index_chunks(f) < 0) {
        printf("test_field: SKIP (no SEGOBJEX)\n");
        return 0;
    }
    ctx.obj = f;
    ctx.entity = NULL;
    r = gff_find(f, "RDFF", 5);
    if (!r || r->length < 4) {
        printf("test_field: SKIP (RDFF 5 missing)\n");
        return 0;
    }
    b = gff_file_bytes(f) + r->location;

    /* bad arguments resolve to 0 instead of reading garbage */
    one[0] = 0;
    assert(dsun_field_resolve(NULL, 5, one, 1, 0) == 0);
    assert(dsun_field_resolve(&ctx, 5, NULL, 1, 0) == 0);
    assert(dsun_field_resolve(&ctx, 5, one, 0, 0) == 0);
    ctx.obj = NULL;
    assert(dsun_field_resolve(&ctx, 5, one, 1, 0) == 0);
    ctx.obj = f;

    /* field 0 is the record's first word; the object is masked to 15 bits */
    assert(dsun_field_resolve(&ctx, 5, one, 1, 0) ==
           (long)((unsigned)b[0] | ((unsigned)b[1] << 8)));
    assert(dsun_field_resolve(&ctx, 5 | 0x8000u, one, 1, 0) ==
           (long)((unsigned)b[0] | ((unsigned)b[1] << 8)));

    /* in a chain the last id selects the offset */
    chain[0] = 0;
    chain[1] = 2;
    assert(dsun_field_resolve(&ctx, 5, chain, 2, 0) ==
           (long)((unsigned)b[2] | ((unsigned)b[3] << 8)));

    /* the record tail is a single byte; field ids are bytes, so use a record
     * shorter than 256 bytes (1287..2040 are 41-byte records) for this and
     * the out-of-range case */
    rs = gff_find(f, "RDFF", 1287);
    assert(rs && rs->length > 1 && rs->length < 256);
    {
        const uint8_t *bs = gff_file_bytes(f) + rs->location;
        last[0] = (uint8_t)(rs->length - 1);
        assert(dsun_field_resolve(&ctx, 1287, last, 1, 0) ==
               (long)bs[rs->length - 1]);
        far[0] = (uint8_t)(rs->length + 1);
        assert(dsun_field_resolve(&ctx, 1287, far, 1, 0) == 0);
    }

    /* an unknown object resolves to 0 */
    assert(dsun_field_resolve(&ctx, 999999, one, 1, 0) == 0);

    /* entity-handle path (fn_838a): the object is a handle, the record is a
     * party combat record, the field id goes through the type-2 row */
    {
        uint8_t crec[GPL_COMBAT_RECORD_LEN];
        dsun_entity_reader er;
        uint8_t f44[1] = {0x44}, f48[1] = {0x48}, f06[1] = {0x06},
                f13[1] = {0x13}, fchain[2] = {0x44, 0x48};

        memset(crec, 0, sizeof(crec));
        crec[2] = 27;             /* psp (field 0x44 -> +2) */
        crec[6] = 0x00;
        crec[7] = 0x83;           /* id -32000 (field 0x48 -> +6) */
        memset(&er, 0, sizeof(er));
        er.record = crec;
        er.len = sizeof(crec);
        er.type = DSUN_FIELD_TYPE_COMBAT;
        ctx.entity = &er;

        assert(dsun_field_resolve(&ctx, 0, f44, 1, 0) == 27);
        assert(dsun_field_resolve(&ctx, 3, f48, 1, 0) == -32000);
        /* "object 0" is an ordinary handle here: nothing in fn_838a keys
         * on the handle value (0x838a at 0x839e rejects only 0x270f and
         * negatives), so handle 0 reads its own record */
        assert(dsun_field_resolve(&ctx, 0, f48, 1, 0) == -32000);
        /* a field the type has no row for (lookup 0xffff) reads 0 */
        assert(dsun_field_resolve(&ctx, 0, f06, 1, 0) == 0);
        /* the chain uses the last id only */
        assert(dsun_field_resolve(&ctx, 0, fchain, 2, 0) == -32000);
        /* name: the type-2 row maps 0x13 -> +0x28, past a 58-byte record */
        memset(&er, 0, sizeof(er));
        er.record = crec;
        er.len = sizeof(crec);
        er.type = DSUN_FIELD_TYPE_CHAR;
        assert(dsun_field_resolve(&ctx, 0, f13, 1, 0) == 0);
        /* the handle's type has no row: fn_8303 is never reached */
        er.type = 3;
        assert(dsun_field_resolve(&ctx, 0, f44, 1, 0) == 0);
        /* no record: the original's type-0 handle, value 0 */
        er.type = DSUN_FIELD_TYPE_COMBAT;
        er.record = NULL;
        assert(dsun_field_resolve(&ctx, 0, f44, 1, 0) == 0);
        /* dsun_field_entity_read is the value part alone */
        er.record = crec;
        assert(dsun_field_entity_read(&er, 0, DSUN_FIELD_TYPE_COMBAT, 0x44) ==
               27);
        assert(dsun_field_entity_read(NULL, 0, DSUN_FIELD_TYPE_COMBAT,
                                      0x44) == 0);
        ctx.entity = NULL;
    }

    /* string fields: field 0x13 is the name in the 16-byte area at +50.
     * RDFF 5 is "Wyvern Master"; 0x8028/40 is "Cheee-smak-tunk!" — sixteen
     * characters that fill the area with no terminator; an empty name (770
     * records) and a missing record resolve to "". */
    {
        uint8_t name_field[1] = {0x13};
        assert(strcmp(dsun_field_resolve_str(&ctx, 5, name_field, 1, 0),
                      "Wyvern Master") == 0);
        assert(strcmp(dsun_field_resolve_str(&ctx, 0x8028, name_field, 1, 0),
                      "Cheee-smak-tunk!") == 0);
        assert(dsun_field_resolve_str(&ctx, 999999, name_field, 1, 0)[0]
               == '\0');
        /* RDFF 301 is a shipped record with an empty name slot */
        assert(dsun_field_resolve_str(&ctx, 301, name_field, 1, 0)[0]
               == '\0');
        /* other field ids / chains are not decoded as strings yet */
        assert(dsun_field_resolve_str(&ctx, 5, one, 1, 0)[0] == '\0');
        assert(dsun_field_resolve_str(NULL, 5, name_field, 1, 0)[0] == '\0');
    }

    printf("test_field: OK (RDFF 5 len %u, first word %ld)\n", r->length,
           dsun_field_resolve(&ctx, 5, one, 1, 0));
    return 0;
}
