/* test_morale.c — adversarial contract for COMBAT MORALE.
 *
 * The task framing was "implement the original's morale check". The oracle
 * says there is NONE: DS1's arena combat has no AD&D-style morale roll, no
 * HP-fraction->flee rule and no per-round rout die. EVERY "flee/rout/panic"
 * string in RESOURCE.GFF is a SPELL description (color spray 0x2756f5, fear
 * 0x27688f, cause fear 0x277850, chaos 0x275ef9, evard's 0x2767bf, cloudkill
 * 0x276edb) — there is no generic "X flees" message. The only way a
 * combatant stops fighting is a status/effect bit: a failed save vs the FEAR
 * effect (spell effect 17, engine/rules/spells_ds1.c) makes it spend its
 * turns moving away. Both sides can be affected ("affected character must
 * save versus fear or flee", shillelagh 0x278715).
 *
 * The engine already models exactly that: combat.c feared()/flee_step.
 * This test pins the VERIFIED facts positively AND pins the verified
 * NEGATIVE (no invented morale) so a future agent cannot add an AD&D morale
 * roll "to be faithful" and pass.
 *
 * Byte-backed sources:
 *   combat rec +0x1c status / +0x1d allegiance only gate the AI
 *     (fn_79d3c 0x79d3c scorer; driver fn_78c19 0x78c47 icon!=0x29);
 *   the actor flag word 0x3b0:+0x41 is READ-ONLY in the image (14 test
 *     sites 0x78c9d/0x7b0xx), set by spells/scripts — never by HP;
 *   combat-record HP (i16 rec+0) is read by NO combat-AI code in the
 *     image (grep 26 8b 47 00 over 0x78000-0x7d000 = 0 hits).
 */
#include "engine/camera.h"
#include "engine/combat.h"
#include "engine/map.h"
#include "engine/spell.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static int failures;
static int passes;

#define CHECK(cond, name, offset, ...)                                        \
    do {                                                                      \
        if (cond) {                                                           \
            passes++;                                                         \
            printf("PASS %s oracle @%s\n", name, offset);                     \
        } else {                                                              \
            failures++;                                                       \
            printf("FAIL %s oracle @%s: ", name, offset);                     \
            printf(__VA_ARGS__);                                              \
            printf("\n");                                                     \
        }                                                                     \
    } while (0)

static combatant *actor_by_object(gpl_combat *c, int32_t object)
{
    int i;
    for (i = 0; i < c->nactors; i++)
        if (c->actors[i].object == object)
            return &c->actors[i];
    return NULL;
}

static void set_current(gpl_combat *c, int32_t object)
{
    int i;
    for (i = 0; i < c->nactors; i++)
        if (c->actors[c->order[i]].object == object) {
            c->turn_pos = i;
            c->current = c->order[i];
            return;
        }
}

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

/* Mark an actor FEARed directly (the state a failed save vs effect 17
 * leaves). This is the state the engine's feared() reads. */
static void afflict_fear(combatant *a)
{
    a->neffects = 1;
    memset(&a->effects[0], 0, sizeof(a->effects[0]));
    a->effects[0].spell = 79; /* CAUSE FEAR */
    a->effects[0].effect = 17;
    a->effects[0].flags = DS_EFFECT_FEAR;
    a->effects[0].remaining = 3;
}

/* T1 (VERIFIED): an ENEMY under FEAR spends its turn moving AWAY from the
 * party and logs "...flees.". effect 17 -> DS_EFFECT_FEAR -> flee_step. */
static void group_monster_fear_flees(engine_arena *a)
{
    gpl_world *w = gpl_world_create(a, 16, 16);
    gpl_combat *c;
    int32_t party[1], foes[1];
    combatant *foe;
    gpl_object *foe_obj;
    int x0, y0, j, moved = 0, logged = 0;
    assert(w);
    member(w, -32100, 20, 14, 14, 14);
    assert(gpl_world_add_object(w, -32100, 3, 4, 0));
    foe_obj = gpl_world_add_object(w, -2100, 6, 4, 0);
    assert(foe_obj);
    party[0] = -32100;
    foes[0] = -2100;
    c = gpl_combat_create(a, w);
    assert(c);
    assert(gpl_combat_begin(c, party, 1, foes, 1) == 1);
    foe = actor_by_object(c, -2100);
    assert(foe);
    afflict_fear(foe);
    x0 = foe_obj->x;
    y0 = foe_obj->y;
    set_current(c, -2100);
    gpl_combat_run_enemies(c);
    if (foe_obj->x != x0 || foe_obj->y != y0)
        moved = 1;
    for (j = 0; j < gpl_combat_log_count(c); j++)
        if (strstr(gpl_combat_log_line(c, j), "flees."))
            logged = 1;
    CHECK(moved, "T1.monster_fear_moves_away", "0x7b120",
          "a FEARed enemy did not move away");
    CHECK(logged, "T1.monster_fear_logs_flee", "0x7b120",
          "no '...flees.' line was logged");
}

/* T2 (VERIFIED): the PARTY is subject to the same rule — a FEARed party
 * member also flees on its auto turn ("affected character ... flee"). */
static void group_party_fear_flees(engine_arena *a)
{
    gpl_world *w = gpl_world_create(a, 16, 16);
    gpl_combat *c;
    int32_t party[1], foes[1];
    combatant *pc;
    gpl_object *pc_obj;
    int x0, y0;
    assert(w);
    member(w, -32100, 20, 14, 14, 14);
    pc_obj = gpl_world_add_object(w, -32100, 3, 4, 0);
    assert(pc_obj);
    assert(gpl_world_add_object(w, -2100, 6, 4, 0));
    party[0] = -32100;
    foes[0] = -2100;
    c = gpl_combat_create(a, w);
    assert(c);
    assert(gpl_combat_begin(c, party, 1, foes, 1) == 1);
    pc = actor_by_object(c, -32100);
    assert(pc);
    afflict_fear(pc);
    x0 = pc_obj->x;
    y0 = pc_obj->y;
    set_current(c, -32100);
    gpl_combat_auto_turn(c);
    CHECK(pc_obj->x != x0 || pc_obj->y != y0,
          "T2.party_is_subject_to_fear", "0x278715",
          "a FEARed party member did not move away");
}

/* T3 (VERIFIED NEGATIVE): there is NO HP-fraction morale. An enemy driven
 * to 1 HP, NOT feared, does not flee — it keeps fighting (attacks the
 * adjacent party member). If someone adds an AD&D "flee below 25% HP" rule
 * this FAILS. */
static void group_no_hp_morale(engine_arena *a)
{
    gpl_world *w = gpl_world_create(a, 16, 16);
    gpl_combat *c;
    int32_t party[1], foes[1];
    combatant *pc, *foe;
    gpl_object *foe_obj;
    int x0, y0, j, feared_line = 0;
    assert(w);
    member(w, -32100, 20, 14, 14, 14);
    assert(gpl_world_add_object(w, -32100, 3, 4, 0));
    foe_obj = gpl_world_add_object(w, -2100, 4, 4, 0); /* adjacent */
    assert(foe_obj);
    party[0] = -32100;
    foes[0] = -2100;
    c = gpl_combat_create(a, w);
    assert(c);
    assert(gpl_combat_begin(c, party, 1, foes, 1) == 1);
    pc = actor_by_object(c, -32100);
    foe = actor_by_object(c, -2100);
    assert(pc && foe);
    pc->hp = pc->max_hp = 100;
    foe->hp = 1;
    foe->max_hp = 100; /* 1% HP: an AD&D morale rule would break here */
    foe->attacks_left = 1;
    x0 = foe_obj->x;
    y0 = foe_obj->y;
    set_current(c, -2100);
    gpl_combat_attack(c, -32100);
    for (j = 0; j < gpl_combat_log_count(c); j++)
        if (strstr(gpl_combat_log_line(c, j), "flees."))
            feared_line = 1;
    CHECK(!feared_line, "T3.no_hp_fraction_flee", "0x78000",
          "an enemy at 1/100 HP (unfeared) fled — no such rule exists");
    CHECK(foe_obj->x == x0 && foe_obj->y == y0,
          "T3.no_hp_fraction_moves", "0x78000",
          "an enemy at 1/100 HP (unfeared) moved away");
}

/* T4 (VERIFIED NEGATIVE): no per-round ROUT DIE. Whatever the world LCG
 * rolls, an unfeared enemy acts normally for many rounds; it never gains a
 * FEAR effect from a die. Sweep several seeds. */
static void group_no_rout_die(void)
{
    uint32_t seed;
    int bad = 0;
    for (seed = 1; seed <= 64; seed++) {
        engine_arena *a = engine_arena_create(8 * 1024 * 1024);
        gpl_world *w;
        assert(a);
        w = gpl_world_create(a, 16, 16);
        gpl_combat *c;
        int32_t party[1], foes[1];
        combatant *foe;
        int r;
        assert(w);
        member(w, -32100, 20, 14, 14, 14);
        assert(gpl_world_add_object(w, -32100, 3, 4, 0));
        assert(gpl_world_add_object(w, -2100, 6, 4, 0));
        party[0] = -32100;
        foes[0] = -2100;
        c = gpl_combat_create(a, w);
        assert(c);
        assert(gpl_combat_begin(c, party, 1, foes, 1) == 1);
        c->rng = seed * 2654435761u + 1;
        foe = actor_by_object(c, -2100);
        assert(foe);
        for (r = 0; r < 8 && c->result == COMBAT_ONGOING; r++) {
            set_current(c, -2100);
            if (foe->neffects > 0 &&
                (foe->effects[0].flags & DS_EFFECT_FEAR))
                bad = 1;
            gpl_combat_attack(c, -32100);
            gpl_combat_end_turn(c);
            gpl_combat_run_enemies(c);
        }
        engine_arena_destroy(a);
    }
    CHECK(!bad, "T4.no_rout_die", "0x822",
          "an unfeared enemy gained FEAR from the RNG — no such morale die");
}

/* T5 (VERIFIED): a feared actor cannot attack (feared() gates the swing):
 * gpl_combat_attack returns 0 and the target takes no damage. */
static void group_fear_blocks_attack(engine_arena *a)
{
    gpl_world *w = gpl_world_create(a, 16, 16);
    gpl_combat *c;
    int32_t party[1], foes[1];
    combatant *pc, *foe;
    int hp0;
    assert(w);
    member(w, -32100, 20, 14, 14, 14);
    assert(gpl_world_add_object(w, -32100, 3, 4, 0));
    assert(gpl_world_add_object(w, -2100, 4, 4, 0));
    party[0] = -32100;
    foes[0] = -2100;
    c = gpl_combat_create(a, w);
    assert(c);
    assert(gpl_combat_begin(c, party, 1, foes, 1) == 1);
    pc = actor_by_object(c, -32100);
    foe = actor_by_object(c, -2100);
    assert(pc && foe);
    pc->hp = pc->max_hp = 100;
    foe->attacks_left = 1;
    afflict_fear(foe);
    hp0 = pc->hp;
    set_current(c, -2100);
    CHECK(gpl_combat_attack(c, -32100) == 0, "T5.fear_blocks_attack", "0x79a89",
          "a FEARed actor's attack was not refused");
    CHECK(pc->hp == hp0, "T5.fear_no_damage", "0x79a89",
          "a FEARed actor still dealt %d damage", hp0 - pc->hp);
}

int main(void)
{
    engine_arena *a;
    setvbuf(stdout, NULL, _IOLBF, 0);
    a = engine_arena_create(8 * 1024 * 1024);
    assert(a);
    group_monster_fear_flees(a);
    group_party_fear_flees(a);
    group_no_hp_morale(a);
    group_no_rout_die();
    group_fear_blocks_attack(a);
    engine_arena_destroy(a);
    printf("%d passed, %d failed\n", passes, failures);
    return failures ? 1 : 0;
}
