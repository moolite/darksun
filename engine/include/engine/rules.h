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
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#ifndef ENGINE_RULES_H
#define ENGINE_RULES_H

/* The original's "no level" sentinel for the class table's level word:
 * the level-up walker (DSUN.EXE overlay 11 file 0x5f7a4, `cmp word
 * es:[bx+0xa],0x270f / jae`) refuses a class row whose level is at or over
 * 0x270f.  Same value the item tables use for an empty slot. */
#define DS_RULES_LEVEL_SENTINEL 0x270f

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

/* Racial ability adjustments (Manual p. 89). `race` is the character
 * record's race byte: 1 human, 2 dwarf, 3 elf, 4 half-elf, 5 half-giant,
 * 6 halfling, 7 mul, 8 thri-kreen. Fills adj[] as str, dex, con, int, wis,
 * cha deltas and returns 0, or returns -1 for an unknown race. */
int ds_rules_race_adj(int race, int adj[6]);

/* Strength to-hit and damage bonuses. `exceptional` is 1..100 for warrior
 * Strength 18/xx, else 0. INFERRED PHB columns: DSUN's swing reads no
 * ability score (see ruleset_ds1.c). combat/combat.c MUST NOT use
 * ds_rules_str_damage: the melee damage path is fn_72976 + fn_79bf9 and
 * has no ability column (see its MELEE DAMAGE block). */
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

/* Per-class level-up lookups.  A class levels on its own experience row
 * when the character's shared XP crosses the row's threshold; these are
 * ds_rules_row_* keyed by class id (0 / -1 when the id has no row).
 *   ds_rules_xp_for_level  xp needed to BE at `level` (the 1st-level
 *                          threshold is 0);
 *   ds_rules_xp_next_level xp at which the class reaches `level + 1`, and
 *                          the width of the `level` band in *span. */
int ds_rules_xp_for_level(int class_id, int level);
int ds_rules_xp_next_level(int class_id, int level, long *span);

/* Hit points a class adds for one level: the class's hit die, read from the
 * warrior/priest/wizard/rogue group (d10/d8/d4/d6 - the DS1 manual gives
 * fighter, gladiator and ranger d10, cleric and druid d8, preserver d4,
 * thief and psionicist d6).  The Constitution modifier is
 * ds_rules_con_hp(con, group) per level, applied on top.  No roll is made
 * here: the caller supplies the die roll (see engine/levelup.h). */
int ds_rules_level_gain(int class_id);

/* The game's eight experience tables, in the order DSUN.EXE stores them at
 * file 0x3e5a4 (40 bytes each). Several classes share a table. */
typedef enum {
    DS_XP_ROW_PRIEST = 0,  /* cleric */
    DS_XP_ROW_DRUID,
    DS_XP_ROW_FIGHTER,
    DS_XP_ROW_GLADIATOR,   /* same numbers as the fighter row */
    DS_XP_ROW_WIZARD,      /* preserver */
    DS_XP_ROW_PSIONIC,
    DS_XP_ROW_RANGER,
    DS_XP_ROW_ROGUE        /* thief */
} ds_xp_row;

#define DS_XP_ROWS 8

/* Class id (the character record's real_class[]) to experience table. The
 * mapping follows the chosen base class; it reproduces every observed class
 * level: a fighter/thief at 2120 XP is 2nd/2nd, a single fighter at 4244 is
 * 3rd, a psionicist/preserver/thief at 2522 is 2nd/2nd/3rd. Returns -1 for
 * an id outside the table. Verified ids: 1 cleric, 9 fighter, 10 gladiator,
 * 11 preserver, 12 psionicist, 13-16 ranger, 17 thief.  DSUN.EXE file
 * 0x45f69 maps id 13 to the psionic row, but the original levels an Air
 * ranger on the ranger row (live probe 2026-11-25: 5th at 32043 XP, 6th at
 * 36542, so the psionic 6th-level 30000 is not used). */
int ds_rules_class_xp_row(int class_id);

/* Rules group for a class id, and the level that class id has at `xp`. */
ds_rules_group ds_rules_class_group(int class_id);
/* Spell group of a class id: 0 preserver, 1 priest, -1 none. */
int ds_rules_class_spell_group(int class_id);
int ds_rules_class_level(int class_id, long xp);

/* Hit die for a class id (0 when the class has no hit die).
 * The tables themselves live in engine/src/rules/ruleset_ds1.c. */
int ds_rules_hit_die(int class_id);

/* Spell slots a class has at a caster level, and the extra spells a high
 * casting ability grants. Both 0 when the class does not cast / the score
 * gives nothing. */
int ds_rules_spell_slots(int class_id, int caster_level, int spell_level);
int ds_rules_wisdom_bonus(int wisdom, int spell_level);

/* Threshold for a table directly, in game units. */
int ds_rules_row_threshold(ds_xp_row row, int level);
int ds_rules_row_level(ds_xp_row row, long xp);
const char *ds_rules_row_name(ds_xp_row row);
/* Constitution percentages and the poison save adjustment (Table 3). */
int ds_rules_con_system_shock(int con);
int ds_rules_con_resurrection(int con);
int ds_rules_con_poison(int con);

#endif
