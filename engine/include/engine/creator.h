/* engine/creator.h — DS1 character creation.
 *
 * The original creator does not use a draft format: a character being built
 * is the same adjacent pair a party member uses — a 71-byte character record
 * followed by a 58-byte combat record (see engine/save.h).  The shipped
 * DSUN.EXE carries a default template of that pair at file 0x3E188 (char
 * record) and 0x3E1CF (combat record), followed by the creation-choice
 * table at file 0x3E20B (17 x {element mask, base class}); the creator
 * patches the template in place.  This module builds the finished pair from
 * the player's choices.
 *
 * Classes are chosen from the original's 17 creation choices, not from the
 * 18-entry class-id table: cleric, druid and ranger each have four elemental
 * variants (masks 0x80 air, 0x40 earth, 0x20 fire, 0x10 water); the other
 * five classes have one choice each.  A finished character stores the real
 * class id in real_class[] and carries the element only as its sphere mask.
 *
 * The four elemental clerics all end up class 1 (the mask only selects the
 * spells); druid is 8, fighter 9, gladiator 10, preserver 11, psionicist 12,
 * thief 17.  The four ranger spheres map 1:1 to real class ids 13-16
 * (Air, Earth, Fire, Water), pinned by the finished parties in save/25 and
 * save/26.
 *
 * The derived values (XP, THAC0, saves, attacks) follow the CHOSEN base
 * class, not the stored real id: an Air ranger stores class 13 but starts
 * with ranger XP 4500 and warrior THAC0/saves, exactly as save/26 shows.
 * The original's level-ups follow the base class too, so the engine maps
 * id 13 to the ranger row (see ds_rules_class_xp_row).
 *
 * A new character starts at level 3 (the original's starting level).  XP is
 * the class's threshold for that level (fighter 4000, cleric 3000, druid
 * 4000, ...); the character record's high-XP field keeps the shipped
 * template's 3000.  Hit points and PSP are rolled by the caller and passed
 * in; the original does not maximise them.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#ifndef ENGINE_CREATOR_H
#define ENGINE_CREATOR_H

#include <stddef.h>
#include <stdint.h>

#include "engine/save.h"

#define DS1_CREATOR_CHOICES 17
#define DS1_CREATOR_CLASSES 8
#define DS1_CREATOR_DEFAULT_LEVEL 3

/* Element (sphere) masks, as the game stores them. */
#define DS1_CREATOR_AIR   0x80
#define DS1_CREATOR_EARTH 0x40
#define DS1_CREATOR_FIRE  0x20
#define DS1_CREATOR_WATER 0x10

/* The headless starting values the original writes into every new record.
 * DS1_CREATOR_LEGAL_CLASS is the creator's placeholder mask; a finished
 * record carries the class bit(s) from ds1_creator_class_mask(). */
#define DS1_CREATOR_HIGH_XP 3000
#define DS1_CREATOR_AC 10
#define DS1_CREATOR_MOVE 12
#define DS1_CREATOR_LEGAL_CLASS 0x20
#define DS1_CREATOR_UNKNOWN_1000 1000
#define DS1_CREATOR_PRIORITY 99
#define DS1_CREATOR_FLAGS 10
#define DS1_CREATOR_ALLEGIANCE 1
#define DS1_CREATOR_NO_ITEM 9999

typedef struct ds1_creator_choice {
    uint8_t element;    /* DS1_CREATOR_AIR/EARTH/FIRE/WATER, or 0 */
    uint8_t base_class; /* 1..8, index into the class-name table */
} ds1_creator_choice;

typedef struct ds1_creator {
    char name[DS1_NAME_LEN]; /* printable, 1..17 characters */
    uint8_t race;            /* 1 human, 2 dwarf, 3 elf, 4 half-elf,
                              * 5 half-giant, 6 halfling, 7 mul,
                              * 8 thri-kreen */
    uint8_t gender;          /* 1 male, 2 female */
    uint8_t alignment;       /* 2e order 1 LG, 2 LN, 3 LE, 4 NG, 5 N,
                              * 6 NE, 7 CG, 8 CN, 9 CE; the party may
                              * only be good or neutral */
    int choice;              /* 1..DS1_CREATOR_CHOICES */
    uint8_t stats[6];        /* rolled scores (str dex con int wis cha),
                              * before racial adjustment */
    int level;               /* starting level, normally 3 */
    int hp;                  /* maximum hit points, Constitution bonus
                              * included; the record's +0x0a gets the
                              * hit-die total without it */
    int psp;                 /* psionic strength points */
    int specialized;         /* weapon specialization (warriors only) */
    uint16_t ready_item;     /* item handle, DS1_CREATOR_NO_ITEM = none */
    uint16_t weapon_item;    /* item handle, DS1_CREATOR_NO_ITEM = none */
    int real_class;          /* 0: derive from `choice`; else force this
                              * real class id (e.g. an unverified variant) */
} ds1_creator;

typedef enum ds1_creator_status {
    DS1_CREATOR_OK = 0,
    DS1_CREATOR_ERR_ARG = -1,
    DS1_CREATOR_ERR_CHOICE = -2,
    DS1_CREATOR_ERR_RACE = -3,
    DS1_CREATOR_ERR_GENDER = -4,
    DS1_CREATOR_ERR_ALIGNMENT = -5,
    DS1_CREATOR_ERR_NAME = -6,
    DS1_CREATOR_ERR_LEVEL = -7,
    DS1_CREATOR_ERR_HP = -8,
    DS1_CREATOR_ERR_PSP = -9,
    DS1_CREATOR_ERR_CLASS = -10, /* no verified real class id for the choice */
    DS1_CREATOR_ERR_STATS = -11
} ds1_creator_status;

/* Human-readable explanation of a ds1_creator_status. */
const char *ds1_creator_status_text(int status);

/* The 17 creation choices, 1-based (choice 0 is invalid). */
int ds1_creator_choice_count(void);
const ds1_creator_choice *ds1_creator_choice_at(int choice);
int ds1_creator_base_class(int choice);      /* 1..8, -1 on bad choice */
int ds1_creator_element(int choice);         /* mask, 0 for non-casters */
int ds1_creator_element_index(int choice);   /* 0 air .. 3 water, -1 none */

/* Base class names in the game's DGROUP order (1..8). */
const char *ds1_creator_base_class_name(int base_class);

/* Real class id a choice becomes: ranger Air/Earth/Fire/Water are
 * 13/14/15/16 (save/25 and save/26). */
int ds1_creator_real_class(int choice);

/* Legal-class mask for a base class (character record +0x12): one bit per
 * base class, 1 << (base_class + 2) — Cleric 0x08 ... Ranger 0x200, Thief
 * 0x400.  Verified on the pre-made party and save/25. */
uint16_t ds1_creator_class_mask(int base_class);

/* The base-figure index for a race/gender: -1 on a bad race/gender.  Races
 * 1-6 use (race-1)*2 + gender-1; the art tail is mul male 12 and
 * thri-kreen 13. */
int ds1_creator_figure(int race, int gender);

/* Good or neutral alignments (1, 2, 4, 5, 7, 8) are legal for the party. */
int ds1_creator_valid_alignment(int alignment);

/* Validate the choices (name, race, gender, alignment, class, level, HP,
 * PSP, stats).  Returns DS1_CREATOR_OK or the first error. */
int ds1_creator_validate(const ds1_creator *c);

/* Final stats with the racial adjustment applied and clamped to 1..25. */
int ds1_creator_stats(const ds1_creator *c, uint8_t out[6]);

/* Derived values for a valid creator, following the chosen base class (the
 * eight base classes are the eight XP rows in order).  All return 0 / -1 on
 * error. */
int ds1_creator_xp(const ds1_creator *c);
int ds1_creator_thac0(const ds1_creator *c);
int ds1_creator_attacks(const ds1_creator *c); /* half-attacks per round */
int ds1_creator_saves(const ds1_creator *c, uint8_t out[5]);

/* Write the finished 71-byte character record and 58-byte combat record.
 * The caller supplies the object handle (the original uses 0x8012 for a
 * stored character and 0x8300 while the creator is still open).  Both
 * buffers must be at least DS1_CHAR_RECORD_SIZE / DS1_COMBAT_RECORD_SIZE
 * bytes.  Returns DS1_CREATOR_OK or an error. */
int ds1_creator_finalize(const ds1_creator *c, uint16_t handle,
                         uint8_t char_rec[DS1_CHAR_RECORD_SIZE],
                         uint8_t combat_rec[DS1_COMBAT_RECORD_SIZE]);

#endif
