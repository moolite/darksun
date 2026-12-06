/* engine/src/combat/combat.c — deterministic combat.
 *
 * The arena encounter needs a real fight: initiative, movement, to-hit,
 * damage, death and victory/defeat. Everything here is native and uses the
 * world tile grid. Melee reads the readied weapon's IT1R dice when the item
 * tables are supplied; spells read the game's 196-record power table
 * through engine/spell.h. Ranged attacks and morale are still placeholders.
 */
#include "engine/combat.h"
#include "engine/action_text.h"
#include "engine/rules.h"
#include "engine/spell.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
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

/* Turn the actor toward its step or target. The original derives the facing
 * from the direction it walks (DS:2F52/DS:2F5B are the eight direction
 * steps) and the action slot is facing*8+action (DS:118C/DS:1184). */
static void anim_face(gpl_combat *c, int32_t object, int dx, int dy)
{
    gpl_object *o = gpl_world_find_object(c->world, object);
    if (!o || (!dx && !dy))
        return;
    if (dx && dy)
        o->facing = (uint8_t)(dy > 0 ? (dx > 0 ? GPL_FACING_SE : GPL_FACING_SW)
                                     : (dx > 0 ? GPL_FACING_NE : GPL_FACING_NW));
    else if (dy)
        o->facing = (uint8_t)(dy > 0 ? GPL_FACING_S : GPL_FACING_N);
    else
        o->facing = (uint8_t)(dx > 0 ? GPL_FACING_E : GPL_FACING_W);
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

/* The combat line is the action event's message (engine/action_text.h):
 * the same sentence the original formats per action, with the action code
 * and actors the action card keys its beat on. */
static void logf_action(gpl_combat *c, int32_t actor, int32_t target,
                        int action, int amount, const char *fmt, ...)
{
    ds1_action_event ev;
    va_list ap;
    if (!c || c->nlog >= COMBAT_MAX_LOG)
        return;
    ds1_action_event_fill(&ev, c->world, actor, action, target, 0);
    ev.arg = amount;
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

/* Chebyshev distance in map tiles (the item table's range unit). */
static int combat_distance(gpl_combat *c, const combatant *a,
                           const combatant *b)
{
    gpl_object *oa = gpl_world_find_object(c->world, a->object);
    gpl_object *ob = gpl_world_find_object(c->world, b->object);
    int dx, dy;
    if (!oa || !ob)
        return 9999;
    dx = abs(oa->x - ob->x);
    dy = abs(oa->y - ob->y);
    return dx > dy ? dx : dy;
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

static void tick_effects(gpl_combat *c);
static int held(const combatant *a);
static int feared(const combatant *a);
static int invisible(const combatant *a);
static int effective_ac(const combatant *t);
static int effective_str(const combatant *t);
static int spell_caster_level(const combatant *a, const ds_spell_info *s);
static int immune_physical(const combatant *t);
static int deflect_missiles(const combatant *t);
static int absorb_attack(gpl_combat *c, combatant *t);
static int spell_blocked(const combatant *t, int level);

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

int gpl_combat_effective_ac(const gpl_combat *c, int32_t object)
{
    int i;
    if (!c)
        return 0;
    for (i = 0; i < c->nactors; i++)
        if (c->actors[i].object == object)
            return effective_ac(&c->actors[i]);
    return 0;
}

int gpl_combat_effective_str(const gpl_combat *c, int32_t object)
{
    int i;
    if (!c)
        return 0;
    for (i = 0; i < c->nactors; i++)
        if (c->actors[i].object == object)
            return effective_str(&c->actors[i]);
    return 0;
}

int gpl_combat_spell_caster_level(const gpl_combat *c, int32_t object,
                                  int spell_id)
{
    ds_spell_info s;
    int i;
    if (!c || !ds_spell_find(spell_id, &s))
        return 0;
    for (i = 0; i < c->nactors; i++)
        if (c->actors[i].object == object)
            return spell_caster_level(&c->actors[i], &s);
    return 0;
}

static void new_round(gpl_combat *c)
{
    c->round++;
    tick_effects(c);
    event_push(c, COMBAT_EV_ROUND, -1, 0, c->round, 0, 0, 0);
    roll_initiative(c);
    logf(c, "Round %d.", c->round);
    if (c->current >= 0) {
        c->actors[c->current].moved = 0;
        c->actors[c->current].mode = COMBAT_MODE_NONE;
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
    c->actors[c->current].mode = COMBAT_MODE_NONE;
    arm_attacks(&c->actors[c->current]);
    event_push(c, COMBAT_EV_TURN, c->actors[c->current].object, 0, 0, 0, 0, 0);
}

int gpl_combat_guard(gpl_combat *c)
{
    combatant *a;
    if (!c || c->result != COMBAT_ONGOING || c->current < 0)
        return 0;
    if (!gpl_combat_is_party_turn(c))
        return 0;
    a = &c->actors[c->current];
    if (!a->alive)
        return 0;
    a->mode = COMBAT_MODE_GUARD;
    logf(c, "%s guards.", a->name);
    gpl_combat_end_turn(c);
    return 1;
}

int gpl_combat_wait(gpl_combat *c)
{
    combatant *a;
    int i, cur, pos;
    if (!c || c->result != COMBAT_ONGOING || c->current < 0)
        return 0;
    if (!gpl_combat_is_party_turn(c))
        return 0;
    a = &c->actors[c->current];
    if (!a->alive)
        return 0;
    a->mode = COMBAT_MODE_WAIT;
    logf(c, "%s waits.", a->name);
    /* Act last this round: move this entry behind the others. end_turn()
     * steps past the cursor, so park the cursor one before the actor that
     * took the vacated slot; when the waiter was already last the round
     * simply ends. */
    pos = c->turn_pos;
    cur = c->order[pos];
    for (i = pos; i + 1 < c->nactors; i++)
        c->order[i] = c->order[i + 1];
    c->order[c->nactors - 1] = cur;
    c->turn_pos = pos + 1 < c->nactors ? pos - 1 : pos;
    gpl_combat_end_turn(c);
    return 1;
}

static int move_step(gpl_combat *c, combatant *a, int dx, int dy)
{
    gpl_object *o;
    int nx, ny;
    if (!a || !a->alive || held(a) || a->moved >= COMBAT_MOVE_ALLOWANCE)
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
    anim_face(c, a->object, dx, dy);
    event_push(c, COMBAT_EV_MOVE, a->object, 0, 0, 0, nx, ny);
    return 1;
}

int gpl_combat_move_step(gpl_combat *c, int dx, int dy)
{
    combatant *a;
    if (!c || c->result != COMBAT_ONGOING || c->current < 0)
        return 0;
    a = &c->actors[c->current];
    if (held(a))
        return 0;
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
    if (target->hp <= 0)
        target->neffects = 0;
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
    logf_action(c, target->object, 0, COMBAT_ACT_DIE, damage,
                "%s falls.", target->name);
    event_push(c, COMBAT_EV_FALL, source ? source->object : 0, target->object,
               damage, spell, 0, 0);
    check_result(c);
}

static void face_target(gpl_combat *c, int32_t from, int32_t to)
{
    gpl_object *a = gpl_world_find_object(c->world, from);
    gpl_object *b = gpl_world_find_object(c->world, to);
    if (!a || !b)
        return;
    anim_face(c, from, b->x - a->x, b->y - a->y);
}

static int roll_attack(gpl_combat *c, const combatant *a, combatant *b)
{
    /* 2e: d20 >= THAC0 - AC; Strength and the weapon's enchantment supply
     * the to-hit bonus. Ironskin makes physical attacks miss outright. */
    int n, need;
    if (immune_physical(b))
        return 0;
    n = roll(c, 20) + ds_rules_str_hit(effective_str(a), 0) + a->weapon_hit;
    need = ds_rules_thac0((ds_rules_group)a->group, a->level) - effective_ac(b);
    if (n >= need && absorb_attack(c, b))
        return 0;
    return n >= need;
}

static int roll_damage(gpl_combat *c, const combatant *a)
{
    /* the readied weapon's dice when the item tables are available, else the
     * unarmed 1d6 placeholder; Strength adds on top */
    int count = a->weapon_dice > 0 ? a->weapon_dice : 1;
    int sides = a->weapon_sides > 0 ? a->weapon_sides : 6;
    int d = a->weapon_bonus, k;
    for (k = 0; k < count; k++)
        d += roll(c, sides);
    d += ds_rules_str_damage(effective_str(a), 0);
    return d > 0 ? d : 1;
}

static int roll_ranged_attack(gpl_combat *c, const combatant *a,
                              combatant *b)
{
    int n, need;
    if (immune_physical(b) || deflect_missiles(b))
        return 0;
    n = roll(c, 20) + ds_rules_dex_missile(a->dex) + a->missile_hit;
    need = ds_rules_thac0((ds_rules_group)a->group, a->level) - effective_ac(b);
    if (n >= need && absorb_attack(c, b))
        return 0;
    return n >= need;
}

static int ranged_attack(gpl_combat *c, combatant *a, combatant *b)
{
    int hit, damage, count, k;
    event_push(c, COMBAT_EV_RANGED, a->object, b->object, 0, 0, 0, 0);
    hit = roll_ranged_attack(c, a, b);
    /* Spend the shot: a finite ammo/thrown supply counts down, 0 = no
     * more shots (the caller already refused to fire, so this is the
     * last real shot). -1 = unlimited. */
    if (a->missile_ammo_left > 0)
        a->missile_ammo_left--;
    if (!hit) {
        logf(c, "%s's shot misses %s.", a->name, b->name);
        event_push(c, COMBAT_EV_MISS, a->object, b->object, 0, 0, 0, 0);
        return 1;
    }
    count = a->missile_dice > 0 ? a->missile_dice : 1;
    damage = a->missile_bonus;
    for (k = 0; k < count; k++)
        damage += roll(c, a->missile_sides);
    if (damage < 1)
        damage = 1;
    logf(c, "%s shoots %s for %d.", a->name, b->name, damage);
    apply_damage(c, a, b, damage, 0);
    return 1;
}

int gpl_combat_attack(gpl_combat *c, int32_t target)
{
    combatant *a, *b;
    int hit, damage;
    if (!c || c->result != COMBAT_ONGOING || c->current < 0)
        return 0;
    a = &c->actors[c->current];
    b = actor_of(c, target);
    if (!a->alive || held(a) || feared(a) || !b || !b->alive ||
        b->side == a->side || a->attacks_left <= 0)
        return 0;
    if (!is_adjacent(c, a, b)) {
        int dist = combat_distance(c, a, b);
        if (a->missile_range <= 0 || dist > a->missile_range)
            return 0;
        /* A missile weapon needs ammunition (a matching ammo stack, or a
         * thrown weapon's own count). At 0 it cannot fire; the actor must
         * close to melee. Unlimited (-1) is only for scripted weapons. */
        if (a->missile_ammo_left == 0) {
            logf_action(c, a->object, b->object, COMBAT_ACT_MISSILE, 0,
                        "%s has no ammunition.", a->name);
            return 0;
        }
        a->attacks_left--;
        a->attacked = a->attacks_left <= 0;
        face_target(c, a->object, b->object);
        return ranged_attack(c, a, b);
    }
    a->attacks_left--;
    a->attacked = a->attacks_left <= 0;
    face_target(c, a->object, b->object);
    event_push(c, COMBAT_EV_ATTACK, a->object, b->object, 0, 0, 0, 0);
    hit = roll_attack(c, a, b);
    if (!hit) {
        logf_action(c, a->object, b->object, COMBAT_ACT_ATTACK, 0,
                    "%s misses %s.", a->name, b->name);
        event_push(c, COMBAT_EV_MISS, a->object, b->object, 0, 0, 0, 0);
        return 1;
    }
    damage = roll_damage(c, a);
    logf_action(c, a->object, b->object, COMBAT_ACT_ATTACK, damage,
                "%s hits %s for %d.", a->name, b->name, damage);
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
        if (!b->alive || b->side == a->side || invisible(b))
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

/* --- native spell casting --------------------------------------------
 * The original has no GPL cast opcode: casting is engine-native and reads
 * the 196-record power table embedded by engine/src/rules/spells_ds1.c.
 * engine/src/engine/spell.c decodes the packed damage/save/duration words;
 * this file only applies them to combatants. Spell ids are the SPIN ids the
 * save/CHARSAVE power lists use. */

/* What the engine can act on is decided by the effect rule: a behaviour
 * flag or an AC/save/damage modifier. Spells outside that set stay
 * uncastable, so a caster never wastes a turn on a no-op. */

static int held(const combatant *a)
{
    int i;
    for (i = 0; i < a->neffects; i++)
        if (a->effects[i].flags & DS_EFFECT_HELD)
            return 1;
    return 0;
}

static int feared(const combatant *a)
{
    int i;
    for (i = 0; i < a->neffects; i++)
        if (a->effects[i].flags & DS_EFFECT_FEAR)
            return 1;
    return 0;
}

static int invisible(const combatant *a)
{
    int i;
    for (i = 0; i < a->neffects; i++)
        if (a->effects[i].flags & DS_EFFECT_INVISIBLE)
            return 1;
    return 0;
}

/* Descending AC after armour/shield/barkskin effects. */
static int effective_ac(const combatant *t)
{
    int ac = t->ac, i;
    for (i = 0; i < t->neffects; i++) {
        const combat_effect *e = &t->effects[i];
        if (e->ac_set > 0 && e->ac_set < ac)
            ac = e->ac_set;
        ac -= e->ac_bonus;
    }
    /* Guarding is worth 2 points of AC until the actor's next turn. The
     * original's setter only stores the stance byte; the consumer lives in
     * a demand-loaded overlay, so the value is the AD&D guard bonus. */
    if (t->mode == COMBAT_MODE_GUARD)
        ac -= 2;
    return ac;
}

static int effective_str(const combatant *t)
{
    int str = t->str, i;
    for (i = 0; i < t->neffects; i++)
        if (t->effects[i].str_set > str)
            str = t->effects[i].str_set;
    return str;
}

static int save_bonus(const combatant *t)
{
    int bonus = 0, i;
    for (i = 0; i < t->neffects; i++)
        bonus += t->effects[i].save_bonus;
    return bonus;
}

static int halves_damage(const combatant *t, unsigned type)
{
    int i;
    for (i = 0; i < t->neffects; i++)
        if (t->effects[i].halve & type)
            return 1;
    return 0;
}

static int immune_physical(const combatant *t)
{
    int i;
    for (i = 0; i < t->neffects; i++)
        if (t->effects[i].immune_physical)
            return 1;
    return 0;
}

static int deflect_missiles(const combatant *t)
{
    int i;
    for (i = 0; i < t->neffects; i++)
        if (t->effects[i].deflect_missiles)
            return 1;
    return 0;
}

/* Stoneskin absorbs a hit; Mirror Image may redirect it to an image.
 * Returns 1 when the blow did not reach the real target. */
static int absorb_attack(gpl_combat *c, combatant *t)
{
    int i;
    for (i = 0; i < t->neffects; i++) {
        combat_effect *e = &t->effects[i];
        if (e->charges <= 0)
            continue;
        if (e->flags & DS_EFFECT_MIRROR) {
            /* 1 in (images + 1) strikes the real target */
            if (roll(c, e->charges + 1) != 1) {
                e->charges--;
                logf(c, "%s's mirror image shatters.", t->name);
                return 1;
            }
            return 0;
        }
        e->charges--;
        logf(c, "%s's stoneskin absorbs the blow.", t->name);
        return 1;
    }
    return 0;
}

static int spell_blocked(const combatant *t, int level)
{
    int i;
    if (level <= 0)
        return 0;
    for (i = 0; i < t->neffects; i++)
        if (t->effects[i].block_spell_level >= level)
            return 1;
    return 0;
}

/* The class level that supplies spellcasting. A fighter/preserver uses the
 * preserver level, not the fighter one; scripted actors fall back to their
 * single level. */
static int caster_level(const combatant *a)
{
    if (a->caster_level > 0)
        return a->caster_level;
    return a->level > 0 ? a->level : 1;
}

/* Known-list gate: SPST holds spell ids 1..138, PSST power ids 139..172.
 * Scripted/temporary actors keep using the small spells[] list. */
static int actor_knows(gpl_combat *c, const combatant *a, int spell_id)
{
    gpl_party_member *m = party_of(c->world, a->object);
    int i;
    if (m) {
        if (spell_id >= 1 && spell_id <= GPL_SPELL_SLOTS &&
            m->spell_known[spell_id - 1])
            return 1;
        if (spell_id >= 139 && spell_id < 139 + GPL_PSI_SLOTS &&
            m->psi_known[spell_id - 139])
            return 1;
    }
    for (i = 0; i < a->nspells; i++)
        if (a->spells[i] == spell_id)
            return 1;
    return 0;
}

/* The caster entry whose spell group matches the spell. */
static int class_index_for(const combatant *a, const ds_spell_info *s)
{
    int i;
    if (!s || s->class_group < 0)
        return -1;
    for (i = 0; i < a->ncasters; i++)
        if (ds_rules_class_spell_group(a->caster_class[i]) == s->class_group)
            return i;
    return -1;
}

static int spell_caster_level(const combatant *a, const ds_spell_info *s)
{
    int k = class_index_for(a, s);
    if (k >= 0)
        return a->caster_levels[k];
    return caster_level(a);
}

static int slot_ok(const combatant *a, const ds_spell_info *s)
{
    int k;
    if (!a->slots_enforced || s->level < 1 || s->level > 5)
        return 1;
    k = class_index_for(a, s);
    if (k < 0)
        return 0;
    return a->class_slots_used[k][s->level] < a->class_slots[k][s->level];
}

static void slot_use(combatant *a, const ds_spell_info *s)
{
    int k;
    if (!a->slots_enforced || s->level < 1 || s->level > 5)
        return;
    k = class_index_for(a, s);
    if (k >= 0)
        a->class_slots_used[k][s->level]++;
}

/* The manual's power check: power score x 5%, rolled on d100; 100 always
 * fails, so even a 20 score can fail occasionally. */
static int power_check(gpl_combat *c, const combatant *a,
                       const ds_spell_info *s)
{
    int score, rollv;
    if (s->psp_score_ability < 0 || s->psp_score_ability > 5)
        return 1;
    score = a->stats[s->psp_score_ability] + s->psp_score_mod;
    if (score < 1)
        score = 1;
    if (score > 20)
        score = 20;
    rollv = roll(c, 100);
    return rollv <= score * 5 && rollv != 100;
}

/* Spend PSP. max_psp 0 marks a scripted/unknown actor: the points are
 * tracked but never block the power. */
static int psp_spend(gpl_combat *c, combatant *a, int cost)
{
    gpl_party_member *m;
    if (cost <= 0)
        return 1;
    if (a->max_psp > 0 && a->psp < cost)
        return 0;
    a->psp -= cost;
    if (a->psp < 0)
        a->psp = 0;
    if (a->side != 0)
        return 1;
    m = party_of(c->world, a->object);
    if (m) {
        m->psp = a->psp;
        m->combat[2] = (uint8_t)(a->psp & 0xff);
        m->combat[3] = (uint8_t)((a->psp >> 8) & 0xff);
    }
    return 1;
}

/* The revised Dark Sun table for Domination and Mass Domination. */
static void domination_cost(int level, int *initial, int *upkeep)
{
    if (level <= 5) {
        *initial = 6;
        *upkeep = 3;
    } else if (level <= 10) {
        *initial = 12;
        *upkeep = 6;
    } else if (level <= 15) {
        *initial = 22;
        *upkeep = 11;
    } else if (level <= 20) {
        *initial = 32;
        *upkeep = 16;
    } else {
        *initial = 50;
        *upkeep = 25;
    }
}

static int living_opponents(const gpl_combat *c, const combatant *a)
{
    int i, n = 0;
    for (i = 0; i < c->nactors; i++)
        if (c->actors[i].alive && c->actors[i].side != a->side)
            n++;
    return n;
}

/* Resolve a spell's initial/upkeep PSP. Variable costs follow the revised
 * Dark Sun psionics rules: Domination/Mass Domination by the subjects'
 * levels, Superior Invisibility 6 per creature hidden from. */
static void spell_cost(const gpl_combat *c, const combatant *a,
                       const ds_spell_info *s, const combatant *target,
                       int *initial, int *upkeep)
{
    int i, n = 0;
    *initial = s->psp_cost;
    *upkeep = s->psp_maintenance;
    switch (s->psp_variable) {
    case DS_PSP_DOMINATION:
        if (target)
            domination_cost(target->level, initial, upkeep);
        break;
    case DS_PSP_MASS_DOMINATION:
        *initial = 0;
        *upkeep = 0;
        for (i = 0; i < c->nactors && n < 5; i++) {
            int bi, bu;
            const combatant *t = &c->actors[i];
            if (!t->alive || t->side == a->side)
                continue;
            domination_cost(t->level, &bi, &bu);
            *initial += bi;
            *upkeep += bu;
            n++;
        }
        break;
    case DS_PSP_INVISIBILITY:
        n = living_opponents(c, a);
        if (n < 1)
            n = 1;
        *initial = 6 * n;
        break;
    default:
        break;
    }
}

/* Area size in 10-ft map tiles from the record's feet. */
static int area_tiles(const ds_spell_info *s, int level)
{
    int feet = s->area + s->area_per_level * level;
    int tiles = (feet + 9) / 10;
    return tiles < 1 ? 1 : tiles;
}

/* Whether `t` lies in an area centred on (cx,cy). POINT is a sphere,
 * WALL a one-tile-wide segment from the caster to the centre, CONE a
 * 90-degree cone from the caster. Other targets fall back to every enemy. */
static int area_hit(gpl_combat *c, const combatant *a, const combatant *t,
                    int cx, int cy, int radius, int shape)
{
    gpl_object *oa = gpl_world_find_object(c->world, a->object);
    gpl_object *ot = gpl_world_find_object(c->world, t->object);
    int dx, dy, cdx, cdy, dot, cross, len2;
    if (!oa || !ot)
        return 0;
    dx = ot->x - oa->x;
    dy = ot->y - oa->y;
    cdx = cx - oa->x;
    cdy = cy - oa->y;
    switch (shape) {
    case DS_SPELL_TARGET_POINT: {
        int px = ot->x - cx;
        int py = ot->y - cy;
        return px * px + py * py <= radius * radius;
    }
    case DS_SPELL_TARGET_CONE:
        dot = dx * cdx + dy * cdy;
        cross = abs(dx * cdy - dy * cdx);
        return dx * dx + dy * dy <= radius * radius && dot > 0 &&
               cross <= dot;
    case DS_SPELL_TARGET_WALL:
        len2 = cdx * cdx + cdy * cdy;
        if (len2 == 0)
            return dx * dx + dy * dy <= 1;
        dot = dx * cdx + dy * cdy;
        if (dot < 0 || dot > len2) {
            int ex = dot < 0 ? 0 : cdx;
            int ey = dot < 0 ? 0 : cdy;
            int px = dx - ex;
            int py = dy - ey;
            return px * px + py * py <= 1;
        }
        cross = abs(dx * cdy - dy * cdx);
        return cross * cross <= len2;
    default:
        return 1;
    }
}

/* Pay for a cast. Returns 1 to proceed, 0 when the cost cannot be paid,
 * 2 when the power check failed (the action and half the cost are spent). */
static int pay_psionic(gpl_combat *c, combatant *a, const ds_spell_info *s,
                       int cost)
{
    if (s->id < 139 || s->id > 172)
        return psp_spend(c, a, cost) ? 1 : 0;
    if (a->max_psp <= 0)
        return psp_spend(c, a, cost) ? 1 : 0;
    if (a->psp < cost)
        return 0;
    if (!power_check(c, a, s)) {
        psp_spend(c, a, (cost + 1) / 2);
        a->attacks_left = 0;
        a->attacked = 1;
        logf(c, "%s fails to manifest %s.", a->name, s->name);
        return 2;
    }
    return psp_spend(c, a, cost) ? 1 : 0;
}

/* The wanted ally if it needs healing, otherwise the most wounded ally. */
static combatant *heal_target(gpl_combat *c, const combatant *a,
                              int32_t wanted)
{
    combatant *t = actor_of(c, wanted);
    combatant *best = NULL;
    int i;
    if (t && t->alive && t->side == a->side && t->hp < t->max_hp)
        return t;
    for (i = 0; i < c->nactors; i++) {
        combatant *b = &c->actors[i];
        if (!b->alive || b->side != a->side || b->hp >= b->max_hp)
            continue;
        if (!best || b->hp * best->max_hp < best->hp * b->max_hp)
            best = b;
    }
    return best;
}

/* Lend Health: the wanted ally, otherwise the most wounded other ally. */
static combatant *lend_target(gpl_combat *c, const combatant *a,
                              int32_t wanted)
{
    combatant *t = actor_of(c, wanted);
    combatant *best = NULL;
    int i;
    if (t && t != a && t->alive && t->side == a->side && t->hp < t->max_hp)
        return t;
    for (i = 0; i < c->nactors; i++) {
        combatant *b = &c->actors[i];
        if (!b->alive || b->side != a->side || b == a || b->hp >= b->max_hp)
            continue;
        if (!best || b->hp * best->max_hp < best->hp * b->max_hp)
            best = b;
    }
    return best;
}

static int roll_dice(gpl_combat *c, const ds_dice *d)
{
    int total = d->bonus, i;
    for (i = 0; i < d->count; i++)
        total += roll(c, d->sides);
    return total;
}

/* Convert a duration in the record's units to combat rounds. The unit
 * multiplier is the original's time encoding: 60 = a round, 600 = a turn,
 * 3600 = an hour. Negative units are indefinite or event-driven. */
static int duration_rounds(int units, int unit)
{
    if (units <= 0)
        return 0;
    if (unit < 0)
        return -1;
    if (unit == 0)
        return 0;
    {
        int rounds = units * unit / 60;
        return rounds < 1 ? 1 : rounds;
    }
}

static void apply_effect(gpl_combat *c, const combatant *caster,
                         combatant *target, const ds_spell_info *s,
                         int upkeep)
{
    ds_dice dur;
    const ds_effect_rule *rule = ds_spell_effect_rule(s->effect);
    unsigned flags;
    int unit = 0, units, rounds;
    if (!rule || !ds_spell_effect_implemented(s->effect) ||
        target->neffects >= COMBAT_MAX_EFFECTS)
        return;
    flags = rule->flags;
    if (!ds_spell_duration_dice(s, spell_caster_level(caster, s), &dur,
                                &unit))
        return;
    units = roll_dice(c, &dur);
    rounds = duration_rounds(units, unit);
    if (rounds == 0)
        return;
    target->effects[target->neffects].spell = s->id;
    target->effects[target->neffects].effect = s->effect;
    target->effects[target->neffects].flags = flags;
    target->effects[target->neffects].remaining = rounds;
    target->effects[target->neffects].old_side = target->side;
    target->effects[target->neffects].ac_set = rule->ac_set;
    target->effects[target->neffects].ac_bonus = rule->ac_bonus;
    if (rule->ac_per_levels > 0) {
        int lvl = caster_level(caster);
        if (lvl > rule->ac_level_base)
            target->effects[target->neffects].ac_bonus +=
                (lvl - rule->ac_level_base) / rule->ac_per_levels;
    }
    target->effects[target->neffects].save_bonus = rule->save_bonus;
    target->effects[target->neffects].halve = rule->halve;
    target->effects[target->neffects].immune_physical =
        rule->immune_physical;
    if (rule->charge_dice > 0) {
        ds_dice cd;
        cd.count = rule->charge_dice;
        cd.sides = rule->charge_sides;
        cd.bonus = 0;
        target->effects[target->neffects].charges = roll_dice(c, &cd);
        if (rule->charge_per_levels > 0)
            target->effects[target->neffects].charges +=
                caster_level(caster) / rule->charge_per_levels;
    }
    target->effects[target->neffects].block_spell_level =
        rule->block_spell_level;
    target->effects[target->neffects].psp_upkeep = upkeep;
    target->effects[target->neffects].caster_object = caster->object;
    if (s->handler == DS_SPELL_HANDLER_ENHANCE_STR)
        target->effects[target->neffects].str_set = s->handler_str_to;
    if (s->handler == DS_SPELL_HANDLER_DEFLECT)
        target->effects[target->neffects].deflect_missiles = 1;
    if (s->handler == DS_SPELL_HANDLER_FLESH_ARMOR) {
        int r = roll(c, 20);
        target->effects[target->neffects].ac_set =
            r <= 1 ? 9 : r == 2 ? 8 : r <= 4 ? 7 : r <= 6 ? 6 :
            r <= 8 ? 5 : r <= 10 ? 4 : 3;
    }
    target->neffects++;
    if (flags & DS_EFFECT_HELD)
        logf(c, "%s is held!", target->name);
    if (flags & DS_EFFECT_CHARM) {
        target->side = caster->side;
        logf(c, "%s is charmed!", target->name);
        check_result(c);
    }
}

static void tick_effects(gpl_combat *c)
{
    int i, j;
    for (i = 0; i < c->nactors; i++) {
        combatant *a = &c->actors[i];
        for (j = 0; j < a->neffects;) {
            if (a->effects[j].psp_upkeep > 0) {
                combatant *caster = actor_of(c, a->effects[j].caster_object);
                if (!caster ||
                    !psp_spend(c, caster, a->effects[j].psp_upkeep)) {
                    logf(c, "%s's %s lapses.", a->name,
                         ds_spell_name(a->effects[j].spell));
                    memmove(&a->effects[j], &a->effects[j + 1],
                            (size_t)(a->neffects - j - 1) *
                                sizeof(a->effects[0]));
                    a->neffects--;
                    continue;
                }
            }
            if (a->effects[j].remaining > 0) {
                a->effects[j].remaining--;
                if (a->effects[j].remaining == 0) {
                    if (a->effects[j].flags & DS_EFFECT_CHARM) {
                        a->side = a->effects[j].old_side;
                        logf(c, "%s's charm ends.", a->name);
                        check_result(c);
                    }
                    logf(c, "%s shakes off %s.", a->name,
                         ds_spell_name(a->effects[j].spell));
                    memmove(&a->effects[j], &a->effects[j + 1],
                            (size_t)(a->neffects - j - 1) *
                                sizeof(a->effects[0]));
                    a->neffects--;
                    continue;
                }
            }
            j++;
        }
    }
}

int gpl_combat_cast(gpl_combat *c, int spell_id, int32_t target)
{
    combatant *a, *chosen, *single;
    ds_spell_info s;
    ds_dice dice;
    int i, area, save_cat, saved, level, has_dice, support;
    int cost = 0, upkeep = 0;
    int area_radius = 0, area_shape = 0, area_cx = 0, area_cy = 0;
    gpl_object *area_center = NULL;
    if (!c || c->result != COMBAT_ONGOING || c->current < 0)
        return 0;
    a = &c->actors[c->current];
    if (!a->alive || held(a) || feared(a))
        return 0;
    if (!actor_knows(c, a, spell_id))
        return 0;
    if (!ds_spell_find(spell_id, &s))
        return 0;
    if (!slot_ok(a, &s))
        return 0;
    if (s.handler == DS_SPELL_HANDLER_ENHANCE_STR) {
        int add = s.handler_str_to - effective_str(a);
        int cost, upkeep, pay;
        if (add <= 0)
            return 0;
        cost = add * s.handler_cost_per_point;
        upkeep = add * s.handler_upkeep_per_point;
        pay = pay_psionic(c, a, &s, cost);
        if (pay == 2)
            return 1;
        if (pay == 0)
            return 0;
        a->attacks_left = 0;
        a->attacked = 1;
        logf(c, "%s casts %s!", a->name, s.name);
        event_push(c, COMBAT_EV_CAST, a->object, a->object, 0, spell_id, 0,
                   0);
        apply_effect(c, a, a, &s, upkeep);
        return 1;
    }
    if (s.psp_cost < 0 && s.psp_variable == DS_PSP_FIXED)
        return 0; /* unhandled "Varies" cost */
    level = spell_caster_level(a, &s);

    /* Healing: the die is handler-side and the target is an ally or self. */
    if (s.handler == DS_SPELL_HANDLER_HEAL) {
        combatant *t = heal_target(c, a, target);
        int heal;
        if (!t)
            return 0;
        cost = s.psp_cost;
        upkeep = s.psp_maintenance;
        {
            int pay = pay_psionic(c, a, &s, cost);
            if (pay == 2)
                return 1;
            if (pay == 0)
                return 0;
        }
        a->attacks_left = 0;
        a->attacked = 1;
        logf(c, "%s casts %s!", a->name, s.name);
        event_push(c, COMBAT_EV_CAST, a->object, t->object, 0, spell_id, 0,
                   0);
        heal = roll_dice(c, &s.handler_dice);
        if (heal < 1)
            heal = 1;
        if (t->hp + heal > t->max_hp)
            heal = t->max_hp - t->hp;
        t->hp += heal;
        if (t->side == 0) {
            gpl_party_member *m = party_of(c->world, t->object);
            if (m)
                m->hp = t->hp;
        }
        logf(c, "%s heals %d.", t->name, heal);
        event_push(c, COMBAT_EV_HEAL, a->object, t->object, heal, spell_id, 0,
                   0);
        slot_use(a, &s);
        return 1;
    }

    /* Lend Health: move hit points from the caster to an ally, leaving the
     * caster at least one. */
    if (s.handler == DS_SPELL_HANDLER_LEND_HEALTH) {
        combatant *t = lend_target(c, a, target);
        int need, xfer, pay;
        gpl_party_member *m;
        if (!t || a->hp <= 1)
            return 0;
        need = t->max_hp - t->hp;
        xfer = a->hp - 1;
        if (xfer > need)
            xfer = need;
        if (xfer <= 0)
            return 0;
        cost = s.psp_cost;
        upkeep = s.psp_maintenance;
        pay = pay_psionic(c, a, &s, cost);
        if (pay == 2)
            return 1;
        if (pay == 0)
            return 0;
        a->attacks_left = 0;
        a->attacked = 1;
        logf(c, "%s casts %s!", a->name, s.name);
        event_push(c, COMBAT_EV_CAST, a->object, t->object, 0, spell_id, 0,
                   0);
        a->hp -= xfer;
        t->hp += xfer;
        if (a->side == 0) {
            m = party_of(c->world, a->object);
            if (m)
                m->hp = a->hp;
        }
        if (t->side == 0) {
            m = party_of(c->world, t->object);
            if (m)
                m->hp = t->hp;
        }
        logf(c, "%s lends %d hit points to %s.", a->name, xfer, t->name);
        event_push(c, COMBAT_EV_HEAL, a->object, t->object, xfer, spell_id, 0,
                   0);
        slot_use(a, &s);
        return 1;
    }

    /* Psionic Blast: the target believes it lost hit points. The compiled
     * handler (ovr32:0x0B2B) reads the target's base hp, halves it and
     * divides by ten - a fifth of the maximum - and subtracts that from the
     * combat record's hp. When the result would reach zero the original
     * skips the hit entirely, so the power cannot kill. */
    if (s.handler == DS_SPELL_HANDLER_PSIONIC_BLAST) {
        combatant *t = actor_of(c, target);
        int loss, pay;
        gpl_party_member *m;
        if (!t || !t->alive || t->side == a->side)
            t = nearest_opponent(c, a);
        if (!t)
            return 0;
        cost = s.psp_cost;
        upkeep = s.psp_maintenance;
        pay = pay_psionic(c, a, &s, cost);
        if (pay == 2)
            return 1;
        if (pay == 0)
            return 0;
        a->attacks_left = 0;
        a->attacked = 1;
        logf(c, "%s casts %s!", a->name, s.name);
        event_push(c, COMBAT_EV_CAST, a->object, t->object, 0, spell_id, 0,
                   0);
        loss = t->max_hp * 2 / 10;
        if (loss > 0 && t->hp > loss) {
            t->hp -= loss;
            if (t->side == 0) {
                m = party_of(c->world, t->object);
                if (m)
                    m->hp = t->hp;
            }
            logf(c, "%s believes it lost %d hit points.", t->name, loss);
            event_push(c, COMBAT_EV_HIT, a->object, t->object, loss, spell_id,
                       0, 0);
        }
        slot_use(a, &s);
        return 1;
    }

    /* Support spells (ally/self target): apply the effect, no damage. */
    support = (s.target == DS_SPELL_TARGET_ALLY ||
               s.target == DS_SPELL_TARGET_SELF) &&
              ds_spell_effect_implemented(s.effect);
    if (support) {
        combatant *t = actor_of(c, target);
        if (!t || !t->alive || t->side != a->side)
            t = a;
        spell_cost(c, a, &s, t, &cost, &upkeep);
        {
            int pay = pay_psionic(c, a, &s, cost);
            if (pay == 2)
                return 1;
            if (pay == 0)
                return 0;
        }
        a->attacks_left = 0;
        a->attacked = 1;
        logf(c, "%s casts %s!", a->name, s.name);
        event_push(c, COMBAT_EV_CAST, a->object, t->object, 0, spell_id, 0,
                   0);
        apply_effect(c, a, t, &s, upkeep);
        slot_use(a, &s);
        return 1;
    }

    has_dice = ds_spell_damage_dice(&s, level, &dice);
    if (!has_dice && (s.handler == DS_SPELL_HANDLER_DAMAGE ||
                      s.handler == DS_SPELL_HANDLER_DRAIN)) {
        dice = s.handler_dice;
        if (s.handler_level_div > 0)
            dice.count = (level + s.handler_level_div - 1) /
                         s.handler_level_div;
        has_dice = dice.count > 0 || dice.bonus != 0;
    }
    if (!has_dice && s.handler != DS_SPELL_HANDLER_SAVE_OR_DIE &&
        !ds_spell_effect_implemented(s.effect))
        return 0;

    area = ds_spell_is_area(&s) ||
           s.psp_variable == DS_PSP_MASS_DOMINATION;
    chosen = actor_of(c, target);
    single = chosen && chosen->alive && chosen->side != a->side ? chosen
                                                               : NULL;
    if (!area && !single)
        single = nearest_opponent(c, a);
    if (!area && !single)
        return 0;
    spell_cost(c, a, &s, single, &cost, &upkeep);
    if (area && single) {
        area_center = gpl_world_find_object(c->world, single->object);
        if (area_center) {
            area_cx = area_center->x;
            area_cy = area_center->y;
            area_radius = area_tiles(&s, level);
            area_shape = s.target;
        }
    }
    {
        int pay = pay_psionic(c, a, &s, cost);
        if (pay == 2)
            return 1;
        if (pay == 0)
            return 0;
    }

    save_cat = ds_spell_save_category(&s);
    a->attacks_left = 0;
    a->attacked = 1;
    logf(c, "%s casts %s!", a->name, s.name);
    {
        combatant *primary = single ? single : nearest_opponent(c, a);
        event_push(c, COMBAT_EV_CAST, a->object,
                   primary ? primary->object : 0, 0, spell_id, 0, 0);
    }
    for (i = 0; i < c->nactors; i++) {
        combatant *t = &c->actors[i];
        int dmg = 0, n;
        if (!t->alive || t->side == a->side)
            continue;
        if (!area) {
            if (t != single)
                continue;
        } else if (area_center &&
                   !area_hit(c, a, t, area_cx, area_cy, area_radius,
                             area_shape)) {
            continue;
        }
        if (spell_blocked(t, s.level)) {
            logf(c, "%s's minor globe absorbs the spell.", t->name);
            continue;
        }
        saved = 0;
        if (save_cat >= 0) {
            int need = t->saves[save_cat] - s.save_modifier -
                       save_bonus(t);
            if (need < 2)
                need = 2;
            if (roll(c, 20) >= need) {
                saved = 1;
                logf(c, "%s saves.", t->name);
            }
        }
        if (s.handler == DS_SPELL_HANDLER_SAVE_OR_DIE) {
            if (!saved) {
                logf(c, "%s is disintegrated!", t->name);
                apply_damage(c, a, t, t->hp > 0 ? t->hp : 1, spell_id);
            }
            if (c->result != COMBAT_ONGOING)
                break;
            continue;
        }
        if (dice.count > 0 || dice.bonus != 0) {
            n = roll_dice(c, &dice);
            if (saved)
                n /= 2;
            if (n > 0 && halves_damage(t, (unsigned)s.effect_type))
                n /= 2;
            dmg = n < 1 ? 1 : n;
            if (s.handler_add_ac)
                dmg += effective_ac(t);
        }
        if (dmg == 0) {
            /* no damage: an effect-only spell, and a successful save
             * negates the effect */
            if (!s.effect || saved)
                continue;
        } else {
            int before = t->hp;
            logf(c, "%s takes %d damage.", t->name, dmg);
            apply_damage(c, a, t, dmg, spell_id);
            if (s.handler == DS_SPELL_HANDLER_DRAIN && before > t->hp) {
                int gain = before - t->hp;
                a->hp += gain;
                if (a->hp > a->max_hp)
                    a->hp = a->max_hp;
                if (a->side == 0) {
                    gpl_party_member *m = party_of(c->world, a->object);
                    if (m)
                        m->hp = a->hp;
                }
                logf(c, "%s drains %d.", a->name, gain);
                event_push(c, COMBAT_EV_HEAL, a->object, a->object, gain,
                           spell_id, 0, 0);
            }
        }
        if (!saved) {
            int eu = upkeep;
            if (s.psp_variable == DS_PSP_MASS_DOMINATION) {
                int bi, bu;
                domination_cost(t->level, &bi, &bu);
                eu = bu;
            }
            apply_effect(c, a, t, &s, eu);
        }
        if (c->result != COMBAT_ONGOING)
            break;
    }
    slot_use(a, &s);
    return 1;
}

/* The caster's spell choice: a heal when badly hurt, otherwise area damage
 * when several opponents are up, then the first supported spell. */
static int pick_spell(gpl_combat *c, combatant *a)
{
    int i, opponents = 0;
    for (i = 0; i < c->nactors; i++)
        if (c->actors[i].alive && c->actors[i].side != a->side)
            opponents++;
    if (a->hp * 2 < a->max_hp) {
        for (i = 0; i < a->nspells; i++) {
            ds_spell_info s;
            if (!ds_spell_find(a->spells[i], &s))
                continue;
            if (s.handler != DS_SPELL_HANDLER_HEAL)
                continue;
            if (!actor_knows(c, a, s.id) || !slot_ok(a, &s))
                continue;
            return a->spells[i];
        }
    }
    for (i = 0; i < a->nspells; i++) {
        ds_spell_info s;
        ds_dice d;
        int has, lvl;
        if (!ds_spell_find(a->spells[i], &s))
            continue;
        if (!actor_knows(c, a, s.id) || !slot_ok(a, &s))
            continue;
        lvl = spell_caster_level(a, &s);
        has = ds_spell_damage_dice(&s, lvl, &d);
        if (!has && (s.handler == DS_SPELL_HANDLER_DAMAGE ||
                     s.handler == DS_SPELL_HANDLER_DRAIN)) {
            d = s.handler_dice;
            if (s.handler_level_div > 0)
                d.count = (lvl + s.handler_level_div - 1) /
                          s.handler_level_div;
            has = d.count > 0 || d.bonus != 0;
        }
        if (!has && s.handler != DS_SPELL_HANDLER_SAVE_OR_DIE &&
            !ds_spell_effect_implemented(s.effect))
            continue;
        if (s.target == DS_SPELL_TARGET_ALLY ||
            s.target == DS_SPELL_TARGET_SELF)
            continue; /* support spells are not picked by the AI yet */
        if (ds_spell_is_area(&s) && opponents < 2)
            continue;
        return a->spells[i];
    }
    return 0;
}

/* A feared creature spends its turn moving away from the nearest threat. */
static void flee_step(gpl_combat *c, combatant *a)
{
    gpl_object *oa = gpl_world_find_object(c->world, a->object);
    combatant *threat = nearest_opponent(c, a);
    gpl_object *ot;
    int best_dx = 0, best_dy = 0, best, d0, dx, dy;
    if (!oa || !threat)
        return;
    ot = gpl_world_find_object(c->world, threat->object);
    if (!ot)
        return;
    d0 = abs(oa->x - ot->x) + abs(oa->y - ot->y);
    best = d0;
    for (dy = -1; dy <= 1; dy++)
        for (dx = -1; dx <= 1; dx++) {
            int d, nx, ny;
            if ((!dx && !dy) || (dx && dy))
                continue; /* four-directional, like AI movement */
            nx = oa->x + dx;
            ny = oa->y + dy;
            if (!gpl_world_walkable(c->world, nx, ny) ||
                tile_occupied(c, nx, ny, a->object))
                continue;
            d = abs(nx - ot->x) + abs(ny - ot->y);
            if (d > best) {
                best = d;
                best_dx = dx;
                best_dy = dy;
            }
        }
    if (best > d0 && move_step(c, a, best_dx, best_dy))
        logf(c, "%s flees.", a->name);
}

static void ai_actor(gpl_combat *c)
{
    combatant *a = gpl_combat_current(c);
    combatant *target;
    gpl_object *oa, *ob;
    int step;
    if (!a || !a->alive || held(a))
        return;
    if (feared(a)) {
        flee_step(c, a);
        return;
    }
    target = nearest_opponent(c, a);
    if (!target)
        return;
    {
        int spell = pick_spell(c, a);
        if (spell && gpl_combat_cast(c, spell, target->object))
            return;
    }
    if (!is_adjacent(c, a, target) && a->missile_range > 0 &&
        combat_distance(c, a, target) <= a->missile_range) {
        /* spend every attack this turn (the missile rate column may be
         * >1), re-targeting if one falls; out of ammo breaks out and falls
         * through to closing on the target */
        while (a->attacks_left > 0) {
            target = nearest_opponent(c, a);
            if (!target || is_adjacent(c, a, target) ||
                c->result != COMBAT_ONGOING)
                break;
            if (!gpl_combat_attack(c, target->object))
                break;
        }
        if (a->attacks_left == 0 || a->missile_ammo_left == 0)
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

/* Resolve the first readied melee weapon from the combat record's weapon
 * chain. Missile weapons stay unwired until ranged combat lands. */
static void init_weapon(gpl_combat *c, combatant *a,
                        const gpl_party_member *m)
{
    ds1_item_chain chains[DS1_CHAIN_COUNT];
    int i;
    if (!c->items || !m->combat)
        return;
    if (ds1_party_inventory(c->items, m->combat, chains) < 0)
        return;
    {
        int have_melee = 0, have_missile = 0;
        for (i = 0; i < chains[DS1_CHAIN_WEAPONS].count; i++) {
            const ds1_item *item =
                &c->items->item[chains[DS1_CHAIN_WEAPONS].index[i]];
            const ds1_item1r *st = ds1_items_stats(c->items, item);
            int bonus;
            if (!st || st->sides == 0)
                continue;
            /* enchant is a byte; out-of-range values mean "not magical" */
            bonus = st->bonus + (item->enchant <= 20 ? item->enchant : 0);
            if (!have_melee && (st->class_bits & 1)) {
                a->weapon_dice = st->dice > 0 ? st->dice : 1;
                a->weapon_sides = st->sides;
                a->weapon_bonus = bonus;
                a->weapon_hit = bonus;
                have_melee = 1;
            }
            if (!have_missile && (st->class_bits & 2) && st->range > 0) {
                a->missile_dice = st->dice > 0 ? st->dice : 1;
                a->missile_sides = st->sides;
                a->missile_bonus = bonus;
                a->missile_hit = bonus;
                a->missile_range = st->range;
                a->missile_attacks = st->attacks; /* 2e missile rate column */
                a->missile_item = chains[DS1_CHAIN_WEAPONS].index[i];
                have_missile = 1;
            }
            if (have_melee && have_missile)
                break;
        }
        /* Ammunition and thrown weapons. A missile weapon fires until it
         * runs out: a matching ammo stack (class bit 8) supplies its
         * quantity, or the weapon itself is thrown (class bit 0x10) and is
         * consumed from its own stack. -1 (unlimited) is the default: when
         * no ammo item is present the engine has nothing to count, so it
         * keeps firing (scripted or ammo-less fixtures). */
        if (have_missile) {
            const ds1_item *mw = &c->items->item[a->missile_item];
            const ds1_item1r *mst = ds1_items_stats(c->items, mw);
            a->missile_ammo_left = -1;
            if (mst && (mst->class_bits & 0x10)) {
                a->missile_thrown = 1;
                a->missile_ammo_left =
                    mw->quantity > 0 ? mw->quantity : 1;
            } else {
                ds1_item_chain *cc;
                int ci;
                for (cc = chains, ci = 0; ci < DS1_CHAIN_COUNT; ci++) {
                    int k;
                    for (k = 0; k < cc[ci].count; k++) {
                        const ds1_item *it =
                            &c->items->item[cc[ci].index[k]];
                        const ds1_item1r *s =
                            ds1_items_stats(c->items, it);
                        if (s && (s->class_bits & 8) && it->quantity > 0) {
                            a->missile_ammo_left = it->quantity;
                            break;
                        }
                    }
                    if (a->missile_ammo_left >= 0)
                        break;
                }
            }
        }
    }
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
        a->missile_ammo_left = -1; /* unlimited unless init_weapon finds ammo */
        a->object = party[i];
        a->side = 0;
        a->hp = m->hp;
        a->max_hp = m->max_hp > 0 ? m->max_hp : m->hp;
        if (a->max_hp < a->hp)
            a->max_hp = a->hp;
        a->ac = m->ac ? m->ac : 10;
        {
            int k;
            for (k = 0; k < 6; k++)
                a->stats[k] = m->stats[k] ? m->stats[k] : 12;
        }
        a->str = a->stats[0];
        a->dex = a->stats[1];
        a->level = m->level > 0 ? m->level : 1;
        a->group = m->group ? m->group : DS_RULES_WARRIOR;
        a->psp = m->psp;
        a->max_psp = m->max_psp;
        init_weapon(c, a, m);
        if (m->attacks_num && m->attacks_den)
            gpl_combat_set_attacks(a, m->attacks_num, m->attacks_den);
        else if (a->missile_attacks > 0 && !a->weapon_sides)
            /* The readied weapon is missile-only (no melee): use its own
             * 2e missile rate column (IT1R attacks, e.g. a bow's 2/round).
             * A weapon usable both ways keeps the class melee rate, which
             * already covers the specialist melee column. */
            gpl_combat_set_attacks(a, a->missile_attacks, 1);
        else
            gpl_combat_set_attacks(
                a, ds_rules_attacks((ds_rules_group)a->group, a->level,
                                    m->specialized),
                2);
        a->nspells = m->nspells;
        if (a->nspells > GPL_COMBAT_SPELLS)
            a->nspells = GPL_COMBAT_SPELLS;
        memcpy(a->spells, m->spells, sizeof(a->spells));
        /* A loaded character has no curated list: derive it from the
         * SPST/PSST known bytes so the AI can use them too. */
        if (a->nspells == 0) {
            int id;
            for (id = 1; id <= GPL_SPELL_SLOTS &&
                         a->nspells < GPL_COMBAT_SPELLS; id++)
                if (m->spell_known[id - 1])
                    a->spells[a->nspells++] = id;
            for (id = 0; id < GPL_PSI_SLOTS &&
                         a->nspells < GPL_COMBAT_SPELLS; id++)
                if (m->psi_known[id])
                    a->spells[a->nspells++] = id + 139;
        }
        /* One slot pool per casting class, so a fighter/preserver uses the
         * preserver level and a cleric/preserver keeps the pools apart. */
        {
            int k, sl;
            a->ncasters = 0;
            for (k = 0; k < 3 && k < m->nclasses && a->ncasters < 3; k++) {
                int cid = m->classes[k];
                int lvl = m->levels[k];
                int class_has = 0;
                if (!cid || lvl <= 0)
                    continue;
                for (sl = 1; sl <= 5; sl++) {
                    int n = ds_rules_spell_slots(cid, lvl, sl);
                    if (n > 0)
                        class_has = 1;
                    a->class_slots[a->ncasters][sl] = n;
                }
                if (class_has) {
                    a->caster_class[a->ncasters] = cid;
                    a->caster_levels[a->ncasters] = lvl;
                    a->ncasters++;
                }
            }
            a->slots_enforced = a->ncasters > 0;
            a->caster_level = a->ncasters > 0 ? a->caster_levels[0]
                                              : a->level;
        }
        {
            int k;
            /* The 58-byte combat record has no save bytes (they live in the
             * character record and are write-only at runtime); use the 2e
             * class/level tables. */
            for (k = 0; k < DS_SAVE_CATEGORIES; k++)
                a->saves[k] = ds_rules_saving_throw(
                    (ds_rules_group)a->group, a->level, (ds_save_category)k);
        }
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
        a->missile_ammo_left = -1;
        a->object = foes[i];
        a->side = 1;
        a->hp = a->max_hp = ENEMY_HP;
        a->ac = ENEMY_AC;
        a->str = ENEMY_STR;
        a->dex = ENEMY_DEX;
        a->stats[0] = ENEMY_STR;
        a->stats[1] = ENEMY_DEX;
        a->stats[2] = a->stats[3] = a->stats[4] = a->stats[5] = 12;
        a->level = ENEMY_LEVEL;
        a->group = DS_RULES_WARRIOR;
        {
            int k;
            for (k = 0; k < DS_SAVE_CATEGORIES; k++)
                a->saves[k] = ds_rules_saving_throw(
                    (ds_rules_group)a->group, a->level, (ds_save_category)k);
        }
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

void gpl_combat_set_items(gpl_combat *c, const ds1_items *items)
{
    if (c)
        c->items = items;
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
