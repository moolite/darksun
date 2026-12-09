/* engine/src/rules/levelup.c — level advancement over the DS1 record.
 *
 * Pure bookkeeping over the ruleset (engine/src/engine/rules.c): no globals,
 * no RNG, no I/O.  The experience rows, THAC0 brackets, saving-throw growth
 * and hit dice all come from ds_rules_*; this file only decides WHO gains
 * and writes the result back into the original's 71-byte character record /
 * 58-byte combat record (engine/save.h) or the live party member
 * (engine/gplworld.h).
 *
 * PROVENANCE (2026-12-07).  Corrects an earlier note here.
 *   - fn_390d1 (resident file 0x3e4d1 = key 0x390d1) and fn_40b10 are NOT
 *     code: they are raw-data table slivers (XP rows at file 0x3e5a4 =
 *     key 0x391a4; save growth at file 0x45f7c = key 0x40b7c).
 *   - The real walker IS in the overlays: fn_5f572, "file" 0x5f572 =
 *     OVERLAY-11 code 0x8e2 (overlay 11 code starts at 0x5ec90).  It is
 *     the action dispatcher for the level-up request: action type 2
 *     (`cmp [bp+6],2`, 0x5f572), action id 15429..15436 (`sub bx,0x3bc5`,
 *     0x5f57b) indexed through the word table at overlay file 0x5f58e.
 *     The level-up arm (block 0x5f6b4 -> 0x5f74e -> 0x5f7df) gates on, in
 *     order: the arena row type byte == 1 (0x5f77a), the arena group word
 *     < 0x270f (0x5f78c, unsigned), the class table level WORD < 0x270f
 *     (0x5f7a4, unsigned: `cmp word es:[bx+0xa],0x270f / jae`), and the
 *     growth bit `stat_tab[0x14*level].+0xf & 8` (0x5f7d7); only then does
 *     it call the level writer far 0x4f0:0x57.  The level-up MENU scan
 *     (0x5f60e..0x5f690) reads `arena_row[i].+0x12` against
 *     `stat_tab[0x14*class_tab[cls].+0xa].+0x10`.
 *   - The class table, the level table and the growth rows are reached
 *     through pointer cells DS:0x165d / 0x1661 / 0x1669, which are ZERO in
 *     the shipped image, and the overlay's stub/trampoline table is absent
 *     too (see the branch note), so the XP write behind 0x5f7df cannot be
 *     disassembled statically.  What IS pinned from the save: the charrec
 *     level BYTE (+0x24) must equal the XP row's level (SAVE01.SAV: 2320
 *     XP = fighter 2 / psionicist 2, 2368 = 2/2/2, 4378 = fighter 3), so
 *     the walker stores the row level, it does not accumulate.
 *   - THAC0, hit points and attacks are NOT recomputed by the walker's
 *     visible code: the plan's THAC0/saves stay rules-as-written (the same
 *     save's combat records carry the HD THAC0 of fn_87666).
 * Fighter row tail: the old row stopped at 2750000 for 19th and 3000000 for
 * 20th (which made 19th and 20th the same threshold).  Cells 16..19 now
 * hold 2500000 / 3000000 / 3500000 / 4000000; UNVERIFIED against the
 * image (a whole-image search finds no copy of the row), they keep the
 * 500000 step the row already uses (16th 2000000 -> 17th 2500000) and are
 * marked INFERRED in ruleset_ds1.c.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#include "engine/levelup.h"

#include <stdio.h>
#include <string.h>

#include "engine/gplworld.h"
#include "engine/rules.h"

static int rd_u16(const uint8_t *p)
{
    return p[0] | (p[1] << 8);
}

static void wr_u16(uint8_t *p, int v)
{
    p[0] = (uint8_t)(v & 0xff);
    p[1] = (uint8_t)((v >> 8) & 0xff);
}

static int rd_u32(const uint8_t *p)
{
    return (int)((uint32_t)p[0] | ((uint32_t)p[1] << 8) |
                 ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24));
}

/* The three fields a plan needs, from either the record or a member. */
typedef struct lu_view {
    long xp;
    int con;
    uint8_t class_id[3], level[3];
} lu_view;

static int plan_build(const lu_view *v, const uint8_t *rolls, size_t nrolls,
                      ds_levelup_plan *plan)
{
    int slot, best = 0, con_hp, roll_hp, i;
    int group_of_best = 0, level_of_best = 1;
    size_t roll = 0;
    memset(plan, 0, sizeof(*plan));
    plan->top_class_id = plan->top_slot = -1;
    for (slot = 0; slot < 3; slot++) {
        int id = v->class_id[slot];
        int old_level, new_level, gain, hp = 0;
        ds_rules_group g;
        if (id == 0)
            continue;
        old_level = v->level[slot] < 1 ? 1 : v->level[slot];
        new_level = ds_rules_class_level(id, v->xp);
        if (new_level < old_level)
            new_level = old_level;
        g = ds_rules_class_group(id);
        /* The original's walker tests the class row's level WORD against
         * the 0x270f (9999) sentinel as an UNSIGNED bound (overlay 11,
         * file 0x5f7a4: `cmp word es:[bx+0xa],0x270f / jae`).  The record
         * stores the level in a BYTE, so a row level at or over the
         * sentinel cannot be written back: treat it as "no row" and leave
         * the class alone, never step it past its stored byte. */
        if (new_level >= DS_RULES_LEVEL_SENTINEL)
            new_level = old_level;
        /* The highest level reached so far decides THAC0 and the saves,
         * whatever the outcome per class; for a character that is at or
         * past its XP row (the normal case) that is the best class. */
        if (new_level > best) {
            best = new_level;
            group_of_best = (int)g;
            level_of_best = new_level;
        }
        /* 0x5f7a4 is a strict `<`: at or past the class row's level there
         * is nothing to apply.  The walker applies ONE level per call, so
         * a class can never skip a row; one die is still rolled per level
         * the XP spans so a resync from an old record stays sane. */
        if (new_level <= old_level)
            continue;
        gain = ds_rules_level_gain(id);
        con_hp = ds_rules_con_hp(v->con, g);
        /* A die roll of 1 is the table's floor too, so a short roll list
         * degrades to the minimum and never to zero. */
        if (roll < nrolls && rolls[roll] > 0) {
            roll_hp = rolls[roll];
            if (gain > 0 && roll_hp > gain)
                roll_hp = gain;
        } else {
            roll_hp = 1;
        }
        roll++;
        for (i = old_level; i < new_level; i++) {
            hp += roll_hp;
            if (con_hp > -roll_hp)
                hp += con_hp;
        }
        plan->cls[plan->count].slot = slot;
        plan->cls[plan->count].class_id = id;
        plan->cls[plan->count].old_level = old_level;
        plan->cls[plan->count].new_level = new_level;
        plan->cls[plan->count].hit_points = hp;
        plan->hit_points += hp;
        plan->count++;
    }
    if (best == 0)
        best = 1;
    if (plan->count > 0) {
        plan->top_class_id = plan->cls[plan->count - 1].class_id;
        plan->top_slot = plan->cls[plan->count - 1].slot;
        plan->top_level = plan->cls[plan->count - 1].new_level;
    }
    plan->thac0 = ds_rules_thac0((ds_rules_group)group_of_best, level_of_best);
    for (i = 0; i < DS_SAVE_CATEGORIES; i++) {
        int s = ds_rules_saving_throw((ds_rules_group)group_of_best,
                                      level_of_best, (ds_save_category)i);
        plan->saves[i] = (uint8_t)(s < 0 ? 0 : s > 255 ? 255 : s);
    }
    return plan->count;
}

int ds1_levelup_plan(const uint8_t *rec, size_t len, const uint8_t *rolls,
                     size_t nrolls, ds_levelup_plan *plan)
{
    lu_view v;
    int i;
    if (!rec || !plan || len < DS1_CHAR_RECORD_SIZE)
        return -1;
    v.xp = (long)(uint32_t)rd_u32(rec + DS1_CHAR_XP);
    v.con = rec[DS1_CHAR_STATS + 2];
    for (i = 0; i < 3; i++) {
        v.class_id[i] = rec[DS1_CHAR_CLASS + i];
        v.level[i] = rec[DS1_CHAR_LEVEL + i];
    }
    return plan_build(&v, rolls, nrolls, plan);
}

int ds1_levelup_member_plan(const gpl_party_member *m, const uint8_t *rolls,
                            size_t nrolls, ds_levelup_plan *plan)
{
    lu_view v;
    int i;
    if (!m || !plan)
        return -1;
    v.xp = m->xp;
    v.con = m->stats[2];
    for (i = 0; i < 3; i++) {
        v.class_id[i] = m->classes[i];
        v.level[i] = m->levels[i];
    }
    return plan_build(&v, rolls, nrolls, plan);
}

int ds1_levelup_apply(uint8_t *rec, uint8_t *combat,
                      const ds_levelup_plan *plan)
{
    int i, hp;
    if (!rec || !combat || !plan)
        return -1;
    for (i = 0; i < plan->count; i++) {
        int slot = plan->cls[i].slot;
        if (slot < 0 || slot > 2)
            continue;
        rec[DS1_CHAR_LEVEL + slot] = (uint8_t)plan->cls[i].new_level;
    }
    if (plan->count > 0) {
        hp = rd_u16(rec + DS1_CHAR_BASE_HP) + plan->hit_points;
        if (hp < 1)
            hp = 1;
        if (hp > 0xffff)
            hp = 0xffff;
        wr_u16(rec + DS1_CHAR_BASE_HP, hp);
        wr_u16(combat + 0x00, hp);
        combat[0x1f] = (uint8_t)plan->thac0;
        memcpy(rec + 0x37, plan->saves, DS_SAVE_CATEGORIES);
    }
    return plan->count;
}

int ds1_levelup_member_apply(gpl_party_member *m, const ds_levelup_plan *plan)
{
    int i, best = 0;
    if (!m || !plan)
        return -1;
    if (plan->count == 0)
        return 0;
    for (i = 0; i < plan->count; i++) {
        int slot = plan->cls[i].slot;
        if (slot < 0 || slot > 2)
            continue;
        m->levels[slot] = (uint8_t)plan->cls[i].new_level;
        m->high_levels[slot] = (uint8_t)plan->cls[i].new_level;
    }
    for (i = 0; i < 3; i++)
        if (m->levels[i] > best)
            best = m->levels[i];
    m->level = best;
    m->max_hp += plan->hit_points;
    m->hp = m->max_hp;
    if (m->combat[0] || m->combat[1])
        wr_u16(m->combat, m->max_hp);
    m->combat[0x1f] = (uint8_t)plan->thac0;
    return 1;
}

int ds1_levelup_message(const char *name, char *buf, size_t n)
{
    int len;
    if (!name || !buf || n == 0)
        return -1;
    len = snprintf(buf, n, "%s gains a level", name);
    if (len < 0 || (size_t)len >= n)
        return -1;
    return len;
}
