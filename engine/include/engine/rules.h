/* engine/rules.h — AD&D 2e rules as written.
 *
 * The engine implements the printed tables, not the original games'
 * adjustments: the SSI games took liberties for playability and for the
 * campaign, so where they differ we follow the books. Sources:
 *   - PHB (2e) chapter 3 (classes: attack rates, THAC0, saves) and the
 *     ability tables in chapter 1,
 *   - Dark Sun Campaign Setting (revised), p. 24: the gladiator uses the
 *     Paladin/Ranger XP table, is proficient with all weapons, may
 *     specialize in any number of weapons, and otherwise follows the
 *     fighter rules (no attack-rate ability of its own).
 *
 * Attack rates are kept in HALF-ATTACKS per round (2 = 1, 3 = 3/2,
 * 4 = 2, 5 = 5/2) because the character sheet prints them that way and the
 * combat model carries the remainder across rounds.
 */
#ifndef ENGINE_RULES_H
#define ENGINE_RULES_H

/* The four 2e class groups. Gladiator and ranger are warriors; preserver
 * and defiler are wizards; clerical and rogue classes map to their groups. */
typedef enum {
    DS_RULES_WARRIOR = 0,
    DS_RULES_PRIEST,
    DS_RULES_ROGUE,
    DS_RULES_WIZARD
} ds_rules_group;

typedef enum {
    DS_SAVE_PARALYZATION = 0, /* paralyzation, poison, death magic */
    DS_SAVE_ROD,              /* rod, staff, or wand */
    DS_SAVE_PETRIFICATION,    /* petrification or polymorph */
    DS_SAVE_BREATH,           /* breath weapon */
    DS_SAVE_SPELL,            /* spell */
    DS_SAVE_CATEGORIES
} ds_save_category;

/* Attacks per round in half-attacks. `specialized` is true for a warrior
 * with weapon specialization in the weapon being used; the specialization
 * progression replaces the class one (PHB: 3/2 at 1st, 2 at 7th, 5/2 at
 * 13th). */
int ds_rules_attacks(ds_rules_group group, int level, int specialized);

/* THAC0 from the class/level tables (20 at 1st level, improving by class
 * group). Clamped to 20..1. */
int ds_rules_thac0(ds_rules_group group, int level);

/* Saving throw target (roll this or higher on d20). */
int ds_rules_saving_throw(ds_rules_group group, int level,
                          ds_save_category category);

/* Strength to-hit and damage bonuses. `exceptional` is 1..100 for warrior
 * Strength 18/xx, else 0. */
int ds_rules_str_hit(int str, int exceptional);
int ds_rules_str_damage(int str, int exceptional);

/* Dexterity defensive adjustment (applies to AC) and missile adjustment. */
int ds_rules_dex_ac(int dex);
int ds_rules_dex_missile(int dex);

/* Constitution hit-point adjustment per die (warriors use the wider,
 * parenthetical column; every other class caps at +2). */
int ds_rules_con_hp(int con, ds_rules_group group);
/* Experience needed to reach a level, in the GAME's units (the 2e tables
 * truncated to hundreds - see rules.c) and the inverse lookup. */
int ds_rules_xp_threshold(ds_rules_group group, int level);
int ds_rules_level_for_xp(ds_rules_group group, int xp);
/* Constitution percentages and the poison save adjustment (Table 3). */
int ds_rules_con_system_shock(int con);
int ds_rules_con_resurrection(int con);
int ds_rules_con_poison(int con);

#endif
