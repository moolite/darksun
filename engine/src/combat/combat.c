/* engine/src/combat/combat.c — deterministic combat.
 *
 * The arena encounter needs a real fight: initiative, movement, to-hit,
 * damage, death and victory/defeat. Everything here is native and uses the
 * world tile grid. Melee reads the readied weapon's IT1R dice when the item
 * tables are supplied; spells read the game's 196-record power table
 * through engine/spell.h. MORALE is the FEAR effect, not a roll: DS1 has
 * no morale check (no HP-fraction flee, no rout die) - see the feared()/
 * flee_step block below and tests/test_morale.c (verified negative).
 *
 * What was TRACED in the oracle (DSUN.EXE, file offsets cited inline) and is
 * used here: the random number (fn_822 @0x822: LCG *0x015A4E35+1, value =
 * high word, die = value*N/32768+1; the swing's die is the 1..20 variant
 * fn_648c1 @0x648c1 draws), the to-hit base (fn_87666 @0x87666: 20 -
 * (HD-1)/12, stored as party-record +0x1f) and the swing itself (fn_79a71
 * @0x79a71 + fn_79d3c @0x79d3c: d20 score vs charrec +0x36, no THAC0 and
 * no ability column). The melee DAMAGE side is traced too: fn_72976
 * (0x72976) adds IT1R +0xe and the instance enchant, and the hit-result
 * ladder fn_79bf9 (0x79bf9) - see roll_damage's comment, there is no
 * ability column in it. The per-class spell/level terms (fn_7cbb0's bit
 * sets over runtime seg 0x3c0) are not in the image, so the PHB
 * transcription in engine/rules.h is still the stand-in there and is
 * marked INFERRED at the place it is used.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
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
/* Script-spawned enemies carry no record in the stats tables the original
 * reads, so there is nothing in the oracle to copy: these are the demo's own
 * numbers. ENEMY_LEVEL also feeds the derived THAC0 in roll_attack, so it
 * must stay >= 1. */
#define ENEMY_DICE 1 /* script foes' natural attack (GUESS: 1d6, 2e bite) */
#define ENEMY_DICE_SIDES 6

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

/* The game's random number: a 32-bit Borland LCG, seed = seed*0x015A4E35+1
 * modulo 2^32, value = HIGH WORD of the seed (0..65535). TRACED - bytes
 * verified in the oracle at file 0x822:
 *   fn_822  resident 0x822 (image 0x822 == file 0x5c22):
 *     8b 0e 24 41          mov cx,[0x4124]   ; seed hi
 *     8b 1e 22 41          mov bx,[0x4122]   ; seed lo
 *     ba 5a 01 / b8 35 4e  mov dx,0x15a / mov ax,0x4e35
 *     e8 a6 ff             call fn_7d9       ; unsigned 32x32 -> dx:ax
 *     05 01 00 / 83 d2 00  add ax,1 / adc dx,0
 *     89 16 24 41 / a3 22 41   seed = dx:ax (hi:lo)
 *     a1 24 41 / 99        mov ax,[0x4124] ; cwd   -> returns the HIGH word
 *   fn_7d9  resident 0x7d9 is a plain 16x16 four-part multiply, so the step
 *     is exactly seed*0x015A4E35+1 mod 2^32 (the add cannot carry out).
 *   fn_814  resident 0x814 seeds it: [0x4124] = 0, [0x4122] = arg.
 * Consumers that ARE mapped (overlay 5, stub 41be0) show the die shape:
 *   fn_589b6 file 0x589b6 (0x589bb): `9a 22 08 00 00` (fn_822), then
 *     66 0f bf c0 / 66 6b c0 14 / 66 bb 00 80 00 00 / 66 99 / 66 f7 fb
 *     40  ->  value*20/0x8000 + 1        = the game d20, 1..21
 *   fn_58c60 (0x58c60):      value*[bp+8]/0x8000 + 1, accumulated over
 *                            [bp+6] draws   = [bp+6]d[bp+8]
 *   fn_593c0 (0x593c0/0x593e9), fn_59bd8 (0x59bd8): value*15/0x8000 + 1
 *                            = d15 (stat rolls)
 * and the skillroll host (fn_5ece resident 0x5ece: seed = arg, one step,
 * /32768) returns 0..arg. So the game does NOT take `value mod N`: it
 * scales by N/32768 and adds 1.
 * The swing's own roll site is fn_648c1 file 0x648c1 (bytes verified):
 *   for (i = 0; i < n; i++) sum += fn_822() * sides / 0x8000 + 1;
 *   return sum;              ; nd(sides), 0 when n < 1
 * so every game die is 1..N with the 0x8000 divisor (the *20 draw is 1..20,
 * a 21 is unreachable). Other combat call sites whose operand is not yet
 * mapped keep ONE assumption: that a combat "roll N" means a dN (1..N). Uniformity is not an assumption: the high word of an LCG with
 * odd multiplier and modulus 2^32 is equidistributed over 0..65535 (mod
 * 2^16 the recurrence is seed = seed*0x4E35+1, period 2^16), so
 * value*N/32768 is a fair die. The old code's `(seed >> 16) & 0x7FFF`
 * never reached 32768 and biased every roll. */
/* fn_822 returns the HIGH word; a die is value*N/32768+1 (fn_648c1: imul
 * sides / idiv 0x8000 / inc). value must be the 15-bit word (0..32767): the
 * full 0..65535 word makes value*N/32768 span 0..2N-1 (d4 -> 1..9). LCG
 * simulation shows &0x7FFF is uniform 1..N. */
static int rng_value(gpl_combat *c)
{
    c->rng = c->rng * 0x015A4E35u + 1u;
    return (int)((c->rng >> 16) & 0x7FFFu);
}

/* Die N (1..N inclusive), the oracle's shape (see rng_value above).
 * ASSUMPTION: the combat call sites whose operand is not mapped roll a dN;
 * the die maths itself is not assumed. */
static int roll(gpl_combat *c, int sides)
{
    if (sides < 1)
        sides = 1;
    return rng_value(c) * sides / 32768 + 1; /* signed mul, idiv 0x8000 */
}

/* 0..n-1 in one draw. ASSUMED shape: the mapped callers of the game RNG
 * (fn_589b6 file 0x589b6, fn_593c0 file 0x593c0, fn_59bd8 file 0x59bd8)
 * all do value*N/0x8000+1, so a container index without the +1 is the only
 * way left to read the same routine; it is used for the mirror-image pick
 * (charges+1 outcomes, 0 = the real target). */
static int roll_range(gpl_combat *c, int n)
{
    if (n < 1)
        return 0;
    return rng_value(c) * n / 32768;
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
static int slowed(const combatant *t);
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

/* engine/combat.h declares this as taking no argument, so the real one has
 * a different name. */
static void tick_effects_impl(gpl_combat *c);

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

/* THE SWING SITE. fn_79a71 (file 0x79a71-0x79bc5, overlay 28, bytes
 * verified) is the melee to-hit test; its argument shape is (obj, id,
 * flag, who) with obj = an actor index into 0x360:actor[] (3-byte records),
 * id = a 0x3a combat-record index, who = a 0x20-byte arena-actor index.
 * The whole chain, decoded 2026-12-06:
 *
 *   A. actor record 0x3b0:[who*0x20]  (stride 0x20 verified by every
 *      reader, e.g. fn_751a1 0x751b9 `di<<5` + 0x30)
 *        +0x4a  word  state flags (tested against 0x86, fn_79a71 0x79b6a;
 *                      low bit 1 = ALLOWED, 0x79a89: bit clear -> miss)
 *        +0x4f  byte  bit0 also the allow gate; bits 5-7 a 3-bit "kind"
 *                      (6 = forced miss, 0x79ae2) and bits 0-4, read
 *                      SIGNED as (b<<11)>>12 = (byte<<3)>>8, added to the
 *                      score in 0x79baf.
 *   B. score = fn_79a71's d20 + fn_79d3c + (kind nibble); a hit is
 *      score < charrec[+0x36]  (0x79bb7 `cmp al,[bp-1]` / `jnc` -> 1).
 *   C. charrec[+0x36] is the record's THRESHOLD byte, i.e. the victim's
 *      ARMOR CLASS: fn_7b66c reads charrec +0x2b/+0x2e/+0x31/+0x34 as
 *      four base scores and +0x36 is one more of the same block - an
 *      8-bit truncated, signed AC. Its producer is not in the unit map
 *      (the character sheet at file 0x5f4xx prints AC from it).
 *   D. fn_79d3c's sums are a tiny ladder on the 0x58 combat record's
 *      flag bytes (field ids 0x10/0x49 etc., engine/fieldmap.c) - see
 *      the term list below - ending in "+1 if the worn armor's record
 *      allegiance byte (+0x1d) matches the party row's, else -1".
 *   E. fn_79bf9 (file 0x79bf9, HEAD SLICE that tests a 0x49 record field
 *      against 0x4b and reads charrec +0x18) is a scroll/UI hit-test
 *      variant, NOT part of the swing: nothing references it.
 *
 * The game's d20 is NOT roll(20): every mapped caller divides by 0x8000
 * (fn_589b6, fn_58c60, fn_593c0), so d20 = v*20/0x8000+1 is 1..20 with
 * 21 unreachable. clib rand() (fn_822 path) is level 5 of fn_648c1
 * (file 0x648c1): seed = (seed*0x41C64E6D + 0x3039) mod 2^32 replaces the
 * fn_822 LCG state, then the fn_822 "value = high word, *N/0x8000+1" shape
 * is unchanged. fn_79a71 calls it with 0x140001 (a constant job id).
 *
 * No Dex column, no Str column and no THAC0 term exist in this chain.
 * Our combatant model has none of the arena/record bytes, so the model
 * keeps the traced SHAPE - d20 + a small class/level margin compared
 * against the victim's AC - with the margin from the PHB table (INFERRED;
 * the original's is fn_7cbb0's bit-set over seg 0x3c0, not in the image). */
#define COMBAT_STATUS_STATUE 3
/* the swing's allowance/threshold bytes live at 0x3b0:actor.f4f.f0 and
 * charrec +0x36. Our model has no arena records: every actor may swing
 * (bit 0 set) and carries no kind nibble. */
#define SWING_ALLOWED 1
#define SWING_KIND 0

static int party_status(gpl_combat *c, const combatant *a)
{
    gpl_party_member *m = party_of(c->world, a->object);
    return m ? m->combat[0x1c] : 0;
}

/* fn_79d3c's +1/-1 tie-break needs a party row; our rows carry one shared
 * byte per formation, so the self-compare is always equal. */
static int party_row_bonus(gpl_combat *c)
{
    int i;
    for (i = 0; i < c->nactors; i++)
        if (c->actors[i].side == 0 && party_of(c->world, c->actors[i].object))
            return 1;
    return 0;
}

static void roll_initiative(gpl_combat *c)
{
    int i, j, bonus = party_row_bonus(c);
    for (i = 0; i < c->nactors; i++) {
        c->order[i] = i;
        c->actors[i].initiative = 0;
        /* fn_79a71 0x79b15-0x79b1f: a participant whose combat record
         * +0x1c is 3 (STATUE) returns 0 before the roll */
        if (party_status(c, &c->actors[i]) == COMBAT_STATUS_STATUE)
            continue;
        {
            /* fn_648c1(1, 20): 1..20 (see rng_value) */
            int n = rng_value(c) * 20 / 0x8000 + 1;
            /* 0x79b59/0x79b5f test the RAW d20 value: 1 = no action,
             * 0x14 (20) = always acts first. */
            if (n == 1)
                n = 0;
            else if (n == 20)
                n = 1000;
            else if (c->actors[i].side == 0)
                n += bonus;
            c->actors[i].initiative = n;
        }
    }
    /* equal scores keep table order (0x9bb7's `>=` lets the first
     * evaluator win) */
    for (i = 1; i < c->nactors; i++) {
        int key = c->order[i];
        j = i - 1;
        while (j >= 0 &&
               c->actors[c->order[j]].initiative <
                   c->actors[key].initiative) {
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
    /* Slow (0x2f): half the attack rate while the effect lasts. The rate
     * is halved by doubling the denominator before the credit accrues. */
    if (a->neffects > 0 && slowed(a)) {
        a->attack_credit += a->attacks_num;
        a->attacks_left = a->attack_credit / (a->attacks_den * 2);
        a->attack_credit %= a->attacks_den * 2;
    } else {
        a->attack_credit += a->attacks_num;
        a->attacks_left = a->attack_credit / a->attacks_den;
        a->attack_credit %= a->attacks_den;
    }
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
    tick_effects_impl(c);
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

/* gpl_combat_option: the engine's single entry for a combat ACTION.
 *
 * WHAT THE ORIGINAL DOES (verified from the bytes, 2026-12-10): the
 * handler at file 0x8027b is ICON-driven. It reads the mouse pixel
 * DS:0369, shifts it right 5 to get the pixel's map/icon cell, and uses
 * that as the pointer into the icon table ([bx+0x15] * 0x48); 0x22 (34)
 * is the index used when the pointer is over no icon. The groups of icons
 * are walked by sub_801d0(index, delta, value) (file 0x801c6), which
 * clamps to 0..0x23 and wraps at 0x7ffe, skipping empty entries. The
 * 20-entry switch at 0x800a3 therefore selects ICON-GRID entries, not
 * movement steps.
 *
 * The eight directions come from the WALKER copy of the switch (file
 * 0x812d6), a different routine that keeps stepping while the walk stays
 * legal (bounded at 0x140 cells). We expose the directions here because
 * they are the only combat action the keyboard can ask for today; the
 * icon grid will map its entries onto the same entry point. The numbers
 * are OUR action ids (see COMBAT_ACTION_* in combat.h), not the original's
 * icon ids. */
enum {
    COMBAT_OPTION_LAST = 20,
    COMBAT_OPTION_END_TURN = 15,
    COMBAT_OPTION_STEPS = 12
};

int gpl_combat_option(gpl_combat *c, int option)
{
    combatant *a;
    int i, taken = 0;
    const int8_t *step;

    if (!c || c->result != COMBAT_ONGOING || c->current < 0)
        return 0;
    if (option < 1 || option > COMBAT_OPTION_LAST)
        return 0;
    a = &c->actors[c->current];
    if (!a->alive)
        return 0;
    if (option == COMBAT_OPTION_END_TURN) {
        gpl_combat_end_turn(c);
        return 1;
    }
    if (option > 8)
        return 0; /* the remaining options need the spell/attack surface */
    if (held(a) || feared(a))
        return 0;
    step = combat_facing_step[option - 1];
    for (i = 0; i < COMBAT_OPTION_STEPS; i++) {
        if (!move_step(c, a, step[1], step[0]))
            break;
        taken++;
    }
    return taken > 0;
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

/* The shipped game's to-hit base for a party record. TRACED:
 *   fn_87666 file 0x87666 (overlay 41, stub 43120, called from the
 *     level-up chain fn_879ca 0x7a82):
 *       fn_876c3(0, buf, arg)            ; 4-entry class pool
 *       for (i = 0; i != 4; i++) {
 *           v = (signed char)buf[i*2] - 1;
 *           v = v * (signed)es:[0x420 + i*4 + 3] / 12;   ; signed idiv
 *           if (v > best) best = v;
 *       }
 *       return 20 - best;                ; 0x876bc: mov ax,0x14 / sub ax,si
 *   fn_66cb8 file 0x66cb8 (overlay 17, stub 422e0) stores that return in
 *     party-record byte +0x1f of the DGROUP 0x1665 table (stride 0x3a);
 *     fn_58113 file 0x58113 (overlay 5) reads it back as the signed base.
 * The divisor 12 and the base 20 are literals in the unit. The seg-0x420
 * input row is runtime-built; the SAVE01.SAV party's +0x1f (19/19/18 for
 * levels 3/3/5) fixes the shape at one point per twelve levels.
 * Our records carry class/level (2e group) and no class pool, so the
 * faithful form (ASSUMPTION: HD = level) is 20 - (level-1)/12, which is
 * what ds_rules_thac0() now returns for every group. */
static int thac0_from_hd(int hd)
{
    return ds_rules_thac0(DS_RULES_WARRIOR, hd);
}

/* Every combatant carries its own AC in row +0x1a (SAVE/5 byte 26); the
 * byte at +0x1f is the character's to-hit base, so the score is compared
 * against THAC0(from HD) - AC(victim). */
static int hit_thac0(const combatant *a)
{
    if (a->level > 0 && (ds_rules_group)a->group == DS_RULES_WARRIOR)
        return thac0_from_hd(a->level);
    /* one to-hit number per character: ds_rules_thac0 is the same HD
     * formula for every group (the PHB brackets do not apply) */
    return ds_rules_thac0((ds_rules_group)a->group, a->level);
}

/* Item/stat plumbing around the swing (bytes verified), kept because the
 * IT1R delta below comes from it:
 *  fn_7b66c (0x7b66c) copies char-row +0x2b/+0x2e/+0x31/+0x34 into four
 *   caller words (w0..w3); for record 0 it forces w1/w3 to 2 / max(w3,10)
 *   on a two-handed item (flags 0x40) and to max(.,1)/max(.,0xa) on a
 *   missile item (flags 0x20, 0x7b733). charrec +0x36 - the swing's
 *   threshold - is the next score byte of that same block.
 *  fn_7b758 (0x7b758) seeds w0..w5 from char-row +0x1b (65 STR/DEX/... on
 *   every shipped record - NOT a raw score, see the fight helper's note
 *   in ruleset_ds1.c), then walks the equipped IT1R rows (fn_7b7c7; cs
 *   table 0x2f00 = {0x13,0x3f..0x44}, stride 0x15):
 *     IT1R +0xf == 0x13      -> w0 = max(w0, 0x18)        (0x7b7f8)
 *     flags 0x40, +0xe < 0x20 -> w2 += +0xe               (0x7b932)
 *     flags 0x10, +0xe < 0x10 -> w1 += +0xe               (0x7b90e)
 *     +0xe >= 0xe0            -> w1 -= +0xe - 0x1f        (0x7b999)
 *   Those words feed the ACTION records, not the swing: fn_79a71 and
 *   fn_79d3c never read them.
 * The hit test itself is in fn_79a71 (see the block above): score (1..20)
 * < charrec[+0x36], i.e. the swing is AC-relative. The engine keeps the
 * unreduced THAC0 base minus the AC, the d20, the IT1R delta (+0xe,
 * enchant <= 20) and the arena slot term (0x3b0:+0x4f>>5&7 -> +0xe, +1 per
 * point over 3, clamp 0x18; 0x7b832).
 * Ironskin makes physical attacks miss outright (engine effect rule). */
static const ds1_item1r *melee_weapon(gpl_combat *c, const combatant *a,
                                      const ds1_item **instance)
{
    ds1_item_chain chains[DS1_CHAIN_COUNT];
    gpl_party_member *m = party_of(c->world, a->object);
    int i;
    if (instance)
        *instance = NULL;
    if (!c->items || !m || !m->combat)
        return NULL;
    if (ds1_party_inventory(c->items, m->combat, chains) < 0)
        return NULL;
    for (i = 0; i < chains[DS1_CHAIN_WEAPONS].count; i++) {
        const ds1_item *item =
            &c->items->item[chains[DS1_CHAIN_WEAPONS].index[i]];
        const ds1_item1r *st = ds1_items_stats(c->items, item);
        if (st && st->sides > 0 && (st->class_bits & 1)) {
            if (instance)
                *instance = item;
            return st;
        }
    }
    return NULL;
}

/* 0x7b832/0x7b808: slot += item delta, clamped to [3, 0x18]. */
static int arena_slot_term(const gpl_combat *c)
{
    int slot = (int)((c->state_flags >> 5) & 7), delta = 0;
    if (slot < 3)
        return 0;
    slot += delta;
    if (slot > 0x18)
        slot = 0x18;
    (void)slot;
    return delta;
}

static int swing_hit(gpl_combat *c, const combatant *a, combatant *b,
                     int ranged)
{
    const ds1_item1r *st = ranged ? NULL : melee_weapon(c, a, NULL);
    int delta = 0, score, threshold;
    if (st)
        delta = (st->flags & 0x10) ? (st->bonus < 0x10 ? st->bonus : 0)
                                   : (st->bonus < 0x20 ? st->bonus : 0);
    /* 0x79a89: actor[who].f4f bit 0 clear -> miss before any roll */
    if (!SWING_ALLOWED)
        return 0;
    /* SCORE - the original's d20 here is v*20/0x8000+1 (1..20, see
     * rng_value), NOT roll(): the 0x8000 divisor is the traced shape of
     * every mapped fn_648c1 caller. */
    score = rng_value(c) * 20 / 0x8000 + 1;
    if (score == 1) /* 0x79b59: a 1 never hits */
        return 0;
    if (score == 20) /* 0x79b5f: a 20 always does */
        return absorb_attack(c, b) ? 0 : 1;
    /* after the d20: fn_79d3c's record ladder, then the kind nibble */
    score += a->weapon_hit + delta + arena_slot_term(c) + SWING_KIND;
    /* THRESHOLD - charrec +0x36 (the victim's truncated AC) - i.e. the
     * traced hit test is AC-relative, not THAC0-relative. Our model keeps
     * its unreduced THAC0 as the base and subtracts the AC, which is the
     * same comparison when the base is 20 (the game's 1st-level value);
     * for higher-level actors the PHB -2..-9 base makes them better than
     * the original, whose THAC0 only moves one point per twelve HD. */
    threshold = hit_thac0(a) - effective_ac(b);
    if (score >= threshold && absorb_attack(c, b))
        return 0;
    return score >= threshold;
}

static int roll_attack(gpl_combat *c, const combatant *a, combatant *b)
{
    if (immune_physical(b))
        return 0;
    return swing_hit(c, a, b, 0);
}

/* fn_79bf9's `testb $0x10,%es:(%bx)` rung (0x79c7d): arg5's constructor,
 * decoded. fn_79bf9 itself never reads IT1R, but its CALLER's caller fills
 * the arg5 record from the readied weapon, whose word[+0] IS the IT1R
 * class word (see the "arg5 CONSTRUCTOR" block below).
 *
 * The real body, file 0x79bf9-0x79d3b (VERIFIED byte-for-byte):
 *   0x79bf9  push bp / mov sp,bp / sub $0xa,sp / push si / push di
 *   0x79c01  mov 0xa(%bp),%di          ; arg3 -> di  (NOT a record build:
 *                                       this is the second body insn)
 *   0x79c43  les 0xe(%bp),%bx          ; arg5 = far ptr to a record
 *   0x79c46  testb $0x4,%es:0x4(%bx)   ; bit2 of arg5 word[+4]
 *   0x79c50  cmpb $0x3,%es:0x1c(%bx)   ; charrec[+0x1c]==3 (statue)
 *   0x79c5a  cmpw $0x4b,0x14(%bp) ; 0x79c63 cmpb $0x9,charrec[+0x18]
 *   0x79c73  testw $0x38,0x12(%bp)     ; the gate (hit-result flags, arg7)
 *   0x79c7d  testb $0x10,%es:(%bx)     ; bit4 of arg5 WORD[+0]
 *   0x79c83  sub $0x2,%si
 *   0x79c86  or si,si / jle 0x74905
 *   0x79c8a  push $0x49; push arg4; lcall $0x598,$0xbb  ; the 0x49 lookup
 *   0x79ceb  charrec(arg4)[+0x1d] vs charrec(idx)[+0x1d] ; == -> si+=1,
 *            else si-=1                        ; +0x1d = the allegiance
 *                                              byte (fieldmap 0x4a)
 *   0x74905  cmpw $0x8c,arg8 -> si += fn_4e0:0x7f(1,di,di)
 *   0x7491a  if arg9==0 && (arg7 & 0x800) -> si = arg5_word[+0] + 0xa
 *   0x74930  si<0 -> 0 ; return si
 *
 * arg5 ([bp+0xe]) is a far pointer the CALLER builds (fn_78e32 passes
 * ss:(bp-0x12)); 0x79c7d reads a word inside THAT record, not the IT1R
 * row. 0x79c01 is `mov 0xa(%bp),%di`, so the old "0x79c01 builds record d"
 * citation was a misread of the arg3 load - re-derived above.
 *
 * arg5 IS built from the readied weapon, so a bit-4 in IT1R byte 0 DOES
 * subtract 2 (0x79c83) on the return si; the verified FLOOR (0x74930) then
 * clamps si at 0 and fn_78e32's /0x64 scale keeps a landed blow >= 1.
 * MODELLED: the -2 rung (class word bit 4) and the floor. Only one shipped
 * row takes the rung: GPLDATA IT1R #84, class_bits 0x11 = melee|thrown.
 * INFERRED / not modelled: word[+4] bit2 and byte +0x1c (see the
 * constructor table). */

/* ARG5 CONSTRUCTOR — how the hit-result ladder's record is built
 * (fn_78c1a, file 0x78c19-0x78ff9, the swing engine; fn_78e32 is its TAIL
 * at 0x78e32..0x78ff9 that calls fn_79bf9 and applies the scale).
 * VERIFIED against the overlay stream (fbov: ovl 28 code starts at file
 * 0x73530; near-call targets are overlay-relative, so read them from the
 * stream, not from key+0x5400). The record is ss:(bp-0x12).
 *
 *   fn_78c1a(di = attacker, si = enemy, arg6=target score word,
 *            arg8 = the <bp+0x14> combat-result code, arg9 = <bp+0x16>,
 *            arg0xa = <bp+8> signature, arg0xc/0xe late-bound):
 *   0x78cc3  lea -0x12(bp); push di ; lcall 0x598:0x25 -> the WORD[+0]
 *            producer: fn_getfield(type, idx, *out) (fn_838a, the
 *            per-type field resolver fieldmap.c reproduces); di is arg1
 *   0x78cd0  lea -0x1c(bp); push arg0xa ; lcall 0x598:0x25 (a snapshot)
 *   0x78ce9  es:0x49(si) (0x3b0 actor word, lo = status field 0x49) -> [bp-0x1e]
 *   0x78d0e  push arg0xc(byte); push si ; lcall 0x598:0x75 -> [bp-0x20]
 *   0x78d38  call 0x7a085(di, arg0xa, &rec, si, arg8, arg9) - resolves the
 *            actor's field type and rewrites SAVE/3 types 1/3 to the
 *            item/IT1R type, i.e. THE READIED WEAPON enters here
 *   0x78d6e  call 0x7a539(...) - the record is now populated
 *   0x78db0  call fn_79a71 only to update the to-hit bookkeeping
 *   0x78e32  push byte [bp-1]; si; arg0xa; ss:&rec; di; arg6; *arg5
 *   0x78e4f  call fn_79bf9(...) -> AX = the ladder's si
 *   0x78e58  *arg5 = AX ; 0x78e5b..7b  *arg5 = AX * arg5_word[+0] / 0x64
 *            (the scale; a nonzero result sets result bit 0 and calls the
 *            hit helper fn_79a01)
 *
 * WORD[+0]: the only SAVE/3 producer of a low word in the object graph is
 * the item instance (type 1). If it were the combat record (type 2), the
 * low word would be type-2 field 0x00, which fieldmap does NOT map. The
 * instance's pool size is 21 and its low word is the IT1R CLASS WORD
 * (class_bits at IT1R +0). The shipped table agrees: the only melee row
 * with bit 4 in that word is IT1R #84 (class_bits 0x11, MELEE|THROWN).
 * See G7 in tests/test_damage.c. (INFERRED: the exact type that
 * 0x78d38 rewrites to, and that di's chain head is the readied weapon -
 * 0x7a085/0x7a539 are not fully decoded.)
 *
 * WORD[+4] bit2 and BYTE[+0x1c]: NOT traced to a producer. 0x79c46 sets
 * si = arg6 (the caller's target score word, [bp+6]) when word[+4] bit2
 * is set or the enemy charrec +0x1c == 3 (statue); 0x74850 reads
 * byte[+0x1c] on the ENEMY's character record, not on arg5. Not modelled.
 */

/* MELEE DAMAGE — what the bytes put on top of the dice (all STATIC; no
 * live trace and no runtime table is needed):
 *
 *  A. THE DICE. IT1R +0xc (sides) and +0xd (dice), read by the attack
 *     action builder fn_72976 (0x729e3/0x729f4 push +0xd then +0xc into
 *     fn_508:0x5c) and by the weapon-sheet renderer fn_728b3 (0x728be
 *     reads the +0xb..+0xe columns). Rolled with the RNG's die shape
 *     (fn_648c1 0x648e0-0x648fd: value*N/0x8000+1).
 *
 *  B. THE FLAT TERMS. fn_72976 0x7299f..0x729d1, pushed to fn_508:0x5c
 *     (0x729e3 +0xd dice, 0x729e2 +0xc sides, 0x729dd +0xe bonus):
 *       flat = (signed)IT1R +0xe                     (weapon.bonus)
 *            + (signed)INSTANCE +0x14 when 0..0x14   (ds1_item.enchant,
 *              the byte range check - out of range means "not magical")
 *            + fn_508:0x52 per-character term        (the same probe the
 *              to-hit width uses, 0x729c6/0x729ca; INFERRED, see below)
 *     fn_5eba9 is NOT here: its 0/-1/-2 material delta has three callers,
 *     all on the character sheet (0x729c6 and 0x72a2d, fn_57010 0x57138,
 *     fn_58892 0x588ea), and it returns 0 for the shipped materials 0/2
 *     (jump table {0,0,-1,-2} at 0x5ebfd; 0x5ebe1 also rejects a magical
 *     IT1R +0x14). Sheet/save arithmetic, never combat.
 *
 *  C. THE HIT-RESULT LADDER fn_79bf9 (file 0x79bf9-0x79d3b; the caller is
 *     fn_78e32, which `call 0x747f9` at file 0x78e4f). The body is
 *     re-derived from the bytes (the full instruction list is in the
 *     block above). It does NOT build a record: 0x79c01 is
 *     `mov 0xa(%bp),%di` (arg3), the second body instruction. arg5
 *     ([bp+0xe]) is a far pointer to a record the CALLER builds; the
 *     ladder reads arg5 word[+0] (bit 4 -> si-=2, 0x79c7d; and as the
 *     +10 source, 0x7492a), arg5 word[+4] bit 2 (0x79c46), and arg5 byte
 *     +0x1c (0x74850). The IT1R row is never read here.
 *     The verified rungs:
 *       0x79c46 arg5 word[+4] bit2 set OR charrec[+0x1c]==3 -> si = arg2
 *       0x79c5a arg8 == 0x4b AND charrec[+0x18] == 9       -> si = si*2
 *       0x79c73 testw $0x38,arg7 ; 0x79c7d arg5 word[+0] bit4 -> si -= 2
 *       0x79c86 si <= 0                                    -> to the floor
 *       0x79c8a push $0x49; push arg4; lcall $0x598,$0xbb   ; the 0x49
 *               lookup (field 0x49 = status, combat record +0x1c;
 *               fieldmap.c) resolves a runtime object-table slot (seg
 *               0x360 offset 0x106, stride 0xa, count DGROUP 0x1e24)
 *       0x79ceb charrec(arg4)[+0x1d] vs charrec(looked-up)[+0x1d]
 *               -> si += 1 if equal else si -= 1  (+0x1d = the allegiance
 *               byte, fieldmap 0x4a; same rung ruleset_ds1.c documents for
 *               fn_79d3c)
 *       0x74905 arg8 == 0x8c -> si += fn_4e0:0x7f(1,di,di)
 *       0x7491a arg9 == 0 AND (arg7 & 0x800)  -> si = arg5 word[+0] + 0xa
 *       0x74930 si < 0 -> 0 ; return si
 *     fn_78e32 then scales the returned word by a caller percentage and
 *     divides by 100; the >= 1 floor is the ladder's own 0x74930 clamp.
 *     MODELLED: the -2 (word[+0] bit4 -> IT1R class word bit 4, 0x74883)
 *     and the floor (0x74930). STILL INFERRED / not modelled: word[+4]
 *     bit2 (0x79c46 -> si = arg6), the 0x4b/charrec+0x18 si*=2 rung
 *     (0x74863, the character record's icon), the 0x49 join +-1 (needs the
 *     runtime seg 0x390 object table), the 0x8c rung (0x74905) and the
 *     arg7&0x800 -> word[+0]+0xa rung (0x7491a). The observed outcome for
 *     the shipped melee rows - a landed blow's dice add on top of the
 *     flat terms, floored at 1, minus 2 only for IT1R #84 - is what the
 *     engine keeps.
 *
 * NOT IN THE FORMULA (each refuted by its bytes):
 *   - No Strength/ability column anywhere: fn_79a71 and fn_79bf9 read no
 *     charrec stat byte and never call fn_7cbb0. The PHB
 *     ds_rules_str_damage column that used to be added here had no byte
 *     behind it and is no longer used by combat (it survives only as the
 *     character-sheet line).
 *   - fn_79d3c (0x79d3c-0x79e8b) is the TO-HIT ladder only: fn_79a71 adds
 *     its return to the d20 at 0x79b9a, then stores it as a byte, so any
 *     score of 21+ is truncated and misses. No damage caller exists.
 *   - fn_77c1a is not an image instruction address at all: the DSUN.EXE
 *     MZ header (mz.py cparhdr) ends at file 0x582a0, and every byte of
 *     [0x77c1a, 0x77c60) is 0x00 (the only non-zero byte in the whole
 *     0x750e0-0x77c60 range is 0x77c03 = 0x28, snapshot padding). The
 *     real overlay-25 code before it is file 0x779b5-0x77c03.
 *
 * Still the demo's placeholder: the unarmed 1d6 fallback when no IT1R row
 * is readied. INFERRED and not modelled: B's per-character probe (no
 * per-class level row in our members) and C's word[+4]/charrec-icon/0x49
 * join/0x8c/arg7-0x800 rungs. Modelled: the -2 (arg5 word[+0] = the IT1R
 * class word, see the "arg5 CONSTRUCTOR" block) and the 0x74930 floor. */
static int roll_damage(gpl_combat *c, const combatant *a)
{
    const ds1_item *inst = NULL;
    const ds1_item1r *w = melee_weapon(c, a, &inst);
    int count = a->weapon_dice > 0 ? a->weapon_dice : ENEMY_DICE;
    int sides = a->weapon_sides > 0 ? a->weapon_sides : ENEMY_DICE_SIDES;
    int d;
    if (w) {
        /* the row IS the weapon: no silent fallback to the unarmed 1d6 - a
         * 0-sides row rolls the 1 of `roll`'s floor. (Keyed on the row,
         * not the instance: a readied row with no instance record still
         * carries the dice.) */
        count = w->dice > 0 ? w->dice : 1;
        sides = w->sides;
    }
    /* fn_72976 0x729aa/0x729bf: +0xe, then the instance enchant if the
     * byte is really an enchantment (0..0x14) */
    d = (w && w->bonus > 0) ? w->bonus : 0;
    if (inst && inst->enchant <= 0x14)
        d += inst->enchant;
    {
        int k;
        for (k = 0; k < count; k++)
            d += roll(c, sides);
    }
    /* fn_79bf9 0x7487d/0x74883: word[+0] bit 4 of the caller-built arg5
     * record - the IT1R class word (see roll_damage's constructor block) -
     * subtracts 2. Only IT1R #84 (class_bits 0x11 = melee|thrown) has the
     * bit in the shipped table. fn_79bf9 0x74930 then floors si at 0. */
    if (w && (w->class_bits & 0x0010))
        d -= 2;
    if (d < 0)
        d = 0;
    /* the 1 floor of a landed blow (the ladder's 0x74886 -> 0x74930 path) */
    return d > 0 ? d : 1;
}

static int roll_ranged_attack(gpl_combat *c, const combatant *a,
                              combatant *b)
{
    int n, need;
    if (immune_physical(b) || deflect_missiles(b))
        return 0;
    /* fn_7cbb0(id 0x2a = DEX) is the missile stat test: a bit-set membership
     * check over absolute segment 0x3c0, worth 0 or 1. A live trace
     * (2026-12-07) shows that segment is NEVER populated - fights, save load
     * and a real level-up all leave it all-zero - so the original bit-set
     * test returns 0 in practice and the stat bonus comes only from the
     * THAC0/d20 path. The engine still adds the PHB ds_rules_dex_missile
     * column here as an INFERRED stand-in; it is the one DEX term whose byte
     * source cannot be reached, kept pending a ranged-attack trace rather
     * than dropped on inference. The die is the 1..20 fn_648c1 draw, not
     * roll(). */
    n = rng_value(c) * 20 / 0x8000 + 1 + ds_rules_dex_missile(a->dex) +
        a->missile_hit;
    need = hit_thac0(a) - effective_ac(b);
    if (n >= need && absorb_attack(c, b))
        return 0;
    return n >= need;
}

static int ranged_attack(gpl_combat *c, combatant *a, combatant *b)
{
    int hit, damage, count, k;
    event_push(c, COMBAT_EV_RANGED, a->object, b->object, 0, 0, 0, 0);
    /* Order: to-hit first, then the damage dice (fn_7b66c's stat */
    /* reads precede any damage roll in every path traced so far). */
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

static int save_bonus(const combatant *t);
static int malison_penalty(const gpl_combat *c, const combatant *t);
static int combat_save(gpl_combat *c, const combatant *t,
                       const ds_spell_info *s, int save_cat);

static int save_bonus(const combatant *t)
{
    int bonus = 0, i;
    for (i = 0; i < t->neffects; i++)
        bonus += t->effects[i].save_bonus;
    return bonus;
}

/* Minor Malison: an enemy standing in the malison saves at -2. The engine
 * keeps no link from a malison to the creatures it was cast on, so the
 * penalty applies to the *victim* while any enemy malison is active - a
 * deliberate approximation of the original's per-victim status bit. */
static int malison_penalty(const gpl_combat *c, const combatant *t)
{
    int i, j, pen = 0;
    for (i = 0; i < c->nactors; i++) {
        const combatant *src = &c->actors[i];
        if (src == t || src->side == t->side)
            continue;
        for (j = 0; j < src->neffects; j++)
            if ((src->effects[j].flags & DS_EFFECT_SAVE_PENALTY) &&
                src->effects[j].save_bonus > pen)
                pen = src->effects[j].save_bonus;
    }
    return pen;
}

/* THE SAVING THROW — the decoded rule (enhanced-repo sub_81E61, exe
 * 0x79A71), cross-checked against our image where it can be (the category
 * map DS:1E75 reads {1,1,1,2,3,3,4,5,5,5} at file 0x4a7d5):
 *
 *  - the record's save-flags byte bit 0 enables the save; bits 5..7 are
 *    the category and category 6 means "no save" (no shipped record uses
 *    6, so that case is unreachable in practice);
 *  - a target whose combat status is 3 (out cold) does not save;
 *  - d20: 1 always fails, 20 always saves; when the record's damage mask
 *    has 0x86 the roll doubles, kept in a byte;
 *  - the roll, the adjustment and the signed modifier are summed in a
 *    BYTE and compared UNSIGNED with the save value: saved when the total
 *    reaches it (AD&D 2e - the save value is what the adjusted d20 must
 *    reach, lower is better).
 *
 * `saves[]` already holds that save value per category. */
static int combat_save(gpl_combat *c, const combatant *t,
                       const ds_spell_info *s, int save_cat)
{
    int total, roll;

    if (save_cat < 0 || save_cat >= DS_SAVE_CATEGORIES)
        return 0;
    if (party_status(c, t) == COMBAT_STATUS_STATUE)
        return 0; /* out cold: no save */
    roll = rng_value(c) * 20 / 0x8000 + 1; /* d20, 1..20 */
    if (roll == 1)
        return 0;
    if (roll == 20)
        return 1;
    if ((s->effect_type & 0x86) != 0)
        roll = (roll << 1) & 0xFF;
    total = (roll - s->save_modifier + save_bonus(t) -
             malison_penalty(c, t)) & 0xFF;
    return (unsigned)total >= (unsigned)t->saves[save_cat];
}


/* Slow: one slow effect halves an actor's attacks for a round. */
static int slowed(const combatant *t)
{
    int i;
    for (i = 0; i < t->neffects; i++)
        if (t->effects[i].flags & DS_EFFECT_SLOW)
            return 1;
    return 0;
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
            /* 1 in (images + 1) strikes the real target. The game's
             * uniform clamp roll (fn_58c60 file 0x58c60: N draws of
             * value*range/32768) gives a top-exclusive value 0..images,
             * which is ASSUMED to be the image picker here. */
            if (roll_range(c, e->charges + 1) != 0) {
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
    /* power = score x 5. The game's d100 shape (fn_58917 file 0x58917:
     * value*100/0x8000 + 1) tops out at 100, so the old extra "!= 100"
     * guard is dead and is dropped. */
    return rollv <= score * 5;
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
    /* TRACED ORDER: the duration is drawn first (duration_per_level x
     * caster level points above), and only then does the armour roll.
     * The 2e rule - "the caster rolls a d4+3 for the base AC, ties to the
     * better class" - does not match this roll: the ladder here takes a
     * d20 (the game's die, fn_58917 file 0x58917), mapping 1..2 -> 9,
     * 3..4 -> 7, 5..6 -> 6, 7..8 -> 5, 9..10 -> 4, 11+ -> 3. */
    if (s->handler == DS_SPELL_HANDLER_FLESH_ARMOR) {
        int r = rng_value(c) * 20 / 0x8000 + 1; /* d20, 1..20 */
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

static void tick_effects_impl(gpl_combat *c)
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
        saved = combat_save(c, t, &s, save_cat);
        if (saved)
            logf(c, "%s saves.", t->name);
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
            if (n < 1)
                n = 1; /* a successful save never turns 1 HP into 0 */
            /* The save halves the damage only when the record asks for it
             * (word +17 bit 0x8000); with the bit clear the original set
             * the damage percentage to 0. */
            if (saved && (s.special & 0x8000) != 0)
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
            fprintf(stderr, "AE obj=%d side=%d dmg=%d saved=%d\n", (int)t->object, t->side, dmg, saved);
            apply_effect(c, a, t, &s, eu);
            fprintf(stderr, "AE2 obj=%d side=%d eff=%d\n", (int)t->object, t->side, t->neffects);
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

/* MORALE. The original has NO morale check: combat AI reads status (+0x1c),
 * allegiance (+0x1d) and stat bytes only, never the combat record's HP,
 * and every 'flee/rout/panic' string in RESOURCE.GFF is a spell blurb -
 * there is no HP-fraction flee and no rout die (tests/test_morale.c).
 * The sole 'break off' is the FEAR effect (failed save -> effect 17),
 * which makes the actor spend its turn moving away from the threat.
 * Both sides can be feared (the fear spells target characters too). */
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
    /* seed from the world RNG; the oracle seeds its LCG through fn_814
     * (resident 0x814: hi = 0, lo = arg), so any non-zero seed is valid. */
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
        /* Natural attack. The original's script foes have no party row, so
         * the record-driven dice path cannot apply; these stay the demo's
         * numbers (see ENEMY_* above). */
        a->weapon_dice = ENEMY_DICE;
        a->weapon_sides = ENEMY_DICE_SIDES;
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
