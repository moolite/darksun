/* engine/src/rules/ruleset_ds1.c — the DS1 rule data.
 *
 * Dark Sun: Shattered Lands, AD&D 2e as printed plus the boxed-set class
 * notes. Nothing here is code: every entry is a table the engine walks, so
 * a different game is a different file like this one and nothing else.
 *
 * Sources: PHB tables 15/35/53/54/60 (attacks, saving throws, THAC0),
 * PHB ability tables (Strength, Dexterity, Constitution), the shipped
 * Manual.pp. 89-92 (racial adjustments, level advancement, hit dice, spell
 * progression, Cleric Wisdom bonus) and the Complete Psionics Handbook
 * (psionicist experience table). Provenance for each number is in
 * wiki/rules/manual.md.
 */
#include "engine/ruleset.h"
#include "engine/spell.h"

/* --- attacks per round, in half-attacks ------------------------------- */

static const ds_ruleset_bracket ds1_attacks_warrior[] = {
    {1, 2},  /* one attack, levels 1-6 */
    {7, 3},  /* 3/2, levels 7-12 */
    {13, 4}, /* two attacks, 13+ */
};

static const ds_ruleset_bracket ds1_attacks_specialist[] = {
    {1, 3},  /* 3/2 from 1st level */
    {7, 4},  /* 2 attacks at 7th */
    {13, 5}, /* 5/2 at 13th */
};

/* --- THAC0 ------------------------------------------------------------ */

/* Warriors improve one point per level (PHB Table 53). */
static const ds_ruleset_bracket ds1_thac0_warrior[] = {
    {1, 20},  {2, 19},  {3, 18},  {4, 17},  {5, 16},
    {6, 15},  {7, 14},  {8, 13},  {9, 12},  {10, 11},
    {11, 10}, {12, 9},  {13, 8},  {14, 7},  {15, 6},
    {16, 5},  {17, 4},  {18, 3},  {19, 2},  {20, 1},
};

static const ds_ruleset_bracket ds1_thac0_priest[] = {
    {1, 20}, {4, 18}, {7, 16}, {10, 14}, {13, 12}, {16, 10}, {19, 8},
};

static const ds_ruleset_bracket ds1_thac0_rogue[] = {
    {1, 20},  {3, 19},  {5, 18},  {7, 17},  {9, 16},
    {11, 15}, {13, 14}, {15, 13}, {17, 12}, {19, 11},
};

static const ds_ruleset_bracket ds1_thac0_wizard[] = {
    {1, 20}, {4, 19}, {7, 18}, {10, 17}, {13, 16}, {16, 15}, {19, 14},
};

/* --- saving throws ----------------------------------------------------
 *
 * The game does NOT use the PHB brackets.  DSUN.EXE holds three bytes per
 * save (base, rate, cap) for the four groups, in file order priest,
 * warrior, wizard, rogue, and the level-up/creation code computes
 *
 *     save = base - min(rate * (level - 1) / 100, cap)
 *
 * Byte-verified 2026-12-06 against GoG/SL/data/DSUN.EXE: the rows live at
 * RAW FILE offset 0x45F7C (resident key 0x40b7c, i.e. file = 0x5400 + key),
 * 5 rows x 3 bytes, e.g. warrior = 0e 45 03 / 10 45 05 / 0f 45 04 /
 * 11 52 04 / 11 45 06.  The key-space copy 0x40B78 (file 0x40b78) is
 * zero-filled - it is NOT a table.  (The engine/src/engine/rules.c and
 * ruleset.h comments still cite 0x45F7C, which is the raw file offset and
 * so is right.)
 *
 * Verified live: ranger (warrior) 3rd = 13/15/14/16/16 and 4th =
 * 12/14/13/15/15; psionicist (rogue) 3rd = 13/13/12/16/14 (the PHB rogue
 * bracket would be 13/14/12/16/15).  The bracketed PHB rows below are
 * kept as a fallback for other rulesets; DS1 uses the growth table. */

static const ds_save_growth ds1_save_growth_warrior[] = {
    {14, 69, 3}, {16, 69, 5}, {15, 69, 4}, {17, 82, 4}, {17, 69, 6},
};

static const ds_save_growth ds1_save_growth_priest[] = {
    {10, 45, 2}, {14, 45, 6}, {13, 45, 5}, {16, 45, 8}, {15, 45, 7},
};

static const ds_save_growth ds1_save_growth_rogue[] = {
    {13, 25, 8}, {14, 50, 4}, {12, 25, 7}, {16, 25, 11}, {15, 50, 5},
};

static const ds_save_growth ds1_save_growth_wizard[] = {
    {14, 30, 8}, {11, 40, 3}, {13, 40, 5}, {15, 40, 7}, {12, 40, 4},
};

/* PHB Table 60 rows, used only when a ruleset has no growth table. */
static const ds_ruleset_save ds1_saves_warrior[] = {
    {1, {14, 16, 15, 17, 17}}, {3, {13, 15, 14, 16, 16}},
    {5, {11, 13, 12, 13, 14}}, {7, {10, 12, 11, 12, 13}},
    {9, {8, 10, 9, 9, 11}},    {11, {7, 9, 8, 8, 10}},
    {13, {5, 7, 6, 5, 8}},     {15, {4, 6, 5, 4, 7}},
    {17, {3, 5, 4, 4, 6}},
};

static const ds_ruleset_save ds1_saves_priest[] = {
    {1, {10, 14, 13, 16, 15}}, {4, {9, 13, 12, 15, 14}},
    {7, {7, 11, 10, 13, 12}},  {10, {6, 10, 9, 12, 11}},
    {13, {5, 9, 8, 11, 10}},   {16, {4, 8, 7, 10, 9}},
    {19, {2, 6, 5, 8, 7}},
};

static const ds_ruleset_save ds1_saves_rogue[] = {
    {1, {13, 14, 12, 16, 15}}, {5, {12, 12, 11, 15, 13}},
    {9, {11, 10, 10, 14, 11}}, {13, {10, 8, 9, 13, 9}},
    {17, {9, 6, 8, 12, 7}},    {21, {8, 4, 7, 11, 5}},
};

static const ds_ruleset_save ds1_saves_wizard[] = {
    {1, {14, 11, 13, 15, 12}}, {6, {13, 9, 11, 13, 10}},
    {11, {11, 7, 9, 11, 8}},   {16, {10, 5, 7, 9, 6}},
    {21, {8, 3, 5, 7, 4}},
};

/* --- ability tables (index 0 unused, scores 1..25) -------------------- */

static const int8_t ds1_str_hit[] = {
    0, -5, -3, -3, -2, -2, -1, -1, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 1, 1, 3, 3, 4, 4, 5, 6, 7,
};

static const int8_t ds1_str_damage[] = {
    0, -4, -2, -1, -1, -1, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 1, 1, 2, 7, 8, 9, 10, 11, 12, 14,
};

/* Exceptional Strength: the percentage lower bounds and the two columns.
 * The bucket is how many thresholds the percentage reaches. */
static const int16_t ds1_str_exc_threshold[] = {51, 76, 91, 100};
static const int8_t ds1_str_exc_hit[] = {1, 2, 2, 2, 3};
static const int8_t ds1_str_exc_damage[] = {3, 3, 4, 5, 6};

static const int8_t ds1_dex_ac[] = {
    0, 5, 5, 4, 3, 2, 1, 0, 0, 0, 0, 0, 0, 0,
    0, -1, -2, -3, -4, -4, -4, -5, -5, -5, -6, -6,
};

static const int8_t ds1_dex_missile[] = {
    0, -6, -4, -3, -2, -1, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 1, 2, 2, 3, 3, 4, 4, 4, 5, 5,
};

static const int8_t ds1_con_hp[] = {
    0, -2, -2, -2, -1, -1, -1, 0, 0, 0, 0, 0, 0,
    0, 0, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2,
};

/* the parenthetical warrior column: 17 +3 ... 25 +7 */
static const int8_t ds1_con_hp_warrior[] = {
    0, -3, -2, -2, -1, -1, -1, 0, 0, 0, 0, 0, 0,
    0, 0, 1, 2, 3, 4, 5, 5, 6, 6, 6, 7, 7,
};

static const int8_t ds1_con_shock[] = {
    0, 25, 30, 35, 40, 45, 50, 55, 60, 65, 70, 75, 80,
    85, 88, 90, 95, 97, 99, 99, 99, 99, 99, 99, 99, 100,
};

static const int8_t ds1_con_resurrect[] = {
    0, 30, 35, 40, 45, 50, 55, 60, 65, 70, 75, 80, 85,
    90, 92, 94, 96, 98, 100, 100, 100, 100, 100, 100, 100, 100,
};

static const int8_t ds1_con_poison[] = {
    0, -2, -1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4,
};

/* --- racial ability adjustments (Manual p. 89) ------------------------ */

static const int8_t ds1_race_adj[][DS_RULESET_STATS] = {
    /* 0 unused */    {0, 0, 0, 0, 0, 0},
    /* 1 human */     {0, 0, 0, 0, 0, 0},
    /* 2 dwarf */     {1, -1, 2, 0, 0, -2},
    /* 3 elf */       {0, 2, -2, 1, -1, 0},
    /* 4 half-elf */  {0, 1, -1, 0, 0, 0},
    /* 5 half-giant */ {4, 0, 2, -2, -2, -2},
    /* 6 halfling */  {-2, 2, -1, 0, 2, -1},
    /* 7 mul */       {2, 0, 1, -1, 0, -2},
    /* 8 thri-kreen */ {0, 2, 0, -1, 1, -2},
};

/* --- classes and experience ------------------------------------------- */

/* Doc-only: the game's "experience band" latch sits at DSUN.EXE file
 * 0x44660 as 9 x 9-byte rows (key 0x440d0).  It is NOT in the shipped EXE:
 * both file 0x44660 and the key-space copy 0x440d0 are zero-filled and a
 * whole-image scan finds no copy.  The rows are DWARF-build junk anyway (a
 * 2-byte start value, a constant 0x38 column) and do not reproduce the
 * level table at 0x3e5a4, so nothing here reads them; xp_rows is the
 * authority.  Column guess (unverified): {xp/100, level-1, thac0,
 * hp warrior, hp priest, hp rogue, half-attacks}. */

/* Doc-only: per-level THAC0/HP/attacks brackets at DSUN.EXE file 0x44750
 * (4 x 11-byte rows, key 0x441bc) - also absent from the shipped EXE (both
 * offsets zero-filled, no copy in the image).  NOT a ruleset table: THAC0
 * uses the PHB rows above and HP per level uses hit_die below.  Row guess
 * (unverified): {bucket, 0, thac0 w/p/r/z, 0, hp fighter+cleric,
 * hp preserver+thief, 100}. */

/* Character class id (the record's real_class[]) to experience table.
 * Confirmed ids: 1 cleric, 8 druid, 9 fighter, 10 gladiator, 11 preserver,
 * 12 psionicist, 13-16 ranger, 17 thief; ids 0-7 all use the cleric table.
 *
 * The game's own byte table (DSUN.EXE 0x45f69) gives id 13 the psionic row,
 * but the original's level-up follows the chosen base class: a live probe
 * (2026-11-25) kept a 5th-level Air ranger (id 13) at 5th through 30968 and
 * 32043 XP after completed fights (the psionic 6th level is 30000) and only
 * made it 6th at 36542 XP, i.e. past the ranger 6th-level 36000.  So the
 * table stores the effective (base-class) mapping, not the raw file bytes. */
static const int8_t ds1_class_xp_row[] = {
    0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4, 5, 6, 6, 6, 6, 7,
};

/* Printed experience needed to reach each level. The game's table is at
 * DSUN.EXE file 0x3e5a4 (resident key 0x391a4): 9 rows of 40 bytes, twenty
 * LITTLE-ENDIAN u16 per row holding the printed XP/100, row 8 all-0xffff.
 * Byte-verified 2026-12-06 (xxd -s 0x3e5a4 -l 40): row 0 = 0, 15, 30, 60,
 * 130, 275, 550, 1100, 2250, 4500, 6750, 9000, 11250, 13500, 15750, 18000,
 * 20250, 22500, 24750, 27000.  The engine keeps printed units.
 *
 * Rows the EXE stores oddly, kept on the printed (PHB) values here:
 *  - row 6 (ranger): the last words repeat 0x3840/0x3850/0x3860 (the
 *    fighter row shifted by 8) instead of continuing 20000/22500/25000, so
 *    a shipped ranger gains 8th/9th at 34000/37000 while the fighter does
 *    at 32500/35000; and the 0x3d86 ranger 6th (15000) is 0x384a (14410)
 *    in the same band.  The engine's ranger row is the printed table.
 *  - row 5 (psionic) rises 15000/18000/21000 then drops to 14000 - the low
 *    words of 0x41f4/0x4218/0x423a re-read; the engine keeps CPsiH.
 *  - row 1 (druid) follows the cleric row from 10th (6750); PHB keeps the
 *    druid ramp.  Rows 0-4 and 7 match the EXE byte for byte.
 *
 * The gladiator uses the Paladin/Ranger row (DS Campaign Setting p. 24)
 * even though the game points class 10 at the fighter row. The druid keeps
 * the Player's Handbook numbers; the shipped manual instead gives it the
 * cleric row, which is the one place the two sources disagree. */
static const int32_t ds1_xp_rows[][DS_RULESET_LEVELS] = {
    /* 0 priest (cleric) */ {0, 1500, 3000, 6000, 13000, 27500, 55000,
                             110000, 225000, 450000, 675000, 900000, 1125000,
                             1350000, 1575000, 1800000, 2025000, 2250000,
                             2475000, 2700000},
    /* 1 druid */           {0, 2000, 4000, 7500, 12500, 20000, 35000, 60000,
                             90000, 125000, 200000, 350000, 750000, 1500000,
                             3000000, 3000000, 3000000, 3000000, 3000000,
                             3000000},
    /* 2 fighter */         {0, 2000, 4000, 8000, 16000, 32000, 64000, 125000,
                             250000, 500000, 750000, 1000000, 1250000,
                             1500000, 1750000, 2000000, 2250000, 2500000,
                             2750000, 3000000},
    /* 3 gladiator */       {0, 2250, 4500, 9000, 18000, 36000, 75000, 150000,
                             225000, 300000, 450000, 600000, 750000, 900000,
                             1050000, 1200000, 1350000, 1500000, 1650000,
                             1800000},
    /* 4 wizard */          {0, 2500, 5000, 10000, 20000, 40000, 60000, 90000,
                             135000, 250000, 375000, 750000, 1125000, 1500000,
                             1875000, 2250000, 2625000, 3000000, 3375000,
                             3750000},
    /* 5 psionic */         {0, 2200, 4400, 8800, 16500, 30000, 55000, 100000,
                             200000, 400000, 600000, 800000, 1000000, 1200000,
                             1500000, 1800000, 2100000, 2400000, 2700000,
                             3000000},
    /* 6 ranger (paladin) */ {0, 2250, 4500, 9000, 18000, 36000, 75000, 150000,
                             225000, 300000, 450000, 600000, 750000, 900000,
                             1050000, 1200000, 1350000, 1500000, 1650000,
                             1800000},
    /* 7 rogue (thief) */   {0, 1200, 2500, 5000, 10000, 20000, 40000, 70000,
                             110000, 160000, 220000, 440000, 660000, 880000,
                             1100000, 1320000, 1540000, 1760000, 1980000,
                             2200000},
};

static const char *const ds1_xp_row_names[] = {
    "Cleric", "Druid", "Fighter", "Gladiator",
    "Preserver", "Psionic", "Ranger", "Thief",
};

/* Class id -> spell group: priests (cleric/druid and the unconfirmed 2..7
 * cleric-row ids) cast priest spells; id 11 is the preserver. */
static const int8_t ds1_class_spell_group[] = {
    -1, 1, 1, 1, 1, 1, 1, 1, 1, -1, -1, 0, -1, -1, -1, -1, -1, -1,
};

/* A class group advances on one row, and a row fights as one group. The
 * psionicist row fights as a rogue (Complete Psionics Handbook Table 7). */
static const int8_t ds1_group_xp_row[DS_RULESET_GROUPS] = {
    /* warrior */ 2, /* priest */ 0, /* rogue */ 7, /* wizard */ 4,
};
static const int8_t ds1_xp_row_group[] = {
    /* 0 cleric    */ 1, /* 1 druid     */ 1,
    /* 2 fighter   */ 0, /* 3 gladiator */ 0,
    /* 4 preserver */ 3, /* 5 psionic   */ 2,
    /* 6 ranger    */ 0, /* 7 thief     */ 2,
};

/* Hit die per experience row: F/G/R d10, Cl/D d8, T/Psi d6, Preserver d4 */
static const int8_t ds1_hit_die[] = {8, 8, 10, 10, 4, 6, 10, 6};

/* --- spell progression (Manual pp. 91-92) ----------------------------- */

static const uint8_t ds1_cleric_slots[][DS_RULESET_SPELL_LEVELS] = {
    {1, 0, 0, 0, 0}, {2, 0, 0, 0, 0}, {2, 1, 0, 0, 0}, {3, 2, 0, 0, 0},
    {3, 3, 1, 0, 0}, {3, 3, 2, 0, 0}, {3, 3, 2, 1, 0}, {3, 3, 3, 2, 0},
    {4, 4, 3, 2, 1},
};

static const uint8_t ds1_preserver_slots[][DS_RULESET_SPELL_LEVELS] = {
    {1, 0, 0, 0, 0}, {2, 0, 0, 0, 0}, {2, 1, 0, 0, 0}, {3, 2, 0, 0, 0},
    {4, 2, 1, 0, 0}, {4, 2, 2, 0, 0}, {4, 3, 2, 1, 0}, {4, 3, 3, 2, 0},
    {4, 3, 3, 2, 1},
};

/* Druids cast from the cleric progression (Manual p. 90); preservers have
 * their own. */
static const uint8_t (*const ds1_spell_tables[])[DS_RULESET_SPELL_LEVELS] = {
    ds1_cleric_slots,
    ds1_preserver_slots,
};
static const int16_t ds1_spell_table_levels[] = {9, 9};

/* class id -> spell progression, -1 for classes that cast nothing here */
static const int8_t ds1_class_spell_table[18] = {
    0, 0, 0, 0, 0, 0, 0, 0, /* 0-7 cleric */
    0,                      /* 8 druid (cleric progression) */
    -1,                     /* 9 fighter */
    -1,                     /* 10 gladiator */
    1,                      /* 11 preserver */
    -1,                     /* 12 psionicist */
    -1, -1, -1, -1, -1,     /* 13-17 */
};

static const uint8_t ds1_wisdom_bonus[][DS_RULESET_SPELL_LEVELS] = {
    {2, 1, 0, 0, 0}, {2, 2, 0, 0, 0}, {2, 2, 1, 0, 0}, {2, 2, 1, 1, 0},
    {3, 2, 1, 2, 0}, {3, 3, 1, 3, 0}, {3, 3, 2, 3, 1}, {3, 3, 2, 4, 2},
};

#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))

const ds_ruleset ds_ruleset_ds1 = {
    .name = "ds1",

    .attacks = {
        ds1_attacks_warrior, 0, 0, 0 /* priest, rogue, wizard: one attack */
    },
    .attacks_count = {
        COUNT(ds1_attacks_warrior), 0, 0, 0
    },
    .default_attacks = 2,
    .specialist_attacks = ds1_attacks_specialist,
    .specialist_attacks_count = COUNT(ds1_attacks_specialist),
    .specialist_groups = 1u << DS_RULES_WARRIOR,

    .thac0 = {
        ds1_thac0_warrior, ds1_thac0_priest, ds1_thac0_rogue, ds1_thac0_wizard
    },
    .thac0_count = {
        COUNT(ds1_thac0_warrior), COUNT(ds1_thac0_priest),
        COUNT(ds1_thac0_rogue), COUNT(ds1_thac0_wizard)
    },
    .thac0_min = 1,
    .thac0_max = 20,

    .saves = {
        ds1_saves_warrior, ds1_saves_priest, ds1_saves_rogue, ds1_saves_wizard
    },
    .saves_count = {
        COUNT(ds1_saves_warrior), COUNT(ds1_saves_priest),
        COUNT(ds1_saves_rogue), COUNT(ds1_saves_wizard)
    },
    .save_growth = {
        ds1_save_growth_warrior, ds1_save_growth_priest,
        ds1_save_growth_rogue, ds1_save_growth_wizard
    },

    .str_hit = ds1_str_hit,
    .str_damage = ds1_str_damage,
    .str_exc_threshold = ds1_str_exc_threshold,
    .str_exc_hit = ds1_str_exc_hit,
    .str_exc_damage = ds1_str_exc_damage,
    .dex_ac = ds1_dex_ac,
    .dex_missile = ds1_dex_missile,
    .con_hp = ds1_con_hp,
    .con_hp_warrior = ds1_con_hp_warrior,
    .con_shock = ds1_con_shock,
    .con_resurrect = ds1_con_resurrect,
    .con_poison = ds1_con_poison,

    .race_adj = ds1_race_adj,
    .race_count = COUNT(ds1_race_adj),

    .class_xp_row = ds1_class_xp_row,
    .class_spell_group = ds1_class_spell_group,
    .class_count = COUNT(ds1_class_xp_row),

    .group_xp_row = ds1_group_xp_row,
    .xp_row_group = ds1_xp_row_group,

    .xp_rows = ds1_xp_rows,
    .xp_row_names = ds1_xp_row_names,
    .xp_row_count = COUNT(ds1_xp_rows),

    .hit_die = ds1_hit_die,

    .spell_tables = ds1_spell_tables,
    .spell_table_levels = ds1_spell_table_levels,
    .spell_table_count = COUNT(ds1_spell_tables),
    .class_spell_table = ds1_class_spell_table,
    .class_spell_count = COUNT(ds1_class_spell_table),
    .wisdom_bonus = ds1_wisdom_bonus,
    .wisdom_bonus_count = COUNT(ds1_wisdom_bonus),
    .wisdom_bonus_first = 15,

    .spells = &ds_spells_ds1,
};

#undef COUNT
