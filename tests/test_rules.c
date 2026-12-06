/* test_rules.c — AD&D 2e tables as written (engine/rules.h).
 *
 * Pins the class/level breakpoints the engine uses: warrior attacks and
 * weapon specialization, THAC0 by class group, the saving-throw brackets
 * and the Strength/Dexterity/Constitution modifiers. */
#include "engine/rules.h"
#include "engine/ruleset.h"
#include "engine/levelup.h"
#include "engine/save.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    /* warrior attacks: 1, 3/2 at 7, 2 at 13 (half-attacks) */
    assert(ds_rules_attacks(DS_RULES_WARRIOR, 1, 0) == 2);
    assert(ds_rules_attacks(DS_RULES_WARRIOR, 6, 0) == 2);
    assert(ds_rules_attacks(DS_RULES_WARRIOR, 7, 0) == 3);
    assert(ds_rules_attacks(DS_RULES_WARRIOR, 12, 0) == 3);
    assert(ds_rules_attacks(DS_RULES_WARRIOR, 13, 0) == 4);
    /* weapon specialization: 3/2 from 1st, 2 at 7, 5/2 at 13 */
    assert(ds_rules_attacks(DS_RULES_WARRIOR, 1, 1) == 3);
    assert(ds_rules_attacks(DS_RULES_WARRIOR, 3, 1) == 3); /* the leader */
    assert(ds_rules_attacks(DS_RULES_WARRIOR, 7, 1) == 4);
    assert(ds_rules_attacks(DS_RULES_WARRIOR, 13, 1) == 5);
    /* priests, rogues and wizards stay at one attack */
    assert(ds_rules_attacks(DS_RULES_PRIEST, 12, 0) == 2);
    assert(ds_rules_attacks(DS_RULES_ROGUE, 12, 1) == 2);
    assert(ds_rules_attacks(DS_RULES_WIZARD, 20, 0) == 2);

    /* THAC0 is the GAME's HD formula, not PHB Table 53 (fn_87666 file
     * 0x87666: 20 - (HD-1)/12 over the 0x420 row; SAVE01.SAV party combat
     * records +0x1f read 19/19/18 for levels 3/3/5). Every group walks one
     * point per twelve levels, so the PHB brackets never apply. */
    assert(ds_rules_thac0(DS_RULES_WARRIOR, 1) == 20);
    assert(ds_rules_thac0(DS_RULES_WARRIOR, 7) == 20);
    assert(ds_rules_thac0(DS_RULES_WARRIOR, 12) == 20);
    assert(ds_rules_thac0(DS_RULES_WARRIOR, 13) == 19);
    assert(ds_rules_thac0(DS_RULES_WARRIOR, 25) == 19); /* clamp at 20 */
    assert(ds_rules_thac0(DS_RULES_WARRIOR, 20) == 19);
    /* one to-hit number per character: the class group changes nothing */
    assert(ds_rules_thac0(DS_RULES_PRIEST, 1) == 20);
    assert(ds_rules_thac0(DS_RULES_PRIEST, 4) == 20);
    assert(ds_rules_thac0(DS_RULES_ROGUE, 3) == 20);   /* Deestan's 5 -> 18 */
    assert(ds_rules_thac0(DS_RULES_ROGUE, 13) == 19);
    assert(ds_rules_thac0(DS_RULES_WIZARD, 4) == 20);
    assert(ds_rules_thac0(DS_RULES_WIZARD, 10) == 20);
    assert(ds_rules_thac0(DS_RULES_WIZARD, 13) == 19);

    /* Saving throws use the game's per-level growth table (DSUN.EXE
     * 0x45F7C): save = base - min(rate*(level-1)/100, cap).  Warrior at
     * 1st and 4th, rogue at 3rd and 9th, wizard at 21st. */
    assert(ds_rules_saving_throw(DS_RULES_WARRIOR, 1, DS_SAVE_PARALYZATION) == 14);
    assert(ds_rules_saving_throw(DS_RULES_WARRIOR, 1, DS_SAVE_ROD) == 16);
    assert(ds_rules_saving_throw(DS_RULES_WARRIOR, 1, DS_SAVE_PETRIFICATION) == 15);
    assert(ds_rules_saving_throw(DS_RULES_WARRIOR, 1, DS_SAVE_BREATH) == 17);
    assert(ds_rules_saving_throw(DS_RULES_WARRIOR, 1, DS_SAVE_SPELL) == 17);
    /* live ranger at 4th: 12/14/13/15/15 (the PHB bracket says 13/15/...) */
    assert(ds_rules_saving_throw(DS_RULES_WARRIOR, 4, DS_SAVE_PARALYZATION) == 12);
    assert(ds_rules_saving_throw(DS_RULES_WARRIOR, 4, DS_SAVE_ROD) == 14);
    assert(ds_rules_saving_throw(DS_RULES_WARRIOR, 4, DS_SAVE_PETRIFICATION) == 13);
    assert(ds_rules_saving_throw(DS_RULES_WARRIOR, 4, DS_SAVE_BREATH) == 15);
    assert(ds_rules_saving_throw(DS_RULES_WARRIOR, 4, DS_SAVE_SPELL) == 15);
    assert(ds_rules_saving_throw(DS_RULES_WARRIOR, 13, DS_SAVE_PARALYZATION) == 11);
    assert(ds_rules_saving_throw(DS_RULES_WARRIOR, 13, DS_SAVE_SPELL) == 11);
    /* live human psionicist (rogue group) at 3rd: 13/13/12/16/14 */
    assert(ds_rules_saving_throw(DS_RULES_ROGUE, 3, DS_SAVE_PARALYZATION) == 13);
    assert(ds_rules_saving_throw(DS_RULES_ROGUE, 3, DS_SAVE_ROD) == 13);
    assert(ds_rules_saving_throw(DS_RULES_ROGUE, 3, DS_SAVE_PETRIFICATION) == 12);
    assert(ds_rules_saving_throw(DS_RULES_ROGUE, 3, DS_SAVE_BREATH) == 16);
    assert(ds_rules_saving_throw(DS_RULES_ROGUE, 3, DS_SAVE_SPELL) == 14);
    assert(ds_rules_saving_throw(DS_RULES_ROGUE, 9, DS_SAVE_PARALYZATION) == 11);
    assert(ds_rules_saving_throw(DS_RULES_ROGUE, 9, DS_SAVE_ROD) == 10);
    assert(ds_rules_saving_throw(DS_RULES_ROGUE, 9, DS_SAVE_PETRIFICATION) == 10);
    assert(ds_rules_saving_throw(DS_RULES_ROGUE, 9, DS_SAVE_BREATH) == 14);
    assert(ds_rules_saving_throw(DS_RULES_ROGUE, 9, DS_SAVE_SPELL) == 11);
    assert(ds_rules_saving_throw(DS_RULES_PRIEST, 1, DS_SAVE_SPELL) == 15);
    assert(ds_rules_saving_throw(DS_RULES_WIZARD, 6, DS_SAVE_SPELL) == 10);
    assert(ds_rules_saving_throw(DS_RULES_WIZARD, 1, DS_SAVE_ROD) == 11);
    assert(ds_rules_saving_throw(DS_RULES_WIZARD, 21, DS_SAVE_ROD) == 8);

    /* Strength: 18/xx exceptional, plain 24 from the half-giant */
    assert(ds_rules_str_hit(18, 0) == 1 && ds_rules_str_damage(18, 0) == 2);
    assert(ds_rules_str_hit(18, 60) == 2 && ds_rules_str_damage(18, 60) == 3);
    assert(ds_rules_str_hit(18, 100) == 3 && ds_rules_str_damage(18, 100) == 6);
    assert(ds_rules_str_hit(24, 0) == 6 && ds_rules_str_damage(24, 0) == 12);
    assert(ds_rules_str_hit(8, 0) == 0 && ds_rules_str_damage(8, 0) == 0);

    /* Dexterity and Constitution columns */
    assert(ds_rules_dex_ac(15) == -1);
    assert(ds_rules_dex_ac(18) == -4);
    assert(ds_rules_dex_missile(18) == 2);
    assert(ds_rules_dex_missile(3) == -3); /* PHB Table 2 */
    assert(ds_rules_dex_missile(4) == -2);
    assert(ds_rules_dex_missile(1) == -6); /* printed low row */
    assert(ds_rules_dex_missile(23) == 4 && ds_rules_dex_missile(24) == 5);
    assert(ds_rules_dex_ac(1) == 5 && ds_rules_dex_ac(23) == -5);
    assert(ds_rules_dex_ac(24) == -6);
    assert(ds_rules_con_hp(16, DS_RULES_WARRIOR) == 2);
    assert(ds_rules_con_hp(16, DS_RULES_ROGUE) == 2);
    assert(ds_rules_con_hp(3, DS_RULES_WARRIOR) == -2);
    /* Table 3 parenthetical warrior column */
    assert(ds_rules_con_hp(17, DS_RULES_WARRIOR) == 3);
    assert(ds_rules_con_hp(18, DS_RULES_WARRIOR) == 4);
    assert(ds_rules_con_hp(20, DS_RULES_WARRIOR) == 5);
    assert(ds_rules_con_hp(23, DS_RULES_WARRIOR) == 6);
    assert(ds_rules_con_hp(25, DS_RULES_WARRIOR) == 7);
    assert(ds_rules_con_hp(25, DS_RULES_WIZARD) == 2); /* capped */
    assert(ds_rules_con_system_shock(1) == 25 && ds_rules_con_system_shock(25) == 100);
    assert(ds_rules_con_resurrection(18) == 100 && ds_rules_con_resurrection(1) == 30);
    assert(ds_rules_con_poison(1) == -2 && ds_rules_con_poison(19) == 1);

    /* Character class ids from the save's real_class[3]. The mapping follows
     * the chosen base class; ids verified against live characters are 1
     * cleric, 9 fighter, 10 gladiator, 11 preserver, 12 psionicist, 13-16
     * ranger and 17 thief.  The file table (0x45f69) points id 13 at the
     * psionic row, but a live probe levelled an Air ranger on the ranger
     * row (5th at 32043 XP, 6th at 36542), so 13 is ranger here. */
    assert(ds_rules_class_xp_row(1) == DS_XP_ROW_PRIEST);
    assert(ds_rules_class_xp_row(9) == DS_XP_ROW_FIGHTER);
    assert(ds_rules_class_xp_row(10) == DS_XP_ROW_GLADIATOR);
    assert(ds_rules_class_xp_row(11) == DS_XP_ROW_WIZARD);
    assert(ds_rules_class_xp_row(12) == DS_XP_ROW_PSIONIC);
    assert(ds_rules_class_xp_row(13) == DS_XP_ROW_RANGER);
    assert(ds_rules_class_xp_row(14) == DS_XP_ROW_RANGER);
    assert(ds_rules_class_xp_row(15) == DS_XP_ROW_RANGER);
    assert(ds_rules_class_xp_row(16) == DS_XP_ROW_RANGER);
    assert(ds_rules_class_group(13) == DS_RULES_WARRIOR);
    assert(ds_rules_class_xp_row(17) == DS_XP_ROW_ROGUE);
    assert(ds_rules_class_xp_row(-1) == -1 && ds_rules_class_xp_row(18) == -1);

    assert(ds_rules_class_group(1) == DS_RULES_PRIEST);
    assert(ds_rules_class_group(9) == DS_RULES_WARRIOR);
    assert(ds_rules_class_group(10) == DS_RULES_WARRIOR);
    assert(ds_rules_class_group(11) == DS_RULES_WIZARD);
    assert(ds_rules_class_group(17) == DS_RULES_ROGUE);
    /* CPsiH Table 7: psionicist THAC0 advances as a rogue */
    assert(ds_rules_class_group(12) == DS_RULES_ROGUE);

    /* Levels derived from the save's shared XP reproduce what the game
     * stored for eight live characters (two parties). */
    assert(ds_rules_class_level(9, 2120) == 2);   /* fighter/thief, 2120 */
    assert(ds_rules_class_level(17, 2120) == 2);
    assert(ds_rules_class_level(9, 4244) == 3);   /* single fighter */
    assert(ds_rules_class_level(1, 2120) == 2);   /* fighter/cleric */
    assert(ds_rules_class_level(12, 2522) == 2);  /* psi/pres/thief */
    assert(ds_rules_class_level(11, 2522) == 2);
    assert(ds_rules_class_level(17, 2522) == 3);
    assert(ds_rules_class_level(10, 5428) == 3);  /* premade leader */
    assert(ds_rules_class_level(7, 2972) == 2);
    assert(ds_rules_class_level(6, 2972) == 2);
    /* Air ranger (13) live probe: ranger row, not the psionic one */
    assert(ds_rules_class_level(13, 8800) == 3);
    assert(ds_rules_class_level(13, 9000) == 4);
    assert(ds_rules_class_level(13, 32043) == 5);
    assert(ds_rules_class_level(13, 35999) == 5);
    assert(ds_rules_class_level(13, 36000) == 6);

    /* The rogue threshold is the stored 1200, not the printed 1250: the
     * game truncates the table to hundreds, so 1200 is a 2nd-level thief. */
    assert(ds_rules_row_level(DS_XP_ROW_ROGUE, 1200) == 2);
    assert(ds_rules_row_level(DS_XP_ROW_ROGUE, 1199) == 1);
    assert(ds_rules_row_threshold(DS_XP_ROW_ROGUE, 2) == 1200);
    /* psionicist table matches CPsiH */
    assert(ds_rules_row_threshold(DS_XP_ROW_PSIONIC, 2) == 2200);
    assert(ds_rules_row_threshold(DS_XP_ROW_PSIONIC, 3) == 4400);
    assert(ds_rules_row_threshold(DS_XP_ROW_PSIONIC, 4) == 8800);
    /* gladiator uses the Paladin/Ranger table (DS setting p. 24), not the
     * fighter row the game points at */
    assert(ds_rules_row_threshold(DS_XP_ROW_GLADIATOR, 2) == 2250);
    assert(ds_rules_row_threshold(DS_XP_ROW_FIGHTER, 2) == 2000);
    assert(strcmp(ds_rules_row_name(DS_XP_ROW_GLADIATOR), "Gladiator") == 0);
    assert(strcmp(ds_rules_row_name((ds_xp_row)99), "?") == 0);

    /* Racial ability adjustments (Manual p. 89). Order: str dex con int
     * wis cha. */
    {
        int adj[6];
        assert(ds_rules_race_adj(1, adj) == 0);
        assert(adj[0] == 0 && adj[1] == 0 && adj[2] == 0 && adj[3] == 0 &&
               adj[4] == 0 && adj[5] == 0); /* human */
        assert(ds_rules_race_adj(2, adj) == 0); /* dwarf: +2 Con, +1 Str,
                                                 * -1 Dex, -2 Cha */
        assert(adj[0] == 1 && adj[1] == -1 && adj[2] == 2 && adj[5] == -2);
        assert(ds_rules_race_adj(3, adj) == 0); /* elf: +2 Dex, +1 Int,
                                                 * -1 Wis, -2 Con */
        assert(adj[1] == 2 && adj[2] == -2 && adj[3] == 1 && adj[4] == -1);
        assert(ds_rules_race_adj(4, adj) == 0); /* half-elf: +1 Dex, -1 Con */
        assert(adj[1] == 1 && adj[2] == -1 && adj[0] == 0);
        /* half-giant: +4 Str, +2 Con, -2 Int, -2 Wis, -2 Cha - the reason
         * the pregenerated Gerakis has Strength 24 */
        assert(ds_rules_race_adj(5, adj) == 0);
        assert(adj[0] == 4 && adj[2] == 2 && adj[3] == -2 && adj[4] == -2 &&
               adj[5] == -2);
        assert(ds_rules_race_adj(6, adj) == 0); /* halfling */
        assert(adj[0] == -2 && adj[1] == 2 && adj[4] == 2);
        assert(ds_rules_race_adj(7, adj) == 0); /* mul */
        assert(adj[0] == 2 && adj[2] == 1 && adj[3] == -1);
        assert(ds_rules_race_adj(8, adj) == 0); /* thri-kreen */
        assert(adj[1] == 2 && adj[3] == -1 && adj[4] == 1);
        assert(ds_rules_race_adj(9, adj) == -1);
        assert(ds_rules_race_adj(-1, adj) == -1);
        assert(ds_rules_race_adj(1, NULL) == -1);
    }

    /* Hit dice per class (Manual p. 90). */
    assert(ds_rules_hit_die(1) == 8);   /* cleric */
    assert(ds_rules_hit_die(8) == 8);   /* druid */
    assert(ds_rules_hit_die(9) == 10);  /* fighter */
    assert(ds_rules_hit_die(10) == 10); /* gladiator */
    assert(ds_rules_hit_die(11) == 4);  /* preserver */
    assert(ds_rules_hit_die(12) == 6);  /* psionicist */
    assert(ds_rules_hit_die(17) == 6);  /* thief */
    assert(ds_rules_hit_die(99) == 0);

    /* Spell progression (Manual p. 91). */
    assert(ds_rules_spell_slots(1, 1, 1) == 1);
    assert(ds_rules_spell_slots(1, 3, 2) == 1);
    assert(ds_rules_spell_slots(1, 3, 3) == 0);
    assert(ds_rules_spell_slots(1, 9, 5) == 1);
    assert(ds_rules_spell_slots(11, 5, 1) == 4); /* preserver */
    assert(ds_rules_spell_slots(11, 5, 3) == 1);
    assert(ds_rules_spell_slots(9, 5, 1) == 0);  /* fighter casts nothing */
    assert(ds_rules_spell_slots(1, 0, 1) == 0);
    assert(ds_rules_spell_slots(1, 1, 9) == 0);
    /* Cleric Wisdom bonus table (Manual p. 91). */
    assert(ds_rules_wisdom_bonus(15, 1) == 2);
    assert(ds_rules_wisdom_bonus(15, 2) == 1);
    assert(ds_rules_wisdom_bonus(15, 3) == 0);
    assert(ds_rules_wisdom_bonus(22, 5) == 2);
    assert(ds_rules_wisdom_bonus(14, 1) == 0);

    /* The engine reads the ACTIVE ruleset, not a built-in one: a variant
     * with a different clamp must take effect, and clearing it must restore
     * the DS1 data. This is what keeps the engine rule-agnostic. */
    {
        ds_ruleset variant = ds_ruleset_ds1;
        variant.name = "test-variant";
        variant.thac0_max = 15;
        variant.thac0_min = 3;
        variant.default_attacks = 4;
        ds_rules_use(&variant);
        assert(ds_rules_active() == &variant);
        assert(ds_rules_thac0(DS_RULES_WARRIOR, 1) == 15);  /* clamped down */
        /* 20th is 19 (one point per twelve levels): inside [3, 15] only
         * after the 15 clamp, so the variant floor shows at level 1 */
        assert(ds_rules_thac0(DS_RULES_WARRIOR, 20) == 15);
        assert(ds_rules_attacks(DS_RULES_ROGUE, 1, 1) == 4);
        ds_rules_use(NULL);
        assert(ds_rules_active() == &ds_ruleset_ds1);
        assert(ds_rules_thac0(DS_RULES_WARRIOR, 1) == 20);
        assert(ds_rules_thac0(DS_RULES_WARRIOR, 20) == 19);
        assert(ds_rules_attacks(DS_RULES_ROGUE, 1, 1) == 2);
    }

    /* --- level-up --------------------------------------------------------
     * The experience rows are the shipped table at DSUN.EXE 0x3e5a4, twenty
     * little-endian u16 per row printed XP/100.  Rows 0-4 and 7 match byte
     * for byte; the row-2 offsets are the ones the creator and the save
     * loader already depend on. */
    assert(ds_rules_xp_for_level(9, 1) == 0);
    assert(ds_rules_xp_for_level(9, 3) == 4000);
    assert(ds_rules_xp_for_level(1, 3) == 3000);
    assert(ds_rules_xp_for_level(10, 3) == 4500); /* gladiator row */
    assert(ds_rules_xp_for_level(11, 5) == 20000);
    assert(ds_rules_xp_for_level(17, 2) == 1200); /* stored 12, not 1250 */
    assert(ds_rules_xp_for_level(12, 4) == 8800);
    assert(ds_rules_xp_for_level(99, 5) == 0);
    {
        long span = -1;
        assert(ds_rules_xp_next_level(9, 2, &span) == 4000);
        assert(span == 2000);
        assert(ds_rules_xp_next_level(1, 5, &span) == 27500);
        assert(span == 14500); /* 13000 -> 27500 */
        assert(ds_rules_xp_next_level(17, 2, NULL) == 2500);
        assert(ds_rules_xp_next_level(99, 2, &span) == 0 && span == 0);
    }
    /* hit die per level: d10/d8/d4/d6 by class group */
    assert(ds_rules_level_gain(9) == 10 && ds_rules_level_gain(10) == 10 &&
           ds_rules_level_gain(13) == 10);
    assert(ds_rules_level_gain(1) == 8 && ds_rules_level_gain(8) == 8);
    assert(ds_rules_level_gain(11) == 4);
    assert(ds_rules_level_gain(17) == 6 && ds_rules_level_gain(12) == 6);
    assert(ds_rules_level_gain(99) == 0);

    /* Plan on a hand-built 71-byte record: a preserver at 2499 XP stays
     * 2nd, 2500 makes it 3rd and the plan carries a d4 + Con bonus. */
    {
        uint8_t rec[DS1_CHAR_RECORD_SIZE], combat[DS1_COMBAT_RECORD_SIZE];
        uint8_t one_roll = 3;
        ds_levelup_plan plan;
        char msg[64];

        memset(rec, 0, sizeof(rec));
        memset(combat, 0, sizeof(combat));
        rec[DS1_CHAR_XP] = (2499 & 0xff);
        rec[DS1_CHAR_XP + 1] = (2499 >> 8) & 0xff;
        rec[DS1_CHAR_BASE_HP] = 10;
        rec[DS1_CHAR_STATS + 2] = 16; /* Con 16: +2 per die */
        rec[DS1_CHAR_CLASS] = 11;     /* preserver */
        rec[DS1_CHAR_LEVEL] = 2;
        assert(ds1_levelup_plan(rec, sizeof(rec), &one_roll, 1, &plan) == 0);
        assert(plan.count == 0 && plan.top_class_id == -1);
        assert(plan.thac0 == ds_rules_thac0(DS_RULES_WIZARD, 2));

        rec[DS1_CHAR_XP] = 0x20;
        rec[DS1_CHAR_XP + 1] = 0x09; /* 2336: still 2nd */
        assert(ds1_levelup_plan(NULL, 0, NULL, 0, &plan) == -1);
        /* 3rd-level preserver threshold: 5000 */
        rec[DS1_CHAR_XP] = 0x90;
        rec[DS1_CHAR_XP + 1] = 0x13; /* 5008 */
        one_roll = 3;                /* d4 roll 3, Con 16 gives +2 */
        assert(ds1_levelup_plan(rec, sizeof(rec), &one_roll, 1, &plan) == 1);
        assert(plan.count == 1 && plan.top_class_id == 11);
        assert(plan.top_slot == 0 && plan.top_level == 3);
        assert(plan.cls[0].old_level == 2 && plan.cls[0].new_level == 3);
        assert(plan.cls[0].hit_points == 5 && plan.hit_points == 5);
        assert(plan.thac0 == ds_rules_thac0(DS_RULES_WIZARD, 3));
        assert(plan.saves[DS_SAVE_SPELL] ==
               ds_rules_saving_throw(DS_RULES_WIZARD, 3, DS_SAVE_SPELL));

        assert(ds1_levelup_apply(rec, combat, &plan) == 1);
        assert(rec[DS1_CHAR_LEVEL] == 3);
        assert((rec[DS1_CHAR_BASE_HP] | (rec[DS1_CHAR_BASE_HP + 1] << 8)) == 15);
        assert((combat[0] | (combat[1] << 8)) == 15);
        assert(combat[0x1f] == plan.thac0);
        assert(rec[0x37 + DS_SAVE_SPELL] == plan.saves[DS_SAVE_SPELL]);
        /* a second pass sees no gain */
        assert(ds1_levelup_plan(rec, sizeof(rec), NULL, 0, &plan) == 0);

        assert(ds1_levelup_message("Cilla", msg, sizeof(msg)) == 19);
        assert(strcmp(msg, "Cilla gains a level") == 0);
        assert(ds1_levelup_message("Cilla", msg, 4) == -1);
    }

    /* Multi-class: one shared XP value levels each class on its own row. A
     * fighter/thief at 2120 was 2nd/2nd in the save and gains together. */
    {
        uint8_t rec[DS1_CHAR_RECORD_SIZE], combat[DS1_COMBAT_RECORD_SIZE];
        uint8_t rolls[4] = {7, 4, 0, 0};
        ds_levelup_plan plan;
        memset(rec, 0, sizeof(rec));
        memset(combat, 0, sizeof(combat));
        rec[DS1_CHAR_XP] = 2120 & 0xff;
        rec[DS1_CHAR_XP + 1] = 2120 >> 8;
        rec[DS1_CHAR_STATS + 2] = 10; /* no Con bonus */
        rec[DS1_CHAR_CLASS] = 9;
        rec[DS1_CHAR_CLASS + 1] = 17;
        rec[DS1_CHAR_LEVEL] = 1;
        rec[DS1_CHAR_LEVEL + 1] = 1;
        rec[DS1_CHAR_BASE_HP] = 6;
        assert(ds1_levelup_plan(rec, sizeof(rec), rolls, 4, &plan) == 2);
        assert(plan.cls[0].slot == 0 && plan.cls[0].class_id == 9);
        assert(plan.cls[1].slot == 1 && plan.cls[1].class_id == 17);
        assert(plan.cls[0].hit_points == 7 && plan.cls[1].hit_points == 4);
        assert(ds1_levelup_apply(rec, combat, &plan) == 2);
        assert(rec[DS1_CHAR_LEVEL] == 2 && rec[DS1_CHAR_LEVEL + 1] == 2);
        assert(ds1_levelup_apply(NULL, combat, &plan) == -1);
    }

    /* Live party member: the same plan applied through the member view
     * updates levels, max HP and the combat record's THAC0. */
    {
        gpl_party_member m;
        uint8_t rolls[2] = {6, 0};
        ds_levelup_plan plan;
        memset(&m, 0, sizeof(m));
        m.xp = 9000; /* ranger 4th threshold */
        m.stats[2] = 14; /* Con 14: +0 on the other-class column */
        m.classes[0] = 13;
        m.levels[0] = 3;
        m.max_hp = 21;
        m.hp = 21;
        assert(ds1_levelup_member_plan(&m, rolls, 2, &plan) == 1);
        assert(plan.cls[0].old_level == 3 && plan.cls[0].new_level == 4);
        assert(plan.cls[0].hit_points == 6);
        assert(ds1_levelup_member_apply(&m, &plan) == 1);
        assert(m.levels[0] == 4 && m.level == 4);
        assert(m.max_hp == 27 && m.hp == 27);
        assert(m.combat[0x1f] == ds_rules_thac0(DS_RULES_WARRIOR, 4));
        /* no second gain */
        assert(ds1_levelup_member_plan(&m, NULL, 0, &plan) == 0);
        assert(ds1_levelup_member_apply(&m, &plan) == 0);
        assert(ds1_levelup_member_apply(NULL, &plan) == -1);
    }

    /* Level-up sentinel: the original's walker refuses a class already at
     * the 0x270f (= 9999) level (overlay 11, file 0x5f7a4:
     * cmp word es:[bx+0xa],0x270f), and never steps a class down.  THAC0
     * and the saves still come from the highest class level reached, gain
     * or no gain. */
    {
        uint8_t rec[DS1_CHAR_RECORD_SIZE];
        ds_levelup_plan plan;
        memset(rec, 0, sizeof(rec));
        rec[DS1_CHAR_XP] = 0xff; /* 0x7fffffff XP, past every row */
        rec[DS1_CHAR_XP + 1] = 0xff;
        rec[DS1_CHAR_XP + 2] = 0xff;
        rec[DS1_CHAR_XP + 3] = 0x7f;
        rec[DS1_CHAR_CLASS] = 9;     /* fighter */
        rec[DS1_CHAR_LEVEL] = 20;    /* the table's top row */
        assert(ds1_levelup_plan(rec, sizeof(rec), NULL, 0, &plan) == 0);
        assert(plan.count == 0 && plan.top_class_id == -1);
        assert(plan.thac0 == ds_rules_thac0(DS_RULES_WARRIOR, 20));
        assert(plan.saves[DS_SAVE_SPELL] ==
               ds_rules_saving_throw(DS_RULES_WARRIOR, 20, DS_SAVE_SPELL));
    }
    {
        gpl_party_member m;
        ds_levelup_plan plan;
        memset(&m, 0, sizeof(m));
        m.xp = 2000000000l; /* far past every row */
        m.classes[0] = 9;
        m.levels[0] = 0xff; /* the record's level byte ceiling */
        assert(ds1_levelup_member_plan(&m, NULL, 0, &plan) == 0);
        assert(plan.count == 0);
        assert(plan.thac0 == ds_rules_thac0(DS_RULES_WARRIOR, 0xff));
    }

    printf("test_rules: OK\n");
    return 0;
}