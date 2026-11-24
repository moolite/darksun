/* engine/src/combat/combat.c — minimal deterministic combat.
 *
 * The arena encounter needs a real fight: initiative, movement, to-hit,
 * damage, death and victory/defeat. Everything here is native and uses the
 * world tile grid; the formulas are deliberately isolated (roll_attack,
 * roll_damage) so verified game tables can replace them later.
 */
#include "engine/combat.h"
#include "engine/rules.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define ENEMY_HP 12
#define ENEMY_AC 10
#define ENEMY_STR 14
#define ENEMY_DEX 12
#define ENEMY_LEVEL 1

static gpl_party_member *party_of(gpl_world *w, int32_t object)
{
    int i;
    if (!w)
        return NULL;
    for (i = 0; i < w->nparty; i++)
        if (w->party[i].object == object)
            return &w->party[i];
    return NULL;
}

static combatant *actor_of(gpl_combat *c, int32_t object)
{
    int i;
    if (!c)
        return NULL;
    for (i = 0; i < c->nactors; i++)
        if (c->actors[i].object == object)
            return &c->actors[i];
    return NULL;
}

static int stat_mod(int stat)
{
    return (stat - 10) / 2;
}

static int roll(gpl_combat *c, int sides)
{
    if (sides < 1)
        sides = 1;
    c->rng = c->rng * 0x015A4E35u + 1u;
    return (int)(((c->rng >> 16) & 0x7FFFu) % (uint32_t)sides) + 1;
}

static void logf(gpl_combat *c, const char *fmt, ...)
{
    va_list ap;
    if (!c || c->nlog >= COMBAT_MAX_LOG)
        return;
    va_start(ap, fmt);
    vsnprintf(c->log[c->nlog], COMBAT_LOG_LEN, fmt, ap);
    va_end(ap);
    c->nlog++;
}

static void event_push(gpl_combat *c, int type, int32_t actor, int32_t target,
                       int amount, int spell, int x, int y)
{
    combat_event *e;
    if (!c || c->nevents >= COMBAT_MAX_EVENTS)
        return;
    e = &c->events[c->nevents++];
    e->type = type;
    e->actor = actor;
    e->target = target;
    e->amount = amount;
    e->spell = spell;
    e->x = x;
    e->y = y;
}

static int is_adjacent(gpl_combat *c, const combatant *a, const combatant *b)
{
    gpl_object *oa = gpl_world_find_object(c->world, a->object);
    gpl_object *ob = gpl_world_find_object(c->world, b->object);
    int dx, dy;
    if (!oa || !ob)
        return 0;
    dx = oa->x - ob->x;
    dy = oa->y - ob->y;
    if (dx < 0)
        dx = -dx;
    if (dy < 0)
        dy = -dy;
    return dx <= 1 && dy <= 1;
}

static int tile_occupied(gpl_combat *c, int x, int y, int32_t except)
{
    int i;
    for (i = 0; i < c->nactors; i++) {
        gpl_object *o;
        if (!c->actors[i].alive || c->actors[i].object == except)
            continue;
        o = gpl_world_find_object(c->world, c->actors[i].object);
        if (o && o->x == x && o->y == y)
            return 1;
    }
    return 0;
}

static int side_alive(gpl_combat *c, int side)
{
    int i, n = 0;
    for (i = 0; i < c->nactors; i++)
        if (c->actors[i].side == side && c->actors[i].alive)
            n++;
    return n;
}

static void check_result(gpl_combat *c)
{
    if (!c || c->result != COMBAT_ONGOING)
        return;
    if (side_alive(c, 1) == 0) {
        c->result = COMBAT_VICTORY;
        c->current = -1;
        logf(c, "Victory! The arena falls silent.");
        event_push(c, COMBAT_EV_END, -1, 0, COMBAT_VICTORY, 0, 0, 0);
    } else if (side_alive(c, 0) == 0) {
        c->result = COMBAT_DEFEAT;
        c->current = -1;
        logf(c, "The party is defeated.");
        event_push(c, COMBAT_EV_END, -1, 0, COMBAT_DEFEAT, 0, 0, 0);
    }
}

static void roll_initiative(gpl_combat *c)
{
    int i, j;
    for (i = 0; i < c->nactors; i++) {
        c->order[i] = i;
        c->actors[i].initiative = roll(c, 10) + stat_mod(c->actors[i].dex);
    }
    /* insertion sort: initiative desc, then dex desc, then actor index */
    for (i = 1; i < c->nactors; i++) {
        int key = c->order[i];
        j = i - 1;
        while (j >= 0 &&
               (c->actors[c->order[j]].initiative <
                    c->actors[key].initiative ||
                (c->actors[c->order[j]].initiative ==
                     c->actors[key].initiative &&
                 c->actors[c->order[j]].dex < c->actors[key].dex))) {
            c->order[j + 1] = c->order[j];
            j--;
        }
        c->order[j + 1] = key;
    }
    c->turn_pos = 0;
    while (c->turn_pos < c->nactors &&
           !c->actors[c->order[c->turn_pos]].alive)
        c->turn_pos++;
    c->current = c->turn_pos < c->nactors ? c->order[c->turn_pos] : -1;
    if (c->current >= 0)
        event_push(c, COMBAT_EV_TURN, c->actors[c->current].object, 0, 0, 0, 0,
                   0);
}

/* Arm the actor's attacks for its turn: the rate is a fraction, and the
 * remainder carries across rounds (3/2 -> one attack, then two, ...). */
static void arm_attacks(combatant *a)
{
    if (!a)
        return;
    if (a->attacks_den <= 0) {
        a->attacks_num = 1;
        a->attacks_den = 1;
    }
    a->attack_credit += a->attacks_num;
    a->attacks_left = a->attack_credit / a->attacks_den;
    a->attack_credit %= a->attacks_den;
    if (a->attacks_left < 1)
        a->attacks_left = 1; /* everyone acts at least once */
    a->attacked = 0;
}

void gpl_combat_set_attacks(combatant *a, int num, int den)
{
    if (!a || den <= 0)
        return;
    a->attacks_num = num > 0 ? num : 1;
    a->attacks_den = den;
}

int gpl_combat_attacks_left(const gpl_combat *c)
{
    if (!c || c->current < 0)
        return 0;
    return c->actors[c->current].attacks_left;
}

static void new_round(gpl_combat *c)
{
    c->round++;
    event_push(c, COMBAT_EV_ROUND, -1, 0, c->round, 0, 0, 0);
    roll_initiative(c);
    logf(c, "Round %d.", c->round);
    if (c->current >= 0) {
        c->actors[c->current].moved = 0;
        arm_attacks(&c->actors[c->current]);
    }
}

void gpl_combat_end_turn(gpl_combat *c)
{
    if (!c || c->result != COMBAT_ONGOING)
        return;
    do {
        c->turn_pos++;
        if (c->turn_pos >= c->nactors) {
            new_round(c);
            return;
        }
    } while (!c->actors[c->order[c->turn_pos]].alive);
    c->current = c->order[c->turn_pos];
    c->actors[c->current].moved = 0;
    arm_attacks(&c->actors[c->current]);
    event_push(c, COMBAT_EV_TURN, c->actors[c->current].object, 0, 0, 0, 0, 0);
}

static int move_step(gpl_combat *c, combatant *a, int dx, int dy)
{
    gpl_object *o;
    int nx, ny;
    if (!a || !a->alive || a->moved >= COMBAT_MOVE_ALLOWANCE)
        return 0;
    o = gpl_world_find_object(c->world, a->object);
    if (!o)
        return 0;
    nx = o->x + dx;
    ny = o->y + dy;
    if (!gpl_world_walkable(c->world, nx, ny))
        return 0;
    if (tile_occupied(c, nx, ny, a->object))
        return 0;
    if (!gpl_world_move_step(c->world, a->object, dx, dy))
        return 0;
    a->moved++;
    event_push(c, COMBAT_EV_MOVE, a->object, 0, 0, 0, nx, ny);
    return 1;
}

int gpl_combat_move_step(gpl_combat *c, int dx, int dy)
{
    combatant *a;
    if (!c || c->result != COMBAT_ONGOING || c->current < 0)
        return 0;
    a = &c->actors[c->current];
    if (dx < -1)
        dx = -1;
    if (dx > 1)
        dx = 1;
    if (dy < -1)
        dy = -1;
    if (dy > 1)
        dy = 1;
    if (!dx && !dy)
        return 0;
    return move_step(c, a, dx, dy);
}

static void apply_damage(gpl_combat *c, combatant *source, combatant *target,
                         int damage, int spell)
{
    gpl_party_member *m;
    if (damage < 1)
        damage = 1;
    target->hp -= damage;
    if (target->hp < 0)
        target->hp = 0;
    if (target->side == 0) {
        m = party_of(c->world, target->object);
        if (m)
            m->hp = target->hp;
    }
    event_push(c, COMBAT_EV_HIT, source ? source->object : 0, target->object,
               damage, spell, 0, 0);
    if (target->hp > 0)
        return;
    target->alive = 0;
    logf(c, "%s falls.", target->name);
    event_push(c, COMBAT_EV_FALL, source ? source->object : 0, target->object,
               damage, spell, 0, 0);
    check_result(c);
}

static int roll_attack(gpl_combat *c, const combatant *a, const combatant *b)
{
    /* 2e: d20 >= THAC0 - AC; the Strength table supplies the to-hit bonus */
    int n = roll(c, 20) + ds_rules_str_hit(a->str, 0);
    int need = ds_rules_thac0((ds_rules_group)a->group, a->level) - b->ac;
    return n >= need;
}

static int roll_damage(gpl_combat *c, const combatant *a)
{
    /* weapon dice are not wired yet; the Strength table's damage column is */
    int d = roll(c, 6) + ds_rules_str_damage(a->str, 0);
    return d > 0 ? d : 1;
}

int gpl_combat_attack(gpl_combat *c, int32_t target)
{
    combatant *a, *b;
    int hit, damage;
    if (!c || c->result != COMBAT_ONGOING || c->current < 0)
        return 0;
    a = &c->actors[c->current];
    b = actor_of(c, target);
    if (!a->alive || !b || !b->alive || b->side == a->side ||
        a->attacks_left <= 0)
        return 0;
    if (!is_adjacent(c, a, b))
        return 0;
    a->attacks_left--;
    a->attacked = a->attacks_left <= 0;
    event_push(c, COMBAT_EV_ATTACK, a->object, b->object, 0, 0, 0, 0);
    hit = roll_attack(c, a, b);
    if (!hit) {
        logf(c, "%s misses %s.", a->name, b->name);
        event_push(c, COMBAT_EV_MISS, a->object, b->object, 0, 0, 0, 0);
        return 1;
    }
    damage = roll_damage(c, a);
    logf(c, "%s hits %s for %d.", a->name, b->name, damage);
    apply_damage(c, a, b, damage, 0);
    return 1;
}

int gpl_combat_attack_nearest(gpl_combat *c)
{
    combatant *a;
    int i;
    if (!c || !gpl_combat_is_party_turn(c))
        return 0;
    a = gpl_combat_current(c);
    for (i = 0; i < c->nactors; i++) {
        combatant *b = &c->actors[i];
        if (b->alive && b->side != a->side && is_adjacent(c, a, b))
            return gpl_combat_attack(c, b->object);
    }
    return 0;
}

static combatant *nearest_opponent(gpl_combat *c, combatant *a)
{
    gpl_object *oa = gpl_world_find_object(c->world, a->object);
    combatant *best = NULL;
    long best_d = 0;
    int i;
    if (!oa)
        return NULL;
    for (i = 0; i < c->nactors; i++) {
        combatant *b = &c->actors[i];
        gpl_object *ob;
        long d;
        int dx, dy;
        if (!b->alive || b->side == a->side)
            continue;
        ob = gpl_world_find_object(c->world, b->object);
        if (!ob)
            continue;
        dx = oa->x - ob->x;
        dy = oa->y - ob->y;
        if (dx < 0)
            dx = -dx;
        if (dy < 0)
            dy = -dy;
        d = dx + dy;
        if (!best || d < best_d) {
            best = b;
            best_d = d;
        }
    }
    return best;
}

/* --- native spell casting (first slice) -------------------------------
 * The game's power table is the source of truth (DSUN.EXE file 0x41f70,
 * 32-byte records; OpenDS spell-catalogue-ds1.md derives the formulas).
 * This slice implements the offensive spells the intro defiler uses:
 *   9  MAGIC MISSILE  ((lvl+1)/2)d4+1, one target
 *   28 FIREBALL       lvl d6, save for half, all opponents
 *   33 LIGHTNING BOLT lvl d6, save for half, one target
 * Casting is engine-native in the original; there is no GPL cast opcode. */
typedef struct combat_spell {
    int id;
    const char *name;
    int dice_per_level; /* 1 = one die per caster level */
    int dice, sides, bonus;
    int save_half;
    int all_targets;
} combat_spell;

static const combat_spell SPELLS[] = {
    {9, "MAGIC MISSILE", 0, 1, 4, 1, 0, 0},
    {28, "FIREBALL", 1, 0, 6, 0, 1, 1},
    {33, "LIGHTNING BOLT", 1, 0, 6, 0, 1, 0},
};

static const combat_spell *find_spell(int id)
{
    size_t i;
    for (i = 0; i < sizeof(SPELLS) / sizeof(SPELLS[0]); i++)
        if (SPELLS[i].id == id)
            return &SPELLS[i];
    return NULL;
}

static int spell_dice(const combatant *a, const combat_spell *s)
{
    int level = a->level > 0 ? a->level : 1;
    if (s->dice_per_level)
        return level;
    if (s->id == 9) /* magic missile: one missile per two levels, min 1 */
        return (level + 1) / 2;
    return s->dice;
}

int gpl_combat_cast(gpl_combat *c, int spell_id, int32_t target)
{
    combatant *a, *chosen, *single;
    const combat_spell *s;
    int i, hits = 0;
    if (!c || c->result != COMBAT_ONGOING || c->current < 0)
        return 0;
    a = &c->actors[c->current];
    if (!a->alive)
        return 0;
    for (i = 0; i < a->nspells; i++)
        if (a->spells[i] == spell_id)
            break;
    if (i >= a->nspells)
        return 0;
    s = find_spell(spell_id);
    if (!s)
        return 0;
    chosen = actor_of(c, target);
    single = chosen && chosen->alive && chosen->side != a->side ? chosen
                                                               : NULL;
    if (!s->all_targets && !single)
        single = nearest_opponent(c, a);
    if (!s->all_targets && !single)
        return 0;
    a->attacks_left = 0;
    a->attacked = 1;
    logf(c, "%s casts %s!", a->name, s->name);
    {
        combatant *primary = single ? single : nearest_opponent(c, a);
        event_push(c, COMBAT_EV_CAST, a->object,
                   primary ? primary->object : 0, 0, spell_id, 0, 0);
    }
    for (i = 0; i < c->nactors; i++) {
        combatant *t = &c->actors[i];
        int dmg, n, k;
        if (!t->alive || t->side == a->side)
            continue;
        if (!s->all_targets && t != single)
            continue;
        n = spell_dice(a, s);
        dmg = s->bonus;
        for (k = 0; k < n; k++)
            dmg += roll(c, s->sides);
        if (s->save_half && roll(c, 20) >= 15)
            dmg /= 2;
        if (dmg < 1)
            dmg = 1;
        logf(c, "%s takes %d damage.", t->name, dmg);
        apply_damage(c, a, t, dmg, spell_id);
        hits++;
        if (c->result != COMBAT_ONGOING)
            break;
    }
    return hits > 0;
}

/* The caster's spell choice: area damage when several opponents are up,
 * otherwise the first supported spell. */
static const combat_spell *pick_spell(gpl_combat *c, combatant *a)
{
    int i, opponents = 0;
    for (i = 0; i < c->nactors; i++)
        if (c->actors[i].alive && c->actors[i].side != a->side)
            opponents++;
    for (i = 0; i < a->nspells; i++) {
        const combat_spell *s = find_spell(a->spells[i]);
        if (!s)
            continue;
        if (s->all_targets && opponents < 2)
            continue;
        return s;
    }
    return NULL;
}

static void ai_actor(gpl_combat *c)
{
    combatant *a = gpl_combat_current(c);
    combatant *target;
    gpl_object *oa, *ob;
    int step;
    if (!a || !a->alive)
        return;
    target = nearest_opponent(c, a);
    if (!target)
        return;
    {
        const combat_spell *s = pick_spell(c, a);
        if (s && gpl_combat_cast(c, s->id, target->object))
            return;
    }
    if (is_adjacent(c, a, target)) {
        /* spend every attack this turn, re-targeting if one falls */
        while (a->attacks_left > 0) {
            target = nearest_opponent(c, a);
            if (!target || !is_adjacent(c, a, target) ||
                c->result != COMBAT_ONGOING)
                break;
            if (!gpl_combat_attack(c, target->object))
                break;
        }
        return;
    }
    oa = gpl_world_find_object(c->world, a->object);
    ob = gpl_world_find_object(c->world, target->object);
    if (!oa || !ob)
        return;
    for (step = 0; step < COMBAT_MOVE_ALLOWANCE; step++) {
        int nx, ny, path = 0;
        int dx, dy;
        if (is_adjacent(c, a, target)) {
            while (a->attacks_left > 0) {
                target = nearest_opponent(c, a);
                if (!target || !is_adjacent(c, a, target) ||
                    c->result != COMBAT_ONGOING)
                    break;
                if (!gpl_combat_attack(c, target->object))
                    break;
            }
            return;
        }
        /* wall-aware step: route through a doorway instead of pressing
         * against the wall (the path search ignores actors; move_step
         * still enforces the tile occupancy) */
        if (!gpl_world_path_step(c->world, oa->x, oa->y, ob->x, ob->y, &nx,
                                 &ny, &path))
            break;
        if (path <= 1)
            break; /* adjacent, but is_adjacent above should have caught it */
        dx = (nx > oa->x) - (nx < oa->x);
        dy = (ny > oa->y) - (ny < oa->y);
        if (!dx && !dy)
            break;
        if (!move_step(c, a, dx, dy))
            break;
    }
    while (a->attacks_left > 0) {
        target = nearest_opponent(c, a);
        if (!target || !is_adjacent(c, a, target) ||
            c->result != COMBAT_ONGOING)
            break;
        if (!gpl_combat_attack(c, target->object))
            break;
    }
}

void gpl_combat_run_enemies(gpl_combat *c)
{
    if (!c)
        return;
    while (c->result == COMBAT_ONGOING && c->current >= 0 &&
           c->actors[c->current].side != 0) {
        ai_actor(c);
        if (c->result != COMBAT_ONGOING)
            break;
        gpl_combat_end_turn(c);
    }
}

void gpl_combat_auto_turn(gpl_combat *c)
{
    if (!c || c->result != COMBAT_ONGOING)
        return;
    if (c->current >= 0 && c->actors[c->current].side == 0) {
        ai_actor(c);
        if (c->result != COMBAT_ONGOING)
            return;
        gpl_combat_end_turn(c);
    }
    gpl_combat_run_enemies(c);
}

int gpl_combat_begin(gpl_combat *c, const int32_t *party, int nparty,
                     const int32_t *foes, int nfoes)
{
    int i;
    if (!c || !c->world || !party || !foes || nparty < 0 || nfoes < 0 ||
        nparty + nfoes > COMBAT_MAX_ACTORS || nparty + nfoes <= 0)
        return -1;
    c->nactors = 0;
    c->nlog = 0;
    c->nevents = 0;
    c->round = 1;
    c->result = COMBAT_ONGOING;
    c->current = -1;
    c->rng = c->world->rng ? c->world->rng : 0x12345678u;
    for (i = 0; i < nparty; i++) {
        gpl_party_member *m = party_of(c->world, party[i]);
        gpl_object *o = gpl_world_find_object(c->world, party[i]);
        combatant *a;
        if (!m || !o)
            return 0;
        a = &c->actors[c->nactors++];
        memset(a, 0, sizeof(*a));
        a->object = party[i];
        a->side = 0;
        a->hp = a->max_hp = m->hp;
        a->ac = m->ac ? m->ac : 10;
        a->str = m->stats[0] ? m->stats[0] : 12;
        a->dex = m->stats[1] ? m->stats[1] : 12;
        a->level = m->level > 0 ? m->level : 1;
        a->group = m->group ? m->group : DS_RULES_WARRIOR;
        if (m->attacks_num && m->attacks_den)
            gpl_combat_set_attacks(a, m->attacks_num, m->attacks_den);
        else
            gpl_combat_set_attacks(
                a, ds_rules_attacks((ds_rules_group)a->group, a->level,
                                    m->specialized),
                2);
        a->nspells = m->nspells;
        if (a->nspells > 4)
            a->nspells = 4;
        memcpy(a->spells, m->spells, sizeof(a->spells));
        a->alive = a->hp > 0;
        snprintf(a->name, sizeof(a->name), "%s",
                 m->name[0] ? m->name : "Party");
    }
    for (i = 0; i < nfoes; i++) {
        gpl_object *o = gpl_world_find_object(c->world, foes[i]);
        combatant *a;
        if (!o)
            return 0;
        a = &c->actors[c->nactors++];
        memset(a, 0, sizeof(*a));
        a->object = foes[i];
        a->side = 1;
        a->hp = a->max_hp = ENEMY_HP;
        a->ac = ENEMY_AC;
        a->str = ENEMY_STR;
        a->dex = ENEMY_DEX;
        a->level = ENEMY_LEVEL;
        a->group = DS_RULES_WARRIOR;
        gpl_combat_set_attacks(a, 2, 2); /* one attack per round */
        a->alive = 1;
        snprintf(a->name, sizeof(a->name), "Beast");
    }
    logf(c, "Combat! %d party vs %d foes.", nparty, nfoes);
    roll_initiative(c);
    if (c->current >= 0)
        arm_attacks(&c->actors[c->current]);
    if (c->current >= 0) {
        int k;
        logf(c, "Round 1 order:");
        for (k = 0; k < c->nactors; k++)
            logf(c, "  %s (%d)", c->actors[c->order[k]].name,
                 c->actors[c->order[k]].initiative);
    }
    check_result(c);
    return 1;
}

gpl_combat *gpl_combat_create(engine_arena *arena, gpl_world *world)
{
    gpl_combat *c;
    if (!arena || !world)
        return NULL;
    c = (gpl_combat *)engine_arena_alloc(arena, sizeof(*c), 8);
    if (!c)
        return NULL;
    memset(c, 0, sizeof(*c));
    c->arena = arena;
    c->world = world;
    c->current = -1;
    return c;
}

int gpl_combat_active(const gpl_combat *c)
{
    return c && c->result == COMBAT_ONGOING;
}

combat_result gpl_combat_result_of(const gpl_combat *c)
{
    return c ? c->result : COMBAT_ONGOING;
}

combatant *gpl_combat_current(gpl_combat *c)
{
    if (!c || c->result != COMBAT_ONGOING || c->current < 0)
        return NULL;
    return &c->actors[c->current];
}

int gpl_combat_is_party_turn(const gpl_combat *c)
{
    return c && c->result == COMBAT_ONGOING && c->current >= 0 &&
           c->actors[c->current].side == 0;
}

int gpl_combat_round(const gpl_combat *c)
{
    return c ? c->round : 0;
}

int gpl_combat_log_count(const gpl_combat *c)
{
    return c ? c->nlog : 0;
}

const char *gpl_combat_log_line(const gpl_combat *c, int i)
{
    if (!c || i < 0 || i >= c->nlog)
        return "";
    return c->log[i];
}

int gpl_combat_actor_hp(const gpl_combat *c, int32_t object)
{
    int i;
    if (!c)
        return -1;
    for (i = 0; i < c->nactors; i++)
        if (c->actors[i].object == object)
            return c->actors[i].hp;
    return -1;
}

int gpl_combat_event_count(const gpl_combat *c)
{
    return c ? c->nevents : 0;
}

const combat_event *gpl_combat_event_at(const gpl_combat *c, int i)
{
    if (!c || i < 0 || i >= c->nevents)
        return NULL;
    return &c->events[i];
}

void gpl_combat_events_clear(gpl_combat *c)
{
    if (c)
        c->nevents = 0;
}

void gpl_combat_reap(gpl_combat *c)
{
    int i;
    if (!c)
        return;
    for (i = 0; i < c->nactors; i++) {
        gpl_object *o;
        if (c->actors[i].alive)
            continue;
        o = gpl_world_find_object(c->world, c->actors[i].object);
        if (o)
            o->sprite = 0;
    }
}
