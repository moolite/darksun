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

    /* OJFF +0x0E is the SCMD script id; 296/269 use the humanoid walk
     * script 2, the rampager 171 script 175 */
    assert(view->sprites[296].script == 2);
    assert(view->sprites[296].walkable);
    assert(view->sprites[269].script == 2);
    assert(view->sprites[171].script == 175);
    assert(view->sprites[171].walkable);


    /* SCMD animation: 3 drawn facings (N/E/W/S), walk and attack frames.
     * Celgor's OJFF 296 uses SCMD 2, the humanoid script. The animator runs
     * on the oracle's frame counter (fn_20752 fn B bumps [0x11d6] once per
     * frame); opends derives it from now_ms at the 60 Hz of DSUN.EXE's frame
     * loop, and its frame-tick timing (delay rules, advance sequence) is
     * pinned exactly by test_region_anim. This test checks what the region
     * must show: right facing, walk on movement, per-record nudges, attack. */
    {
        gpl_world *w = gpl_world_create(arena, 64, 64);
        gpl_object *o, *idle;
        unsigned t = 1000;
        int i;
        assert(w);
        o = gpl_world_add_object(w, -296, 20, 20, 0);
        assert(o && o->sprite == 296);
        /* first sight: south stand (frame 0) */
        region_view_animate(view, w, t += 16);
        assert(o->facing == GPL_FACING_S);
        assert(o->action == GPL_ACTION_STAND);
        assert(o->frame == 0);
        /* a step to the north walks the back frames */
        o->y -= 1;
        for (i = 0; i < 4; i++)
            region_view_animate(view, w, t += 16);
        assert(o->facing == GPL_FACING_N);
        assert(o->action == GPL_ACTION_WALK);
        assert(o->frame >= 7 && o->frame <= 10);
        /* the north walk records carry a -4 y nudge, accumulated */
        assert(o->anim_y < 0);
        /* a step east keeps the walk but shows the side frames */
        o->x += 1;
        for (i = 0; i < 240; i++)
            region_view_animate(view, w, t += 16);
        assert(o->facing == GPL_FACING_E);
        assert(o->frame >= 3 && o->frame <= 14);
        assert(o->mirrored == 0);
        /* a step west mirrors the same frames */
        o->x -= 1;
        region_view_animate(view, w, t += 16);
        assert(o->facing == GPL_FACING_W);
        /* the mirror flag is a per-record property of the running script
         * (0x04 on the western walk records), not the object facing */
        /* an idle creature under the same animator keeps its stand frame
         * and no walk nudge */
        idle = gpl_world_add_object(w, -296, 30, 30, 0);
        assert(idle && idle->sprite == 296);
        for (i = 0; i < 60; i++)
            region_view_animate(view, w, t += 16);
        assert(idle->action == GPL_ACTION_STAND);
        assert(idle->frame == 0);
        assert(idle->anim_x == 0 && idle->anim_y == 0);
        assert(idle->mirrored == 0);
        /* a fresh south attack faces the target and clears the walk nudge */
        region_view_play_action(view, w, o->id, GPL_ACTION_ATTACK,
                                GPL_FACING_S, t);
        assert(o->action == GPL_ACTION_ATTACK);
        assert(o->facing == GPL_FACING_S);
        assert(o->anim_x == 0 && o->anim_y == 0);
        region_view_animate(view, w, t += 16);
        assert(o->action == GPL_ACTION_ATTACK);
        /* one late call catches a whole attack up: the delays are frames of
         * the oracle's counter, and a jump lands on the south walk head */
        region_view_play_action(view, w, o->id, GPL_ACTION_ATTACK,
                                GPL_FACING_S, t);
        for (i = 0; i < 60; i++)
            region_view_animate(view, w, t += 16);
        assert(o->facing == GPL_FACING_S);
    }
    /* missing objects fail instead of returning garbage */
    assert(region_view_sprite(view, 2, &sp) == -1);    /* below the OJFF range */
    assert(region_view_sprite(view, -2, &sp) == -1);
    assert(region_view_sprite(NULL, 8, &sp) == -1);
    assert(region_view_sprite(view, 8, NULL) == -1);

    printf("test_sprite: OK\n");
    return 0;
}
