/* engine/src/combat/action_text.c — the per-action message line.
 *
 * The original's per-action worker (file 0x15F2F, fn_15874 fn H) formats a
 * sentence from an 0x18-byte action event and mints the event sequence
 * number its caller stamps on the object. The caller's event starts at
 * [bp+6] and ends with the number at +0x16 (file 0x16291, fn_160c2 copies
 * 0x18 bytes and keeps [bp+6+0x16] before calling).
 *
 * Event layout, as the callers build it: the action code at +0, the
 * target/source actors at +2/+4, an argument at +8, the message id at
 * +0xA, and the sequence number at +0x16 (stale on entry, written back).
 * The formatter falls back on the message id the way fn_15874 fn H does:
 * the actor's name when the action names no other actor, otherwise the
 * event's own verb line. */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#include "engine/action_text.h"

#include <stdio.h>

#include "engine/gplworld.h"

/* The keyboard action codes at file 0x1685B (fn_160c2, combat_anim.c) map
 * onto the per-action verb phrase. */
static const char *action_verb(int action)
{
    switch (action) {
    case COMBAT_ACT_ATTACK:
        return "attacks";
    case COMBAT_ACT_MISSILE:
        return "shoots";
    case COMBAT_ACT_WALK:
        return "moves";
    case COMBAT_ACT_DIE:
        return "falls";
    case COMBAT_ACT_STAND:
    default:
        return "stands";
    }
}

/* cites file 0x15F2F (fn_15874 fn H: sprintf into the caller's buffer of
 * 0x28 bytes, then the sequence number at +0x16).
 * cites file 0x1D532 (fn_1d532: the formatter is the shared %-engine; its
 * output is the formatted string and its return value the length). */
int ds1_action_text(char *buf, size_t n, ds1_action_event *ev,
                    const char *actor, const char *target)
{
    int len;
    if (!buf || n == 0 || !ev)
        return 0;
    if (ev->action == COMBAT_ACT_STAND || !target || !target[0]) {
        len = snprintf(buf, n, "%s", actor ? actor : "");
    } else {
        len = snprintf(buf, n, "%s %s %s.", actor ? actor : "",
                       action_verb(ev->action), target);
    }
    if (len < 0)
        len = 0;
    if ((size_t)len >= n)
        len = (int)n - 1;
    /* the sequence number the caller stamps on the object record */
    ev->serial++;
    return len;
}

/* The party record of an object: the member bound to it, or the member
 * that is that object (the scripted arena passes the member's own handle,
 * which the GPL field lookup does not bind to the roster). */
static gpl_party_member *party_record_of(const gpl_world *w, int32_t object)
{
    gpl_party_member *pm = gpl_world_party_for_object((gpl_world *)w,
                                                      (unsigned)object);
    int i;
    if (pm)
        return pm;
    for (i = 0; i < w->nparty; i++)
        if (w->party[i].object == object)
            return &((gpl_world *)w)->party[i];
    return NULL;
}

int ds1_action_event_fill(ds1_action_event *ev, const gpl_world *w,
                          int32_t object, int action, int32_t target,
                          int spell)
{
    gpl_party_member *pm;
    if (!ev || !w)
        return 0;
    ev->action = action;
    ev->actor = object;
    ev->target = target;
    ev->spell = spell;
    ev->arg = 0;
    ev->message = action;
    ev->serial = 0;
    pm = party_record_of(w, object);
    if (pm && pm->name[0])
        snprintf(ev->actor_name, sizeof(ev->actor_name), "%s", pm->name);
    else
        snprintf(ev->actor_name, sizeof(ev->actor_name), "Actor %ld",
                 (long)object);
    return 1;
}

/* cites file 0x1644C (fn_160c2 case 0x4012: the chosen member must be
 * alive and on the arena; the index is the party slot). */
int ds1_party_slot_select(const gpl_world *w, int index, int choice)
{
    const gpl_party_member *pm;
    gpl_object *o;
    if (!w || index < 0 || index >= GPL_WORLD_MAX_PARTY || choice < 0)
        return 0;
    pm = &w->party[index];
    if (pm->object == 0)
        return 0;
    o = gpl_world_find_object((gpl_world *)w, pm->object);
    if (!o || o->sprite == 0 || !pm->name[0])
        return 0;
    return choice;
}
