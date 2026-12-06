/* engine/levelup.h — level advancement for a saved DS1 character record.
 *
 * The original levels a character when the XP it shares among its classes
 * crosses a class row's threshold in the table at DSUN.EXE 0x3e5a4: every
 * class
 * levels on its own row, so a fighter/thief at 2120 XP is 2nd/2nd and a
 * psionicist/preserver/thief at 2522 is 2nd/2nd/3rd.  On a gain it shows
 * "%Fs gains a level" (the format string lives among the level-screen
 * strings in the shipped data at file 0x46641; no resident code cites it),
 * rolls the class hit die for the new maximum HP, re-derives
 * THAC0 and the five saving throws from the per-level tables, and lets a
 * caster pick the new spell slots.
 *
 * This module is the pure, deterministic half of that: it compares a
 * 71-byte character record against the ruleset and fills a plan the caller
 * applies to the live party member and the save.  The hit-die roll is the
 * caller's (it comes from the combat RNG), so a test or replay can pin it.
 */
#ifndef ENGINE_LEVELUP_H
#define ENGINE_LEVELUP_H

#include <stdint.h>

#include "engine/ruleset.h"
#include "engine/save.h"

/* One class slot crossing a threshold. */
typedef struct ds_levelup_class {
    int slot;           /* 0..2 index into the record's class[3] */
    int class_id;       /* the record's real_class[] value */
    int old_level;
    int new_level;
    int hit_points;     /* die roll + Constitution, summed over the levels */
} ds_levelup_class;

typedef struct ds_levelup_plan {
    int count;                          /* classes that gained a level */
    ds_levelup_class cls[3];
    int hit_points;                     /* total new maximum HP */
    int thac0;                          /* new THAC0 (max over the classes) */
    uint8_t saves[DS_SAVE_CATEGORIES];  /* new saving throws */
    /* The highest class that gained, for the "%s gains a level" line and
     * for the spell-slot picker; -1 when nothing gained. */
    int top_class_id, top_slot, top_level;
} ds_levelup_plan;

/* Scan the record's classes against the ruleset.  Returns the number of
 * classes that have crossed into a new level (0 when none), or a negative
 * value on a bad argument.  Sets plan->count and fills any gain whose
 * rolled hit points fit in `rolls` (one die result per level gained, by
 * class slot then level; a short list counts as the minimum of 1).  The
 * THAC0 and saves are always filled from the highest class level reached,
 * with and without a gain, so the caller can resync a record. */
int ds1_levelup_plan(const uint8_t *char_rec, size_t len,
                     const uint8_t *rolls, size_t nrolls,
                     ds_levelup_plan *plan);

/* The same plan for a live party member: XP and the class/level arrays come
 * from the member, the ability scores (Constitution included) from its
 * stats.  `rolls`/`nrolls` as above.  Returns the number of classes that
 * gained, or -1 on a bad argument. */
struct gpl_party_member;
int ds1_levelup_member_plan(const struct gpl_party_member *m,
                            const uint8_t *rolls, size_t nrolls,
                            ds_levelup_plan *plan);

/* Apply a plan in place to a live party member: raises each gained class's
 * level, the best `level`, max HP (rolled + Constitution), THAC0 and the
 * combat record's HP/THAC0.  The saving throws already live in the
 * member's combat record, so a resync of those is the caller's save step.
 * Missing rolls face a deterministic default (half the die); the game
 * loop passes its own.  Returns 1 when anything was applied, 0 when no
 * class gained, -1 on a bad argument. */
int ds1_levelup_member_apply(struct gpl_party_member *m,
                             const ds_levelup_plan *plan);

/* Apply a plan in place to the 71-byte character record and the matching
 * 58-byte combat record (the sheet's live view: HP +0, THAC0 +0x1f, the
 * five saving throws).  Levels, the per-slot level array and the base-HP
 * fields are rewritten; the record's stats are read from +0x1b.  Returns
 * the number of classes that gained, or a negative value on a bad
 * argument. */
int ds1_levelup_apply(uint8_t char_rec[DS1_CHAR_RECORD_SIZE],
                      uint8_t combat_rec[DS1_COMBAT_RECORD_SIZE],
                      const ds_levelup_plan *plan);

/* "NAME gains a level" (the original's format at file 0x46641).  Writes a
 * NUL-terminated line into buf and returns its length, or -1. */
int ds1_levelup_message(const char *name, char *buf, size_t n);

#endif
