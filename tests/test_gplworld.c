/* test_gplworld.c — world-side implementations of the typed GPL arms. */
#include "engine/gplworld.h"
#include "engine/gplast.h"
#include "engine/gplvm.h"
#include "engine/map.h"

#include <assert.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

/* Living party members must never share a tile. */
static int test_party_distinct(gpl_world *w)
{
    int i, j;
    for (i = 0; i < w->nparty; i++) {
        gpl_party_member *a = &w->party[i];
        gpl_object *oa;
        if (a->hp <= 0)
            continue;
        oa = gpl_world_find_object(w, a->object);
        if (!oa)
            continue;
        for (j = i + 1; j < w->nparty; j++) {
            gpl_party_member *b = &w->party[j];
            gpl_object *ob;
            if (b->hp <= 0)
                continue;
            ob = gpl_world_find_object(w, b->object);
            if (ob && oa->x == ob->x && oa->y == ob->y)
                return 0;
        }
    }
    return 1;
}

static int test_trail_index(const gpl_world *w, const gpl_object *o)
{
    int k;
    for (k = 0; k < w->trail_n; k++) {
        int idx = (w->trail_head - k + GPL_WORLD_TRAIL_MAX * 2) %
                  GPL_WORLD_TRAIL_MAX;
        if (w->trail_x[idx] == o->x && w->trail_y[idx] == o->y)
            return k;
    }
    return -1;
}

void test_anim_tick(void);

int main(void)
{
    engine_arena *a = engine_arena_create(4 * 1024 * 1024);
    gpl_world *w = gpl_world_create(a, 128, 98);
    gpl_host h;
    gpl_object *o;
    gpl_object *o2;
    long vals[4];

    assert(w);
    o = gpl_world_add_object(w, -2059, 0, 0, 1);
    assert(o);
    o2 = gpl_world_add_object(w, -2060, 1, 1, 1);
    assert(o2);
    assert(gpl_world_add_party(w, 7, 2, 0x01, 10));
    assert(gpl_world_add_party(w, 8, 2, 0x02, 10));
    gpl_world_host_init(&h, w);

    /* typed value queries (conservative object-grid implementations) */
    o->state = 3;
    assert(h.get_status(h.ud, -2059) == 3);
    assert(h.get_status(h.ud, 1234) == 0);
    assert(h.next_to(h.ud, -2059, -2060) == 1);
    assert(h.get_range(h.ud, -2059, -2060) == 1);
    assert(h.get_los(h.ud, -2059, 2, 0) == 1);
    /* 0x33 search: a live object handle comes back as itself; anything
     * absent (or the "none" sentinels) resolves to 0xffff. */
    assert(h.search && h.search(h.ud, -2059, NULL, 0) == -2059);
    assert(h.search(h.ud, 4242, NULL, 0) == 0xffff);
    assert(h.search(h.ud, 0xffff, NULL, 0) == 0xffff);
    assert(h.request(h.ud, 10, 0, 1, 0) == 1);
    assert(h.get_los(h.ud, -2059, 2, 0) == 0);
    assert(h.request(h.ud, 11, 0, 1, 0) == 1);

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
    /* The oracle's request 17 leaves AX undefined after the far place and
     * no corpus script reads the result; only the placement is observable. */
    (void)h.request(h.ud, 17, -2059, 14, 15);
    assert(o->x == 14 && o->y == 15);
    /* 5 (0x7ff96) toggles record bit 0x40, then falls into rest(0) */
    assert(h.request(h.ud, 5, -2059, 0, 0) == 1 && w->resting == 0);
    assert(o->flags & 0x40);
    /* 9 (0x7ffe1) writes property 0 <- P3 for a positive object only
     * (`or si,si; jng`); object 0 is the boundary and is not positive */
    assert(h.request(h.ud, 9, 0, 3, 4) == 1); /* spawns, no write */
    assert(w->nobjects == 3);
    assert(h.request(h.ud, 2, -2059, 9, 1) == 1);
    assert(o->byte == 9);

    /* party / world */
    /* Arm 20 (helper 0x812e9) counts the group's party members whose
     * condition bits meet P2; mask 0 asks for the whole party. */
    assert(h.request(h.ud, 20, 0, 0x00, 0) == w->nparty);
    assert(h.request(h.ud, 20, 0, 0x02, 0) == 0); /* no condition dwords */
    assert(h.request(h.ud, 8, 0, 0, 0) == 1 && w->encounters == 1);
    assert(h.request(h.ud, 1, 0, 0, 0) == 1 && w->resting == 1);
    assert(h.request(h.ud, 6, 0, 300, 0) == 1 && w->last_effect == 300);
    assert(h.request(h.ud, 16, 0, 3, 0) == 1 && w->last_music_branch == 3);
    /* Arms 3/18 (group helper 0x801bd) return max(member[+0x10]) + P2, the
     * value the scripts read back. The world carries the follower counter
     * as an approximation of the creature record's +0x10 word. */
    {
        long r18;
        int i;
        gpl_host h18;
        gpl_world_host_init(&h18, w);
        h18.request = NULL;
        for (i = 0; i < w->nparty; i++)
            w->party[i].follower_counter = 0;
        /* Code 3 returns DI = the helper's `best`; code 18 calls the same
         * helper but the arm keeps DI = 0 (0x8008b: `push dword [bp+0xa];
         * push si; call 0x81076`, then the epilogue). */
        assert(gpl_request_ds1(&h18, 3, 0, 5, 0x01) == 5);
        for (i = 0; i < w->nparty; i++)
            assert(w->party[i].flags & 0x01);
        w->party[w->nparty - 1].follower_counter = 7;
        r18 = gpl_request_ds1(&h18, 3, 0, 5, 0);
        assert(r18 == 12);
        assert(gpl_request_ds1(&h18, 18, 0, 5, 0) == 0);
        w->party[w->nparty - 1].follower_counter = 0;
    }
    /* arm 19 only writes [0x116a] and returns; the flag is the effect */
    (void)h.request(h.ud, 19, 7, 0, 0);
    assert(w->in_combat == 1);
    assert(h.request(h.ud, 15, 0, 0, 0) == 1 && w->interaction_mode == 1);
    assert(h.request(h.ud, 99, 0, 0, 0) == 0); /* no recursion, arm_unknown */

    /* engine services: movement orders on object o (handle -2059).
     *
     * ORACLE (DSUN.EXE bytes; see tests/test_gplservice.c for offsets):
     *  - the ORDER OBJECT is PARAM 0 (es:0xb4 / VM 0x369), not gpl_world.self
     *    and not setother's register.
     *  - 0x08 hunt(p): object=target=p (one param does both). */
    vals[0] = -2059;
    assert(h.service(h.ud, 0x41, vals, 1) == 1); /* setother: separate reg */
    /* go(obj, target-object): o walks to where the target (-2060) stands.
     * RE-DERIVED 2026-12-09: shipped go sites pass object ids (-55/-103/
     * GNAM[37]), not packed tiles (chunk 14 clone -55 then go -41,-55). */
    vals[0] = -2059;
    vals[1] = -2060;
    assert(h.service(h.ud, 0x3A, vals, 2) != 0);
    assert(o->order == GPL_ORDER_GO);
    assert(o->dest_x == o2->x && o->dest_y == o2->y);
    /* readorders is the raw order record byte+6: a live order reads non-zero */
    vals[0] = -2059;
    assert(h.service(h.ud, 0x3D, vals, 1) != 0);
    /* hunt(obj=target=p) reassigns o's order */
    vals[0] = -2059;
    assert(h.service(h.ud, 0x08, vals, 1) != 0);
    assert(o->order == GPL_ORDER_HUNT && o->target == -2059);
    /* fetch/follow(obj, target): object=param0 (-2059), target=param1 */
    vals[0] = -2059;
    vals[1] = -2060;
    assert(h.service(h.ud, 0x32, vals, 2) != 0);
    assert(o->order == GPL_ORDER_FETCH && o->target == -2060);
    assert(h.service(h.ud, 0x37, vals, 2) != 0);
    assert(o->order == GPL_ORDER_FOLLOW && o->target == -2060);
    /* flee(obj) */
    vals[0] = -2059;
    assert(h.service(h.ud, 0x36, vals, 1) != 0 && o->order == GPL_ORDER_FLEE);
    /* go again to drive the tick loop below: walk o to where o2 stands */
    vals[0] = -2059;
    vals[1] = -2060;
    assert(h.service(h.ud, 0x3A, vals, 2) != 0);
    assert(o->order == GPL_ORDER_GO);
    assert(o->dest_x == o2->x && o->dest_y == o2->y);
    /* goxy(obj, p1, p2): object=param0 = o2 (-2060) */
    vals[0] = -2060;
    vals[1] = 5;
    vals[2] = 6;
    assert(h.service(h.ud, 0x3C, vals, 3) != 0);
    assert(o2->order == GPL_ORDER_GOXY && o2->dest_x == 5 && o2->dest_y == 6);

    /* orders execute one tile per tick */
    for (int i = 0; i < 40 && o->order != GPL_ORDER_NONE; i++)
        gpl_world_tick(w);
    assert(o->order == GPL_ORDER_NONE);
    for (int i = 0; i < 40 && o2->order != GPL_ORDER_NONE; i++)
        gpl_world_tick(w);
    assert(o2->x == 5 && o2->y == 6 && o2->order == GPL_ORDER_NONE);

    /* party query, fight, money, inventory transfer */
    vals[0] = 9999;
    assert(h.service(h.ud, 0x34, vals, 1) == 7);
    vals[0] = 7;
    assert(h.service(h.ud, 0x34, vals, 1) == 8);
    vals[0] = 8;
    assert(h.service(h.ud, 0x34, vals, 1) == 9999);
    assert(h.service(h.ud, 0x35, vals, 0) == 1 && w->in_combat == 1);
    vals[0] = 100;
    assert(h.service(h.ud, 0x0C, vals, 1) == 100 && w->money == 100);
    vals[0] = 72;
    assert(h.service(h.ud, 0x5D, vals, 1) == 1 && w->last_sound == 72);
    assert(h.service(h.ud, 0x5F, vals, 1) == 1 && w->last_music == 72);
    vals[0] = 12;
    assert(h.service(h.ud, 0x54, vals, 1) == 1 && w->last_picture == 12 &&
           w->picture_visible);
    h.service(h.ud, 0x2A, vals, 0); /* return = helper AX @0x4251:0x61 (undecoded) */
    assert(!w->picture_visible);
    assert(h.set_quantity(h.ud, -2059, 33, 7) == 1);
    vals[0] = -2059;
    vals[1] = -2060;
    vals[2] = 33;
    vals[3] = 2;
    assert(h.service(h.ud, 0x39, vals, 4) == 1);
    assert(gpl_world_quantity(w, -2059, 33) == 5);
    assert(gpl_world_quantity(w, -2060, 33) == 2);
    vals[0] = -2059;
    vals[1] = 33;
    vals[2] = 1;
    assert(h.service(h.ud, 0x2F, vals, 3) == 1);
    assert(gpl_world_quantity(w, -2059, 33) == 4);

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
    assert(w->nobjects == 4);
    /* the scene-action block below drives the DS1 arms */
    w->game = 1;

    /* --- walkability, player steps, go orders --- */
    {
        gpl_world *w3 = gpl_world_create(a, 16, 16);
        gpl_object *o;
        int i;
        assert(w3);
        o = gpl_world_add_object(w3, -32000, 5, 5, 0);
        assert(o);

        assert(gpl_world_walkable(w3, 5, 5));
        assert(!gpl_world_walkable(w3, -1, 0));
        assert(!gpl_world_walkable(w3, 16, 0));
        assert(!gpl_world_walkable(NULL, 0, 0));

        /* a blocked tile stops the step, the object stays put */
        w3->gmap[5 * 16 + 6] = 0x40;
        assert(gpl_world_move_step(w3, -32000, 1, 0) == 0);
        assert(o->x == 5 && o->y == 5);
        assert(gpl_world_move_step(w3, -32000, 0, 1) == 1);
        assert(o->x == 5 && o->y == 6);

        /* a diagonal may not cut a corner */
        w3->gmap[6 * 16 + 6] = 0x40; /* blocks (6,6) */
        w3->gmap[7 * 16 + 7] = 0;    /* (7,7) stays open */
        assert(gpl_world_move_step(w3, -32000, 1, 1) == 0);
        assert(o->x == 5 && o->y == 6);
        w3->gmap[6 * 16 + 6] = 0;
        assert(gpl_world_move_step(w3, -32000, 1, 1) == 1);
        assert(o->x == 6 && o->y == 7);

        /* steps clamp to one tile and reject no-ops/unknown objects */
        assert(gpl_world_move_step(w3, -32000, 0, 0) == 0);
        assert(gpl_world_move_step(w3, -32000, 5, 0) == 1);
        assert(o->x == 7 && o->y == 7);
        assert(gpl_world_move_step(w3, 12345, 1, 0) == 0);
        assert(gpl_world_move_step(NULL, -32000, 1, 0) == 0);

        /* orders walk one tile per tick and clear on arrival */
        assert(gpl_world_order_go(w3, -32000, 3, 3) == 1);
        assert(o->order == GPL_ORDER_GO);
        for (i = 0; i < 16 && o->order != GPL_ORDER_NONE; i++)
            gpl_world_tick(w3);
        assert(o->x == 3 && o->y == 3);
        assert(o->order == GPL_ORDER_NONE);
        assert(gpl_world_order_go(w3, -32000, 99, 99) == 0); /* outside */
        assert(gpl_world_order_go(w3, 12345, 1, 1) == 0);
        assert(gpl_world_order_go(NULL, -32000, 1, 1) == 0);
    }

    /* --- object lookup at a tile --- */
    {
        gpl_world *w4 = gpl_world_create(a, 8, 8);
        assert(w4);
        assert(gpl_world_add_object(w4, -10, 2, 3, 0));
        assert(gpl_world_add_object(w4, -11, 2, 3, 0));
        assert(gpl_world_object_at(w4, 2, 3, 0) == -10);
        assert(gpl_world_object_at(w4, 2, 3, -10) == -11);
        assert(gpl_world_object_at(w4, 2, 3, -11) == -10);
        assert(gpl_world_object_at(w4, 5, 5, 0) == 0);
        assert(gpl_world_object_at(NULL, 2, 3, 0) == 0);
    }

    /* --- main character + combat placement --- */
    {
        gpl_world *w2 = gpl_world_create(a, 32, 32);
        assert(w2);
        assert(gpl_world_add_party(w2, -32000, 0, 0, 34));
        assert(gpl_world_add_party(w2, -32001, 0, 0, 1));
        assert(gpl_world_main(w2) == NULL); /* unset until chosen */
        assert(gpl_world_set_main(w2, -32001) == &w2->party[1]);
        assert(gpl_world_main(w2) == &w2->party[1]);
        assert(gpl_world_set_main(w2, 1234) == NULL); /* unknown object */
        assert(gpl_world_main(w2) == &w2->party[1]);
        assert(gpl_world_set_main(w2, -32000) == &w2->party[0]);
        assert(gpl_world_main(w2) == &w2->party[0]);
        assert(w2->party[1].main == 0); /* exactly one main */

        /* complex-operand objects resolve to party members: arena slots
         * 0x8025+i (scripts) and save handles 0x8300+i (u16 of -32000-i) */
        assert(gpl_world_party_for_object(w2, 0x8025) == &w2->party[0]);
        assert(gpl_world_party_for_object(w2, 0x8026) == &w2->party[1]);
        assert(gpl_world_party_for_object(w2, 0x8300) == &w2->party[0]);
        assert(gpl_world_party_for_object(w2, 0x82ff) == &w2->party[1]);
        assert(gpl_world_party_for_object(w2, 0x8000) == NULL);
        assert(gpl_world_party_for_object(w2, 0x8027) == NULL);
        assert(gpl_world_party_for_object(NULL, 0x8025) == NULL);

        /* outside combat the party has no positions; combat places all */
        assert(gpl_world_find_object(w2, -32000) == NULL);
        assert(gpl_world_find_object(w2, -32001) == NULL);
        assert(gpl_world_combat_place(w2) == 2);
        assert(gpl_world_find_object(w2, -32000) != NULL);
        assert(gpl_world_find_object(w2, -32001) != NULL);
        assert(gpl_world_combat_place(w2) == 0); /* idempotent */

        assert(gpl_world_set_main(NULL, 1) == NULL);
        assert(gpl_world_main(NULL) == NULL);
        assert(gpl_world_combat_place(NULL) == -1);
    }

    /* --- party following: trail, bands, unique tiles, dynamic leader ---
     * The leader moves immediately; followers are dragged on the follow
     * tick, path-follow the leader's trail and never share a tile. */
    {
        gpl_world *w5 = gpl_world_create(a, 16, 16);
        gpl_object *mo, *o1, *o2;
        int i, t;
        assert(w5);
        assert(gpl_world_add_party(w5, -32000, 0, 0, 10));
        assert(gpl_world_add_party(w5, -32001, 0, 0, 10));
        assert(gpl_world_add_party(w5, -32002, 0, 0, 10));
        assert(gpl_world_set_main(w5, -32000) != NULL);
        mo = gpl_world_add_object(w5, -32000, 7, 7, 0);
        assert(mo != NULL);
        /* creation only: no repositioning at combat start */
        assert(gpl_world_combat_place(w5) == 2);
        gpl_world_party_gather(w5);
        assert(w5->follow_leader == -32000);
        assert(w5->trail_n == 1 && w5->nfollowers == 2);
        assert(w5->trail_x[w5->trail_head] == 7);
        assert(w5->trail_y[w5->trail_head] == 7);
        o1 = gpl_world_find_object(w5, w5->followers[0]);
        o2 = gpl_world_find_object(w5, w5->followers[1]);
        assert(o1 && o2 && o1 != o2);
        assert(test_party_distinct(w5));

        /* walk south: the leader is immediate, followers lag on the tick */
        for (i = 0; i < 6; i++) {
            assert(gpl_world_move_party(w5, -32000, 0, 1) == 1);
            for (t = 0; t < 6; t++)
                gpl_world_party_step(w5);
            assert(test_party_distinct(w5));
        }
        assert(mo->x == 7 && mo->y == 13);
        assert(w5->trail_n >= 2);
        /* each ranked follower is on the trail inside its path band, or
         * off-trail but no farther than its max on the walkable path */
        for (i = 0; i < w5->nfollowers; i++) {
            gpl_object *fo = gpl_world_find_object(w5, w5->followers[i]);
            int k = test_trail_index(w5, fo);
            int lo = i == 0 ? 1 : (i == 1 ? 2 : 3);
            int hi = i == 0 ? 3 : (i == 1 ? 4 : 5);
            assert(fo);
            assert(!(fo->x == mo->x && fo->y == mo->y));
            if (k >= 0) {
                assert(k >= lo && k <= hi);
            } else {
                int nx, ny, d = 0;
                assert(gpl_world_path_step(w5, fo->x, fo->y, mo->x, mo->y,
                                           &nx, &ny, &d));
                assert(d <= hi);
            }
        }

        /* reversal: the leader walks back onto a follower's tile; the
         * follow ticks must separate them again */
        assert(gpl_world_move_party(w5, -32000, 0, -1) == 1);
        for (t = 0; t < 12; t++)
            gpl_world_party_step(w5);
        assert(test_party_distinct(w5));

        /* the leader is dynamic: switching the main member rebuilds the
         * trail and reranks the followers (the old leader becomes one) */
        assert(gpl_world_set_main(w5, -32001) != NULL);
        for (t = 0; t < 4; t++)
            gpl_world_party_step(w5);
        assert(w5->follow_leader == -32001);
        assert(w5->nfollowers == 2);
        for (i = 0; i < w5->nfollowers; i++)
            assert(w5->followers[i] != -32001);
        /* the old leader is now one of the followers */
        for (i = 0; i < w5->nfollowers; i++)
            if (w5->followers[i] == -32000)
                break;
        assert(i < w5->nfollowers);
        assert(gpl_world_move_party(w5, -32001, 0, 1) == 1);
        for (t = 0; t < 12; t++)
            gpl_world_party_step(w5);
        assert(test_party_distinct(w5));
        assert(w5->follow_leader == -32001);
    }

    /* --- followers route around walls to the door, not into the wall ---
     * The leader is east of a wall with a single door at (5,5); the
     * follower starts west of it. A greedy step would press against x=4. */
    {
        gpl_world *w6 = gpl_world_create(a, 12, 12);
        gpl_object *o;
        int i, t;
        assert(w6);
        for (i = 0; i < 12; i++)
            if (i != 5)
                w6->gmap[i * w6->width + 5] = 0x40;
        assert(gpl_world_add_party(w6, -32000, 0, 0, 10));
        assert(gpl_world_add_party(w6, -32001, 0, 0, 10));
        assert(gpl_world_set_main(w6, -32000) != NULL);
        assert(gpl_world_add_object(w6, -32000, 8, 5, 0) != NULL);
        o = gpl_world_add_object(w6, -32001, 3, 3, 0);
        assert(o != NULL);
        gpl_world_party_trail_reset(w6);
        for (t = 0; t < 40; t++)
            gpl_world_party_step(w6);
        assert(o->x == 5 && o->y == 5);
        assert(test_party_distinct(w6));
    }

    /* --- scene actions: place creates, spawn carries a sprite, clone, and
     * runtime trigger registration is accepted --- */

    /* --- scene actions: place creates, spawn carries a sprite, clone, and
     * runtime trigger registration is accepted --- */
    (void)h.request(h.ud, 17, -8302, 14, 65);
    {
        gpl_object *p = gpl_world_find_object(w, -8302);
        assert(p && p->x == 14 && p->y == 65 && p->sprite == 8302);
    }
    {
        int before = w->nobjects, i, found = 0;
        assert(h.request(h.ud, 7, -2039, 59, 15) == 1);
        assert(w->nobjects == before + 1);
        for (i = 0; i < w->nobjects; i++)
            if (w->objects[i].sprite == 2039 && w->objects[i].x == 59 &&
                w->objects[i].y == 15)
                found = 1;
        assert(found);
    }
    {
        int before = w->nobjects;
        vals[0] = -1269;
        vals[1] = 2;
        vals[2] = 0;
        vals[3] = 2;
        /* ORACLE 0x25 (file 0xa9c1): the params live in BYTE registers and
         * the accumulator is the sign-extended number of copies made (not
         * the old 0/1 success flag). */
        assert(h.service(h.ud, 0x25, vals, 4) == 2);
        assert(w->nobjects == before + 2);
        assert(w->objects[w->nobjects - 1].sprite == 1269);
    }
    vals[0] = 6598;
    vals[1] = 5;
    vals[2] = 0;
    assert(h.service(h.ud, 0x6F, vals, 3) == 1);

    {
        gpl_campaign_state state;
        gpl_world *fresh;
        gpl_world_campaign_save(w, &state);
        fresh = gpl_world_create(a, 4, 4);
        assert(fresh);
        gpl_world_campaign_restore(fresh, &state);
        assert(fresh->nparty == w->nparty);
        assert(fresh->party[0].object == w->party[0].object);
        assert(fresh->ninv == w->ninv && fresh->money == w->money);
        assert(fresh->rng == w->rng && fresh->global_word == w->global_word);
        assert(fresh->nobjects == 0 && fresh->map_filled == 0);
    }

    /* --- GPL award -> level-up: the base class XP row decides --- */
    {
        gpl_party_member *air = gpl_world_add_party(w, 32760, 2, 0, 15);
        gpl_party_member *earth = gpl_world_add_party(w, 32761, 2, 0, 16);
        static const uint8_t st[6] = {17, 14, 17, 17, 18, 16};
        const char *src =
            "(gplast\n"
            "  (length 0)\n"
            "  (insns\n"
            "    (0 33 award (params (lit 32766 i32)"
            " (lit 4500 i32)))\n"
            "    (10 49 exit-gpl)))\n";
        gpl_vm *vm;
        gpl_host wh;
        gpl_program *prog;
        uint8_t *code;
        size_t len = 0;
        assert(air && earth);
        /* Air ranger (class 13) and Earth ranger (class 14), both level 3
         * at 4500 XP and with the ranger ability requirements. */
        air->classes[0] = 13;
        air->nclasses = 1;
        air->levels[0] = 3;
        air->xp = 4500;
        memcpy(air->stats, st, 6);
        earth->classes[0] = 14;
        earth->nclasses = 1;
        earth->levels[0] = 3;
        earth->xp = 4500;
        memcpy(earth->stats, st, 6);
        vm = gpl_vm_create(a, NULL);
        assert(vm);
        gpl_world_host_init(&wh, w);
        gpl_vm_set_host(vm, &wh);
        prog = gpl_ast_read_sexp(a, src, strlen(src));
        assert(prog);
        code = gpl_ast_compile(prog, &len);
        assert(code && len > 0);
        assert(gpl_vm_run_code(vm, code, len, 0) == 0);
        /* Both reach 9000. The original levels an Air ranger (class 13)
         * on the ranger row like 14-16 (live probe: 5th level at 32043,
         * 6th at 36542), so both cross the 4th level at 9000 here and the
         * psionic 4th-level 8800 does not apply. */
        assert(air->xp == 9000 && earth->xp == 9000);
        assert(air->levels[0] == 4);
        assert(earth->levels[0] == 4);
        assert(air->level == 4 && earth->level == 4);
    }

    /* --- gpl_world_party_award: the direct API and its guards --- */
    {
        /* A fresh world so the party size and XP are known. Party member i
         * resolves by the save handle -32000-i (or arena slot 37+i). */
        gpl_world *wa = gpl_world_create(a, 16, 16);
        gpl_party_member *m0, *m1;
        assert(wa);
        m0 = gpl_world_add_party(wa, -32000, 2, 0, 10);
        m1 = gpl_world_add_party(wa, -32001, 2, 0, 10);
        assert(m0 && m1);
        m0->classes[0] = 9; /* fighter */
        m0->nclasses = 1;
        m1->classes[0] = 9;
        m1->nclasses = 1;

        /* guard: a non-positive award changes nothing and returns 0 */
        assert(gpl_world_party_award(wa, 32766, 0) == 0);
        assert(gpl_world_party_award(wa, 32766, -5) == 0);
        assert(m0->xp == 0 && m1->xp == 0);

        /* 32766 = every member; the total is amount * members */
        assert(gpl_world_party_award(wa, 32766, 2000) == 4000);
        assert(m0->xp == 2000 && m1->xp == 2000);
        /* 2000 is the fighter 2nd-level threshold */
        assert(m0->levels[0] == 2 && m0->level == 2);
        assert(m1->levels[0] == 2 && m1->level == 2);

        /* a single member, by its save handle: only it is credited */
        assert(gpl_world_party_award(wa, -32001, 6000) == 6000);
        assert(m0->xp == 2000);          /* untouched */
        assert(m1->xp == 8000);          /* 8000 is the fighter 4th level */
        assert(m1->levels[0] == 4 && m1->level == 4);

        /* an object that is not a party member: no-op, returns 0 */
        assert(gpl_world_party_award(wa, 1234, 500) == 0);
        assert(m0->xp == 2000 && m1->xp == 8000);
    }

    /* objects[] is a member of gpl_world, so its offset is fixed by the
     * compiler and cannot move with the arena's base alignment. This guards
     * against a re-introduced "needs 8-byte alignment" workaround that would
     * split the array out of the struct. */
    {
        engine_arena *ab = engine_arena_create(8u * 1024u * 1024u);
        gpl_world *wb;
        assert(_Alignof(gpl_world) <= 16);
        assert(offsetof(gpl_world, objects) % _Alignof(gpl_object) == 0);
        assert(ab);
        wb = gpl_world_create(ab, 32, 32);
        assert(wb);
        wb->objects[0].x = 111;
        wb->objects[GPL_WORLD_MAX_OBJECTS - 1].x = 222;
        assert(wb->objects[0].x == 111);
        assert(wb->objects[GPL_WORLD_MAX_OBJECTS - 1].x == 222);
        engine_arena_destroy(ab);
    }

    test_anim_tick();
    engine_arena_destroy(a);
    printf("test_gplworld: OK\n");
    return 0;
}

/* Actor frame tick (fn_20290 fn2 + fn_20752 fn B, see gplworld.c):
 *  - nothing ticks until a view, GPL_DATA and the enabled flag are attached
 *    (fn_20290 0x202e6/0x202ed: [0x1f80] then [0x1f7e]);
 *  - the counter is now_ms * 60 / 1000 (region_view_anim_clock) and the tick
 *    is idempotent within one counter frame;
 *  - fn_20290 fn2 0x2033a: a record is due once the counter has PASSED the
 *    stamp it was armed on plus its own +1 delay (the 0x64 x10 rule of
 *    0x20323), and the advance stamps the frame it became due on.
 * Skipped without the game data. */
void test_anim_tick(void)
{
    const char *dir = getenv("DARKSUN_SL");
    char rgn[512], res[512], gpl[512], obj[512];
    engine_arena *arena;
    dsun_region_view *view;
    gpl_world *w;
    gpl_object *o;
    const dsun_scmd *scmd;
    uint32_t f;

    if (!dir) {
        printf("test_gplworld: anim tick SKIP (DARKSUN_SL unset)\n");
        return;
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
        printf("test_gplworld: anim tick SKIP (region data unreadable)\n");
        engine_arena_destroy(arena);
        return;
    }
    w = gpl_world_create(arena, 64, 64);
    assert(w);
    o = gpl_world_add_object(w, -296, 20, 20, 0); /* SCMD 2 humanoid */
    assert(o && o->sprite == 296);
    scmd = region_view_object_scmd(view, o->sprite);
    assert(scmd == &view->scmds[2]);

    /* the 60 Hz counter and its idempotence */
    f = region_view_anim_clock(0);
    assert(f == 0);
    assert(region_view_anim_clock(16) == 0);  /* 0.96 frames */
    assert(region_view_anim_clock(33) == 1);  /* 1.98 frames */
    assert(region_view_anim_clock(1000) == 60);

    /* gated: no view, no GPL_DATA ([0x1f82]) or not enabled ([0x1f80]) ->
     * no tick and the counter stays put */
    assert(gpl_world_tick_anim(w, NULL, 1000) == 0);
    assert(gpl_world_frame(w) == 0);
    gpl_world_attach_anim(w, view, 0, 1);
    assert(!gpl_world_anim_ready(w));
    assert(gpl_world_tick_anim(w, NULL, 1000) == 0);
    gpl_world_attach_anim(w, view, 1, 0);
    assert(!gpl_world_anim_ready(w));
    assert(gpl_world_tick_anim(w, NULL, 1000) == 0);
    assert(gpl_world_frame(w) == 0);
    gpl_world_attach_anim(w, view, 1, 1);
    assert(w->anim_view == view); /* the seed region_view_world_fill sets */
    assert(gpl_world_anim_ready(w));

    /* first sight at counter 2: south stand, frame 0 */
    assert(gpl_world_tick_anim(w, NULL, 16) == 0); /* counter 0 */
    assert(gpl_world_frame(w) == 0);
    assert(gpl_world_tick_anim(w, NULL, 40) == 1); /* counter 2 */
    assert(gpl_world_frame(w) == 2);
    assert(o->facing == GPL_FACING_S && o->action == GPL_ACTION_STAND);
    assert(o->frame == 0);

    /* a step is noticed on the next tick and starts the walk from the east
     * walk slot (facing 2: stand 16 + walk); the start stamps that counter */
    o->x += 1;
    assert(gpl_world_tick_anim(w, NULL, 51) == 1); /* 51 ms -> counter 3 */
    assert(gpl_world_frame(w) == 3);
    assert(o->facing == GPL_FACING_E && o->action == GPL_ACTION_WALK);
    assert(o->anim_index == 18); /* SCMD 2: the east walk head */
    assert(o->anim_stamp == 3);

    /* the head is a 7-frame record: due only once the counter passes 3 + 7,
     * and the advance only re-stamps it (fn_20290 fn2 0x20360) */
    {
        int k;
        for (k = 4; k <= 10; k++) {
            gpl_world_tick_anim(w, NULL, (uint32_t)(k * 1000 / 60 + 1));
            assert(gpl_world_frame(w) == (uint32_t)k);
            assert(o->anim_index == 18);
        }
        gpl_world_tick_anim(w, NULL, (uint32_t)(11 * 1000 / 60 + 1));
        assert(gpl_world_frame(w) == 11);
        assert(o->anim_index == 18); /* 18 is a 7-frame record: the advance
                                     * stamps it and it shows again */
        assert(o->anim_stamp == 11); /* stamped on the frame it was due */
    }

    /* the same counter again does not tick twice */
    assert(gpl_world_tick_anim(w, NULL, (uint32_t)(11 * 1000 / 60 + 5)) == 0);

    /* the region path drives the very same per-object tick and clock: the
     * same state reaches the same record on the same counter frame */
    {
        int via_world;
        uint32_t world_stamp;
        region_view_scmd_speed(1, 1);
        o->anim_index = 19;
        o->anim_stamp = 11;
        gpl_world_tick_anim(w, NULL, (uint32_t)(19 * 1000 / 60 + 1));
        via_world = o->anim_index;
        world_stamp = o->anim_stamp;
        assert(gpl_world_frame(w) == 19);
        assert(via_world == 20); /* 19 is plain: the table advances */
        assert(world_stamp == 19);
        o->anim_index = 19;
        o->anim_stamp = 11;
        region_view_animate(view, w, (uint32_t)(19 * 1000 / 60 + 1));
        assert(o->anim_index == via_world);
        assert(o->anim_stamp == world_stamp);
        region_view_scmd_speed(2, 1);
    }

    /* a sprite frame resolves for the frame the animator advanced to */
    {
        dsun_sprite sp;
        memset(&sp, 0, sizeof(sp));
        assert(region_view_sprite_frame(view, o->sprite, o->frame, &sp) == 0);
        assert(sp.bm.w > 0 && sp.bm.h > 0);
    }
    engine_arena_destroy(arena);
}
