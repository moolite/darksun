/* test_field.c — complex-operand field resolution against SEGOBJEX RDFF.
 * Skips when the game data is not available (DARKSUN_SL). */
#include "engine/field.h"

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
     * shorter than 256 bytes for this and the out-of-range case */
    rs = gff_find(f, "RDFF", 8);
    if (rs && rs->length > 1 && rs->length < 256) {
        const uint8_t *bs = gff_file_bytes(f) + rs->location;
        last[0] = (uint8_t)(rs->length - 1);
        assert(dsun_field_resolve(&ctx, 8, last, 1, 0) ==
               (long)bs[rs->length - 1]);
        far[0] = (uint8_t)(rs->length + 1);
        assert(dsun_field_resolve(&ctx, 8, far, 1, 0) == 0);
    } else {
        printf("  (RDFF 8 not short; tail/out-of-range cases skipped)\n");
    }

    /* an unknown object resolves to 0 */
    assert(dsun_field_resolve(&ctx, 999999, one, 1, 0) == 0);

    printf("test_field: OK (RDFF 5 len %u, first word %ld)\n", r->length,
           dsun_field_resolve(&ctx, 5, one, 1, 0));
    return 0;
}
