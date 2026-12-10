/* test_combat.c — minimal combat: initiative, actions, death, result. */
#include "engine/action_text.h"
#include "engine/camera.h"
#include "engine/combat.h"
#include "engine/combat_anim.h"
#include "engine/map.h"
#include "engine/spell.h"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

/* Initiative is the oracle's, not d10 + Dex (fn_79a71 file 0x79a71: one
 * d20, 1 = cannot act, 20 = always first, plus fn_79d3c's party term).
 * A round rerolls it: with one party member and one foe the party draws
 * first, and a known seed pins the two d20s. */
static gpl_combat *initiative_fixture(engine_arena *a, uint32_t seed,
                                      combatant **me, combatant **foe)
{
    gpl_world *w = gpl_world_create(a, 32, 32);
    gpl_combat *c;
    int32_t party[1], foes[1];
    assert(w);
    member(w, -32100, 20, 14, 18, 18); /* high Dex: no Dex term exists */
    assert(gpl_world_add_object(w, -32100, 2, 2, 0));
    assert(gpl_world_add_object(w, -2100, 6, 2, 0));
    party[0] = -32100;
    foes[0] = -2100;
    c = gpl_combat_create(a, w);
    assert(c);
    assert(gpl_combat_begin(c, party, 1, foes, 1) == 1);
    /* the party member is FIRST in the rolled order (roll_initiative goes
     * in actor-table order and the table is party first), so the party
     * member is LAST in wait's reshuffle: wait ends the round there and
     * roll_initiative runs again - that second pass is the one we pin. */
    c->order[0] = actor_by_object(c, -2100) - c->actors;
    c->order[1] = actor_by_object(c, -32100) - c->actors;
    c->turn_pos = 1;
    c->current = c->order[1];
    c->rng = seed;
    assert(gpl_combat_wait(c) == 1);
    assert(c->round == 2);
    *me = actor_by_object(c, -32100);
    *foe = actor_by_object(c, -2100);
    assert(*me && *foe);
    return c;
}


static void test_initiative_traced(void)
{
    engine_arena *a = engine_arena_create(8 * 1024 * 1024);
    gpl_combat *c;
    combatant *me, *foe;

    assert(a);
    /* The game's d20 is fn_648c1(1, 20): value*20/0x8000 + 1 (file
     * 0x648c1 `mov ebx,0x8000 / idiv / inc ax`), so it runs 1..20. The
     * 21 the old *N/32768 form could reach is NOT part of the game: a d20
     * 1 means "cannot act" (0x79b59) and a 20 "never misses/first"
     * (0x79b5f). The values below were re-measured from this build after
     * the change; they are a regression pin, not an oracle capture. */
    c = initiative_fixture(a, 1, &me, &foe);
    {
        /* seed 1: both sides roll a natural 1 (15-bit die); a 1 means
         * "cannot act" (0x79b59) -> initiative 0 for both. */
        assert(me->initiative == 0 && foe->initiative == 0);
    }
    engine_arena_destroy(a);

    /* seed 238: party d20 11 -> 12 (a plain score takes the fn_79d3c party
     * term); foe d20 9. The member's Dex (18) and Strength (18) change
     * neither number - no ability term exists anywhere in the chain. */
    a = engine_arena_create(8 * 1024 * 1024);
    assert(a);
    c = initiative_fixture(a, 238, &me, &foe);
    assert(me->initiative == 12);
    assert(foe->initiative == 9);
    assert(c->order[0] == (int)(me - c->actors)); /* 12 > 9 acts first */
    engine_arena_destroy(a);
}

static void test_facing_array(void)
{
    int f;
    for (f = 0; f < 8; f++) {
        assert(combat_facing_step[f][0] >= -1);
        assert(combat_facing_step[f][1] >= -1);
    }
    assert(combat_facing_step[GPL_FACING_N][0] == -1);
    assert(combat_facing_step[GPL_FACING_N][1] == 0);
    assert(combat_facing_step[GPL_FACING_NE][1] == 1);
    assert(combat_facing_step[GPL_FACING_E][0] == 0);
    assert(combat_facing_step[GPL_FACING_SE][0] == 1);
    assert(combat_facing_step[GPL_FACING_S][1] == 0);
    assert(combat_facing_step[GPL_FACING_SW][1] == -1);
    assert(combat_facing_step[GPL_FACING_W][1] == -1);
    assert(combat_facing_step[GPL_FACING_NW][0] == -1);
    assert(combat_stand_slot[GPL_FACING_N] == 0);
    assert(combat_stand_slot[GPL_FACING_S] == 16);
    assert(combat_walk_slot[GPL_FACING_N] == 1);
    assert(combat_walk_slot[GPL_FACING_NW] == 31);
}

static void test_action_timing(void)
{
    combat_action a;
    assert(combat_action_timing(COMBAT_ACT_ATTACK, &a) == 1);
    assert(a.action == COMBAT_ACT_ATTACK);
    assert(a.beats == 4);
    assert(a.beat[a.beats - 1].kind == COMBAT_BEAT_STAND);
    assert(a.total_ms > 0);
    assert(combat_action_timing(COMBAT_ACT_WALK, &a) == 1);
    assert(a.beats == 3);
    assert(combat_action_timing(COMBAT_ACT_STAND, &a) == 1);
    assert(a.beat[0].kind == COMBAT_BEAT_STAND);
    assert(combat_action_timing(COMBAT_ACT_NUM, &a) == 0);
    assert(combat_action_timing(COMBAT_ACT_ATTACK, NULL) == 0);
}

static void test_action_state(void)
{
    /* a two-frame attack: frame 1 for 10 ticks, frame 2 for 20 ticks, then
     * the stop bit returns the actor to its stand frame */
    static uint8_t rec[6 * 8];
    static dsun_scmd s;
    combat_action a;
    int i;
    memset(&s, 0, sizeof(s));
    for (i = 0; i < 6 * 8; i++)
        rec[i] = 0;
    for (i = 0; i < 32; i++)
        s.slots[i] = 0x10 + (uint16_t)i;
    rec[0 * 8 + 0] = 3; /* stand frame for facing 0 */
    rec[4 * 8 + 0] = 1; /* attack slot = facing*8 + 4 */
    rec[4 * 8 + 1] = 10;
    rec[5 * 8 + 0] = 2;
    rec[5 * 8 + 1] = 20;
    rec[5 * 8 + 2] = 0x02;
    s.records = rec;
    s.nrecords = 6;
    s.ok = 1;
    assert(combat_action_parse_scmd(&s, 0, COMBAT_ACT_ATTACK, &a) == 3);
    assert(a.beats == 3);
    assert(a.beat[0].kind == COMBAT_BEAT_FRAME);
    assert(a.beat[0].frame == 1);
    assert(a.beat[0].ms == 10 * 1000 / 96);
    assert(a.beat[1].frame == 2);
    assert(a.beat[2].kind == COMBAT_BEAT_STAND);
    assert(a.total_ms == a.beat[0].ms + a.beat[1].ms);
    assert(combat_action_parse_scmd(&s, 0, COMBAT_ACT_STAND, &a) == 1);
    assert(a.beat[0].kind == COMBAT_BEAT_STAND);
    assert(combat_action_for_object(NULL, NULL, 7, COMBAT_ACT_ATTACK, 2,
                                    &a) > 0);
    assert(a.object == 7);
    assert(a.facing == 2);
    assert(combat_action_parse_scmd(NULL, 0, COMBAT_ACT_ATTACK, &a) == 0);
    s.ok = 0;
    assert(combat_action_parse_scmd(&s, 0, COMBAT_ACT_ATTACK, &a) == 0);
    s.ok = 1;
    s.nrecords = 0;
    assert(combat_action_parse_scmd(&s, 0, COMBAT_ACT_ATTACK, &a) == 0);
    s.nrecords = 6;
    assert(combat_action_parse_scmd(&s, 0, COMBAT_ACT_ATTACK, &a) == 3);
}

/* The combat option dispatcher's table must equal the oracle's bytes at
 * DSUN.EXE file 0x800ab (overlay 38's `jmp *%cs:<rel>(,%bx,2)` table). */
static int read_bytes_at(const char *dir, long off, void *out, size_t n)
{
    char path[512];
    FILE *f;
    int ok;

    if (!dir)
        return 0;
    snprintf(path, sizeof(path), "%s/DSUN.EXE", dir);
    f = fopen(path, "rb");
    if (!f)
        return 0;
    ok = fseek(f, off, SEEK_SET) == 0 && fread(out, 1, n, f) == n;
    fclose(f);
    return ok;
}

static void test_option_table(const char *dir)
{
    uint8_t exe_tab[36];

    assert(combat_option_table[0] == 0x40); /* 1 -> 0x80140 */
    assert(combat_option_table[1] == 0x00);
    /* the table is 20 little-endian words (1..20 -> 0x80140..0x80166) */
    if (!read_bytes_at(dir, 0x800abL, exe_tab, sizeof exe_tab))
        return; /* no game data: the shape checks above still ran */
    assert(memcmp(exe_tab, combat_option_table, sizeof exe_tab) == 0);
}

/* The option dispatcher: directions walk, 15 ends the turn. */
static void test_option_dispatch(void)
{
    engine_arena *ar = engine_arena_create(4 * 1024 * 1024);
    gpl_world *w;
    gpl_combat *c;
    int32_t p[1], f[1];
    combatant *a;
    int32_t x0, y0;
    int32_t round0;
    int guard;

    assert(ar);
    w = gpl_world_create(ar, 16, 16);
    assert(w);
    member(w, -33200, 20, 14, 12, 14);
    assert(gpl_world_add_object(w, -33200, 8, 8, 0));
    assert(gpl_world_add_object(w, -2120, 8, 12, 0));
    p[0] = -33200;
    f[0] = -2120;
    c = gpl_combat_create(ar, w);
    assert(c && gpl_combat_begin(c, p, 1, f, 1) == 1);
    a = actor_by_object(c, -33200);
    assert(a);
    set_current(c, -33200);

    assert(gpl_combat_option(c, 0) == 0); /* out of range */
    assert(gpl_combat_option(c, 21) == 0);
    /* option 3 is East: one press may spend the whole walk allowance, so
     * only the axis is asserted */
    x0 = gpl_world_find_object(w, -33200)->x;
    y0 = gpl_world_find_object(w, -33200)->y;
    assert(gpl_combat_option(c, 3) == 1);
    assert(gpl_world_find_object(w, -33200)->x > x0);
    assert(gpl_world_find_object(w, -33200)->y == y0);
    /* the walk allowance caps a press */
    a->moved = COMBAT_MOVE_ALLOWANCE;
    assert(gpl_combat_option(c, 2) == 0);
    /* 15 ends the turn: the round moves on (the foe then acts) */
    round0 = gpl_combat_round(c);
    for (guard = 0; guard < 8 && gpl_combat_active(c) &&
                    gpl_combat_round(c) == round0; guard++) {
        a->moved = 0;
        assert(gpl_combat_option(c, 15) == 1);
    }
    assert(!gpl_combat_active(c) || gpl_combat_round(c) != round0);
}

static void test_key_table(void)
{
    assert(combat_key_action('1') == 1);
    assert(combat_key_action('5') == 5);
    assert(combat_key_action('6') == 6);
    assert(combat_key_action('P') == COMBAT_KEY_NONE);
    assert(combat_key_action('p') == COMBAT_KEY_NONE);
    assert(combat_key_action(' ') == COMBAT_KEY_NONE);
    assert(combat_key_action('H') == 7);
    assert(combat_key_action('I') == 0);
    assert(combat_key_action('K') == 4);
    assert(combat_key_action('M') == 5);
    assert(combat_key_action('k') == 4);
    assert(combat_key_action('i') == 0);
    assert(combat_key_action(0x80) == COMBAT_KEY_NONE);
    assert(combat_key_action_row(16) == 7);
    assert(combat_key_action_row(0) == 1);
}

static void test_active_table(void)
{
    combat_anim_table t;
    int slot;
    combat_anim_table_reset(&t);
    assert(combat_anim_table_count(&t) == 0);
    slot = combat_anim_table_start(&t, 100, 0);
    assert(slot == 0);
    assert(combat_anim_table_active(&t, 100));
    assert(combat_anim_table_start(&t, 100, 10) == -1);
    assert(combat_anim_table_start(&t, 200, 10) == 1);
    assert(combat_anim_table_count(&t) == 2);
    combat_anim_table_advance(&t, COMBAT_BEAT_LIMIT_MS + 1);
    combat_anim_table_cancel(&t, 100);
    assert(combat_anim_table_count(&t) <= 2);
    assert(!combat_anim_table_active(&t, 100));
    combat_anim_table_cancel(&t, 200);
    assert(combat_anim_table_count(&t) == 0);
    assert(combat_anim_table_start(NULL, 1, 0) == -1);
    assert(combat_anim_table_active(NULL, 1) == 0);
    assert(combat_anim_table_count(NULL) == 0);
}

/* Camera outputs go to volatile cells: this toolchain's optimizer folds a
 * call with constant arguments and then reads its output slot as a constant
 * (gcc 16.2 -O1, conditio-select lowering). */
__attribute__((noinline)) static void cam_reset(volatile int *x, volatile int *y)
{
    *x = 0;
    *y = 0;
}

static void test_camera(void)
{
    volatile int vx, vy;
    int x, y;
    cam_reset(&vx, &vy);
    combat_camera_focus(0, 0, &x, &y);
    vx = x;
    vy = y;
    assert(vx == 8 && vy == 8);
    cam_reset(&vx, &vy);
    combat_camera_focus(10, 10, &x, &y);
    vx = x;
    vy = y;
    assert(vx == 10 * 16 + 8 && vy == 10 * 16 + 8);
    cam_reset(&vx, &vy);
    combat_camera_target(-5, 10000, &x, &y);
    vx = x;
    vy = y;
    assert(vx == 0 && vy == 0x200 - CAMERA_H);
    cam_reset(&vx, &vy);
    combat_camera_init(0, 0, &x, &y);
    vx = x;
    vy = y;
    assert(vx == 0 && vy == 0);
    /* visibility: strictly inside the 0x140 x 0xC8 view */
    assert(combat_camera_visible(10, 6, 9 * 16, 6 * 16));
    assert(!combat_camera_visible(10, 6, 10 * 16, 10 * 16));
    assert(!combat_camera_visible(10, 6, 0, 10 * 16));
    assert(!combat_camera_visible(20, 6, 0, 0));
    /* the view origin centres and clamps */
    x = y = 0;
    ds1_camera_follow(10 * 16 + 8, 10 * 16 + 8, &x, &y);
    assert(x == 10 * 16 + 8 - CAMERA_W / 2);
    assert(y == 10 * 16 + 8 - CAMERA_H / 2);
    x = 1000;
    y = 1000;
    ds1_camera_clamp(&x, &y);
    assert(x == CAMERA_MAX_X && y == CAMERA_MAX_Y);
    /* arrows pan one tile and stop at the region edge */
    x = y = 0;
    combat_camera_pan_step(&x, &y, GPL_FACING_W, CAMERA_MAX_X, CAMERA_MAX_Y);
    assert(x == 0 && y == 0);
    ds1_camera_key('d', &x, &y);
    assert(x == 16);
    x = CAMERA_MAX_X;
    ds1_camera_key('d', &x, &y);
    assert(x == CAMERA_MAX_X);
    assert(ds1_camera_key('q', &x, &y) == 0);
    assert(combat_camera_pan_dir(0x48) == GPL_FACING_N);
    assert(combat_camera_pan_dir(0x4D) == GPL_FACING_E);
    assert(combat_camera_pan_dir('q') == -1);
}

static void test_action_text(void)
{
    ds1_action_event ev;
    char buf[64];
    int n, ser;
    engine_arena *a = engine_arena_create(1024 * 1024);
    gpl_world *w;
    assert(a);
    w = gpl_world_create(a, 16, 16);
    assert(w);
    assert(ds1_action_event_fill(&ev, w, -101, COMBAT_ACT_ATTACK, -201, 0));
    assert(ev.actor == -101);
    assert(ev.target == -201);
    assert(strstr(ev.actor_name, "-101") != NULL);
    ser = ev.serial;
    n = ds1_action_text(buf, sizeof(buf), &ev, "Brom", "Gik");
    assert(n == (int)strlen("Brom attacks Gik."));
    assert(strcmp(buf, "Brom attacks Gik.") == 0);
    assert(ev.serial == ser + 1);
    n = ds1_action_text(buf, sizeof(buf), &ev, "Brom", NULL);
    assert(strcmp(buf, "Brom") == 0);
    /* a tiny buffer truncates instead of overrunning */
    n = ds1_action_text(buf, 4, &ev, "Brom", "Gik");
    assert(n == 3);
    assert(strcmp(buf, "Bro") == 0);
    /* only a party slot with a member on the arena may be chosen */
    assert(ds1_party_slot_select(w, 0, 1) == 0);
    {
        gpl_party_member *m = gpl_world_add_party(w, -101, 0, 0, 10);
        assert(m);
        snprintf(m->name, sizeof(m->name), "Sunna");
        assert(ds1_party_slot_select(w, 0, 1) == 0); /* not placed */
        assert(gpl_world_add_object(w, -101, 3, 3, 0));
        assert(ds1_party_slot_select(w, 0, 1) == 1);
        assert(ds1_party_slot_select(w, 5, 1) == 0);
        assert(ds1_party_slot_select(w, 0, -1) == 0);
        ds1_action_event_fill(&ev, w, -101, COMBAT_ACT_ATTACK, -201, 0);
        assert(strcmp(ev.actor_name, "Sunna") == 0);
    }
}

/* The event's message uses the action event (engine/action_text.h): the
 * per-action worker formats the sentence the original shows for a blow. */
static void test_combat_action_event(gpl_combat *c)
{
    gpl_world *w = c->world;
    ds1_action_event ev;
    char buf[64];
    assert(ds1_action_event_fill(&ev, w, c->actors[0].object,
                                 COMBAT_ACT_ATTACK, c->actors[1].object, 0));
    assert(ev.actor == c->actors[0].object);
    assert(ev.target == c->actors[1].object);
    assert(ds1_action_text(buf, sizeof(buf), &ev, c->actors[0].name,
                           c->actors[1].name) > 0);
    assert(strstr(buf, "attacks") != NULL);
}

int main(void)
{
    test_facing_array();
    test_action_timing();
    test_action_state();
    test_option_dispatch();
    test_key_table();
    test_option_table(getenv("DARKSUN_SL"));
    test_active_table();
    test_camera();
    test_action_text();
    test_initiative_traced();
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
    test_combat_action_event(c);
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
        /* make the save certain to fail so the effect is deterministic:
         * the save value is what the adjusted d20 must reach, and no d20
         * reaches 21 */
        target->saves[DS_SAVE_SPELL] = 21; /* cannot save */
        set_current(c6, -32300);
        /* known draws (the true RNG is 1..65535) */
        c6->rng = 1;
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
            set_current(c6, -2040); /* the foe's turn */
            gpl_combat_run_enemies(c6);
            assert(caster->hp == hp);
            assert(target->hp == target->max_hp);
        }
    }


    /* known-list gate: a loaded character casts from SPST/PSST, and an
     * unknown id is refused even though the combatant exists */
    {
        gpl_world *w7 = gpl_world_create(a, 16, 16);
        gpl_combat *c7;
        gpl_party_member *mage, *nobody;
        int32_t p2[2], f1[1];
        combatant *cm, *cn, *foe;
        assert(w7);
        mage = member(w7, -32400, 30, 14, 12, 14);
        mage->level = 5;
        mage->spell_known[27] = 0x08; /* FIREBALL (id 28) */
        nobody = member(w7, -32401, 30, 14, 12, 14);
        nobody->level = 5;
        assert(gpl_world_add_object(w7, -32400, 3, 3, 0));
        assert(gpl_world_add_object(w7, -32401, 3, 4, 0));
        assert(gpl_world_add_object(w7, -2041, 8, 3, 0));
        p2[0] = -32400;
        p2[1] = -32401;
        f1[0] = -2041;
        c7 = gpl_combat_create(a, w7);
        assert(c7);
        assert(gpl_combat_begin(c7, p2, 2, f1, 1) == 1);
        cm = actor_by_object(c7, -32400);
        cn = actor_by_object(c7, -32401);
        foe = actor_by_object(c7, -2041);
        assert(cm && cn && foe);
        foe->hp = foe->max_hp = 100;
        set_current(c7, -32400);
        assert(gpl_combat_cast(c7, 28, -2041) == 1);
        set_current(c7, -32401);
        assert(gpl_combat_cast(c7, 28, -2041) == 0); /* not known */
    }

    /* spell slots: a 5th-level preserver has one 3rd-level slot */
    {
        gpl_world *w8 = gpl_world_create(a, 16, 16);
        gpl_combat *c8;
        gpl_party_member *mage;
        int32_t p1[1], f1[1];
        combatant *cm, *foe;
        assert(w8);
        mage = member(w8, -32410, 30, 14, 12, 14);
        mage->level = 5;
        mage->classes[0] = 11; /* preserver */
        mage->levels[0] = 5;
        mage->nclasses = 1;
        mage->spell_known[27] = 0x08; /* FIREBALL */
        assert(gpl_world_add_object(w8, -32410, 3, 3, 0));
        assert(gpl_world_add_object(w8, -2042, 8, 3, 0));
        p1[0] = -32410;
        f1[0] = -2042;
        c8 = gpl_combat_create(a, w8);
        assert(c8);
        assert(gpl_combat_begin(c8, p1, 1, f1, 1) == 1);
        cm = actor_by_object(c8, -32410);
        foe = actor_by_object(c8, -2042);
        assert(cm && foe);
        assert(cm->caster_level == 5);
        assert(cm->slots_enforced == 1);
        assert(cm->ncasters == 1);
        assert(cm->caster_class[0] == 11);
        assert(cm->class_slots[0][3] == 1);
        foe->hp = foe->max_hp = 100;
        set_current(c8, -32410);
        assert(gpl_combat_cast(c8, 28, -2042) == 1);
        assert(cm->class_slots_used[0][3] == 1);
        assert(gpl_combat_cast(c8, 28, -2042) == 0); /* slot spent */
    }

    /* handler-side healing: Cure Light Wounds heals 1d8, capped at max */
    {
        gpl_world *w9 = gpl_world_create(a, 16, 16);
        gpl_combat *c9;
        gpl_party_member *cleric;
        int32_t p1[1], f1[1];
        combatant *cc, *foe;
        int j, healed = 0;
        assert(w9);
        cleric = member(w9, -32420, 20, 14, 12, 14);
        cleric->level = 5;
        cleric->classes[0] = 1; /* cleric */
        cleric->levels[0] = 5;
        cleric->nclasses = 1;
        cleric->spell_known[71] = 0x08; /* CURE LIGHT WOUNDS (id 72) */
        assert(gpl_world_add_object(w9, -32420, 3, 3, 0));
        assert(gpl_world_add_object(w9, -2043, 8, 3, 0));
        p1[0] = -32420;
        f1[0] = -2043;
        c9 = gpl_combat_create(a, w9);
        assert(c9);
        assert(gpl_combat_begin(c9, p1, 1, f1, 1) == 1);
        cc = actor_by_object(c9, -32420);
        foe = actor_by_object(c9, -2043);
        assert(cc && foe);
        foe->hp = foe->max_hp = 100;
        cc->hp = 5;
        set_current(c9, -32420);
        assert(gpl_combat_cast(c9, 72, -32420) == 1);
        assert(cc->hp > 5 && cc->hp <= cc->max_hp);
        for (j = 0; j < gpl_combat_event_count(c9); j++) {
            const combat_event *e = gpl_combat_event_at(c9, j);
            if (e && e->type == COMBAT_EV_HEAL) {
                healed = 1;
                assert(e->amount > 0);
            }
        }
        assert(healed);
    }

    /* handler-side damage: DETONATE is 1d10 from the compiled handler */
    {
        gpl_world *w10 = gpl_world_create(a, 16, 16);
        gpl_combat *c10;
        gpl_party_member *psi;
        int32_t p1[1], f1[1];
        combatant *cp, *foe;
        int before;
        assert(w10);
        psi = member(w10, -32430, 20, 14, 12, 14);
        psi->level = 5;
        psi->spells[0] = 139; /* DETONATE */
        psi->nspells = 1;
        assert(gpl_world_add_object(w10, -32430, 3, 3, 0));
        assert(gpl_world_add_object(w10, -2044, 8, 3, 0));
        p1[0] = -32430;
        f1[0] = -2044;
        c10 = gpl_combat_create(a, w10);
        assert(c10);
        assert(gpl_combat_begin(c10, p1, 1, f1, 1) == 1);
        cp = actor_by_object(c10, -32430);
        foe = actor_by_object(c10, -2044);
        assert(cp && foe);
        foe->hp = foe->max_hp = 100;
        /* DETONATE has a save-for-half; make it fail so the whole 1d10
         * lands (the to-hit/save draws are the game's LCG, 1..65535). */
        foe->saves[DS_SAVE_SPELL] = 21; /* cannot save */
        c10->rng = 1;
        before = foe->hp;
        set_current(c10, -32430);
        assert(gpl_combat_cast(c10, 139, -2044) == 1);
        assert(foe->hp < before);
        assert(before - foe->hp >= 1 && before - foe->hp <= 10);
    }

    /* fear: a failed save leaves the target fleeing instead of attacking */
    {
        gpl_world *w11 = gpl_world_create(a, 16, 16);
        gpl_combat *c11;
        gpl_party_member *mage;
        gpl_object *foe_obj;
        int32_t p1[1], f1[1];
        combatant *cm, *foe;
        int j, found = 0;
        assert(w11);
        mage = member(w11, -32440, 20, 14, 12, 14);
        mage->level = 5;
        mage->spells[0] = 79; /* CAUSE FEAR */
        mage->nspells = 1;
        assert(gpl_world_add_object(w11, -32440, 3, 3, 0));
        foe_obj = gpl_world_add_object(w11, -2045, 8, 3, 0);
        assert(foe_obj);
        p1[0] = -32440;
        f1[0] = -2045;
        c11 = gpl_combat_create(a, w11);
        assert(c11);
        assert(gpl_combat_begin(c11, p1, 1, f1, 1) == 1);
        c11->rng = 1; /* a known save draw: the save is 21, the true RNG
                       * (1..65535) only rolls 1..20 from here */
        cm = actor_by_object(c11, -32440);
        foe = actor_by_object(c11, -2045);
        assert(cm && foe);
        foe->hp = foe->max_hp = 100;
        foe->saves[DS_SAVE_SPELL] = 21; /* cannot save */
        set_current(c11, -32440);
        assert(gpl_combat_cast(c11, 79, -2045) == 1);
        assert(foe->neffects == 1);
        assert(foe->effects[0].flags & DS_EFFECT_FEAR);
        {
            int x0 = foe_obj->x, y0 = foe_obj->y;
            set_current(c11, -2045); /* the foe's turn */
            gpl_combat_run_enemies(c11);
            assert(foe_obj->x != x0 || foe_obj->y != y0);
        }
        for (j = 0; j < gpl_combat_log_count(c11); j++)
            if (strstr(gpl_combat_log_line(c11, j), "flees."))
                found = 1;
        assert(found);
    }

    /* invisibility: the AI cannot find a target and the party is unharmed */
    {
        gpl_world *w12 = gpl_world_create(a, 16, 16);
        gpl_combat *c12;
        gpl_party_member *mage;
        int32_t p1[1], f1[1];
        combatant *cm, *foe;
        int hp;
        assert(w12);
        mage = member(w12, -32450, 20, 14, 12, 14);
        mage->level = 5;
        mage->spells[0] = 18; /* INVISIBILITY */
        mage->nspells = 1;
        assert(gpl_world_add_object(w12, -32450, 3, 3, 0));
        assert(gpl_world_add_object(w12, -2046, 4, 3, 0));
        p1[0] = -32450;
        f1[0] = -2046;
        c12 = gpl_combat_create(a, w12);
        assert(c12);
        assert(gpl_combat_begin(c12, p1, 1, f1, 1) == 1);
        cm = actor_by_object(c12, -32450);
        foe = actor_by_object(c12, -2046);
        assert(cm && foe);
        set_current(c12, -32450);
        assert(gpl_combat_cast(c12, 18, -32450) == 1);
        assert(cm->neffects == 1);
        assert(cm->effects[0].flags & DS_EFFECT_INVISIBLE);
        hp = cm->hp;
        set_current(c12, -2046); /* the foe's turn */
        gpl_combat_run_enemies(c12);
        assert(cm->hp == hp);
    }


    /* readied weapon: the item chain supplies the dice instead of the
     * unarmed 1d6 placeholder */
    {
        gpl_world *w13 = gpl_world_create(a, 16, 16);
        gpl_combat *c13;
        gpl_party_member *fighter;
        ds1_items *items;
        int32_t p1[1], f1[1];
        combatant *cf, *foe;
        int hp;
        assert(w13);
        items = (ds1_items *)engine_arena_alloc(a, sizeof(*items), 8);
        assert(items);
        memset(items, 0, sizeof(*items));
        items->nhandles = 1;
        items->handle[0].type = DS1_OBJ_ITEM;
        items->handle[0].index = 0;
        items->nitems = 1;
        items->item[0].id = -1;
        items->item[0].item_index = 0;
        items->item[0].next = DS1_HANDLE_NONE;
        items->nit1r = 1;
        items->it1r[0].class_bits = 1; /* melee */
        items->it1r[0].dice = 2;
        items->it1r[0].sides = 4;
        items->it1r[0].bonus = 1;
        fighter = member(w13, -32460, 30, 14, 12, 14);
        fighter->level = 1;
        fighter->combat[DS1_COMBAT_WEAPONS] = 0; /* handle 0 */
        assert(gpl_world_add_object(w13, -32460, 3, 3, 0));
        assert(gpl_world_add_object(w13, -2047, 4, 3, 0));
        p1[0] = -32460;
        f1[0] = -2047;
        c13 = gpl_combat_create(a, w13);
        assert(c13);
        gpl_combat_set_items(c13, items);
        assert(gpl_combat_begin(c13, p1, 1, f1, 1) == 1);
        cf = actor_by_object(c13, -32460);
        foe = actor_by_object(c13, -2047);
        assert(cf && foe);
        assert(cf->weapon_dice == 2);
        assert(cf->weapon_sides == 4);
        assert(cf->weapon_bonus == 1);
        foe->ac = 20; /* THAC0 20 - 20 = 0: always hit */
        foe->hp = foe->max_hp = 100;
        set_current(c13, -32460);
        cf->attacks_left = 1;
        hp = foe->hp;
        assert(gpl_combat_attack(c13, -2047) == 1);
        assert(foe->hp < hp);
        assert(hp - foe->hp >= 3 && hp - foe->hp <= 9); /* 2d4+1, Str 12 */
    }


    /* Vampiric Touch: 1d6 per two levels, and the caster gains the damage
     * actually dealt */
    {
        gpl_world *w14 = gpl_world_create(a, 16, 16);
        gpl_combat *c14;
        gpl_party_member *mage;
        int32_t p1[1], f1[1];
        combatant *cm, *foe;
        int hp0, dealt;
        assert(w14);
        mage = member(w14, -32470, 30, 14, 12, 14);
        mage->level = 4;
        mage->spells[0] = 40; /* VAMPIRIC TOUCH */
        mage->nspells = 1;
        assert(gpl_world_add_object(w14, -32470, 3, 3, 0));
        assert(gpl_world_add_object(w14, -2048, 8, 3, 0));
        p1[0] = -32470;
        f1[0] = -2048;
        c14 = gpl_combat_create(a, w14);
        assert(c14);
        assert(gpl_combat_begin(c14, p1, 1, f1, 1) == 1);
        cm = actor_by_object(c14, -32470);
        foe = actor_by_object(c14, -2048);
        assert(cm && foe);
        foe->hp = foe->max_hp = 100;
        cm->hp = 5;
        hp0 = cm->hp;
        set_current(c14, -32470);
        assert(gpl_combat_cast(c14, 40, -2048) == 1);
        dealt = 100 - foe->hp;
        assert(dealt >= 2 && dealt <= 12); /* 2d6 at 4th level */
        assert(cm->hp == hp0 + dealt);
    }

    /* Disintegrate: a failed death-magic save kills outright */
    {
        gpl_world *w15 = gpl_world_create(a, 16, 16);
        gpl_combat *c15;
        gpl_party_member *psi;
        int32_t p1[1], f1[1];
        combatant *cp, *foe;
        assert(w15);
        psi = member(w15, -32480, 20, 14, 12, 14);
        psi->level = 9;
        psi->spells[0] = 140; /* DISINTEGRATE */
        psi->nspells = 1;
        assert(gpl_world_add_object(w15, -32480, 3, 3, 0));
        assert(gpl_world_add_object(w15, -2049, 8, 3, 0));
        p1[0] = -32480;
        f1[0] = -2049;
        c15 = gpl_combat_create(a, w15);
        assert(c15);
        assert(gpl_combat_begin(c15, p1, 1, f1, 1) == 1);
        c15->rng = 1; /* a save draw that is always 1..20 (see below) */
        cp = actor_by_object(c15, -32480);
        foe = actor_by_object(c15, -2049);
        assert(cp && foe);
        foe->saves[DS_SAVE_PARALYZATION] = 21; /* cannot save */
        set_current(c15, -32480);
        assert(gpl_combat_cast(c15, 140, -2049) == 1);
        assert(!foe->alive);
        assert(gpl_combat_result_of(c15) == COMBAT_VICTORY);
    }

    /* Project Force: 1d6 plus the target's AC */
    {
        gpl_world *w16 = gpl_world_create(a, 16, 16);
        gpl_combat *c16;
        gpl_party_member *psi;
        int32_t p1[1], f1[1];
        combatant *cp, *foe;
        int hp0;
        assert(w16);
        psi = member(w16, -32490, 20, 14, 12, 14);
        psi->level = 5;
        psi->spells[0] = 141; /* PROJECT FORCE */
        psi->nspells = 1;
        assert(gpl_world_add_object(w16, -32490, 3, 3, 0));
        assert(gpl_world_add_object(w16, -2050, 8, 3, 0));
        p1[0] = -32490;
        f1[0] = -2050;
        c16 = gpl_combat_create(a, w16);
        assert(c16);
        assert(gpl_combat_begin(c16, p1, 1, f1, 1) == 1);
        cp = actor_by_object(c16, -32490);
        foe = actor_by_object(c16, -2050);
        assert(cp && foe);
        foe->ac = 7;
        foe->hp = foe->max_hp = 100;
        foe->saves[DS_SAVE_SPELL] = 21; /* cannot save */
        c16->rng = 1; /* known save draw (d20 range) */
        hp0 = foe->hp;
        set_current(c16, -32490);
        assert(gpl_combat_cast(c16, 141, -2050) == 1);
        assert(hp0 - foe->hp >= 8 && hp0 - foe->hp <= 13); /* 1d6+7 */
    }


    /* charm: the target fights for the caster until the effect expires */
    {
        gpl_world *w17 = gpl_world_create(a, 16, 16);
        gpl_combat *c17;
        gpl_party_member *psi;
        int32_t p1[1], f2[2];
        combatant *cp, *a1, *b1;
        int j, round0, found_charm = 0, found_end = 0;
        assert(w17);
        psi = member(w17, -32500, 20, 14, 12, 14);
        psi->level = 5;
        psi->spells[0] = 143; /* CONTROL BODY: charm, 5d1 rounds */
        psi->nspells = 1;
        assert(gpl_world_add_object(w17, -32500, 3, 3, 0));
        assert(gpl_world_add_object(w17, -2051, 8, 3, 0));
        assert(gpl_world_add_object(w17, -2052, 8, 5, 0));
        p1[0] = -32500;
        f2[0] = -2051;
        f2[1] = -2052;
        c17 = gpl_combat_create(a, w17);
        assert(c17);
        assert(gpl_combat_begin(c17, p1, 1, f2, 2) == 1);
        c17->rng = 1; /* known save/duration draws (1..65535 RNG) */
        cp = actor_by_object(c17, -32500);
        a1 = actor_by_object(c17, -2051);
        b1 = actor_by_object(c17, -2052);
        assert(cp && a1 && b1);
        a1->saves[DS_SAVE_PARALYZATION] = 21; /* cannot save */
        set_current(c17, -32500);
        assert(gpl_combat_cast(c17, 143, -2051) == 1);
        assert(a1->side == 0);
        assert(a1->neffects == 1);
        assert(a1->effects[0].flags & DS_EFFECT_CHARM);
        assert(a1->effects[0].old_side == 1);
        /* spell 143 = 5d1, duration_per_level 0 -> exactly 5 rounds */
        assert(a1->effects[0].remaining == 5);
        for (j = 0; j < gpl_combat_log_count(c17); j++) {
            if (strstr(gpl_combat_log_line(c17, j), "is charmed!"))
                found_charm = 1;
        }
        assert(found_charm);
        /* expire it: one more round tick restores the original side */
        a1->effects[0].remaining = 1;
        round0 = gpl_combat_round(c17);
        while (gpl_combat_active(c17) && gpl_combat_round(c17) == round0)
            gpl_combat_end_turn(c17);
        assert(a1->side == 1);
        assert(a1->neffects == 0);
        for (j = 0; j < gpl_combat_log_count(c17); j++) {
            if (strstr(gpl_combat_log_line(c17, j), "charm ends."))
                found_end = 1;
        }
        assert(found_end);
    }


    /* AC effects: armour/shield/barkskin/vestment stack as descending AC,
     * and ironskin makes physical attacks miss */
    {
        gpl_world *w18 = gpl_world_create(a, 16, 16);
        gpl_combat *c18;
        gpl_party_member *mage;
        int32_t p1[1], f1[1];
        combatant *cm, *foe;
        int hp;
        assert(w18);
        mage = member(w18, -32510, 30, 10, 12, 14);
        mage->level = 8;
        mage->spells[0] = 1;   /* ARMOR: AC 6 */
        mage->spells[1] = 82;  /* BARKSKIN: +1/4 levels, +1 saves */
        mage->spells[2] = 100; /* MAGICAL VESTMENT: AC 5 +1/3 past 5 */
        mage->spells[3] = 134; /* IRONSKIN */
        mage->nspells = 4;
        assert(gpl_world_add_object(w18, -32510, 3, 3, 0));
        assert(gpl_world_add_object(w18, -2053, 4, 3, 0));
        p1[0] = -32510;
        f1[0] = -2053;
        c18 = gpl_combat_create(a, w18);
        assert(c18);
        assert(gpl_combat_begin(c18, p1, 1, f1, 1) == 1);
        cm = actor_by_object(c18, -32510);
        foe = actor_by_object(c18, -2053);
        assert(cm && foe);
        foe->hp = foe->max_hp = 100;
        set_current(c18, -32510);
        assert(gpl_combat_cast(c18, 1, -32510) == 1);
        assert(cm->effects[0].ac_set == 6);
        assert(gpl_combat_effective_ac(c18, -32510) == 6);
        assert(gpl_combat_cast(c18, 82, -32510) == 1);
        assert(cm->effects[1].ac_bonus == 2); /* 8th level / 4 */
        assert(cm->effects[1].save_bonus == 1);
        assert(gpl_combat_effective_ac(c18, -32510) == 4);
        assert(gpl_combat_cast(c18, 100, -32510) == 1);
        assert(cm->effects[2].ac_set == 5);
        assert(cm->effects[2].ac_bonus == 1); /* (8-5)/3 */
        assert(gpl_combat_effective_ac(c18, -32510) == 3);
        assert(gpl_combat_cast(c18, 134, -32510) == 1);
        assert(cm->effects[3].immune_physical);
        /* a physical attack now misses outright */
        set_current(c18, -2053);
        foe->attacks_left = 1;
        hp = cm->hp;
        assert(gpl_combat_attack(c18, -32510) == 1);
        assert(cm->hp == hp);
    }


    /* Stoneskin absorbs physical hits, one charge each */
    {
        gpl_world *w19 = gpl_world_create(a, 16, 16);
        gpl_combat *c19;
        gpl_party_member *mage;
        int32_t p1[1], f1[1];
        combatant *cm, *foe;
        int charges, hp;
        assert(w19);
        mage = member(w19, -32520, 30, 10, 12, 14);
        mage->level = 5;
        mage->spells[0] = 53; /* STONESKIN */
        mage->nspells = 1;
        assert(gpl_world_add_object(w19, -32520, 3, 3, 0));
        assert(gpl_world_add_object(w19, -2054, 4, 3, 0));
        p1[0] = -32520;
        f1[0] = -2054;
        c19 = gpl_combat_create(a, w19);
        assert(c19);
        assert(gpl_combat_begin(c19, p1, 1, f1, 1) == 1);
        cm = actor_by_object(c19, -32520);
        foe = actor_by_object(c19, -2054);
        assert(cm && foe);
        set_current(c19, -32520);
        assert(gpl_combat_cast(c19, 53, -32520) == 1);
        charges = cm->effects[0].charges;
        assert(charges >= 3 && charges <= 6); /* 1d4 + 5/2 */
        cm->ac = 20; /* always hit */
        set_current(c19, -2054);
        foe->attacks_left = 1;
        hp = cm->hp;
        assert(gpl_combat_attack(c19, -32520) == 1);
        assert(cm->hp == hp);
        assert(cm->effects[0].charges == charges - 1);
    }

    /* Minor Globe blocks spells of levels 1-3 */
    {
        gpl_world *w20 = gpl_world_create(a, 16, 16);
        gpl_combat *c20;
        gpl_party_member *mage;
        int32_t p1[1], f1[1];
        combatant *cm, *foe;
        int hp;
        assert(w20);
        mage = member(w20, -32530, 30, 10, 12, 14);
        mage->level = 5;
        mage->spells[0] = 48; /* MINOR GLOBE OF INVULNERABILITY */
        mage->nspells = 1;
        assert(gpl_world_add_object(w20, -32530, 3, 3, 0));
        assert(gpl_world_add_object(w20, -2055, 8, 3, 0));
        p1[0] = -32530;
        f1[0] = -2055;
        c20 = gpl_combat_create(a, w20);
        assert(c20);
        assert(gpl_combat_begin(c20, p1, 1, f1, 1) == 1);
        cm = actor_by_object(c20, -32530);
        foe = actor_by_object(c20, -2055);
        assert(cm && foe);
        set_current(c20, -32530);
        assert(gpl_combat_cast(c20, 48, -32530) == 1);
        assert(cm->effects[0].block_spell_level == 3);
        foe->level = 9;
        foe->caster_level = 9;
        foe->spells[0] = 28; /* FIREBALL, level 3 */
        foe->nspells = 1;
        set_current(c20, -2055);
        hp = cm->hp;
        assert(gpl_combat_cast(c20, 28, -32530) == 1);
        assert(cm->hp == hp);
    }


    /* Mirror Image: a hit can shatter an image instead of striking the
     * caster (seed 3 makes the to-hit roll hit and the image roll 2) */
    {
        gpl_world *w21 = gpl_world_create(a, 16, 16);
        gpl_combat *c21;
        gpl_party_member *mage;
        int32_t p1[1], f1[1];
        combatant *cm, *foe;
        int hp, j, found = 0;
        assert(w21);
        mage = member(w21, -32540, 30, 10, 12, 14);
        mage->level = 5;
        mage->spells[0] = 20; /* MIRROR IMAGE */
        mage->nspells = 1;
        assert(gpl_world_add_object(w21, -32540, 3, 3, 0));
        assert(gpl_world_add_object(w21, -2056, 4, 3, 0));
        p1[0] = -32540;
        f1[0] = -2056;
        c21 = gpl_combat_create(a, w21);
        assert(c21);
        assert(gpl_combat_begin(c21, p1, 1, f1, 1) == 1);
        cm = actor_by_object(c21, -32540);
        foe = actor_by_object(c21, -2056);
        assert(cm && foe);
        set_current(c21, -32540);
        assert(gpl_combat_cast(c21, 20, -32540) == 1);
        assert(cm->effects[0].flags & DS_EFFECT_MIRROR);
        cm->effects[0].charges = 1;
        cm->ac = 20; /* always hit */
        set_current(c21, -2056);
        foe->attacks_left = 1;
        hp = cm->hp;
        /* The RNG is the game's LCG and a die is value*N/32768+1 (a d20
         * never yields 0). Seed 86: attack d20 = 19 (hit), then the image
         * space roll is 1 of 2 -> an image shatters. */
        c21->rng = 5; /* 15-bit die: to-hit d20=2 (hit), mirror pick 1/2 */
        assert(gpl_combat_attack(c21, -32540) == 1);
        assert(cm->hp == hp);
        assert(cm->effects[0].charges == 0);
        for (j = 0; j < gpl_combat_log_count(c21); j++)
            if (strstr(gpl_combat_log_line(c21, j), "mirror image shatters."))
                found = 1;
        assert(found);
    }


    /* PSP costs: Detonate spends 18, a second cast fails, and a "Varies"
     * power is refused; spells cost no PSP */
    {
        gpl_world *w22 = gpl_world_create(a, 16, 16);
        gpl_combat *c22;
        gpl_party_member *psi;
        int32_t p1[1], f2[2];
        combatant *cp, *foe;
        assert(w22);
        psi = member(w22, -32550, 30, 14, 12, 14);
        psi->level = 5;
        psi->psp = psi->max_psp = 27;
        psi->stats[2] = 20; /* Con 20: Detonate power score 17 */
        psi->stats[4] = 20; /* Wis 20: Domination power score 16 */
        psi->spells[0] = 139; /* DETONATE */
        psi->nspells = 1;
        assert(gpl_world_add_object(w22, -32550, 3, 3, 0));
        assert(gpl_world_add_object(w22, -2057, 8, 3, 0));
        assert(gpl_world_add_object(w22, -2061, 10, 3, 0));
        p1[0] = -32550;
        f2[0] = -2057;
        f2[1] = -2061;
        c22 = gpl_combat_create(a, w22);
        assert(c22);
        assert(gpl_combat_begin(c22, p1, 1, f2, 2) == 1);
        cp = actor_by_object(c22, -32550);
        foe = actor_by_object(c22, -2057);
        assert(cp && foe);
        foe->hp = foe->max_hp = 100;
        assert(cp->psp == 27 && cp->max_psp == 27);
        set_current(c22, -32550);
        c22->rng = 1; /* power check 47 <= 85 */
        assert(gpl_combat_cast(c22, 139, -2057) == 1);
        assert(cp->psp == 9);
        assert(gpl_combat_cast(c22, 139, -2057) == 0); /* 9 < 18 */
        assert(cp->psp == 9);
        cp->spells[0] = 159; /* DOMINATION: 6/3 for a level-1 target */
        c22->rng = 1; /* power check 47 <= 80 */
        assert(gpl_combat_cast(c22, 159, -2057) == 1);
        assert(cp->psp == 3); /* 9 - 6 */
        /* a normal spell does not touch PSP */
        cp->psp = 27;
        cp->spells[0] = 28; /* FIREBALL */
        foe->hp = foe->max_hp = 100;
        assert(gpl_combat_cast(c22, 28, -2057) == 1);
        assert(cp->psp == 27);
    }

    /* PSP maintenance: Inertial Barrier costs 7, then 5 per round */
    {
        gpl_world *w23 = gpl_world_create(a, 16, 16);
        gpl_combat *c23;
        gpl_party_member *psi;
        int32_t p1[1], f1[1];
        combatant *cp, *foe;
        int r0, j, found = 0;
        assert(w23);
        psi = member(w23, -32560, 30, 14, 12, 14);
        psi->level = 5;
        psi->psp = psi->max_psp = 20;
        psi->stats[2] = 20;
        psi->spells[0] = 144; /* INERTIAL BARRIER */
        psi->nspells = 1;
        assert(gpl_world_add_object(w23, -32560, 3, 3, 0));
        assert(gpl_world_add_object(w23, -2058, 12, 12, 0));
        p1[0] = -32560;
        f1[0] = -2058;
        c23 = gpl_combat_create(a, w23);
        assert(c23);
        assert(gpl_combat_begin(c23, p1, 1, f1, 1) == 1);
        cp = actor_by_object(c23, -32560);
        foe = actor_by_object(c23, -2058);
        assert(cp && foe);
        /* move the foe out of reach so the rounds are quiet */
        {
            gpl_object *o = gpl_world_find_object(w23, -2058);
            assert(o);
            o->x = 12;
            o->y = 12;
        }
        set_current(c23, -32560);
        c23->rng = 1; /* power check 47 <= 85 */
        assert(gpl_combat_cast(c23, 144, -32560) == 1);
        assert(cp->psp == 13);
        assert(cp->neffects == 1);
        assert(cp->effects[0].psp_upkeep == 5);
        r0 = gpl_combat_round(c23);
        while (gpl_combat_round(c23) == r0)
            gpl_combat_end_turn(c23);
        assert(cp->psp == 8);
        r0 = gpl_combat_round(c23);
        while (gpl_combat_round(c23) == r0)
            gpl_combat_end_turn(c23);
        assert(cp->psp == 3);
        r0 = gpl_combat_round(c23);
        while (gpl_combat_round(c23) == r0)
            gpl_combat_end_turn(c23);
        assert(cp->psp == 3); /* cannot pay the 5, the power lapses */
        assert(cp->neffects == 0);
        for (j = 0; j < gpl_combat_log_count(c23); j++)
            if (strstr(gpl_combat_log_line(c23, j), "lapses."))
                found = 1;
        assert(found);
        assert(w23->party[0].psp == 3);
    }


    /* power check failure: Con 1 gives a score of 1 (5%), seed 1 rolls 47,
     * so the power fails and half the initial cost is spent */
    {
        gpl_world *w24 = gpl_world_create(a, 16, 16);
        gpl_combat *c24;
        gpl_party_member *psi;
        int32_t p1[1], f1[1];
        combatant *cp, *foe;
        int hp, j, found = 0;
        assert(w24);
        psi = member(w24, -32570, 30, 14, 12, 14);
        psi->level = 5;
        psi->spells[0] = 139; /* DETONATE */
        psi->nspells = 1;
        assert(gpl_world_add_object(w24, -32570, 3, 3, 0));
        assert(gpl_world_add_object(w24, -2059, 8, 3, 0));
        p1[0] = -32570;
        f1[0] = -2059;
        c24 = gpl_combat_create(a, w24);
        assert(c24);
        assert(gpl_combat_begin(c24, p1, 1, f1, 1) == 1);
        cp = actor_by_object(c24, -32570);
        foe = actor_by_object(c24, -2059);
        assert(cp && foe);
        foe->hp = foe->max_hp = 100;
        hp = foe->hp;
        /* A power score of 1 (5%) fails on any roll above 5. With the game's
         * RNG (a 32-bit LCG, value = top 16 bits, die = value*N/32768+1) the
         * first draw sits in 1639..3276 for 2% of the seeds and then only
         * ~3 draws in 1000 can clear it, so pin the seed that does. */
        memset(cp->stats, 0, sizeof(cp->stats));
        cp->psp = cp->max_psp = 27;
        set_current(c24, -32570);
        c24->rng = 133; /* d100 -> 76, above the 5% chance */
        assert(gpl_combat_cast(c24, 139, -2059) == 1); /* attempt used turn */
        assert(cp->psp == 18); /* half of the 18-point cost */
        assert(foe->hp == hp);
        assert(cp->attacks_left == 0);
        for (j = 0; j < gpl_combat_log_count(c24); j++)
            if (strstr(gpl_combat_log_line(c24, j), "fails to manifest"))
                found = 1;
        assert(found);
    }


    /* Enhanced Strength: +6 Str from 18 costs 12 PSP, upkeep 6/round, and
     * the effective Strength is 24 while it lasts */
    {
        gpl_world *w25 = gpl_world_create(a, 16, 16);
        gpl_combat *c25;
        gpl_party_member *psi;
        int32_t p1[1], f1[1];
        combatant *cp, *foe;
        int r0;
        assert(w25);
        psi = member(w25, -32580, 30, 14, 18, 14);
        psi->level = 5;
        psi->psp = psi->max_psp = 30;
        psi->stats[4] = 20; /* Wis 20: power score 17 */
        psi->spells[0] = 154; /* ENHANCED STRENGTH */
        psi->nspells = 1;
        assert(gpl_world_add_object(w25, -32580, 3, 3, 0));
        assert(gpl_world_add_object(w25, -2060, 12, 12, 0));
        p1[0] = -32580;
        f1[0] = -2060;
        c25 = gpl_combat_create(a, w25);
        assert(c25);
        assert(gpl_combat_begin(c25, p1, 1, f1, 1) == 1);
        cp = actor_by_object(c25, -32580);
        foe = actor_by_object(c25, -2060);
        assert(cp && foe);
        set_current(c25, -32580);
        c25->rng = 1; /* power check 47 <= 85 */
        assert(gpl_combat_cast(c25, 154, -32580) == 1);
        assert(cp->psp == 18); /* 6 added points x 2 */
        assert(cp->neffects == 1);
        assert(cp->effects[0].str_set == 24);
        assert(cp->effects[0].psp_upkeep == 6);
        assert(gpl_combat_effective_str(c25, -32580) == 24);
        r0 = gpl_combat_round(c25);
        while (gpl_combat_round(c25) == r0)
            gpl_combat_end_turn(c25);
        assert(cp->psp == 12);
        r0 = gpl_combat_round(c25);
        while (gpl_combat_round(c25) == r0)
            gpl_combat_end_turn(c25);
        assert(cp->psp == 6);
        r0 = gpl_combat_round(c25);
        while (gpl_combat_round(c25) == r0)
            gpl_combat_end_turn(c25);
        assert(cp->psp == 0);
        r0 = gpl_combat_round(c25);
        while (gpl_combat_round(c25) == r0)
            gpl_combat_end_turn(c25);
        assert(cp->psp == 0);
        assert(cp->neffects == 0);
        assert(gpl_combat_effective_str(c25, -32580) == 18);
    }


    /* Mass Domination: one domination cost per subject (6 for level 1,
     * 22 for level 12), and each charmed victim keeps its own upkeep */
    {
        gpl_world *w26 = gpl_world_create(a, 16, 16);
        gpl_combat *c26;
        gpl_party_member *psi;
        int32_t p1[1], f2[2];
        combatant *cp, *a1, *b1;
        assert(w26);
        psi = member(w26, -32590, 30, 14, 12, 14);
        psi->level = 5;
        psi->psp = psi->max_psp = 60;
        psi->stats[4] = 20; /* Mass Domination: Wis -6 -> score 14 */
        psi->spells[0] = 160;
        psi->nspells = 1;
        assert(gpl_world_add_object(w26, -32590, 3, 3, 0));
        assert(gpl_world_add_object(w26, -2062, 8, 3, 0));
        assert(gpl_world_add_object(w26, -2063, 8, 5, 0));
        p1[0] = -32590;
        f2[0] = -2062;
        f2[1] = -2063;
        c26 = gpl_combat_create(a, w26);
        assert(c26);
        assert(gpl_combat_begin(c26, p1, 1, f2, 2) == 1);
        cp = actor_by_object(c26, -32590);
        a1 = actor_by_object(c26, -2062);
        b1 = actor_by_object(c26, -2063);
        assert(cp && a1 && b1);
        a1->level = 12;
        b1->level = 1;
        /* Both saves must fail or the charm cannot apply: a save value of
         * 0 cannot be reached by any adjusted d20. */
        /* Under "reach the save value" a low value is the HARD save: 21
         * cannot be reached by any adjusted d20, so the charm lands. */
        a1->saves[DS_SAVE_SPELL] = 21;
        b1->saves[DS_SAVE_SPELL] = 21;
        set_current(c26, -32590);
        c26->rng = 10; /* d20 draws 3, 19, 7: mid-range, no specials */
        assert(gpl_combat_cast(c26, 160, -2062) == 1);
        assert(cp->psp == 32); /* 60 - (22 + 6) */
        assert(a1->side == 0 && b1->side == 0);
        assert(a1->effects[0].psp_upkeep == 11);
        assert(b1->effects[0].psp_upkeep == 3);
        assert(gpl_combat_result_of(c26) == COMBAT_VICTORY);
    }

    /* Superior Invisibility: 6 PSP per creature hidden from, 5/round */
    {
        gpl_world *w27 = gpl_world_create(a, 16, 16);
        gpl_combat *c27;
        gpl_party_member *psi;
        int32_t p1[1], f2[2];
        combatant *cp, *a1, *b1;
        int r0;
        assert(w27);
        psi = member(w27, -32600, 30, 14, 12, 14);
        psi->level = 5;
        psi->psp = psi->max_psp = 60;
        psi->stats[3] = 20; /* Superior Invisibility: Int -5 -> score 15 */
        psi->spells[0] = 162;
        psi->nspells = 1;
        assert(gpl_world_add_object(w27, -32600, 3, 3, 0));
        assert(gpl_world_add_object(w27, -2064, 9, 3, 0));
        assert(gpl_world_add_object(w27, -2065, 9, 5, 0));
        p1[0] = -32600;
        f2[0] = -2064;
        f2[1] = -2065;
        c27 = gpl_combat_create(a, w27);
        assert(c27);
        assert(gpl_combat_begin(c27, p1, 1, f2, 2) == 1);
        cp = actor_by_object(c27, -32600);
        a1 = actor_by_object(c27, -2064);
        b1 = actor_by_object(c27, -2065);
        assert(cp && a1 && b1);
        set_current(c27, -32600);
        c27->rng = 1; /* power check 47 <= 75 */
        assert(gpl_combat_cast(c27, 162, -32600) == 1);
        assert(cp->psp == 48); /* 60 - 6 x 2 creatures */
        assert(cp->neffects == 1);
        assert(cp->effects[0].flags & DS_EFFECT_INVISIBLE);
        assert(cp->effects[0].psp_upkeep == 5);
        r0 = gpl_combat_round(c27);
        while (gpl_combat_round(c27) == r0)
            gpl_combat_end_turn(c27);
        assert(cp->psp == 43);
    }


    /* Lend Health transfers HP to an ally, leaving the caster at least one */
    {
        gpl_world *w28 = gpl_world_create(a, 16, 16);
        gpl_combat *c28;
        gpl_party_member *caster, *ally;
        int32_t p2[2], f1[1];
        combatant *cc, *ca, *foe;
        int j, healed = 0;
        assert(w28);
        caster = member(w28, -32610, 20, 14, 12, 14);
        caster->level = 5;
        caster->max_hp = 30;
        caster->psp = caster->max_psp = 20;
        caster->stats[2] = 20;
        caster->spells[0] = 157; /* LEND HEALTH */
        caster->nspells = 1;
        ally = member(w28, -32611, 5, 14, 12, 14);
        ally->max_hp = 20;
        assert(gpl_world_add_object(w28, -32610, 3, 3, 0));
        assert(gpl_world_add_object(w28, -32611, 3, 4, 0));
        assert(gpl_world_add_object(w28, -2066, 8, 3, 0));
        p2[0] = -32610;
        p2[1] = -32611;
        f1[0] = -2066;
        c28 = gpl_combat_create(a, w28);
        assert(c28);
        assert(gpl_combat_begin(c28, p2, 2, f1, 1) == 1);
        cc = actor_by_object(c28, -32610);
        ca = actor_by_object(c28, -32611);
        foe = actor_by_object(c28, -2066);
        assert(cc && ca && foe);
        assert(cc->hp == 20 && cc->max_hp == 30);
        assert(ca->hp == 5 && ca->max_hp == 20);
        set_current(c28, -32610);
        c28->rng = 1; /* power check 47 <= 95 */
        assert(gpl_combat_cast(c28, 157, -32611) == 1);
        assert(cc->hp == 5);   /* 15 transferred: 20 -> 5 */
        assert(ca->hp == 20);
        assert(cc->psp == 16); /* cost 4 */
        for (j = 0; j < gpl_combat_event_count(c28); j++) {
            const combat_event *e = gpl_combat_event_at(c28, j);
            if (e && e->type == COMBAT_EV_HEAL && e->target == -32611) {
                healed = 1;
                assert(e->amount == 15);
            }
        }
        assert(healed);
        /* at 1 HP the caster cannot lend */
        cc->hp = 1;
        ca->hp = 5;
        assert(gpl_combat_cast(c28, 157, -32611) == 0);
        assert(cc->psp == 16);
    }


    /* multi-class: cleric/preserver keeps separate slot pools and uses the
     * class level for each spell */
    {
        gpl_world *w29 = gpl_world_create(a, 16, 16);
        gpl_combat *c29;
        gpl_party_member *mage;
        int32_t p1[1], f1[1];
        combatant *cm, *foe;
        assert(w29);
        mage = member(w29, -32620, 30, 14, 12, 14);
        mage->classes[0] = 1;  /* cleric */
        mage->levels[0] = 5;
        mage->classes[1] = 11; /* preserver */
        mage->levels[1] = 5;
        mage->nclasses = 2;
        mage->spell_known[27] = 0x08; /* FIREBALL (28) */
        mage->spell_known[86] = 0x08; /* cleric HOLD PERSON (87) */
        assert(gpl_world_add_object(w29, -32620, 3, 3, 0));
        assert(gpl_world_add_object(w29, -2067, 8, 3, 0));
        p1[0] = -32620;
        f1[0] = -2067;
        c29 = gpl_combat_create(a, w29);
        assert(c29);
        assert(gpl_combat_begin(c29, p1, 1, f1, 1) == 1);
        cm = actor_by_object(c29, -32620);
        foe = actor_by_object(c29, -2067);
        assert(cm && foe);
        assert(cm->ncasters == 2);
        assert(gpl_combat_spell_caster_level(c29, -32620, 28) == 5);
        assert(gpl_combat_spell_caster_level(c29, -32620, 87) == 5);
        foe->hp = foe->max_hp = 100;
        foe->saves[DS_SAVE_PARALYZATION] = 21; /* cannot save */
        set_current(c29, -32620);
        assert(gpl_combat_cast(c29, 28, -2067) == 1);
        assert(cm->class_slots_used[1][3] == 1); /* preserver 3rd */
        assert(cm->class_slots_used[0][2] == 0); /* cleric 2nd untouched */
        assert(gpl_combat_cast(c29, 87, -2067) == 1);
        assert(cm->class_slots_used[0][2] == 1); /* cleric 2nd */
    }


    /* ranged attack: the readied missile weapon fires at map-tile range,
     * and the melee weapon is still used when adjacent */
    {
        gpl_world *w30 = gpl_world_create(a, 16, 32);
        gpl_combat *c30;
        gpl_party_member *archer;
        ds1_items *items;
        gpl_object *foe_obj;
        int32_t p1[1], f1[1];
        combatant *ca, *foe;
        int j, ranged = 0, attacks = 0, hp0;
        assert(w30);
        items = (ds1_items *)engine_arena_alloc(a, sizeof(*items), 8);
        assert(items);
        memset(items, 0, sizeof(*items));
        items->nhandles = 1;
        items->handle[0].type = DS1_OBJ_ITEM;
        items->handle[0].index = 0;
        items->nitems = 2;
        items->item[0].id = -1;
        items->item[0].item_index = 0;
        items->item[0].next = 1;
        items->item[1].id = -2;
        items->item[1].item_index = 1;
        items->item[1].next = DS1_HANDLE_NONE;
        items->nit1r = 2;
        items->it1r[0].class_bits = 1; /* melee 1d8 */
        items->it1r[0].dice = 1;
        items->it1r[0].sides = 8;
        items->it1r[1].class_bits = 2; /* missile 1d4, range 15 tiles */
        items->it1r[1].dice = 1;
        items->it1r[1].sides = 4;
        items->it1r[1].range = 15;
        archer = member(w30, -32630, 30, 10, 12, 14);
        archer->level = 5;
        archer->combat[DS1_COMBAT_WEAPONS] = 0;
        assert(gpl_world_add_object(w30, -32630, 1, 1, 0));
        foe_obj = gpl_world_add_object(w30, -2068, 10, 1, 0);
        assert(foe_obj);
        p1[0] = -32630;
        f1[0] = -2068;
        c30 = gpl_combat_create(a, w30);
        assert(c30);
        gpl_combat_set_items(c30, items);
        assert(gpl_combat_begin(c30, p1, 1, f1, 1) == 1);
        ca = actor_by_object(c30, -32630);
        foe = actor_by_object(c30, -2068);
        assert(ca && foe);
        assert(ca->weapon_sides == 8);
        assert(ca->missile_sides == 4 && ca->missile_range == 15);
        foe->ac = 20; /* always hit */
        foe->hp = foe->max_hp = 100;
        set_current(c30, -32630);
        ca->attacks_left = 1;
        hp0 = foe->hp;
        assert(gpl_combat_attack(c30, -2068) == 1);
        assert(foe->hp < hp0 && hp0 - foe->hp <= 4);
        for (j = 0; j < gpl_combat_event_count(c30); j++) {
            const combat_event *e = gpl_combat_event_at(c30, j);
            if (e && e->type == COMBAT_EV_RANGED)
                ranged = 1;
        }
        assert(ranged);
        /* out of range: 29 tiles against a 15-tile bow */
        foe_obj->x = 30;
        ca->attacks_left = 1;
        assert(gpl_combat_attack(c30, -2068) == 0);
        /* adjacent: the melee weapon is used */
        foe_obj->x = 2;
        ca->attacks_left = 1;
        gpl_combat_events_clear(c30);
        assert(gpl_combat_attack(c30, -2068) == 1);
        for (j = 0; j < gpl_combat_event_count(c30); j++) {
            const combat_event *e = gpl_combat_event_at(c30, j);
            if (e && e->type == COMBAT_EV_ATTACK)
                attacks = 1;
        }
        assert(attacks);
    }

    /* Missile ammo, thrown weapons and the per-weapon rate column */
    {
        gpl_world *w = gpl_world_create(a, 16, 32);
        gpl_combat *c;
        gpl_party_member *archer;
        ds1_items *items;
        int32_t p1[1], f1[1];
        combatant *ca, *foe;
        assert(w);
        items = (ds1_items *)engine_arena_alloc(a, sizeof(*items), 8);
        assert(items);
        memset(items, 0, sizeof(*items));
        /* handle 0 = weapon chain (bow); handle 1 = pack (arrows x2) */
        items->nhandles = 2;
        items->handle[0].type = DS1_OBJ_ITEM;
        items->handle[0].index = 0;
        items->handle[1].type = DS1_OBJ_ITEM;
        items->handle[1].index = 2;
        items->nitems = 3;
        items->item[0].id = -1;           /* bow */
        items->item[0].item_index = 0;
        items->item[0].next = DS1_HANDLE_NONE;
        items->item[2].id = -3;           /* arrows, a stack of 2 */
        items->item[2].item_index = 2;
        items->item[2].quantity = 2;
        items->item[2].next = DS1_HANDLE_NONE;
        items->nit1r = 3;
        items->it1r[0].class_bits = 2;    /* bow: missile only */
        items->it1r[0].dice = 1;
        items->it1r[0].sides = 6;
        items->it1r[0].range = 15;
        items->it1r[0].attacks = 2;       /* two shots per round */
        items->it1r[1].class_bits = 1;    /* (unused) */
        items->it1r[1].sides = 4;
        items->it1r[2].class_bits = 8;    /* ammo */
        items->it1r[2].sides = 1;
        archer = member(w, -32660, 30, 10, 12, 14);
        archer->level = 1;
        archer->combat[DS1_COMBAT_WEAPONS] = 0;
        archer->combat[DS1_COMBAT_PACK] = 1;
        assert(gpl_world_add_object(w, -32660, 1, 1, 0));
        assert(gpl_world_add_object(w, -2070, 10, 1, 0));
        p1[0] = -32660;
        f1[0] = -2070;
        c = gpl_combat_create(a, w);
        assert(c);
        gpl_combat_set_items(c, items);
        assert(gpl_combat_begin(c, p1, 1, f1, 1) == 1);
        ca = actor_by_object(c, -32660);
        foe = actor_by_object(c, -2070);
        assert(ca && foe);
        /* bow: no melee, missile-only -> its own 2/round column arms */
        assert(ca->weapon_sides == 0);
        assert(ca->missile_sides == 6 && ca->missile_range == 15);
        assert(ca->missile_attacks == 2);
        assert(ca->missile_ammo_left == 2);          /* arrows in the pack */
        assert(ca->attacks_num == 2 && ca->attacks_den == 1);
        foe->ac = 20;                                 /* always hit */
        foe->hp = foe->max_hp = 100;
        set_current(c, -32660);
        ca->attacks_left = 2;
        assert(gpl_combat_attack(c, -2070) == 1);
        assert(ca->missile_ammo_left == 1);
        assert(gpl_combat_attack(c, -2070) == 1);
        assert(ca->missile_ammo_left == 0);
        /* out of arrows: cannot fire, though a turn attack remains */
        ca->attacks_left = 1;
        assert(gpl_combat_attack(c, -2070) == 0);
        assert(ca->missile_ammo_left == 0);
    }

    /* Thrown weapon: a javelin consumes its own stack */
    {
        gpl_world *w = gpl_world_create(a, 16, 32);
        gpl_combat *c;
        gpl_party_member *thrower;
        ds1_items *items;
        int32_t p1[1], f1[1];
        combatant *ca, *foe;
        assert(w);
        items = (ds1_items *)engine_arena_alloc(a, sizeof(*items), 8);
        assert(items);
        memset(items, 0, sizeof(*items));
        items->nhandles = 1;
        items->handle[0].type = DS1_OBJ_ITEM;
        items->handle[0].index = 0;
        items->nitems = 1;
        items->item[0].id = -1;
        items->item[0].item_index = 0;
        items->item[0].quantity = 2;      /* two javelins */
        items->item[0].next = DS1_HANDLE_NONE;
        items->nit1r = 1;
        items->it1r[0].class_bits = 2 | 0x10; /* missile + thrown */
        items->it1r[0].dice = 1;
        items->it1r[0].sides = 6;
        items->it1r[0].range = 6;
        thrower = member(w, -32661, 30, 10, 14, 12);
        thrower->combat[DS1_COMBAT_WEAPONS] = 0;
        assert(gpl_world_add_object(w, -32661, 1, 1, 0));
        assert(gpl_world_add_object(w, -2071, 5, 1, 0));
        p1[0] = -32661;
        f1[0] = -2071;
        c = gpl_combat_create(a, w);
        assert(c);
        gpl_combat_set_items(c, items);
        assert(gpl_combat_begin(c, p1, 1, f1, 1) == 1);
        ca = actor_by_object(c, -32661);
        foe = actor_by_object(c, -2071);
        assert(ca && foe);
        assert(ca->missile_thrown == 1);
        assert(ca->missile_ammo_left == 2);
        foe->ac = 20;
        foe->hp = foe->max_hp = 100;
        set_current(c, -32661);
        ca->attacks_left = 1;
        assert(gpl_combat_attack(c, -2071) == 1);
        assert(ca->missile_ammo_left == 1);
        ca->attacks_left = 1;
        assert(gpl_combat_attack(c, -2071) == 1);
        assert(ca->missile_ammo_left == 0);
        ca->attacks_left = 1;
        assert(gpl_combat_attack(c, -2071) == 0); /* no javelins left */
    }


    /* Deflection: small projectiles miss the protected target */
    {
        gpl_world *w31 = gpl_world_create(a, 16, 16);
        gpl_combat *c31;
        gpl_party_member *priest;
        int32_t p1[1], f1[1];
        combatant *cp, *foe;
        int hp;
        assert(w31);
        priest = member(w31, -32640, 30, 14, 12, 14);
        priest->level = 5;
        priest->spells[0] = 130; /* DEFLECTION */
        priest->nspells = 1;
        assert(gpl_world_add_object(w31, -32640, 1, 1, 0));
        assert(gpl_world_add_object(w31, -2069, 10, 1, 0));
        p1[0] = -32640;
        f1[0] = -2069;
        c31 = gpl_combat_create(a, w31);
        assert(c31);
        assert(gpl_combat_begin(c31, p1, 1, f1, 1) == 1);
        cp = actor_by_object(c31, -32640);
        foe = actor_by_object(c31, -2069);
        assert(cp && foe);
        set_current(c31, -32640);
        assert(gpl_combat_cast(c31, 130, -32640) == 1);
        assert(cp->effects[0].deflect_missiles == 1);
        foe->missile_range = 15;
        foe->missile_dice = 1;
        foe->missile_sides = 6;
        set_current(c31, -2069);
        foe->attacks_left = 1;
        hp = cp->hp;
        assert(gpl_combat_attack(c31, -32640) == 1); /* shot is deflected */
        assert(cp->hp == hp);
    }


    /* Flesh Armor: the power-check roll chooses the AC (seed 21 -> AC 9,
     * seed 8 -> AC 3, after the ten duration dice) */
    {
        gpl_world *w32 = gpl_world_create(a, 16, 16);
        gpl_combat *c32;
        gpl_party_member *psi;
        int32_t p1[1], f1[1];
        combatant *cp, *foe;
        assert(w32);
        psi = member(w32, -32650, 30, 14, 12, 14);
        psi->level = 5;
        psi->psp = psi->max_psp = 20;
        psi->stats[2] = 20; /* Con -3 -> power score 17 */
        psi->spells[0] = 155; /* FLESH ARMOR */
        psi->nspells = 1;
        assert(gpl_world_add_object(w32, -32650, 3, 3, 0));
        assert(gpl_world_add_object(w32, -2070, 8, 3, 0));
        p1[0] = -32650;
        f1[0] = -2070;
        c32 = gpl_combat_create(a, w32);
        assert(c32);
        assert(gpl_combat_begin(c32, p1, 1, f1, 1) == 1);
        cp = actor_by_object(c32, -32650);
        foe = actor_by_object(c32, -2070);
        assert(cp && foe);
        set_current(c32, -32650);
        /* FLESH ARMOR draws its duration first (a d1 per level on top of
         * the 4-per-level point term), then rolls the AC d20. Seed 3:
         * duration draws, then d20 20 -> AC 3. */
        c32->rng = 3;
        assert(gpl_combat_cast(c32, 155, -32650) == 1);
        assert(cp->psp == 12);
        assert(cp->effects[0].ac_set == 3);
        assert(gpl_combat_effective_ac(c32, -32650) == 3);
        /* the second cast draws more duration dice (the first effect
         * lowers the effective AC, not the caster's level) */
        c32->rng = 3;
        assert(gpl_combat_cast(c32, 155, -32650) == 1);
        assert(cp->psp == 4);
        assert(cp->effects[1].ac_set == 3);
        assert(gpl_combat_effective_ac(c32, -32650) == 3);
    }


    /* Cell Adjustment: the engine handler is a flat 2 HP heal */
    {
        gpl_world *w33 = gpl_world_create(a, 16, 16);
        gpl_combat *c33;
        gpl_party_member *psi, *ally;
        int32_t p2[2], f1[1];
        combatant *cp, *ca, *foe;
        assert(w33);
        psi = member(w33, -32660, 20, 14, 12, 14);
        psi->level = 5;
        psi->max_hp = 30;
        psi->psp = psi->max_psp = 20;
        psi->stats[2] = 20;
        psi->spells[0] = 152; /* CELL ADJUSTMENT */
        psi->nspells = 1;
        ally = member(w33, -32661, 5, 14, 12, 14);
        ally->max_hp = 20;
        assert(gpl_world_add_object(w33, -32660, 3, 3, 0));
        assert(gpl_world_add_object(w33, -32661, 3, 4, 0));
        assert(gpl_world_add_object(w33, -2071, 8, 3, 0));
        p2[0] = -32660;
        p2[1] = -32661;
        f1[0] = -2071;
        c33 = gpl_combat_create(a, w33);
        assert(c33);
        assert(gpl_combat_begin(c33, p2, 2, f1, 1) == 1);
        cp = actor_by_object(c33, -32660);
        ca = actor_by_object(c33, -32661);
        foe = actor_by_object(c33, -2071);
        assert(cp && ca && foe);
        set_current(c33, -32660);
        c33->rng = 1; /* power check 47 <= 85 */
        assert(gpl_combat_cast(c33, 152, -32661) == 1);
        assert(ca->hp == 7); /* exactly +2 */
        assert(cp->psp == 15); /* cost 5 */
    }


    /* Psionic Blast: a fifth of the target's maximum hit points, and the
     * original skips the hit when it would reach zero, so it never kills. */
    {
        gpl_world *w35 = gpl_world_create(a, 16, 16);
        gpl_combat *c35;
        gpl_party_member *psi;
        int32_t p1[1], f1[1];
        combatant *cp, *foe;
        assert(w35);
        psi = member(w35, -32670, 20, 14, 12, 14);
        psi->level = 5;
        psi->max_hp = 30;
        psi->psp = psi->max_psp = 30;
        psi->stats[4] = 20; /* Wisdom drives the power check */
        psi->spells[0] = 170; /* PSIONIC BLAST */
        psi->nspells = 1;
        assert(gpl_world_add_object(w35, -32670, 3, 3, 0));
        assert(gpl_world_add_object(w35, -2071, 6, 3, 0));
        p1[0] = -32670;
        f1[0] = -2071;
        c35 = gpl_combat_create(a, w35);
        assert(c35);
        assert(gpl_combat_begin(c35, p1, 1, f1, 1) == 1);
        cp = actor_by_object(c35, -32670);
        foe = actor_by_object(c35, -2071);
        assert(cp && foe);
        set_current(c35, -32670);
        foe->max_hp = 50;
        foe->hp = 50;
        c35->rng = 1; /* power check passes (d100 2 <= 85) */
        assert(gpl_combat_cast(c35, 170, -2071) == 1);
        assert(foe->hp == 40); /* 50 * 2 / 10 = 10 */
        assert(cp->psp == 20); /* cost 10 */

        /* At 10 hit points the same loss would reach zero: no damage. */
        foe->hp = 10;
        c35->current = cp - c35->actors;
        cp->attacks_left = 1;
        cp->attacked = 0;
        c35->rng = 1; /* the second cast draws its own power check */
        assert(gpl_combat_cast(c35, 170, -2071) == 1);
        assert(foe->hp == 10);
        assert(cp->psp == 10);
    }


    /* Guard / Wait: the stance menu the original opens when a click yields
     * neither a move nor an attack. Guard is +2 AC until the next turn and
     * ends the turn; wait moves the actor to the end of the round. */
    {
        gpl_world *w36 = gpl_world_create(a, 16, 16);
        gpl_combat *c36;
        gpl_party_member *pm;
        int32_t party[1], f1[1];
        combatant *me, *foe;
        int ac_before, i, found, round_before;
        assert(w36);
        pm = member(w36, -32680, 20, 14, 12, 14);
        assert(pm);
        assert(gpl_world_add_object(w36, -32680, 2, 3, 0));
        assert(gpl_world_add_object(w36, -2071, 8, 8, 0));
        party[0] = -32680;
        f1[0] = -2071;
        c36 = gpl_combat_create(a, w36);
        assert(c36);
        assert(gpl_combat_begin(c36, party, 1, f1, 1) == 1);
        me = actor_by_object(c36, -32680);
        foe = actor_by_object(c36, -2071);
        assert(me && foe);

        /* pin the order (initiative is rolled), party actor first */
        c36->order[0] = (int)(me - c36->actors);
        c36->order[1] = (int)(foe - c36->actors);
        c36->turn_pos = 0;
        c36->current = c36->order[0];
        assert(gpl_combat_is_party_turn(c36));

        ac_before = gpl_combat_effective_ac(c36, -32680);
        assert(gpl_combat_guard(c36) == 1);
        assert(me->mode == COMBAT_MODE_GUARD);
        assert(gpl_combat_effective_ac(c36, -32680) == ac_before - 2);
        assert(!gpl_combat_is_party_turn(c36)); /* the turn moved on */
        found = 0;
        for (i = 0; i < gpl_combat_log_count(c36); i++)
            if (strstr(gpl_combat_log_line(c36, i), "guards."))
                found = 1;
        assert(found);

        /* the stance is per actor, not per side */
        assert(foe->mode == COMBAT_MODE_NONE);
        assert(gpl_combat_effective_ac(c36, -2071) != ac_before - 2);

        /* Wait: the waiter leaves the round's order position. WAIT reads
         * the SLOT at the cursor, not the actor index; the actors that took
         * part in the guard above are all out of turn now, so rewind the
         * whole round (order, cursor and eligibility) to slot 0. */
        {
            int slot, n = c36->nactors;
            foe->mode = COMBAT_MODE_NONE;
            for (slot = 0; slot < n; slot++)
                c36->order[slot] = slot;
            me->mode = COMBAT_MODE_NONE;
            me->moved = 0;
            me->attacks_left = 1;
            me->attacked = 0;
            c36->turn_pos = 0;
            c36->current = 0;
            round_before = gpl_combat_round(c36);
            assert(gpl_combat_wait(c36) == 1);
            assert(me->mode == COMBAT_MODE_WAIT);
        }
        found = 0;
        for (i = 0; i < gpl_combat_log_count(c36); i++)
            if (strstr(gpl_combat_log_line(c36, i), "waits."))
                found = 1;
        assert(found);
    }


    /* WAIT when the waiter is NOT last (the case the batch flagged): with a
     * 3-actor order and the waiter at slot 1, wait moves the waiter to the
     * end but the turn must advance to the actor that slid into slot 1 -- it
     * must not re-arm the waiter nor skip the next actor. The waiter then
     * still acts last this round. */
    {
        gpl_world *w37 = gpl_world_create(a, 16, 16);
        gpl_combat *c37;
        int32_t party[2], f1[1];
        combatant *a0, *a1, *a2;
        int idx0, idx1, idx2;
        assert(w37);
        assert(member(w37, -32700, 20, 14, 16, 14));
        assert(member(w37, -32701, 20, 14, 16, 14));
        assert(gpl_world_add_object(w37, -32700, 2, 2, 0));
        assert(gpl_world_add_object(w37, -32701, 2, 4, 0));
        assert(gpl_world_add_object(w37, -2075, 8, 8, 0));
        party[0] = -32700;
        party[1] = -32701;
        f1[0] = -2075;
        c37 = gpl_combat_create(a, w37);
        assert(c37);
        assert(gpl_combat_begin(c37, party, 2, f1, 1) == 1);
        a0 = actor_by_object(c37, -32700);
        a1 = actor_by_object(c37, -32701);
        a2 = actor_by_object(c37, -2075);
        assert(a0 && a1 && a2 && c37->nactors == 3);
        idx0 = (int)(a0 - c37->actors);
        idx1 = (int)(a1 - c37->actors);
        idx2 = (int)(a2 - c37->actors);
        /* pin order [a0, a1(waiter), a2] and start on the waiter */
        c37->order[0] = idx0;
        c37->order[1] = idx1;
        c37->order[2] = idx2;
        set_current(c37, -32701);
        assert(c37->turn_pos == 1);
        assert(gpl_combat_is_party_turn(c37));
        assert(gpl_combat_wait(c37) == 1);
        /* waiter moved to the last slot, still alive, not current */
        assert(c37->order[2] == idx1);
        assert(c37->order[0] == idx0 && c37->order[1] == idx2);
        /* the waiter was at slot 1; after the reshuffle slot 1 holds a2, and
         * end_turn (run inside wait) advances to it. */
        assert(c37->current == idx2);
        assert(a1->mode == COMBAT_MODE_WAIT);
        /* a2 ends its turn -> the waiter (now last) is up, same round */
        gpl_combat_end_turn(c37);
        assert(c37->current == idx1); /* the waiter acts last, same round */
        /* and the waiter, once done, wraps the round: new_round rerolls
         * initiative, so whoever is current is a live actor (order changed) */
        gpl_combat_end_turn(c37);
        assert(c37->current >= 0 && c37->current < c37->nactors);
        assert(c37->actors[c37->current].alive);
    }


    /* area geometry: fireball is an 8-tile sphere around its centre, so a
     * second foe 20 tiles away is untouched */
    {
        gpl_world *w34 = gpl_world_create(a, 32, 32);
        gpl_combat *c34;
        gpl_party_member *mage;
        int32_t p1[1], f2[2];
        combatant *cm, *a1, *b1;
        assert(w34);
        mage = member(w34, -32670, 30, 14, 12, 14);
        mage->level = 5;
        mage->spells[0] = 28; /* FIREBALL */
        mage->nspells = 1;
        assert(gpl_world_add_object(w34, -32670, 1, 1, 0));
        assert(gpl_world_add_object(w34, -2072, 10, 10, 0));
        assert(gpl_world_add_object(w34, -2073, 30, 10, 0));
        p1[0] = -32670;
        f2[0] = -2072;
        f2[1] = -2073;
        c34 = gpl_combat_create(a, w34);
        assert(c34);
        assert(gpl_combat_begin(c34, p1, 1, f2, 2) == 1);
        cm = actor_by_object(c34, -32670);
        a1 = actor_by_object(c34, -2072);
        b1 = actor_by_object(c34, -2073);
        assert(cm && a1 && b1);
        a1->hp = a1->max_hp = 100;
        b1->hp = b1->max_hp = 100;
        set_current(c34, -32670);
        assert(gpl_combat_cast(c34, 28, -2072) == 1);
        assert(a1->hp < 100);
        assert(b1->hp == 100); /* outside the 8-tile radius */
    }

    assert(gpl_combat_begin(NULL, party, 2, foes, 2) == -1);
    assert(gpl_combat_begin(c, NULL, 2, foes, 2) == -1);
    assert(gpl_combat_begin(c, party, 0, NULL, 0) == -1);
    assert(gpl_combat_begin(c, party, -1, foes, 2) == -1);
    assert(gpl_combat_begin(c, party, 2, foes, 0) == 1); /* fresh fight */

    assert(gpl_combat_create(NULL, w) == NULL);

    /* Minor Malison (0x2d): the rule table now implements it; a party mage
     * casts it and the effect lands with a +2 save-bonus entry. Slow (0x2f)
     * and Minor Spell Turning (0x2c) and Prayer (0x49) are implemented
     * rules too. The attack-rate halving is visible through the public
     * turn API: a slowed 2/1 actor gets one attack per turn. */
    {
        gpl_world *w14 = gpl_world_create(a, 16, 16);
        gpl_combat *c14;
        gpl_party_member *mage;
        int32_t p1[1], f1[1];
        combatant *cm, *foe;
        assert(w14);
        mage = member(w14, -32460, 20, 14, 12, 14);
        mage->level = 5;
        mage->spells[0] = 35; /* MINOR MALISON (target 1: a point spell) */
        mage->nspells = 1;
        assert(gpl_world_add_object(w14, -32460, 3, 3, 0));
        assert(gpl_world_add_object(w14, -2047, 6, 3, 0));
        p1[0] = -32460;
        f1[0] = -2047;
        c14 = gpl_combat_create(a, w14);
        assert(c14);
        assert(gpl_combat_begin(c14, p1, 1, f1, 1) == 1);
        cm = actor_by_object(c14, -32460);
        foe = actor_by_object(c14, -2047);
        assert(cm && foe);
        set_current(c14, -32460);
        assert(gpl_combat_cast(c14, 35, -2047) == 1);
        /* MINOR MALISON targets a point and covers an area, so the effect
         * lands on the ENEMY in it, not on the caster. */
        assert(foe->neffects == 1);
        assert(foe->effects[0].flags & DS_EFFECT_SAVE_PENALTY);
        assert(foe->effects[0].save_bonus == 2);
        (void)cm;
        assert(ds_spell_effect_implemented(44));
        assert(ds_spell_effect_implemented(45));
        assert(ds_spell_effect_implemented(47));
        assert(ds_spell_effect_implemented(73));
        assert(ds_spell_effect_rule(44)->block_spell_level == 3);
    }
    {
        gpl_world *w15 = gpl_world_create(a, 16, 16);
        gpl_combat *c15;
        gpl_party_member *mage;
        int32_t p1[1], f1[1];
        combatant *cm, *foe;
        assert(w15);
        mage = member(w15, -32470, 20, 14, 12, 14);
        mage->level = 5;
        mage->spells[0] = 38; /* SLOW */
        mage->nspells = 1;
        assert(gpl_world_add_object(w15, -32470, 3, 3, 0));
        assert(gpl_world_add_object(w15, -2048, 6, 3, 0));
        p1[0] = -32470;
        f1[0] = -2048;
        c15 = gpl_combat_create(a, w15);
        assert(c15);
        assert(gpl_combat_begin(c15, p1, 1, f1, 1) == 1);
        cm = actor_by_object(c15, -32470);
        foe = actor_by_object(c15, -2048);
        assert(cm && foe);
        foe->saves[DS_SAVE_SPELL] = 21; /* cannot save */
        set_current(c15, -32470);
        assert(gpl_combat_cast(c15, 38, -2048) == 1);
        assert(foe->neffects == 1);
        assert(foe->effects[0].flags & DS_EFFECT_SLOW);
        /* On the slowed foe's turn it is armed with half the rate: a 2/1
         * attacker gets a single attack where an unslowed one gets 2. */
        gpl_combat_set_attacks(foe, 2, 1);
        foe->attack_credit = 0;
        while (c15->current >= 0 && c15->actors[c15->current].object == -2048 &&
               c15->result == COMBAT_ONGOING)
            gpl_combat_end_turn(c15);
        while (c15->current >= 0 &&
               c15->actors[c15->current].object != -2048 &&
               c15->result == COMBAT_ONGOING)
            gpl_combat_end_turn(c15);
        if (c15->result == COMBAT_ONGOING &&
            c15->actors[c15->current].object == -2048) {
            assert(gpl_combat_attacks_left(c15) == 1);
        }
    }
    engine_arena_destroy(a);
    printf("test_combat: OK\n");
    return 0;
}
