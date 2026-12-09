/* engine/ruleset.h — the rule DATA, separated from the code that applies it.
 *
 * The engine never hard-codes a game's numbers. Everything a rule needs is a
 * table in a `ds_ruleset`; `engine/src/engine/rules.c` only walks those
 * tables. A second game (or a house-ruled variant) is a new ruleset file and
 * one call to ds_rules_use() - nothing in the engine changes.
 *
 * The DS1 ruleset (Dark Sun: Shattered Lands, 2e + the boxed set) lives in
 * engine/src/rules/ruleset_ds1.c and is the default.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#ifndef ENGINE_RULESET_H
#define ENGINE_RULESET_H

#include <stdint.h>

#include "engine/rules.h"

struct ds_spells;

#define DS_RULESET_LEVELS 20   /* experience levels per table */
#define DS_RULESET_SPELL_LEVELS 5
#define DS_RULESET_ABILITY_MAX 25
#define DS_RULESET_EXC_BUCKETS 5 /* 18/01-50, 51-75, 76-90, 91-99, 00 */
#define DS_RULESET_GROUPS 4
#define DS_RULESET_STATS 6     /* str dex con int wis cha */

/* One "level bracket": the value holds from `level` up to the next row. */
typedef struct ds_ruleset_bracket {
    int16_t level;
    int16_t value;
} ds_ruleset_bracket;

/* One saving-throw bracket, one value per ds_save_category. */
typedef struct ds_ruleset_save {
    int16_t level;
    int8_t save[DS_SAVE_CATEGORIES];
} ds_ruleset_save;

/* The DS1 game's per-level saving-throw growth: three bytes per save
 * (DSUN.EXE raw file 0x45F7C, resident key 0x40b7c; four groups in the
 * order priest, warrior, wizard, rogue).  The game computes
 *     save = base - min(rate * (level - 1) / 100, cap)
 * so saves improve every level instead of jumping at the PHB brackets
 * (a rogue is 13/13/12/16/14 at 3rd level, the PHB rogue bracket is
 * 13/14/12/16/15). */
typedef struct ds_save_growth {
    uint8_t base, rate, cap;
} ds_save_growth;

typedef struct ds_ruleset {
    const char *name;

    /* Attacks per round in HALF-attacks, per ds_rules_group. A NULL row
     * means the group uses `default_attacks` (one attack). */
    const ds_ruleset_bracket *attacks[DS_RULESET_GROUPS];
    int attacks_count[DS_RULESET_GROUPS];
    int16_t default_attacks;
    /* Weapon specialization replaces the class progression, but only for
     * the class groups in `specialist_groups` (a bit per group). */
    const ds_ruleset_bracket *specialist_attacks;
    int specialist_attacks_count;
    uint8_t specialist_groups;

    /* THAC0 per ds_rules_group, with the clamp the books apply. */
    const ds_ruleset_bracket *thac0[DS_RULESET_GROUPS];
    int thac0_count[DS_RULESET_GROUPS];
    int16_t thac0_min, thac0_max;

    /* Saving throws per ds_rules_group.  `save_growth` is the game's
     * per-level formula (one row per ds_save_category); when set it takes
     * precedence over the bracketed `saves` rows. */
    const ds_ruleset_save *saves[DS_RULESET_GROUPS];
    int saves_count[DS_RULESET_GROUPS];
    const ds_save_growth *save_growth[DS_RULESET_GROUPS];

    /* Ability tables, indexed by score 0..DS_RULESET_ABILITY_MAX. */
    const int8_t *str_hit;
    const int8_t *str_damage;
    /* Exceptional Strength (score 18 with a percentage). `exc_threshold`
     * holds the lower bounds 51/76/91/100; the bucket is how many of them
     * the percentage reaches, giving an index into exc_hit/exc_damage. */
    const int16_t *str_exc_threshold;
    const int8_t *str_exc_hit;
    const int8_t *str_exc_damage;
    const int8_t *dex_ac;
    const int8_t *dex_missile;
    const int8_t *con_hp;          /* non-warrior column */
    const int8_t *con_hp_warrior;  /* the parenthetical warrior column */
    const int8_t *con_shock;
    const int8_t *con_resurrect;
    const int8_t *con_poison;

    /* Racial ability adjustments, row per race id (0 unused);
     * str dex con int wis cha deltas. */
    const int8_t (*race_adj)[DS_RULESET_STATS];
    int race_count;

    /* Character class id -> experience table (the save's real_class[]).
     * -1 for an id the ruleset does not define. */
    const int8_t *class_xp_row;
    /* Class id -> spell group (0 preserver, 1 priest, -1 none). */
    const int8_t *class_spell_group;
    int class_count;

    /* Which experience row a ds_rules_group advances on (for the
     * group-level helpers), and which rules group an experience row
     * fights as. Both keep the engine free of "group 2 means rogue"
     * assumptions. */
    const int8_t *group_xp_row;
    const int8_t *xp_row_group;

    /* Experience tables: xp_rows[row][level-1], printed units. */
    const int32_t (*xp_rows)[DS_RULESET_LEVELS];
    const char *const *xp_row_names;
    int xp_row_count;

    /* Hit die per experience row, 0 when the row has none. */
    const int8_t *hit_die;

    /* Spell progression: one table per caster progression, holding
     * slots[caster level - 1][spell level - 1]. `class_spell_table` maps a
     * class id (the save's real_class[]) to one of them, -1 when the class
     * casts nothing. */
    const uint8_t (*const *spell_tables)[DS_RULESET_SPELL_LEVELS];
    const int16_t *spell_table_levels;
    int spell_table_count;
    const int8_t *class_spell_table;
    int class_spell_count;

    /* Extra spells for a high casting ability: wisdom_bonus[score - 15]
     * [spell level - 1], or NULL. */
    const uint8_t (*wisdom_bonus)[DS_RULESET_SPELL_LEVELS];
    int wisdom_bonus_count;
    int wisdom_bonus_first;

    /* The spell/psionic power table (engine/spell.h). */
    const struct ds_spells *spells;
} ds_ruleset;

/* The ruleset the engine is currently using. */
const ds_ruleset *ds_rules_active(void);
/* Install another ruleset (NULL restores the DS1 one). */
void ds_rules_use(const ds_ruleset *rs);

extern const ds_ruleset ds_ruleset_ds1;

#endif
