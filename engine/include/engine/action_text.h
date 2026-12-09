/* engine/action_text.h — the 0x18-byte per-action event and its message.
 *
 * One struct the original passes by value on the stack (an action code, its
 * actor and target, a spell or argument word, a message id and a sequence
 * number). The formatter turns it into the line the action card shows;
 * the fill helper sets an event up from a world object the way the
 * combat front end does. */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#ifndef ENGINE_ACTION_TEXT_H
#define ENGINE_ACTION_TEXT_H

#include <stddef.h>
#include <stdint.h>

#include "engine/combat_anim.h"
#include "engine/gplworld.h"

/* 0x18 bytes in the original, the sequence number at +0x16. */
typedef struct ds1_action_event {
    int action; /* combat_act */
    int32_t actor;
    int32_t target;
    int spell;
    int arg;
    int message;
    int serial;
    char actor_name[GPL_WORLD_NAME_LEN];
} ds1_action_event;

/* Format the event's message into buf; bumps the event's sequence
 * number. Returns the length written (excluding the terminator). */
int ds1_action_text(char *buf, size_t n, ds1_action_event *ev,
                    const char *actor, const char *target);

/* Fill an event for one action on one object, naming the actor from the
 * party record when it has one. */
int ds1_action_event_fill(ds1_action_event *ev, const gpl_world *w,
                          int32_t object, int action, int32_t target,
                          int spell);

/* The member-select event: 1 and `choice` when the party slot holds a
 * member standing on the arena, 0 otherwise. */
int ds1_party_slot_select(const gpl_world *w, int index, int choice);

#endif
