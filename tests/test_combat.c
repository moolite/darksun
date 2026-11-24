/* test_combat.c — minimal combat: initiative, actions, death, result. */
#include "engine/combat.h"
#include "engine/spell.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static gpl_party_member *member(gpl_world *w, int32_t object, int hp, int ac,
                                int str, int dex)
{
    gpl_party_member *m = gpl_world_add_party(w, object, 0, 0, hp);
    assert(m);
    m->ac = ac;
    m->stats[0] = (uint8_t)str;
    m->stats[1] = (uint8_t)dex;
    m->stats[2] = 14;
    snprintf(m->name, sizeof(m->name), "P%d", (int)(-object));
    return m;
}

int main(void)
{
    engine_arena *a = engine_arena_create(8 * 1024 * 1024);
    gpl_world *w;
    gpl_combat *c;
    int32_t party[4], foes[4];
    int i;

    assert(a);
    w = gpl_world_create(a, 32, 32);
    assert(w);

    /* two strong party members vs two normal arena beasts */
    member(w, -32000, 30, 15, 18, 15);
    member(w, -32001, 30, 15, 18, 15);
    assert(gpl_world_add_object(w, -32000, 5, 5, 0));
    assert(gpl_world_add_object(w, -32001, 6, 5, 0));
    assert(gpl_world_add_object(w, -2039, 5, 8, 0));
    assert(gpl_world_add_object(w, -1269, 7, 8, 0));
    party[0] = -32000;
    party[1] = -32001;
    foes[0] = -2039;
    foes[1] = -1269;

    c = gpl_combat_create(a, w);
    assert(c);
    assert(gpl_combat_begin(c, party, 2, foes, 2) == 1);
    assert(gpl_combat_active(c));
    assert(gpl_combat_current(c) != NULL);
    assert(gpl_combat_log_count(c) > 0);
    assert(strstr(gpl_combat_log_line(c, 0), "Combat") != NULL);

    for (i = 0; i < 500 && gpl_combat_active(c); i++)
        gpl_combat_auto_turn(c);
    assert(!gpl_combat_active(c));
    assert(gpl_combat_result_of(c) == COMBAT_VICTORY);
    assert(gpl_combat_log_count(c) > 0);
    assert(gpl_combat_current(c) == NULL);
    printf("combat: victory after %d rounds, %d log lines\n",
           gpl_combat_round(c), gpl_combat_log_count(c));

    /* a single weak member against three beasts is a defeat */
    {
        gpl_world *w2 = gpl_world_create(a, 32, 32);
        gpl_combat *c2;
        int32_t p1[1], f3[3];
        assert(w2);
        member(w2, -32002, 1, 5, 8, 8);
        assert(gpl_world_add_object(w2, -32002, 5, 5, 0));
        assert(gpl_world_add_object(w2, -2037, 5, 8, 0));
        assert(gpl_world_add_object(w2, -2038, 6, 8, 0));
        assert(gpl_world_add_object(w2, -2036, 7, 8, 0));
        p1[0] = -32002;
        f3[0] = -2037;
        f3[1] = -2038;
        f3[2] = -2036;
        c2 = gpl_combat_create(a, w2);
        assert(c2);
        assert(gpl_combat_begin(c2, p1, 1, f3, 3) == 1);
        for (i = 0; i < 500 && gpl_combat_active(c2); i++)
            gpl_combat_auto_turn(c2);
        assert(!gpl_combat_active(c2));
        assert(gpl_combat_result_of(c2) == COMBAT_DEFEAT);
    }

    /* wall-aware movement: the foe must route to the doorway, not press
     * against the wall between it and the party member */
    {
        gpl_world *w3 = gpl_world_create(a, 16, 16);
        gpl_combat *c3;
        gpl_object *foe;
        int32_t p1[1], f1[1];
        assert(w3);
        for (i = 0; i < 16; i++)
            if (i != 6)
                w3->gmap[i * w3->width + 6] = 0x40; /* wall x=6, door y=6 */
        member(w3, -32100, 30, 12, 14, 14);
        assert(gpl_world_add_object(w3, -32100, 3, 3, 0));
        assert(gpl_world_add_object(w3, -2035, 10, 3, 0));
        p1[0] = -32100;
        f1[0] = -2035;
        c3 = gpl_combat_create(a, w3);
        assert(c3);
        assert(gpl_combat_begin(c3, p1, 1, f1, 1) == 1);
        /* hand the turn to the foe and let its AI move */
        for (i = 0; i < 8 && gpl_combat_is_party_turn(c3); i++)
            gpl_combat_end_turn(c3);
        assert(!gpl_combat_is_party_turn(c3));
        foe = gpl_world_find_object(w3, -2035);
        assert(foe);
        gpl_combat_run_enemies(c3);
        assert(foe->y == 6); /* walked down to the door row */
        assert(foe->x == 10);
    }

    /* a caster's AI casts its offensive spell instead of meleeing; the
     * engine also records the presentation events the app paces out */
    {
        gpl_world *w4 = gpl_world_create(a, 16, 16);
        gpl_combat *c4;
        gpl_party_member *caster;
        gpl_object *foe0;
        int32_t p1[1], f2[2];
        int found = 0;
        int cast_batches = 0, hits_after_cast = 0, total_falls = 0;
        assert(w4);
        caster = member(w4, -32110, 40, 12, 14, 14);
        caster->level = 9;
        caster->spells[0] = 28; /* FIREBALL */
        caster->nspells = 1;
        assert(gpl_world_add_object(w4, -32110, 3, 5, 0));
        foe0 = gpl_world_add_object(w4, -2034, 9, 5, 0);
        assert(foe0);
        foe0->sprite = 269;
        {
            gpl_object *foe1 = gpl_world_add_object(w4, -2033, 9, 7, 0);
            assert(foe1);
            foe1->sprite = 269;
        }
        p1[0] = -32110;
        f2[0] = -2034;
        f2[1] = -2033;
        c4 = gpl_combat_create(a, w4);
        assert(c4);
        assert(gpl_combat_begin(c4, p1, 1, f2, 2) == 1);
        for (i = 0; i < 100 && gpl_combat_active(c4); i++) {
            int j, n, cast = 0, hits = 0;
            gpl_combat_events_clear(c4);
            gpl_combat_auto_turn(c4);
            n = gpl_combat_event_count(c4);
            for (j = 0; j < n; j++) {
                const combat_event *e = gpl_combat_event_at(c4, j);
                assert(e);
                if (e->type == COMBAT_EV_CAST) {
                    cast = 1;
                    assert(e->spell == 28);
                } else if (cast && e->type == COMBAT_EV_HIT) {
                    assert(e->amount > 0);
                    assert(e->spell == 28); /* carries the spell's damage type */
                    hits++;
                }
                if (e->type == COMBAT_EV_FALL)
                    total_falls++;
            }
            if (cast) {
                cast_batches++;
                hits_after_cast += hits;
            }
        }
        for (i = 0; i < gpl_combat_log_count(c4); i++)
            if (strstr(gpl_combat_log_line(c4, i), "casts FIREBALL!"))
                found = 1;
        assert(found);
        assert(cast_batches >= 1);
        assert(hits_after_cast >= 2); /* the area spell hit every foe */
        assert(total_falls >= 2);
        assert(gpl_combat_result_of(c4) == COMBAT_VICTORY);
        /* death is deferred: the app plays the fall event first, then reaps */
        assert(foe0->sprite == 269);
        gpl_combat_reap(c4);
        assert(foe0->sprite == 0);
        assert(gpl_combat_event_at(c4, -1) == NULL);
        assert(gpl_combat_event_at(c4, gpl_combat_event_count(c4)) == NULL);
    }

    /* hp is reported and updated by damage */
    assert(gpl_combat_actor_hp(c, -32000) >= 0);
    assert(gpl_combat_actor_hp(c, 1234) == -1);
    assert(gpl_combat_actor_hp(NULL, -32000) == -1);
    assert(!gpl_combat_is_party_turn(c)); /* finished */

    /* bad arguments */
    /* attack rate: the demo leader's sheet prints 1.5x (3/2), so the turn
     * grants one attack, then two, then one, ... — the remainder carries
     * across rounds */
    {
        gpl_world *w5 = gpl_world_create(a, 12, 12);
        gpl_combat *c5;
        gpl_party_member *leader;
        int32_t p1[1], f1[1];
        assert(w5);
        leader = member(w5, -32200, 60, 12, 14, 14);
        leader->attacks_num = 3;
        leader->attacks_den = 2;
        assert(gpl_world_add_object(w5, -32200, 3, 3, 0));
        assert(gpl_world_add_object(w5, -2030, 3, 4, 0));
        p1[0] = -32200;
        f1[0] = -2030;
        c5 = gpl_combat_create(a, w5);
        assert(c5);
        assert(gpl_combat_begin(c5, p1, 1, f1, 1) == 1);
        while (!gpl_combat_is_party_turn(c5))
            gpl_combat_end_turn(c5);
        assert(gpl_combat_attacks_left(c5) == 1); /* 3/2: round one */
        do {
            gpl_combat_end_turn(c5);
        } while (gpl_combat_active(c5) && !gpl_combat_is_party_turn(c5));
        assert(gpl_combat_attacks_left(c5) == 2); /* 3/2: round two */
        do {
            gpl_combat_end_turn(c5);
        } while (gpl_combat_active(c5) && !gpl_combat_is_party_turn(c5));
        assert(gpl_combat_attacks_left(c5) == 1); /* back to one */
    }


    /* spell effects: HOLD PERSON applies a HELD effect for 2 rounds per
     * caster level, and a held combatant does nothing on its turn */
    {
        gpl_world *w6 = gpl_world_create(a, 16, 16);
        gpl_combat *c6;
        gpl_party_member *mage;
        gpl_object *foe;
        int32_t p1[1], f1[1];
        combatant *caster = NULL, *target = NULL;
        int j, cast;
        assert(w6);
        mage = member(w6, -32300, 20, 14, 12, 14);
        mage->level = 5;
        mage->group = DS_RULES_WIZARD;
        mage->spells[0] = 31; /* HOLD PERSON */
        mage->nspells = 1;
        assert(gpl_world_add_object(w6, -32300, 3, 3, 0));
        foe = gpl_world_add_object(w6, -2040, 6, 3, 0);
        assert(foe);
        p1[0] = -32300;
        f1[0] = -2040;
        c6 = gpl_combat_create(a, w6);
        assert(c6);
        assert(gpl_combat_begin(c6, p1, 1, f1, 1) == 1);
        for (j = 0; j < c6->nactors; j++) {
            if (c6->actors[j].object == -32300)
                caster = &c6->actors[j];
            if (c6->actors[j].object == -2040)
                target = &c6->actors[j];
        }
        assert(caster && target);
        /* make the save certain to fail so the effect is deterministic */
        target->saves[DS_SAVE_SPELL] = 25;
        c6->current = (int)(caster - c6->actors);
        cast = gpl_combat_cast(c6, 31, -2040);
        assert(cast == 1);
        assert(target->neffects == 1);
        assert(target->effects[0].spell == 31);
        assert(target->effects[0].effect == 34);
        assert(target->effects[0].flags & DS_EFFECT_HELD);
        assert(target->effects[0].remaining == 10); /* 2 per level, 5th */
        {
            int found = 0;
            for (j = 0; j < gpl_combat_log_count(c6); j++)
                if (strstr(gpl_combat_log_line(c6, j), "is held!"))
                    found = 1;
            assert(found);
        }
        /* the held foe gets its turn but cannot act */
        {
            int hp = caster->hp;
            gpl_combat_run_enemies(c6);
            assert(caster->hp == hp);
            assert(target->hp == target->max_hp);
        }
    }

    assert(gpl_combat_begin(NULL, party, 2, foes, 2) == -1);
    assert(gpl_combat_begin(c, NULL, 2, foes, 2) == -1);
    assert(gpl_combat_begin(c, party, 0, NULL, 0) == -1);
    assert(gpl_combat_begin(c, party, -1, foes, 2) == -1);
    assert(gpl_combat_begin(c, party, 2, foes, 0) == 1); /* fresh fight */

    assert(gpl_combat_create(NULL, w) == NULL);

    engine_arena_destroy(a);
    printf("test_combat: OK\n");
    return 0;
}
