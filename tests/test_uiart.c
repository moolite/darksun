/* test_uiart.c — UI art table: RESOURCE.GFF BMP/ICON chunks decode by id.
 * Skips when the game data is not available (DARKSUN_SL). */
#include "engine/uiart.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void)
{
    const char *dir = getenv("DARKSUN_SL");
    char path[512];
    engine_arena *arena;
    gff_file *res;
    uiart art;
    const uiart_sprite *sp;
    int decoded;

    if (!dir) {
        printf("test_uiart: SKIP (DARKSUN_SL unset)\n");
        return 0;
    }
    snprintf(path, sizeof(path), "%s/RESOURCE.GFF", dir);
    arena = engine_arena_create(64 * 1024 * 1024);
    assert(arena);
    res = gff_open(arena, path);
    assert(res);

    decoded = uiart_load(&art, arena, res);
    assert(decoded > 0);
    /* the SL data ships 105 BMP and 292 ICON chunks */
    assert(uiart_count(&art, UIART_BMP) > 0);
    assert(uiart_count(&art, UIART_ICON) > 0);

    /* ids resolve to decoded bitmaps with non-zero extents */
    sp = uiart_get(&art, UIART_BMP, 14000);
    assert(sp && sp->ok);
    assert(sp->bm.w > 0 && sp->bm.h > 0 && sp->bm.px);
    printf("test_uiart: BMP 14000 = %dx%d, %d frame(s)\n", sp->bm.w, sp->bm.h,
           sp->frames);

    /* a multi-frame icon decodes its first frame */
    sp = uiart_get(&art, UIART_ICON, 100);
    assert(sp && sp->ok);
    assert(sp->frames >= 1);
    assert(sp->bm.w > 0 && sp->bm.h > 0);
    printf("test_uiart: ICON 100 = %dx%d, %d frame(s)\n", sp->bm.w, sp->bm.h,
           sp->frames);

    /* unknown and out-of-range ids are misses, not garbage */
    assert(uiart_get(&art, UIART_BMP, 1) == NULL);
    assert(uiart_get(&art, UIART_ICON, -1) == NULL);
    assert(uiart_get(&art, UIART_ICON, 100000) == NULL);

    /* blitting writes the opaque pixels and skips the transparent index */
    {
        static uint8_t frame[320 * 200];
        ui u;
        ui_init(&u, frame, 320, 200, 320);
        ui_clear(&u, 0);
        sp = uiart_get(&art, UIART_BMP, 14000);
        assert(sp && sp->ok);
        uiart_blit(&u, &sp->bm, 4, 4, -1);
        assert(frame[4 * 320 + 4] == sp->bm.px[0]);
        /* clipped: a huge offset must not write outside the frame */
        uiart_blit(&u, &sp->bm, 319, 199, -1);
        ui_clear(&u, 0);
        uiart_blit(&u, &sp->bm, -1000, -1000, -1);
        assert(frame[0] == 0);
    }

    engine_arena_destroy(arena);
    printf("test_uiart: ok\n");
    return 0;
}
