/* test_gplworld.c — world-side implementations of the typed GPL arms. */
#include "engine/gplworld.h"

#include <assert.h>
#include <stdio.h>

int main(void)
{
    engine_arena *a = engine_arena_create(4 * 1024 * 1024);
    gpl_world *w = gpl_world_create(a, 128, 98);
    gpl_host h;
    gpl_object *o;

    assert(w);
    o = gpl_world_add_object(w, -2059, 0, 0, 1);
    assert(o);
    assert(gpl_world_add_party(w, 7, 2, 0x01, 10));
    assert(gpl_world_add_party(w, 8, 2, 0x02, 10));
    gpl_world_host_init(&h, w);

    /* DS1 map flags */
    assert(h.request(h.ud, 10, 0, 5, 6) == 1);
    assert(gpl_world_gmap(w, 5, 6) & 0x40);
    assert(h.request(h.ud, 11, 0, 5, 6) == 1);
    assert(!(gpl_world_gmap(w, 5, 6) & 0x40));
    assert(h.request(h.ud, 12, 0, 5, 6) == 1);
    assert(gpl_world_gmap(w, 5, 6) & 0x80);
    assert(h.request(h.ud, 13, 0, 5, 6) == 1);
    assert(!(gpl_world_gmap(w, 5, 6) & 0x80));

    /* objects */
    assert(h.request(h.ud, 17, -2059, 14, 15) == 1);
    assert(o->x == 14 && o->y == 15);
    assert(h.request(h.ud, 5, -2059, 0, 0) == 1);
    assert(o->flags & 0x40);
    assert(h.request(h.ud, 9, -2059, 3, 4) == 1);
    assert(o->state == 3 && o->byte == 4);
    assert(h.request(h.ud, 2, -2059, 9, 1) == 1);
    assert(o->byte == 9);

    /* party / world */
    assert(h.request(h.ud, 20, 0, 0x01, 0) == 1);
    assert(h.request(h.ud, 8, 0, 0, 0) == 1 && w->encounters == 1);
    assert(h.request(h.ud, 1, 0, 0, 0) == 1 && w->resting == 1);
    assert(h.request(h.ud, 6, 0, 300, 0) == 1 && w->last_effect == 300);
    assert(h.request(h.ud, 99, 0, 0, 0) == 0); /* no recursion, arm_unknown */

    /* DS2 */
    w->game = 2;
    assert(h.request(h.ud, 49, -2059, 33, 7) == 1);
    assert(gpl_world_quantity(w, -2059, 33) == 7);
    assert(h.request(h.ud, 31, 0, 2, 3) == 1);
    assert(w->chunk_flags[2] & (1 << 3));
    assert(h.request(h.ud, 32, 0, 2, 3) == 1);
    assert(!(w->chunk_flags[2] & (1 << 3)));
    assert(h.request(h.ud, 39, -2059, 20, 21) == 1);
    assert(o->x == 20 && o->y == 21);
    assert(h.request(h.ud, 37, -2059, 5, 0) == 1);
    assert(o->byte == 5);
    w->state_flags[0] = 1;
    w->state_flags[1] = 1;
    assert(h.request(h.ud, 50, 0, 0, 0) == 1);
    w->state_flags[0] = 0;
    assert(h.request(h.ud, 50, 0, 0, 0) == 2);
    assert(h.request(h.ud, 21, 0, 0, 0) == (long)w->global_word);

    assert(h.request(h.ud, 7, -2059, 30, 31) == 1);
    assert(w->nobjects == 2);

    engine_arena_destroy(a);
    printf("test_gplworld: OK\n");
    return 0;
}
