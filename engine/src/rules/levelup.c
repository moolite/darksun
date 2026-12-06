/* engine/src/rules/levelup.c — level advancement over the DS1 record.
 *
 * Pure bookkeeping over the ruleset (engine/src/engine/rules.c): no globals,
 * no RNG, no I/O.  The experience rows, THAC0 brackets, saving-throw growth
 * and hit dice all come from ds_rules_*; this file only decides WHO gains
 * and writes the result back into the original's 71-byte character record /
 * 58-byte combat record (engine/save.h) or the live party member
 * (engine/gplworld.h).
 *
 * PROVENANCE (2026-12-06).  An older comment here claimed the table walkers
 * were "not in the shipped EXE / regions zero-filled".  That is FALSE, and
 * the two units it named are not code at all:
 *   - fn_390d1 (resident file 0x3e4d1 = key 0x390d1) is NOT an XP row: it
 *     sits 0x79 before the XP table (0x3e5a4 = key 0x391a4) and holds that
 *     table's header (per-row next-level counts 0x0f/0x13/0x14 ... and the
 *     last-level word 0x20) plus the first two u16 of row 0.  DATA.
 *   - fn_40b10 (resident file 0x40b10 = key 0x40b10) is likewise DATA:
 *     0x40b10 + 0x5400 = file 0x45f10, which is the class->XP-row block
 *     (the 0x45f69 map that serves as key 0x40b69), not the save-growth
 *     rows the ruleset cites at 0x45f7c (key 0x40b7c = fn_40b7c territory).
 * The consuming code IS in the overlays and was found by scanning the whole
 * FBOV stream (all 52 overlays) for the tables' key offsets - note that
 * overlay units in project/map.tsv are named by FILE offset, not key:
 *   - no 16-bit reference to the save-growth table 0x40b7c exists anywhere in
 *     the image or the overlays (the one raw byte pair is inside a `jg`
 *     rel8, not an operand), so the base/rate/cap formula below is
 *     byte-confirmed as DATA only, not traced as CODE;
 *   - the XP table is read at overlay-11 file 0x5f79c/0x5f7bc
 *     (unit fn_5f572, a level-up/dialog action dispatcher; map.tsv
 *     "f 5f572 5f687 fn_5f572"):  `class = es:[0x360:0xc37 + 3*slot]; row =
 *     es:[0x165d + 0x15*class]; level = es:[es:bx + 0xa]` - both the class
 *     -> row map (loaded from the 0x40b6x block) and the XP rows (key
 *     0x391a4) behind one table head.  The stored level WORD is the
 *     authority (it is what advance_party copies to +0x24), and the XP-row
 *     cells are u32 28.8 fixed point (u16 XP/100 on the even offsets, i.e.
 *     the rogue row's 12 = the game's 1200 = 2nd thief the wiki records).
 * What is NOT traced: the recompute of THAC0 / hit points / attacks per
 * round.  No code reads the doc-only per-level THAC0/HP/attacks brackets at
 * file 0x44750 (key 0x441ac, absent), so those three stay rules-as-written.
 */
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
        /* The highest level reached so far decides THAC0 and the saves,
         * whatever the outcome per class; for a character that is at or
         * past its XP row (the normal case) that is the best class. */
        if (new_level > best) {
            best = new_level;
            group_of_best = (int)g;
            level_of_best = new_level;
        }
        /* The original's walker (overlay 11, file 0x5f7a4: cmp word
         * es:[bx+0xa],0x270f) refuses to advance a class already at the
         * 0x270f (= 9999) sentinel level; it never steps a class down. */
        if (new_level == old_level || old_level >= 0x270f)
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
