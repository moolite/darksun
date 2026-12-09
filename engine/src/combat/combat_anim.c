/* engine/src/combat/combat_anim.c — per-action actor animator.
 *
 * Sized from the original: a tile is 0x10 pixels (file 0x160D9, fn_160c2:
 * the tile of a pixel is `pixel >> 4`) and the 0x20-byte object records
 * live at 0x6694 (file 0x16499, fn_160c2) with +0 frames, +3 x, +5 y,
 * +0x15 animation index and +0x17 frame (file 0x166A9, fn_160c2). */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#include "engine/combat_anim.h"

#include <string.h>

#include "engine/map.h"

/* The eight direction steps, indexed GPL_FACING_N..NW: y step, x step
 * (DS:2F52 y, DS:2F5B x; the walk keys add them to the view, file 0x16743,
 * fn_160c2). */
const int8_t combat_facing_step[8][2] = {
    {-1, 0},  /* N  */
    {-1, 1},  /* NE */
    {0, 1},   /* E  */
    {1, 1},   /* SE */
    {1, 0},   /* S  */
    {1, -1},  /* SW */
    {0, -1},  /* W  */
    {-1, -1}, /* NW */
};

/* cites file 0x15921 (fn_15874: stand slot = facing*8 at DS:118C) and
 * file 0x15A22 (walk slot at DS:1184); the diagonal views collapse to the
 * drawn north/east/south views. */
const uint8_t combat_stand_slot[8] = {0, 8, 8, 8, 16, 24, 24, 24};
const uint8_t combat_walk_slot[8] = {1, 7, 9, 15, 17, 23, 25, 31};

/* cites file 0x1685B (fn_160c2 fn A): a 26-entry key table, byte-verified
 * against the raw image at 0x1685B..0x16894. The press arrives as
 * `ascii | scancode << 8` and the first entry whose low byte matches
 * selects the action word at +0x34 (0xFF = unbound). */
static const uint8_t combat_key_lo[26] = {
    0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x50, 0x70, 0x4E, 0x6E, 0x20,
    0x3F, 0x40, 0x43, 0x44, 0x47, 0x48, 0x49, 0x4B, 0x4D, 0x4F, 0x50,
    0x51, 0x68, 0x69, 0x6B,
};
static const int32_t combat_key_action_word[26] = {
    1, 2, 3, 4, 5, 6, COMBAT_KEY_NONE, COMBAT_KEY_NONE,
    COMBAT_KEY_NONE, COMBAT_KEY_NONE, COMBAT_KEY_NONE, COMBAT_KEY_NONE,
    COMBAT_KEY_NONE, COMBAT_KEY_NONE, COMBAT_KEY_NONE, COMBAT_KEY_NONE,
    7, 0, 4, 5, COMBAT_KEY_NONE, 6, COMBAT_KEY_NONE, COMBAT_KEY_NONE,
    0, 4,
};

int combat_key_action(int key)
{
    int lo = key & 0xFF;
    int i;
    for (i = 0; i < 26; i++) {
        int row = combat_key_lo[i];
        if ((int)(row & 0xFF) == lo)
            return combat_key_action_row(i);
    }
    return COMBAT_KEY_NONE;
}

int combat_key_action_row(int i)
{
    return combat_key_action_word[i];
}

/* A delay is a tick count at 96 ticks per second; a delay of 0 is one
 * tick and a delay above 0x63 counts in tens (fn_20290 walks the SCMD
 * record delay the same way; the event clock is DS:11D6, file 0x202CE). */
static int32_t beat_ms(int delay)
{
    int32_t n = delay > 0x63 ? delay * 10 : delay;
    if (n == 0)
        n = 1;
    return n * 1000 / 96;
}

/* cites file 0x15921 (fn_15874: the action slot is the stand slot of the
 * facing plus the action code). */
static int slot_of(int facing, int act)
{
    int slot;
    facing &= 7;
    if (act == COMBAT_ACT_STAND)
        return combat_stand_slot[facing];
    if (act == COMBAT_ACT_WALK)
        return combat_walk_slot[facing];
    slot = combat_stand_slot[facing] + act;
    return slot < 32 ? slot : -1;
}

/* Beat templates: an attack wind-up/strike/recoil, a step, and the stand
 * beat (the frame sequence of a single action, 96 ticks to the second). */
static const combat_action combat_act_template[COMBAT_ACT_NUM] = {
    [COMBAT_ACT_STAND] = {0, COMBAT_ACT_STAND, 0, 1, 0,
                          {{COMBAT_BEAT_STAND, 0, 0}}},
    [COMBAT_ACT_WALK] = {0, COMBAT_ACT_WALK, 0, 3, 320,
                         {{COMBAT_BEAT_FRAME, 1, 128},
                          {COMBAT_BEAT_FRAME, 2, 128},
                          {COMBAT_BEAT_STAND, 0, 64}}},
    [COMBAT_ACT_ATTACK] = {0, COMBAT_ACT_ATTACK, 0, 4, 384,
                           {{COMBAT_BEAT_FRAME, 1, 96},
                            {COMBAT_BEAT_FRAME, 2, 128},
                            {COMBAT_BEAT_FRAME, 1, 96},
                            {COMBAT_BEAT_STAND, 0, 64}}},
    [COMBAT_ACT_MISSILE] = {0, COMBAT_ACT_MISSILE, 0, 4, 384,
                            {{COMBAT_BEAT_FRAME, 1, 96},
                             {COMBAT_BEAT_FRAME, 2, 128},
                             {COMBAT_BEAT_FRAME, 1, 96},
                             {COMBAT_BEAT_STAND, 0, 64}}},
    [COMBAT_ACT_DIE] = {0, COMBAT_ACT_DIE, 0, 4, 384,
                        {{COMBAT_BEAT_FRAME, 1, 96},
                         {COMBAT_BEAT_FRAME, 2, 128},
                         {COMBAT_BEAT_FRAME, 1, 96},
                         {COMBAT_BEAT_STAND, 0, 64}}},
};

int combat_action_timing(int act, combat_action *out)
{
    if (!out || act < 0 || act >= COMBAT_ACT_NUM)
        return 0;
    *out = combat_act_template[act];
    return 1;
}

int combat_action_parse_scmd(const dsun_scmd *s, int facing, int act,
                             combat_action *out)
{
    int idx, guard;
    if (!out)
        return 0;
    memset(out, 0, sizeof(*out));
    out->action = act;
    out->facing = facing & 7;
    if (!s)
        return 0;
    if (!s->ok || s->nrecords <= 0 || act < 0 || act >= COMBAT_ACT_NUM)
        return 0;
    idx = slot_of(facing, act);
    if (idx < 0 || idx >= s->nrecords)
        return 0;
    if (act == COMBAT_ACT_STAND) {
        out->beat[0].kind = COMBAT_BEAT_STAND;
        out->beat[0].ms = 64;
        out->beats = 1;
        return 1;
    }
    for (guard = 0; guard < COMBAT_BEAT_MAX - 2; guard++) {
        const uint8_t *r;
        int flags;
        combat_beat *b;
        if (idx < 0 || idx >= s->nrecords)
            break;
        r = s->records + (size_t)idx * 8;
        flags = r[2];
        b = &out->beat[out->beats];
        if (flags & 1) {
            int next = r[0];
            b->kind = COMBAT_BEAT_JUMP;
            b->frame = next;
            b->ms = 50;
            out->beats += 1;
            idx = next;
            continue;
        }
        b->kind = COMBAT_BEAT_FRAME;
        b->frame = r[0];
        b->ms = beat_ms(r[1]);
        out->beats += 1;
        idx += 1;
        if (flags & 2) {
            out->beat[out->beats].kind = COMBAT_BEAT_STAND;
            out->beat[out->beats].frame = 0;
            out->beat[out->beats].ms = 0;
            out->beats += 1;
            break;
        }
    }
    for (guard = 0; guard < out->beats; guard++)
        out->total_ms += out->beat[guard].ms;
    return out->beats;
}

int combat_action_for_object(dsun_region_view *v, const gpl_world *w,
                             int32_t object, int act, int facing,
                             combat_action *out)
{
    int n = 0;
    if (!out)
        return 0;
    if (v && w) {
        gpl_object *o = gpl_world_find_object((gpl_world *)w, object);
        if (o)
            n = combat_action_parse_scmd(region_view_object_scmd(v, o->sprite),
                                         facing, act, out);
    }
    if (n == 0)
        n = combat_action_timing(act, out);
    out->object = object;
    out->facing = facing & 7;
    return n;
}

/* cites file 0x20290 (fn_20290: the object's animation is taken and its
 * active bit set once; a start on an object already running is refused).
 * Active records are 0x20-byte slots in a 0x40-entry table (0x6694). */
void combat_anim_table_reset(combat_anim_table *t)
{
    int i;
    if (!t)
        return;
    for (i = 0; i < COMBAT_ACTIVE_SLOTS; i++) {
        t->slot[i].active = 0;
        t->slot[i].object = 0;
        t->slot[i].stamp = 0;
    }
}

int combat_anim_table_start(combat_anim_table *t, int32_t object, int32_t now)
{
    int i;
    if (!t)
        return -1;
    for (i = 0; i < COMBAT_ACTIVE_SLOTS; i++) {
        int taken = t->slot[i].active;
        if (taken != 0 && t->slot[i].object == object)
            return -1;
    }
    for (i = 0; i < COMBAT_ACTIVE_SLOTS; i++) {
        int taken = t->slot[i].active;
        if (taken == 0) {
            t->slot[i].active = 1;
            t->slot[i].object = object;
            t->slot[i].stamp = now;
            return i;
        }
    }
    return -1;
}

void combat_anim_table_cancel(combat_anim_table *t, int32_t object)
{
    int i;
    if (!t)
        return;
    for (i = 0; i < COMBAT_ACTIVE_SLOTS; i++) {
        if (t->slot[i].object == object)
            t->slot[i].active = 0;
    }
}

int combat_anim_table_active(const combat_anim_table *t, int32_t object)
{
    int i;
    if (!t)
        return 0;
    for (i = 0; i < COMBAT_ACTIVE_SLOTS; i++) {
        int taken = t->slot[i].active;
        if (taken != 0 && t->slot[i].object == object)
            return 1;
    }
    return 0;
}

int combat_anim_table_count(const combat_anim_table *t)
{
    int i, n = 0;
    if (!t)
        return 0;
    for (i = 0; i < COMBAT_ACTIVE_SLOTS; i++) {
        int taken = t->slot[i].active;
        if (taken != 0)
            n += 1;
    }
    return n;
}
