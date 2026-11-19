/* test_world.c — region GFF -> gpl_world population (GMAP, ETAB objects).
 * The active party comes from the save (tests/test_party.c), not the region.
 * Skips when the game data is not available (DARKSUN_SL). */
#include "engine/gff.h"
#include "engine/gplworld.h"
#include "engine/map.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void path(char *out, size_t cap, const char *dir, const char *name)
{
    snprintf(out, cap, "%s/%s", dir, name);
}

int main(void)
{
    const char *dir = getenv("DARKSUN_SL");
    char rgn[512], res[512], gpl[512], obj[512];
    engine_arena *arena;
    dsun_region_view *view;
    gpl_world *w;
    int nobjects, x, y, blocked, walls, mismatch;
    const uint8_t *src;

    if (!dir) {
        printf("test_world: SKIP (DARKSUN_SL unset)\n");
        return 0;
    }
    path(rgn, sizeof(rgn), dir, "RGN02.GFF");
    path(res, sizeof(res), dir, "RESOURCE.GFF");
    path(gpl, sizeof(gpl), dir, "GPLDATA.GFF");
    path(obj, sizeof(obj), dir, "SEGOBJEX.GFF");

    arena = engine_arena_create(64 * 1024 * 1024);
    assert(arena);
    view = (dsun_region_view *)engine_arena_alloc(arena, sizeof(*view), 8);
    assert(view);
    if (region_view_init(view, arena, rgn, res, gpl, obj) != 0) {
        printf("test_world: SKIP (region data unreadable)\n");
        return 0;
    }
    assert(view->region_number == 2);

    w = gpl_world_create(arena, MAP_W, MAP_H);
    assert(w);
    nobjects = region_view_world_fill(view, w);
    /* ETAB is the entity-placement table: every on-grid record becomes an
     * object; duplicate OJFF ids get synthetic handles. RGN02 has 558
     * records, 93 of them off-grid staging placements. */
    assert(nobjects > 0);
    assert(w->nobjects == nobjects);
    assert(gpl_world_find_object(w, -248) != NULL); /* a trigger target */

    /* the world grid forwards the two GMAP collision bits exactly:
     * 0x40 = MAP_BLOCK, 0x80 = script "special"/LOS flag. The low five
     * bits are a render-only wall sprite index and must not block. */
    blocked = 0;
    walls = 0;
    mismatch = 0;
    src = gff_file_bytes(view->rgn) + view->gmap->location;
    for (y = 0; y < w->height; y++)
        for (x = 0; x < w->width; x++) {
            uint8_t g = gpl_world_gmap(w, x, y);
            uint8_t s = src[y * MAP_W + x];
            mismatch += ((g & 0x40) != (s & 0x40));
            mismatch += ((g & 0x80) != (s & 0x80));
            mismatch += (g & 0x3F) != 0; /* wall index is not carried */
            blocked += (g & 0x40) != 0;
            walls += (g & 0x80) != 0;
        }
    assert(mismatch == 0);
    assert(blocked > 0); /* solid geometry exists */
    assert(walls > 0);   /* the 0x80 flag is forwarded */
    /* ETAB places at arbitrary region pixels: the sub-tile remainder must
     * survive the fill or every prop snaps to the tile centre/bottom */
    {
        int i, sub = 0;
        for (i = 0; i < w->nobjects; i++)
            if (w->objects[i].x_off != 8 || w->objects[i].y_off != 16)
                sub++;
        assert(sub > 0);
    }
    /* outside the grid reads as open */
    assert(gpl_world_gmap(w, -1, 0) == 0);
    assert(gpl_world_gmap(w, w->width, 0) == 0);

    /* the region seeds no party, and the spawn tile is walkable floor */
    assert(w->nparty == 0);
    {
        int sx = -1, sy = -1;
        assert(region_view_find_spawn(view, w, &sx, &sy) == 1);
        assert(gpl_world_walkable(w, sx, sy));
        assert(region_view_find_spawn(NULL, w, &sx, &sy) == 0);
        assert(region_view_find_spawn(view, NULL, &sx, &sy) == 0);
        assert(region_view_find_spawn(view, w, NULL, &sy) == 0);
    }

    /* a second fill adds nothing (the world records that it was seeded) */
    assert(region_view_world_fill(view, w) == 0);
    assert(w->nobjects == nobjects);
    assert(w->nparty <= GPL_WORLD_MAX_PARTY);

    /* bad input is rejected */
    assert(region_view_world_fill(NULL, w) == -1);
    assert(region_view_world_fill(view, NULL) == -1);

    /* the region's MAS master script registers triggers on the VM */
    {
        gpl_vm *vm = gpl_vm_create(arena, view->gpl);
        int n;
        assert(vm);
        n = region_view_triggers(view, vm);
        assert(n > 0);
        assert(gpl_vm_trigger_count(vm) == n);
        assert(region_view_triggers(NULL, vm) == -1);
        assert(region_view_triggers(view, NULL) == -1);
        {
            dsun_region_view bare = *view;
            bare.mas = NULL;
            assert(region_view_triggers(&bare, vm) == 0);
        }
        printf("  MAS/%d: %d triggers\n", view->region_number, n);
    }

    printf("test_world: OK (%d blocked, %d flagged tiles)\n", blocked, walls);
    return 0;
}
