/* engine/creator.c — build DS1 character records from creation choices.
 *
 * The table and the record layout come from the shipped DSUN.EXE (file
 * 0x3E188 template pair, 0x3E20B choice table) and from the live creator
 * states saved on 2026-11-25.  See engine/creator.h for the model.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#include "engine/creator.h"

#include "engine/rules.h"
#include "engine/ruleset.h"

#include <string.h>

/* DSUN.EXE file 0x3E20B: 17 x (element mask, base class index). */
static const ds1_creator_choice creator_choices[DS1_CREATOR_CHOICES] = {
    {DS1_CREATOR_AIR, 1},   {DS1_CREATOR_EARTH, 1},
    {DS1_CREATOR_FIRE, 1},  {DS1_CREATOR_WATER, 1},
    {DS1_CREATOR_AIR, 2},   {DS1_CREATOR_EARTH, 2},
    {DS1_CREATOR_FIRE, 2},  {DS1_CREATOR_WATER, 2},
    {0, 3},                 /* fighter */
    {0, 4},                 /* gladiator */
    {0, 5},                 /* preserver */
    {0, 6},                 /* psionicist */
    {DS1_CREATOR_AIR, 7},   {DS1_CREATOR_EARTH, 7},
    {DS1_CREATOR_FIRE, 7},  {DS1_CREATOR_WATER, 7},
    {0, 8},                 /* thief */
};

/* DSUN.EXE file 0x49BED, NUL-separated, 1-based. */
static const char *const base_class_names[DS1_CREATOR_CLASSES] = {
    "Cleric", "Druid", "Fighter", "Gladiator",
    "Preserver", "Psionic", "Ranger", "Thief",
};

/* Real class id each choice becomes.  Cleric (1) and fighter (9) coincide
 * with the creation entry; druid's real id is 8 while its choices are 5-8.
 *
 * The four ranger spheres map 1:1 to ids 13-16 (Air, Earth, Fire, Water).
 * Both save/25 parties pin this: Earth is 14, Fire is 15, and the four
 * human rangers span 13-16 in the table's order. */
static const int8_t choice_real_class[DS1_CREATOR_CHOICES] = {
    1, 1, 1, 1,
    8, 8, 8, 8,
    9, 10, 11, 12,
    13, 14, 15, 16,
    17,
};

/* Canonical real id of each base class, used for the group/THAC0/save
 * tables.  The creator follows the CHOSEN base class even when the stored
 * real id disagrees: an Air ranger is real class 13 (whose id-13 XP row is
 * the psionic one) but still gets ranger XP 4500 and warrior THAC0/saves,
 * as the finished party in save/26 shows. */
static const uint8_t base_class_ids[DS1_CREATOR_CLASSES] = {
    1, 8, 9, 10, 11, 12, 14, 17,
};

static void put_u16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xff);
    p[1] = (uint8_t)(v >> 8);
}

static void put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xff);
    p[1] = (uint8_t)((v >> 8) & 0xff);
    p[2] = (uint8_t)((v >> 16) & 0xff);
    p[3] = (uint8_t)((v >> 24) & 0xff);
}

uint16_t ds1_creator_class_mask(int base_class)
{
    /* The character record's legal-class mask gives each base class one bit:
     * Cleric 0x08, Druid 0x10, Fighter 0x20, Gladiator 0x40, Preserver
     * 0x80, Psionicist 0x100, Ranger 0x200, Thief 0x400.  Verified on the
     * pre-made party and on save/25 (ranger/thief/preserver = 0x680). */
    if (base_class < 1 || base_class > DS1_CREATOR_CLASSES)
        return 0;
    return (uint16_t)(1u << (base_class + 2));
}

static int creator_base_class(const ds1_creator *c)
{
    return ds1_creator_base_class(c ? c->choice : 0);
}

static int base_class_group(int base_class)
{
    if (base_class < 1 || base_class > DS1_CREATOR_CLASSES)
        return -1;
    return (int)ds_rules_class_group(base_class_ids[base_class - 1]);
}

const char *ds1_creator_status_text(int status)
{
    switch (status) {
    case DS1_CREATOR_OK: return "ok";
    case DS1_CREATOR_ERR_ARG: return "missing creator";
    case DS1_CREATOR_ERR_CHOICE: return "invalid class choice";
    case DS1_CREATOR_ERR_RACE: return "invalid race";
    case DS1_CREATOR_ERR_GENDER: return "invalid gender";
    case DS1_CREATOR_ERR_ALIGNMENT: return "alignment must be good or neutral";
    case DS1_CREATOR_ERR_NAME: return "invalid name";
    case DS1_CREATOR_ERR_LEVEL: return "invalid level";
    case DS1_CREATOR_ERR_HP: return "invalid hit points";
    case DS1_CREATOR_ERR_PSP: return "invalid psionic points";
    case DS1_CREATOR_ERR_CLASS: return "no verified class id for this choice";
    case DS1_CREATOR_ERR_STATS: return "invalid ability scores";
    default: return "unknown creator error";
    }
}

int ds1_creator_choice_count(void)
{
    return DS1_CREATOR_CHOICES;
}

const ds1_creator_choice *ds1_creator_choice_at(int choice)
{
    if (choice < 1 || choice > DS1_CREATOR_CHOICES)
        return NULL;
    return &creator_choices[choice - 1];
}

int ds1_creator_base_class(int choice)
{
    const ds1_creator_choice *c = ds1_creator_choice_at(choice);
    return c ? c->base_class : -1;
}

int ds1_creator_element(int choice)
{
    const ds1_creator_choice *c = ds1_creator_choice_at(choice);
    return c ? c->element : 0;
}

int ds1_creator_element_index(int choice)
{
    switch (ds1_creator_element(choice)) {
    case DS1_CREATOR_AIR: return 0;
    case DS1_CREATOR_EARTH: return 1;
    case DS1_CREATOR_FIRE: return 2;
    case DS1_CREATOR_WATER: return 3;
    default: return -1;
    }
}

const char *ds1_creator_base_class_name(int base_class)
{
    if (base_class < 1 || base_class > DS1_CREATOR_CLASSES)
        return NULL;
    return base_class_names[base_class - 1];
}

int ds1_creator_real_class(int choice)
{
    if (choice < 1 || choice > DS1_CREATOR_CHOICES)
        return -1;
    return choice_real_class[choice - 1];
}

int ds1_creator_figure(int race, int gender)
{
    if (race >= 1 && race <= 6 && gender >= 1 && gender <= 2)
        return (race - 1) * 2 + (gender - 1);
    if (race == 7 || race == 8) {
        /* the art tail skips the second gender of these races */
        if (gender < 1 || gender > 2)
            return -1;
        return race == 7 ? 12 : 13;
    }
    return -1;
}

int ds1_creator_valid_alignment(int alignment)
{
    /* 2e order: LG, LN, LE, NG, N, NE, CG, CN, CE.  The party must be
     * good or neutral (manual). */
    return alignment == 1 || alignment == 2 || alignment == 4 ||
           alignment == 5 || alignment == 7 || alignment == 8;
}

static int valid_name(const char *name)
{
    size_t i, n = 0;
    if (!name)
        return 0;
    for (i = 0; i < DS1_NAME_LEN; i++) {
        unsigned char ch = (unsigned char)name[i];
        if (ch == 0)
            break;
        if (ch < 32 || ch > 126)
            return 0;
        if (ch != ' ')
            n++;
    }
    if (i == DS1_NAME_LEN || i == 0 || n == 0)
        return 0;
    return 1;
}

static int resolved_class(const ds1_creator *c)
{
    int real;
    if (!c)
        return -1;
    real = c->real_class ? c->real_class : ds1_creator_real_class(c->choice);
    if (real <= 0 || real > 0xff)
        return -1;
    if (ds_rules_class_xp_row(real) < 0)
        return -1;
    return real;
}

int ds1_creator_validate(const ds1_creator *c)
{
    int i;
    if (!c)
        return DS1_CREATOR_ERR_ARG;
    if (!valid_name(c->name))
        return DS1_CREATOR_ERR_NAME;
    if (c->race < 1 || c->race > 8)
        return DS1_CREATOR_ERR_RACE;
    if (c->gender < 1 || c->gender > 2)
        return DS1_CREATOR_ERR_GENDER;
    if (c->alignment < 1 || c->alignment > 9 ||
        !ds1_creator_valid_alignment(c->alignment))
        return DS1_CREATOR_ERR_ALIGNMENT;
    if (c->choice < 1 || c->choice > DS1_CREATOR_CHOICES)
        return DS1_CREATOR_ERR_CHOICE;
    if (resolved_class(c) < 0)
        return DS1_CREATOR_ERR_CLASS;
    if (c->level < 1 || c->level > DS_RULESET_LEVELS)
        return DS1_CREATOR_ERR_LEVEL;
    if (c->hp < 1 || c->hp > 0xffff)
        return DS1_CREATOR_ERR_HP;
    if (c->psp < 0 || c->psp > 0xffff)
        return DS1_CREATOR_ERR_PSP;
    for (i = 0; i < 6; i++)
        if (c->stats[i] < 1 || c->stats[i] > DS_RULESET_ABILITY_MAX)
            return DS1_CREATOR_ERR_STATS;
    return DS1_CREATOR_OK;
}

int ds1_creator_stats(const ds1_creator *c, uint8_t out[6])
{
    int adj[6];
    int i;
    if (!c || !out)
        return DS1_CREATOR_ERR_ARG;
    if (ds_rules_race_adj(c->race, adj) < 0)
        return DS1_CREATOR_ERR_RACE;
    for (i = 0; i < 6; i++) {
        int v = (int)c->stats[i] + adj[i];
        if (v < 1)
            v = 1;
        if (v > DS_RULESET_ABILITY_MAX)
            v = DS_RULESET_ABILITY_MAX;
        out[i] = (uint8_t)v;
    }
    return DS1_CREATOR_OK;
}

/* The creator's starting XP is the CHOSEN base class's level threshold:
 * the eight base classes are the eight XP rows in order (Cleric priest,
 * Druid druid, Fighter fighter, Gladiator gladiator, Preserver wizard,
 * Psionicist psionic, Ranger ranger, Thief rogue). */
int ds1_creator_xp(const ds1_creator *c)
{
    int base = creator_base_class(c);
    if (base < 1 || !c || c->level < 1)
        return -1;
    return ds_rules_row_threshold((ds_xp_row)(base - 1), c->level);
}

int ds1_creator_thac0(const ds1_creator *c)
{
    int group = base_class_group(creator_base_class(c));
    if (!c || group < 0)
        return -1;
    return ds_rules_thac0((ds_rules_group)group, c->level);
}

int ds1_creator_attacks(const ds1_creator *c)
{
    int group = base_class_group(creator_base_class(c));
    if (!c || group < 0)
        return -1;
    return ds_rules_attacks((ds_rules_group)group, c->level,
                            c->specialized != 0);
}

int ds1_creator_saves(const ds1_creator *c, uint8_t out[5])
{
    int group = base_class_group(creator_base_class(c));
    int i;
    if (!c || !out || group < 0)
        return DS1_CREATOR_ERR_ARG;
    for (i = 0; i < 5; i++) {
        int v = ds_rules_saving_throw((ds_rules_group)group, c->level,
                                      (ds_save_category)i);
        out[i] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
    }
    return DS1_CREATOR_OK;
}

int ds1_creator_finalize(const ds1_creator *c, uint16_t handle,
                         uint8_t char_rec[DS1_CHAR_RECORD_SIZE],
                         uint8_t combat_rec[DS1_COMBAT_RECORD_SIZE])
{
    uint8_t stats[6], saves[5];
    int status, real, xp, thac0, attacks, name_len;

    if (!c || !char_rec || !combat_rec)
        return DS1_CREATOR_ERR_ARG;
    status = ds1_creator_validate(c);
    if (status != DS1_CREATOR_OK)
        return status;
    real = resolved_class(c);
    if (real < 0)
        return DS1_CREATOR_ERR_CLASS;
    status = ds1_creator_stats(c, stats);
    if (status != DS1_CREATOR_OK)
        return status;
    status = ds1_creator_saves(c, saves);
    if (status != DS1_CREATOR_OK)
        return status;
    xp = ds1_creator_xp(c);
    thac0 = ds1_creator_thac0(c);
    attacks = ds1_creator_attacks(c);
    if (xp < 0 || thac0 < 0 || attacks < 0)
        return DS1_CREATOR_ERR_CLASS;

    /* 71-byte character record: the same layout the save loader reads.
     * +0x08 is the maximum HP including the Constitution bonus; +0x0a is
     * the hit-die total without it (Kornec 15/9 with Con 16, Zulak 30/18
     * with Con 18, Ulf 16/16 with Con 13). */
    int con_bonus = ds_rules_con_hp(stats[2],
                                    (ds_rules_group)base_class_group(
                                        ds1_creator_base_class(c->choice)));
    int die_hp = c->hp - con_bonus * c->level;
    if (die_hp < 0)
        die_hp = 0;
    if (die_hp > 0xffff)
        die_hp = 0xffff;
    memset(char_rec, 0, DS1_CHAR_RECORD_SIZE);
    put_u32(char_rec + 0x00, (uint32_t)xp);
    put_u32(char_rec + 0x04, DS1_CREATOR_HIGH_XP);
    put_u16(char_rec + 0x08, (uint16_t)c->hp);
    put_u16(char_rec + 0x0a, (uint16_t)die_hp);
    put_u16(char_rec + 0x0c, (uint16_t)c->psp);
    put_u16(char_rec + 0x0e, DS1_CREATOR_UNKNOWN_1000);
    put_u16(char_rec + 0x10, handle);
    put_u16(char_rec + 0x12,
            ds1_creator_class_mask(ds1_creator_base_class(c->choice)));
    char_rec[0x18] = c->race;
    char_rec[0x19] = c->gender;
    char_rec[0x1a] = c->alignment;
    memcpy(char_rec + 0x1b, stats, 6);
    char_rec[0x21] = (uint8_t)real;
    char_rec[0x24] = (uint8_t)c->level;
    char_rec[0x27] = DS1_CREATOR_AC;
    char_rec[0x28] = DS1_CREATOR_MOVE;
    char_rec[0x2a] = (uint8_t)attacks;
    char_rec[0x2b] = (uint8_t)attacks;
    char_rec[0x2e] = 1;
    char_rec[0x31] = 1;
    memcpy(char_rec + 0x37, saves, 5);
    char_rec[0x3c] = 1;
    char_rec[0x3f] = (uint8_t)c->level;

    /* 58-byte combat record: the sheet's live view of the character. */
    memset(combat_rec, 0, DS1_COMBAT_RECORD_SIZE);
    put_u16(combat_rec + 0x00, (uint16_t)c->hp);
    put_u16(combat_rec + 0x02, (uint16_t)c->psp);
    put_u16(combat_rec + 0x06, handle);
    put_u16(combat_rec + 0x08,
            c->ready_item ? c->ready_item : DS1_CREATOR_NO_ITEM);
    put_u16(combat_rec + 0x0a,
            c->weapon_item ? c->weapon_item : DS1_CREATOR_NO_ITEM);
    put_u16(combat_rec + 0x0c, DS1_CREATOR_NO_ITEM);
    put_u16(combat_rec + 0x0e, DS1_CREATOR_NO_ITEM);
    put_u16(combat_rec + 0x10, DS1_CREATOR_NO_ITEM);
    put_u16(combat_rec + 0x18,
            (uint16_t)ds1_creator_figure(c->race, c->gender));
    combat_rec[0x1a] = DS1_CREATOR_AC;
    combat_rec[0x1b] = DS1_CREATOR_MOVE;
    combat_rec[0x1c] = 1; /* normal status (the review snapshot has 0) */
    combat_rec[0x1d] = DS1_CREATOR_ALLEGIANCE;
    combat_rec[0x1f] = (uint8_t)thac0;
    combat_rec[0x20] = DS1_CREATOR_PRIORITY;
    combat_rec[0x21] = DS1_CREATOR_FLAGS;
    memcpy(combat_rec + 0x22, stats, 6);
    name_len = (int)strlen(c->name);
    if (name_len > DS1_NAME_LEN - 1)
        name_len = DS1_NAME_LEN - 1;
    memcpy(combat_rec + 0x28, c->name, (size_t)name_len);
    return DS1_CREATOR_OK;
}
