/* test_sprite.c — object sprite resolution (OJFF -> BMP) from SEGOBJEX.
 * Skips when the game data is not available (DARKSUN_SL). */
#include "engine/gplworld.h"
#include "engine/map.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void)
{
    const char *dir = getenv("DARKSUN_SL");
    char rgn[512], res[512], gpl[512], obj[512];
    engine_arena *arena;
    dsun_region_view *view;
    dsun_sprite sp;

    if (!dir) {
        printf("test_sprite: SKIP (DARKSUN_SL unset)\n");
        return 0;
    }
    snprintf(rgn, sizeof(rgn), "%s/RGN02.GFF", dir);
    snprintf(res, sizeof(res), "%s/RESOURCE.GFF", dir);
    snprintf(gpl, sizeof(gpl), "%s/GPLDATA.GFF", dir);
    snprintf(obj, sizeof(obj), "%s/SEGOBJEX.GFF", dir);

    arena = engine_arena_create(64 * 1024 * 1024);
    assert(arena);
    view = (dsun_region_view *)engine_arena_alloc(arena, sizeof(*view), 8);
    assert(view);
    if (region_view_init(view, arena, rgn, res, gpl, obj) != 0) {
        printf("test_sprite: SKIP (region data unreadable)\n");
        return 0;
    }
    assert(view->etab && view->etab_len >= 8);

    /* party sprites are OJFF[32000 + slot]; a signed handle works too */
    {
        memset(&sp, 0, sizeof(sp));
        assert(region_view_sprite(view, 32000, &sp) == 0);
        assert(sp.bm.w > 0 && sp.bm.h > 0);
        assert(sp.bm.px != NULL);
        assert(region_view_sprite(view, -32000, &sp) == 0);
        assert(sp.bm.w > 0);
    }

    /* a party icon (combat-record icon) is an OJFF id too */
    assert(region_view_sprite(view, 8, &sp) == 0);
    assert(sp.bm.w > 0 && sp.bm.px != NULL);
    assert(region_view_sprite(view, 13, &sp) == 0);

    /* missing objects fail instead of returning garbage */
    assert(region_view_sprite(view, 2, &sp) == -1);    /* below the OJFF range */
    assert(region_view_sprite(view, -2, &sp) == -1);
    assert(region_view_sprite(NULL, 8, &sp) == -1);
    assert(region_view_sprite(view, 8, NULL) == -1);

    printf("test_sprite: OK\n");
    return 0;
}
