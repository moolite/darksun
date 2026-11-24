/* engine/rules.c — AD&D 2e rules as written (see rules.h).
 *
 * Transcribed from the 2e Player's Handbook tables: attacks per round by
 * class group (warrior 1, 3/2 at 7, 2 at 13; weapon specialization 3/2 at
 * 1, 2 at 7, 5/2 at 13), THAC0 by class group, saving throws by class
 * group, and the Strength attack/damage bonuses. The Dark Sun Campaign
 * Setting (revised) adds only class fluff here: a gladiator follows the
 * fighter tables and may specialize freely, which is what `specialized`
 * encodes.
 *
 * Where the printed table has a breakpoint, the value holds until the next
 * breakpoint (the book's bracketed level ranges).
 */
#include "engine/rules.h"

/* Warrior attacks: PHB "Attacks per Round", warrior column. Half-attacks. */
static const struct {
    int level;   /* first level of the bracket */
    int attacks; /* half-attacks per round */
} warrior_attacks[] = {
    {1, 2},  /* 1 attack (levels 1-6) */
    {7, 3},  /* 3/2 (levels 7-12) */
    {13, 4}, /* 2 attacks (levels 13+) */
};

/* Warrior with weapon specialization: PHB "Weapon Specialization". */
static const struct {
    int level;
    int attacks;
} specialist_attacks[] = {
    {1, 3},  /* 3/2 from 1st level */
    {7, 4},  /* 2 attacks at 7th */
    {13, 5}, /* 5/2 at 13th */
};

/* THAC0 by class group: PHB "THAC0 by Class Group". Warriors improve one
 * point per level; the others in three- or five-level brackets. */
static const struct {
    int level; /* first level of the bracket */
    int thac0;
} thac0_priest[] = {
    {1, 20}, {4, 18}, {7, 16}, {10, 14}, {13, 12}, {16, 10}, {19, 8},
};
static const struct {
    int level;
    int thac0;
} thac0_rogue[] = {
    /* PHB Table 53: 20 at 1-2, then 19/18/17/... every two levels */
    {1, 20}, {3, 19}, {5, 18}, {7, 17}, {9, 16}, {11, 15},
    {13, 14}, {15, 13}, {17, 12}, {19, 11},
};
static const struct {
    int level;
    int thac0;
} thac0_wizard[] = {
    /* PHB Table 53: 20 at 1-3, then one point every three levels */
    {1, 20}, {4, 19}, {7, 18}, {10, 17}, {13, 16}, {16, 15}, {19, 14},
};

/* Saving throws: PHB "Saving Throws by Class Group", one row per level
 * bracket, columns paralyzation/rod/petrification/breath/spell. */
static const struct {
    int level;
    int save[DS_SAVE_CATEGORIES];
} saves_warrior[] = {
    {1, {14, 16, 15, 17, 17}},  {3, {13, 15, 14, 16, 16}},
    {5, {11, 13, 12, 13, 14}},  {7, {10, 12, 11, 12, 13}},
    {9, {8, 10, 9, 9, 11}},     {11, {7, 9, 8, 8, 10}},
    {13, {5, 7, 6, 5, 8}},      {15, {4, 6, 5, 4, 7}},
    {17, {3, 5, 4, 4, 6}},
}, saves_priest[] = {
    {1, {10, 14, 13, 16, 15}},  {4, {9, 13, 12, 15, 14}},
    {7, {7, 11, 10, 13, 12}},   {10, {6, 10, 9, 12, 11}},
    {13, {5, 9, 8, 11, 10}},    {16, {4, 8, 7, 10, 9}},
    {19, {2, 6, 5, 8, 7}},
}, saves_rogue[] = {
    {1, {13, 14, 12, 16, 15}},  {5, {12, 12, 11, 15, 13}},
    {9, {11, 10, 10, 14, 11}},  {13, {10, 8, 9, 13, 9}},
    {17, {9, 6, 8, 12, 7}},     {21, {8, 4, 7, 11, 5}},
}, saves_wizard[] = {
    /* PHB Table 60: the rod column runs 11/9/7/5/3 */
    {1, {14, 11, 13, 15, 12}},  {6, {13, 9, 11, 13, 10}},
    {11, {11, 7, 9, 11, 8}},    {16, {10, 5, 7, 9, 6}},
    {21, {8, 3, 5, 7, 4}},
};

static int bracket(const void *rows, int count, int stride_level, int level)
{
    const int *r = (const int *)rows;
    int i, value = 0;
    if (level < 1)
        level = 1;
    for (i = 0; i < count; i++)
        if (level >= r[i * stride_level])
            value = i;
    return value;
}

int ds_rules_attacks(ds_rules_group group, int level, int specialized)
{
    int i, value = 2;
    if (group != DS_RULES_WARRIOR)
        return 2; /* one attack per round */
    if (level < 1)
        level = 1;
    if (specialized) {
        for (i = 0; i < (int)(sizeof(specialist_attacks) /
                              sizeof(specialist_attacks[0]));
             i++)
            if (level >= specialist_attacks[i].level)
                value = specialist_attacks[i].attacks;
        return value;
    }
    for (i = 0; i < (int)(sizeof(warrior_attacks) / sizeof(warrior_attacks[0]));
         i++)
        if (level >= warrior_attacks[i].level)
            value = warrior_attacks[i].attacks;
    return value;
}

int ds_rules_thac0(ds_rules_group group, int level)
{
    int thac0;
    if (level < 1)
        level = 1;
    switch (group) {
    case DS_RULES_WARRIOR:
        thac0 = 21 - level;
        break;
    case DS_RULES_PRIEST:
        thac0 = thac0_priest[bracket(thac0_priest,
                                     (int)(sizeof(thac0_priest) /
                                           sizeof(thac0_priest[0])),
                                     (int)sizeof(thac0_priest[0]) /
                                         (int)sizeof(int),
                                     level)]
                    .thac0;
        break;
    case DS_RULES_ROGUE:
        thac0 = thac0_rogue[bracket(thac0_rogue,
                                    (int)(sizeof(thac0_rogue) /
                                          sizeof(thac0_rogue[0])),
                                    (int)sizeof(thac0_rogue[0]) /
                                        (int)sizeof(int),
                                    level)]
                    .thac0;
        break;
    default:
        thac0 = thac0_wizard[bracket(thac0_wizard,
                                     (int)(sizeof(thac0_wizard) /
                                           sizeof(thac0_wizard[0])),
                                     (int)sizeof(thac0_wizard[0]) /
                                         (int)sizeof(int),
                                     level)]
                    .thac0;
        break;
    }
    if (thac0 > 20)
        thac0 = 20;
    if (thac0 < 1)
        thac0 = 1;
    return thac0;
}

int ds_rules_saving_throw(ds_rules_group group, int level,
                          ds_save_category category)
{
    const void *rows;
    int count, stride, idx;
    if (category < 0 || category >= DS_SAVE_CATEGORIES)
        return 20;
    if (level < 1)
        level = 1;
    switch (group) {
    case DS_RULES_WARRIOR:
        rows = saves_warrior;
        count = (int)(sizeof(saves_warrior) / sizeof(saves_warrior[0]));
        break;
    case DS_RULES_PRIEST:
        rows = saves_priest;
        count = (int)(sizeof(saves_priest) / sizeof(saves_priest[0]));
        break;
    case DS_RULES_ROGUE:
        rows = saves_rogue;
        count = (int)(sizeof(saves_rogue) / sizeof(saves_rogue[0]));
        break;
    default:
        rows = saves_wizard;
        count = (int)(sizeof(saves_wizard) / sizeof(saves_wizard[0]));
        break;
    }
    stride = (int)(sizeof(saves_warrior[0]) / sizeof(int));
    idx = bracket(rows, count, stride, level);
    return ((const int *)rows)[idx * stride + 1 + category];
}

/* Strength: PHB "Ability Scores" tables, hit and damage columns. */
int ds_rules_str_hit(int str, int exceptional)
{
    static const int hit[26] = {
        0,  -5, -3, -3, -2, -2, -1, -1, 0, 0, 0, 0, 0, 0, 0,
        0,  0,  1,  1,  3,  3,  4,  4,  5,  6,  7,
    };
    static const int exc_hit[5] = {1, 2, 2, 2, 3};
    if (str < 1)
        str = 1;
    if (str > 25)
        str = 25;
    if (str == 18 && exceptional > 0) {
        if (exceptional >= 100)
            return 3; /* 18/00 */
        if (exceptional >= 91)
            return exc_hit[3];
        if (exceptional >= 76)
            return exc_hit[2];
        if (exceptional >= 51)
            return exc_hit[1];
        return exc_hit[0];
    }
    return hit[str];
}

int ds_rules_str_damage(int str, int exceptional)
{
    static const int dmg[26] = {
        0,  -4, -2, -1, -1, -1, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0,  1,  1,  2,  7,  8,  9,  10, 11, 12, 14,
    };
    static const int exc_dmg[5] = {3, 3, 4, 5, 6};
    if (str < 1)
        str = 1;
    if (str > 25)
        str = 25;
    if (str == 18 && exceptional > 0) {
        if (exceptional >= 100)
            return 6; /* 18/00 */
        if (exceptional >= 91)
            return exc_dmg[3];
        if (exceptional >= 76)
            return exc_dmg[2];
        if (exceptional >= 51)
            return exc_dmg[1];
        return exc_dmg[0];
    }
    return dmg[str];
}

int ds_rules_dex_ac(int dex)
{
    /* PHB Table 2 (Dexterity), defensive column */
    static const int ac[26] = {
        0, 5, 5, 4, 3, 2, 1, 0, 0, 0, 0, 0, 0, 0, 0,
        -1, -2, -3, -4, -4, -4, -5, -5, -5, -6, -6,
    };
    if (dex < 1)
        dex = 1;
    if (dex > 25)
        dex = 25;
    return ac[dex];
}

int ds_rules_dex_missile(int dex)
{
    /* Missile Attack Adjustment (PHB Dexterity table); the starter set's
     * printed table confirms the low end: Dex 3 = -3, Dex 4 = -2. */
    /* PHB Table 2 (Dexterity), missile attack column: Dex 1 is -6 and the
     * 23 row stays at +4 (only 24-25 reach +5) */
    static const int adj[26] = {
        0, -6, -4, -3, -2, -1, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 1, 2, 2, 3, 3, 4, 4, 4, 5, 5,
    };
    if (dex < 1)
        dex = 1;
    if (dex > 25)
        dex = 25;
    return adj[dex];
}

int ds_rules_con_hp(int con, ds_rules_group group)
{
    /* PHB Table 3 (Constitution). The warrior values from 17 up are the
     * parenthetical column: 17 +3, 18 +4, 19 +5, 20 +5, 21-23 +6, 24-25
     * +7. Every other class caps at +2 per die. */
    static const int warrior_hp[26] = {
        0, -3, -2, -2, -1, -1, -1, 0, 0, 0, 0, 0, 0,
        0,  0,  1,  2,  3,  4,  5,  5,  6,  6,  6,  7, 7,
    };
    static const int other_hp[26] = {
        0, -2, -2, -2, -1, -1, -1, 0, 0, 0, 0, 0, 0,
        0,  0,  1,  2,  2,  2,  2,  2,  2,  2,  2,  2, 2,
    };
    if (con < 1)
        con = 1;
    if (con > 25)
        con = 25;
    return group == DS_RULES_WARRIOR ? warrior_hp[con] : other_hp[con];
}

int ds_rules_con_system_shock(int con)
{
    static const int pct[26] = {
        0, 25, 30, 35, 40, 45, 50, 55, 60, 65, 70, 75, 80,
        85, 88, 90, 95, 97, 99, 99, 99, 99, 99, 99, 99, 100,
    };
    if (con < 1)
        con = 1;
    if (con > 25)
        con = 25;
    return pct[con];
}

int ds_rules_con_resurrection(int con)
{
    static const int pct[26] = {
        0, 30, 35, 40, 45, 50, 55, 60, 65, 70, 75, 80, 85,
        90, 92, 94, 96, 98, 100, 100, 100, 100, 100, 100, 100, 100,
    };
    if (con < 1)
        con = 1;
    if (con > 25)
        con = 25;
    return pct[con];
}

int ds_rules_con_poison(int con)
{
    /* poison save adjustment, applied to the roll */
    static const int adj[26] = {
        0, -2, -1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0,  0,  0,  0,  0, 0, 1, 1, 2, 2, 3, 3, 4,
    };
    if (con < 1)
        con = 1;
    if (con > 25)
        con = 25;
    return adj[con];
}

/* Experience thresholds as the GAME stores them (DSUN.EXE file 0x3e5a4 ..
 * 0x3e6dc). These are the AD&D 2e class tables divided by 100 and stored as
 * 16-bit words, one per level starting at level 1 = 0. The division truncates,
 * so a printed 1250 becomes 1200 in play. Rows confirmed against the image:
 * priest 0x3e5a4, druid 0x3e5cc, warrior 0x3e5f4 and 0x3e61c (two identical
 * rows - fighter and gladiator), wizard 0x3e644, rogue/bard 0x3e6bc. */
static const int xp_warrior[21] = {
    0, 2000, 4000, 8000, 16000, 32000, 64000, 125000, 250000, 500000,
    750000, 1000000, 1250000, 1500000, 1750000, 2000000, 2250000,
    2500000, 2750000, 3000000,
};
static const int xp_priest[21] = {
    0, 1500, 3000, 6000, 13000, 27500, 55000, 110000, 225000, 450000,
    675000, 900000, 1125000, 1350000, 1575000, 1800000, 2025000,
    2250000, 2475000, 2700000,
};
static const int xp_rogue[21] = {
    0, 1200, 2500, 5000, 10000, 20000, 40000, 70000, 110000, 160000,
    220000, 440000, 660000, 880000, 1100000, 1320000, 1540000,
    1760000, 1980000, 2200000,
};
static const int xp_wizard[21] = {
    0, 2500, 5000, 10000, 20000, 40000, 60000, 90000, 135000,
    250000, 375000, 750000, 1125000, 1500000, 1875000, 2250000,
    2625000, 3000000, 3375000, 3750000,
};

int ds_rules_xp_threshold(ds_rules_group group, int level)
{
    const int *t;
    if (level < 1)
        return 0;
    if (level > 20)
        level = 20;
    switch (group) {
    case DS_RULES_PRIEST: t = xp_priest; break;
    case DS_RULES_ROGUE:  t = xp_rogue;  break;
    case DS_RULES_WIZARD: t = xp_wizard; break;
    default:              t = xp_warrior; break;
    }
    return t[level];
}

int ds_rules_level_for_xp(ds_rules_group group, int xp)
{
    int lv = 1;
    while (lv < 20 && xp >= ds_rules_xp_threshold(group, lv + 1))
        lv++;
    return lv;
}
