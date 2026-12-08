/* test_actors.c — world objects drawn over the region, camera-independent.
 * Skips when the game data is not available (DARKSUN_SL). */
#include "engine/gplworld.h"
#include "engine/map.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FW 320
#define FH 200

static int differs(const uint8_t *a, const uint8_t *b)
{
    int i;
    for (i = 0; i < FW * FH; i++)
        if (a[i] != b[i])
            return 1;
    return 0;
}

int main(void)
{
    const char *dir = getenv("DARKSUN_SL");
    char rgn[512], res[512], gpl[512], obj[512];
    engine_arena *arena;
    dsun_region_view *view;
    gpl_world *w;
    static uint8_t plain[FW * FH], drawn[FW * FH];
    dsun_sprite sp;
    int32_t oid;

    if (!dir) {
        printf("test_actors: SKIP (DARKSUN_SL unset)\n");
        return 0;
    }
    snprintf(rgn, sizeof(rgn), "%s/RGN02.GFF", dir);
    snprintf(res, sizeof(res), "%s/RESOURCE.GFF", dir);
    snprintf(gpl, sizeof(gpl), "%s/GPLDATA.GFF", dir);
    snprintf(obj, sizeof(obj), "%s/SEGOBJEX.GFF", dir);

    arena = engine_arena_create(128 * 1024 * 1024);
    assert(arena);
    view = (dsun_region_view *)engine_arena_alloc(arena, sizeof(*view), 8);
    assert(view);
    if (region_view_init(view, arena, rgn, res, gpl, obj) != 0) {
        printf("test_actors: SKIP (region data unreadable)\n");
        return 0;
    }
    w = gpl_world_create(arena, 112, 112);
    assert(w);

    /* a party sprite (OJFF 32002, third slot), placed at a known tile */
    oid = 32002;
    assert(region_view_sprite(view, oid, &sp) == 0);

    region_view_render(view, plain, FW, FH, 0, 0);
    region_view_render_objects(view, w, plain, FW, FH, 0, 0);
    assert(!differs(plain, plain)); /* no-op sanity */

    {
        gpl_object *o = gpl_world_add_object(w, oid, 10, 10, 0);
        int sx, sy, x, y, found = 0;
        assert(o);
        assert(o->sprite == (oid < 0 ? -oid : oid));
        /* the object's sprite is what the renderer resolves */
        assert(region_view_sprite(view, o->sprite, &sp) == 0);
        /* walkable sprites anchor at the frame's bottom centre, so the
         * pixel probe must use the per-frame anchor the renderer uses */
        assert(region_view_sprite_frame(view, o->sprite, o->frame, &sp) == 0);

        memset(drawn, 0, sizeof(drawn));
        region_view_render(view, drawn, FW, FH, 0, 0);
        region_view_render_objects(view, w, drawn, FW, FH, 0, 0);
        assert(differs(plain, drawn));

        /* a pixel inside the anchored sprite box changed */
        sx = 10 * TILE + TILE / 2 - sp.xoff;
        sy = 10 * TILE + TILE - sp.yoff;
        for (y = sy; y < sy + sp.bm.h && y < FH && !found; y++)
            for (x = sx; x < sx + sp.bm.w && x < FW; x++)
                if (x >= 0 && y >= 0 && drawn[y * FW + x] != plain[y * FW + x]) {
                    found = 1;
                    break;
                }
        assert(found);
    }

    /* a sprite-less object draws nothing */
    {
        gpl_world *w2 = gpl_world_create(arena, 112, 112);
        static uint8_t empty[FW * FH];
        gpl_object *o;
        assert(w2);
        o = gpl_world_add_object(w2, 0, 20, 20, 0);
        assert(o && o->sprite == 0);
        memset(empty, 0, sizeof(empty));
        region_view_render(view, empty, FW, FH, 0, 0);
        region_view_render_objects(view, w2, empty, FW, FH, 0, 0);
        assert(!differs(plain, empty));
    }

    /* off-screen objects are skipped */
    {
        gpl_world *w3 = gpl_world_create(arena, 112, 112);
        static uint8_t far[FW * FH];
        assert(w3);
        assert(gpl_world_add_object(w3, oid, 200, 200, 0));
        memset(far, 0, sizeof(far));
        region_view_render(view, far, FW, FH, 0, 0);
        region_view_render_objects(view, w3, far, FW, FH, 0, 0);
        assert(!differs(plain, far));
    }

    /* a sprite anchored just below the visible rows still shows its top:
     * culling by anchor row alone would pop it out whole */
    {
        gpl_world *w4 = gpl_world_create(arena, 128, 98);
        static uint8_t base[FW * FH], near[FW * FH];
        assert(w4);
        region_view_render_scene(view, w4, base, FW, FH, 0, 0);
        assert(gpl_world_add_object(w4, 171, 10, 13, 0));
        region_view_render_scene(view, w4, near, FW, FH, 0, 0);
        assert(differs(base, near));
    }

    /* drawing never allocates: the assets were all decoded at preload */
    {
        size_t before = engine_arena_highwater(arena);
        int i;
        for (i = 0; i < 50; i++) {
            region_view_render(view, drawn, FW, FH, 0, 0);
            region_view_render_objects(view, w, drawn, FW, FH, 0, 0);
        }
        assert(engine_arena_highwater(arena) == before);
    }

    /* bad arguments are ignored, not crashed on */
    region_view_render_objects(NULL, w, drawn, FW, FH, 0, 0);
    region_view_render_objects(view, NULL, drawn, FW, FH, 0, 0);
    region_view_render_objects(view, w, NULL, FW, FH, 0, 0);

    /* sprite draw-record clip (oracle code.bin 0x2050d): reject when the
     * rect lies wholly past an edge; a rect touching an edge stays visible
     * (the oracle's bounds tests are strict). Camera rect 0..319 x 0..199. */
    {
        sprite_draw_rec r;
        r.w = 16;
        r.h = 16;
        r.zkey = 7;
        r.x = 0;   r.y = 0;   assert(sprite_draw_rec_clip(&r, 0, 0, 319, 199));
        r.x = 303; r.y = 183; assert(sprite_draw_rec_clip(&r, 0, 0, 319, 199));
        r.x = 305; r.y = 0;   assert(sprite_draw_rec_clip(&r, 0, 0, 319, 199)); /* spans 305..320, touches 319 */
        r.x = 320; r.y = 0;   assert(!sprite_draw_rec_clip(&r, 0, 0, 319, 199)); /* x > right */
        r.x = -16; r.y = 0;   assert(sprite_draw_rec_clip(&r, 0, 0, 319, 199)); /* x+w==0 touches */
        r.x = -17; r.y = 0;   assert(!sprite_draw_rec_clip(&r, 0, 0, 319, 199)); /* x+w < left */
        r.x = 0;   r.y = 200; assert(!sprite_draw_rec_clip(&r, 0, 0, 319, 199)); /* y > bottom */
        r.x = 0;   r.y = -17; assert(!sprite_draw_rec_clip(&r, 0, 0, 319, 199)); /* y+h < top */
        assert(!sprite_draw_rec_clip(NULL, 0, 0, 319, 199));
    }

    printf("test_actors: OK (oid %d, %dx%d)\n", (int)oid, sp.bm.w, sp.bm.h);
    return 0;
}
