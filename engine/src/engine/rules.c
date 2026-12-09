/* engine/src/engine/rules.c — applies a ds_ruleset, nothing else.
 *
 * Every number this file uses comes out of the active ruleset: the tables
 * themselves live in engine/src/rules/ruleset_ds1.c (or any other ruleset
 * file). Keeping the code and the data apart means a new game, or a
 * house-ruled variant, is a new data file plus ds_rules_use() - no engine
 * change at all.
 *
 * Where a printed table has a breakpoint, the value holds until the next
 * breakpoint (the book's bracketed level ranges); that is what the bracket
 * walk below does.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#include "engine/rules.h"
#include "engine/ruleset.h"

static const ds_ruleset *active_ruleset;

const ds_ruleset *ds_rules_active(void)
{
    return active_ruleset ? active_ruleset : &ds_ruleset_ds1;
}

void ds_rules_use(const ds_ruleset *rs)
{
    active_ruleset = rs;
}

/* The last bracket whose `level` the character has reached. */
static int bracket_value(const ds_ruleset_bracket *rows, int count, int level)
{
    int i, value;
    if (!rows || count <= 0)
        return 0;
    value = rows[0].value;
    for (i = 0; i < count; i++)
        if (level >= rows[i].level)
            value = rows[i].value;
    return value;
}

static int bracket_index(const ds_ruleset_save *rows, int count, int level)
{
    int i, idx = 0;
    for (i = 0; i < count; i++)
        if (level >= rows[i].level)
            idx = i;
    return idx;
}

static int clamp_level(int level)
{
    return level < 1 ? 1 : level;
}

static int group_row(int group)
{
    const ds_ruleset *rs = ds_rules_active();
    if (group < 0 || group >= DS_RULESET_GROUPS || !rs->group_xp_row)
        return 0;
    return rs->group_xp_row[group];
}

int ds_rules_attacks(ds_rules_group group, int level, int specialized)
{
    const ds_ruleset *rs = ds_rules_active();
    int g = (int)group;
    if (g < 0 || g >= DS_RULESET_GROUPS)
        g = DS_RULES_WARRIOR;
    if (specialized && rs->specialist_attacks &&
        ((rs->specialist_groups >> g) & 1))
        return bracket_value(rs->specialist_attacks,
                             rs->specialist_attacks_count,
                             clamp_level(level));
    if (!rs->attacks[g] || rs->attacks_count[g] <= 0)
        return rs->default_attacks;
    return bracket_value(rs->attacks[g], rs->attacks_count[g],
                         clamp_level(level));
}

int ds_rules_thac0(ds_rules_group group, int level)
{
    const ds_ruleset *rs = ds_rules_active();
    int g = (int)group, thac0;
    if (g < 0 || g >= DS_RULESET_GROUPS)
        g = DS_RULES_WARRIOR;
    thac0 = bracket_value(rs->thac0[g], rs->thac0_count[g],
                          clamp_level(level));
    if (thac0 > rs->thac0_max)
        thac0 = rs->thac0_max;
    if (thac0 < rs->thac0_min)
        thac0 = rs->thac0_min;
    return thac0;
}

int ds_rules_saving_throw(ds_rules_group group, int level,
                          ds_save_category category)
{
    const ds_ruleset *rs = ds_rules_active();
    int g = (int)group;
    if (category < 0 || category >= DS_SAVE_CATEGORIES)
        return 20;
    if (g < 0 || g >= DS_RULESET_GROUPS)
        return 20;
    if (rs->save_growth && rs->save_growth[g]) {
        /* The game's per-level progression (DSUN.EXE raw file 0x45F7C,
         * key 0x40b7c):
         * base - min(rate * (level - 1) / 100, cap), integer math. */
        const ds_save_growth *gr = &rs->save_growth[g][category];
        int lv = clamp_level(level);
        int gain = (int)gr->rate * (lv - 1) / 100;
        if (gain > (int)gr->cap)
            gain = (int)gr->cap;
        return (int)gr->base - gain;
    }
    if (!rs->saves[g] || rs->saves_count[g] <= 0)
        return 20;
    return rs->saves[g][bracket_index(rs->saves[g], rs->saves_count[g],
                                      clamp_level(level))]
        .save[category];
}

int ds_rules_race_adj(int race, int adj[6])
{
    const ds_ruleset *rs = ds_rules_active();
    int i;
    if (!adj || !rs->race_adj || race < 0 || race >= rs->race_count)
        return -1;
    for (i = 0; i < 6; i++)
        adj[i] = rs->race_adj[race][i];
    return 0;
}

/* Exceptional Strength bucket: how many of the printed lower bounds the
 * percentage reaches (18/01-50, 51-75, 76-90, 91-99, 00). */
static int exc_bucket(int exceptional)
{
    const ds_ruleset *rs = ds_rules_active();
    int b = 0, i;
    for (i = 0; i < DS_RULESET_EXC_BUCKETS - 1; i++)
        if (exceptional >= rs->str_exc_threshold[i])
            b = i + 1;
    return b;
}

static int ability_score(int v, int max)
{
    if (v < 1)
        v = 1;
    if (v > max)
        v = max;
    return v;
}

int ds_rules_str_hit(int str, int exceptional)
{
    const ds_ruleset *rs = ds_rules_active();
    str = ability_score(str, DS_RULESET_ABILITY_MAX);
    if (str == 18 && exceptional > 0)
        return rs->str_exc_hit[exc_bucket(exceptional)];
    return rs->str_hit[str];
}

int ds_rules_str_damage(int str, int exceptional)
{
    const ds_ruleset *rs = ds_rules_active();
    str = ability_score(str, DS_RULESET_ABILITY_MAX);
    if (str == 18 && exceptional > 0)
        return rs->str_exc_damage[exc_bucket(exceptional)];
    return rs->str_damage[str];
}

int ds_rules_dex_ac(int dex)
{
    const ds_ruleset *rs = ds_rules_active();
    return rs->dex_ac[ability_score(dex, DS_RULESET_ABILITY_MAX)];
}

int ds_rules_dex_missile(int dex)
{
    const ds_ruleset *rs = ds_rules_active();
    return rs->dex_missile[ability_score(dex, DS_RULESET_ABILITY_MAX)];
}

int ds_rules_con_hp(int con, ds_rules_group group)
{
    const ds_ruleset *rs = ds_rules_active();
    con = ability_score(con, DS_RULESET_ABILITY_MAX);
    return group == DS_RULES_WARRIOR ? rs->con_hp_warrior[con]
                                     : rs->con_hp[con];
}

int ds_rules_con_system_shock(int con)
{
    const ds_ruleset *rs = ds_rules_active();
    return rs->con_shock[ability_score(con, DS_RULESET_ABILITY_MAX)];
}

int ds_rules_con_resurrection(int con)
{
    const ds_ruleset *rs = ds_rules_active();
    return rs->con_resurrect[ability_score(con, DS_RULESET_ABILITY_MAX)];
}

int ds_rules_con_poison(int con)
{
    const ds_ruleset *rs = ds_rules_active();
    return rs->con_poison[ability_score(con, DS_RULESET_ABILITY_MAX)];
}

/* --- classes and experience ------------------------------------------- */

int ds_rules_class_xp_row(int class_id)
{
    const ds_ruleset *rs = ds_rules_active();
    if (!rs->class_xp_row || class_id < 0 || class_id >= rs->class_count)
        return -1;
    return rs->class_xp_row[class_id];
}

int ds_rules_class_spell_group(int class_id)
{
    const ds_ruleset *rs = ds_rules_active();
    if (!rs->class_spell_group || class_id < 0 ||
        class_id >= rs->class_count)
        return -1;
    return rs->class_spell_group[class_id];
}

ds_rules_group ds_rules_class_group(int class_id)
{
    const ds_ruleset *rs = ds_rules_active();
    int row = ds_rules_class_xp_row(class_id);
    if (row < 0 || !rs->xp_row_group || row >= rs->xp_row_count)
        return DS_RULES_WARRIOR;
    return (ds_rules_group)rs->xp_row_group[row];
}

int ds_rules_row_threshold(ds_xp_row row, int level)
{
    const ds_ruleset *rs = ds_rules_active();
    if ((int)row < 0 || (int)row >= rs->xp_row_count)
        return 0;
    if (level < 1)
        return 0;
    if (level > DS_RULESET_LEVELS)
        level = DS_RULESET_LEVELS;
    return rs->xp_rows[row][level - 1];
}

int ds_rules_row_level(ds_xp_row row, long xp)
{
    const ds_ruleset *rs = ds_rules_active();
    int lv = 1;
    if ((int)row < 0 || (int)row >= rs->xp_row_count)
        return 1;
    while (lv < DS_RULESET_LEVELS && xp >= rs->xp_rows[row][lv])
        lv++;
    return lv;
}

const char *ds_rules_row_name(ds_xp_row row)
{
    const ds_ruleset *rs = ds_rules_active();
    if (!rs->xp_row_names || (int)row < 0 || (int)row >= rs->xp_row_count)
        return "?";
    return rs->xp_row_names[row];
}

int ds_rules_class_level(int class_id, long xp)
{
    int row = ds_rules_class_xp_row(class_id);
    if (row < 0)
        return 1;
    return ds_rules_row_level((ds_xp_row)row, xp);
}

int ds_rules_hit_die(int class_id)
{
    const ds_ruleset *rs = ds_rules_active();
    int row = ds_rules_class_xp_row(class_id);
    if (row < 0 || !rs->hit_die || row >= rs->xp_row_count)
        return 0;
    return rs->hit_die[row];
}

int ds_rules_spell_slots(int class_id, int caster_level, int spell_level)
{
    const ds_ruleset *rs = ds_rules_active();
    int t;
    if (!rs->class_spell_table || !rs->spell_tables ||
        class_id < 0 || class_id >= rs->class_spell_count)
        return 0;
    t = rs->class_spell_table[class_id];
    if (t < 0 || t >= rs->spell_table_count)
        return 0;
    if (caster_level < 1 || caster_level > rs->spell_table_levels[t])
        return 0;
    if (spell_level < 1 || spell_level > DS_RULESET_SPELL_LEVELS)
        return 0;
    return rs->spell_tables[t][caster_level - 1][spell_level - 1];
}

int ds_rules_wisdom_bonus(int wisdom, int spell_level)
{
    const ds_ruleset *rs = ds_rules_active();
    int row;
    if (!rs->wisdom_bonus || spell_level < 1 ||
        spell_level > DS_RULESET_SPELL_LEVELS)
        return 0;
    row = wisdom - rs->wisdom_bonus_first;
    if (row < 0 || row >= rs->wisdom_bonus_count)
        return 0;
    return rs->wisdom_bonus[row][spell_level - 1];
}

int ds_rules_xp_threshold(ds_rules_group group, int level)
{
    return ds_rules_row_threshold((ds_xp_row)group_row((int)group), level);
}

int ds_rules_level_for_xp(ds_rules_group group, int xp)
{
    return ds_rules_row_level((ds_xp_row)group_row((int)group), xp);
}

/* --- level-up helpers ------------------------------------------------- */

int ds_rules_xp_for_level(int class_id, int level)
{
    int row = ds_rules_class_xp_row(class_id);
    if (row < 0)
        return 0;
    return ds_rules_row_threshold((ds_xp_row)row, level);
}

int ds_rules_xp_next_level(int class_id, int level, long *span)
{
    int row = ds_rules_class_xp_row(class_id);
    long lo, hi;
    if (span)
        *span = 0;
    if (row < 0 || level < 1)
        return 0;
    lo = ds_rules_row_threshold((ds_xp_row)row, level);
    hi = ds_rules_row_threshold((ds_xp_row)row, level + 1);
    if (span && hi > lo)
        *span = hi - lo;
    return hi;
}

int ds_rules_level_gain(int class_id)
{
    const ds_ruleset *rs = ds_rules_active();
    int row = ds_rules_class_xp_row(class_id);
    ds_rules_group g;
    if (row < 0 || row >= rs->xp_row_count || !rs->hit_die)
        return 0;
    g = ds_rules_class_group(class_id);
    if (g == DS_RULES_WARRIOR)
        return 10;
    if (g == DS_RULES_PRIEST)
        return 8;
    if (g == DS_RULES_WIZARD)
        return 4;
    /* rogue group: the thief rolls d6, the psionicist d6 (CPsiH), and
     * nothing else maps here - the row's own hit die decides. */
    return rs->hit_die[row] > 0 ? rs->hit_die[row] : 6;
}
