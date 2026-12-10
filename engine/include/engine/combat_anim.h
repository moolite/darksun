/* engine/combat_anim.h — the per-action actor animator and the combat
 * camera.
 *
 * The original runs an actor's action as a timed beat (wind-up, strike,
 * recoil, stand) and keeps the camera centred on whoever is acting. This
 * is the presentation side of combat; engine/combat.h owns the rules. */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#ifndef ENGINE_COMBAT_ANIM_H
#define ENGINE_COMBAT_ANIM_H

#include <stdint.h>

#include "engine/map.h"

#define COMBAT_BEAT_MAX 8
#define COMBAT_ACTIVE_SLOTS 0x40
#define COMBAT_BEAT_LIMIT_MS 30000

/* SCMD slot = facing * 8 + action, so a creature's action code is the
 * slot offset from its stand slot (DS:118C stand / DS:1184 walk). */
typedef enum {
    COMBAT_ACT_STAND = 0,
    COMBAT_ACT_WALK = 1,
    COMBAT_ACT_ATTACK = 4,
    COMBAT_ACT_MISSILE = 5,
    COMBAT_ACT_DIE = 6,
    COMBAT_ACT_NUM
} combat_act;

enum {
    COMBAT_BEAT_END = 0,
    COMBAT_BEAT_FRAME, /* draw this frame for its duration */
    COMBAT_BEAT_STAND, /* back to the facing's stand frame */
    COMBAT_BEAT_JUMP   /* one record of a jump chain, 50 ms */
};

typedef struct combat_beat {
    int32_t kind;
    int32_t frame;
    int32_t ms;
} combat_beat;

typedef struct combat_action {
    int32_t object;
    int action;
    int facing;
    int32_t beats;
    int32_t total_ms;
    combat_beat beat[COMBAT_BEAT_MAX];
} combat_action;

/* Facing steps per key direction, indexed GPL_FACING_N..NW (DS:2F52 y,
 * DS:2F5B x: N -1/0, NE -1/+1, E 0/+1, SE +1/+1, S +1/0, SW +1/-1,
 * W 0/-1, NW -1/-1). */
extern const int8_t combat_facing_step[8][2];

/* facing*8+action -> 32-slot SCMD table (DS:118C, DS:1184). */
extern const uint8_t combat_stand_slot[8];
extern const uint8_t combat_walk_slot[8];

/* Built-in beat timing for an action without SCMD data: a wind-up on the
 * action's own first frame, the strike frame, then a return to stand
 * (DS:118C/1184 the frame countdowns, DS:11D6 the 1 ms clock). */
int combat_action_timing(int act, combat_action *out);

/* Decode an object's SCMD walk/attack/missile/die sequences into `out`:
 * one beat per record, a beat's ms from its delay byte (0 = one tick,
 * > 0x63 = x10; 96 ticks per second). A stand record ends the beat after
 * its delay; a jump record changes the frame for 50 ms. Returns the beat
 * count, or 0 when the object has no walkable SCMD data. */
int combat_action_parse_scmd(const dsun_scmd *s, int facing, int act,
                             combat_action *out);
/* The same for one creature of the world, looked up in the region view. */
int combat_action_for_object(dsun_region_view *v, const gpl_world *w,
                             int32_t object, int act, int facing,
                             combat_action *out);

/* The original's 0x40-slot object-animation table (0x20-byte records at
 * 0x6694): active bit + start stamp, started once per object until it
 * advances or is cancelled. */
typedef struct combat_anim_table {
    struct {
        int active;
        int32_t object;
        int32_t stamp;
    } slot[COMBAT_ACTIVE_SLOTS];
} combat_anim_table;
void combat_anim_table_reset(combat_anim_table *t);
int combat_anim_table_start(combat_anim_table *t, int32_t object, int32_t now);
/* Age the table: every slot started more than COMBAT_BEAT_LIMIT_MS ago
 * is released (fn_20290 stamps the start and compares against the clock). */
static inline void combat_anim_table_advance(combat_anim_table *t, int32_t now)
{
    int i;
    if (!t)
        return;
    for (i = 0; i < COMBAT_ACTIVE_SLOTS; i++) {
        int32_t age = now - t->slot[i].stamp;
        if (age > COMBAT_BEAT_LIMIT_MS)
            t->slot[i].active = 0;
    }
}
void combat_anim_table_cancel(combat_anim_table *t, int32_t object);
int combat_anim_table_active(const combat_anim_table *t, int32_t object);
int combat_anim_table_count(const combat_anim_table *t);

/* The keyboard action table: `key | raw scan code << 8` -> the combat
 * action the key selects (0xFF = no action). */
#define COMBAT_KEY_NONE 0xFF
int combat_key_action(int key);
int combat_key_action_row(int i);

/* The combat option dispatcher's 20-entry table, raw words (file 0x800ab, 36 bytes).
 * Not wired into the engine yet; tests/test_combat.c pins it to the image. */
extern const uint8_t combat_option_table[36];

/* Combat camera: target view pixel for an actor (tile*16 + half a tile,
 * clamped to the region), a clamped world-pixel target, and a block-step
 * pan that moves one tile per key repeat like the original's arrow keys. */
void combat_camera_focus(int32_t x, int32_t y, int *px, int *py);
void combat_camera_target(int32_t world_x, int32_t world_y, int *px,
                          int *py);
int combat_camera_visible(int32_t x, int32_t y, int32_t view_x,
                          int32_t view_y);
void combat_camera_init(int32_t actor_x, int32_t actor_y, int *px, int *py);
int combat_camera_pan_step(int *px, int *py, int dir, int32_t max_x,
                           int32_t max_y);
int combat_camera_pan_dir(int key);

#endif
