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
     * Celgor's OJFF 296 uses SCMD 2, the humanoid script. */
    {
        gpl_world *w = gpl_world_create(arena, 64, 64);
        gpl_object *o;
        assert(w);
        o = gpl_world_add_object(w, -296, 20, 20, 0);
        assert(o && o->sprite == 296);
        /* first sight: south stand (frame 0) */
        region_view_animate(view, w, 1000);
        assert(o->facing == GPL_FACING_S);
        assert(o->action == GPL_ACTION_STAND);
        assert(o->frame == 0);
        /* step north: the back frames 7..10 */
        o->y -= 1;
        region_view_animate(view, w, 1100);
        assert(o->facing == GPL_FACING_N);
        assert(o->action == GPL_ACTION_WALK);
        assert(o->frame >= 7 && o->frame <= 10);
        region_view_animate(view, w, 2000);
        assert(o->action == GPL_ACTION_STAND);
        assert(o->frame == 1); /* north stand */
        /* step east: side frames 11..14 */
        o->x += 1;
        region_view_animate(view, w, 3000);
        assert(o->facing == GPL_FACING_E);
        assert(o->frame >= 11 && o->frame <= 14);
        /* step west: the same frames mirrored */
        o->x -= 1;
        region_view_animate(view, w, 3500);
        assert(o->facing == GPL_FACING_W);
        assert(o->mirrored == 1);
        assert(o->frame >= 11 && o->frame <= 14);
        /* attack south: frames 0,1,2 of the south sequence. Those
         * records carry delay 0, which the 2x clock floors at 32ms,
         * so step through them on their real deadlines. */
        region_view_play_action(view, w, o->id, GPL_ACTION_ATTACK,
                                GPL_FACING_S, 4000);
        region_view_animate(view, w, 4000);
        assert(o->action == GPL_ACTION_ATTACK);
        assert(o->facing == GPL_FACING_S);
        assert(o->frame == 0);
        region_view_animate(view, w, 4040);
        assert(o->frame == 1);
        region_view_animate(view, w, 4080);
        assert(o->frame == 2);
        region_view_animate(view, w, 4200);
        assert(o->action == GPL_ACTION_STAND);
        assert(o->frame == 0);
        /* one late call catches the whole sequence up: the clock is
         * absolute, so an idle frame cannot stretch the action */
        region_view_play_action(view, w, o->id, GPL_ACTION_ATTACK,
                                GPL_FACING_S, 5000);
        region_view_animate(view, w, 6000);
        assert(o->action == GPL_ACTION_STAND);
        assert(o->frame == 0);
    }

    /* missing objects fail instead of returning garbage */
    assert(region_view_sprite(view, 2, &sp) == -1);    /* below the OJFF range */
    assert(region_view_sprite(view, -2, &sp) == -1);
    assert(region_view_sprite(NULL, 8, &sp) == -1);
    assert(region_view_sprite(view, 8, NULL) == -1);

    printf("test_sprite: OK\n");
    return 0;
}
