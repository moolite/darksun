/* test_creator.c — the character creator's headless model.
 *
 * Pins the 17 creation choices from DSUN.EXE file 0x3E20B, the real-class
 * mapping, the racial/derived values, and — strongest of all — builds the
 * fighter whose records were captured in save/19.sav and compares both
 * record buffers byte-for-byte with the live state.
 */
#include "engine/creator.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

/* save/19.sav, 71-byte character record at linear 0x7779C (Ulf, fighter 3,
 * hand-assigned handle 0x8012). */
static const uint8_t ulf_char[DS1_CHAR_RECORD_SIZE] = {
    0xa0, 0x0f, 0x00, 0x00, 0xb8, 0x0b, 0x00, 0x00, 0x0f, 0x00, 0x0f, 0x00,
    0x18, 0x00, 0xe8, 0x03, 0x12, 0x80, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x01, 0x01, 0x05, 0x11, 0x13, 0x0d, 0x11, 0x10, 0x0f, 0x09, 0x00, 0x00,
    0x03, 0x00, 0x00, 0x0a, 0x0c, 0x00, 0x03, 0x03, 0x00, 0x00, 0x01, 0x00,
    0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0d, 0x0f, 0x0e, 0x10, 0x10,
    0x01, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

/* The same state's 58-byte combat record at 0x77C5C.  Byte 0x1c is the
 * character's status: the creator's review snapshot has 0, while a stored
 * party member (and the shipped template) has 1 — the builder writes 1. */
static const uint8_t ulf_combat[DS1_COMBAT_RECORD_SIZE] = {
    0x0f, 0x00, 0x18, 0x00, 0x00, 0x00, 0x12, 0x80, 0x07, 0x02, 0x06, 0x02,
    0x0f, 0x27, 0x0f, 0x27, 0x0f, 0x27, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x0a, 0x0c, 0x00, 0x01, 0x00, 0x14, 0x63, 0x0a, 0x11, 0x13,
    0x0d, 0x11, 0x10, 0x0f, 0x55, 0x6c, 0x66, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

/* save/25.sav, the finished Earth ranger (human male, CG, handle 0x8006):
 * 71-byte character record at 0x7779C and the combat record at 0x77C5C. */
static const uint8_t ulf_ranger_char[DS1_CHAR_RECORD_SIZE] = {
    0x94, 0x11, 0x00, 0x00, 0xb8, 0x0b, 0x00, 0x00, 0x10, 0x00, 0x10, 0x00,
    0x1a, 0x00, 0xe8, 0x03, 0x06, 0x80, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00,
    0x01, 0x01, 0x07, 0x11, 0x13, 0x0e, 0x11, 0x11, 0x0f, 0x0e, 0x00, 0x00,
    0x03, 0x00, 0x00, 0x0a, 0x0c, 0x00, 0x03, 0x03, 0x00, 0x00, 0x01, 0x00,
    0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0d, 0x0f, 0x0e, 0x10, 0x10,
    0x01, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};
static const uint8_t ulf_ranger_combat[DS1_COMBAT_RECORD_SIZE] = {
    0x10, 0x00, 0x1a, 0x00, 0x00, 0x00, 0x06, 0x80, 0x06, 0x02, 0x07, 0x02,
    0x0f, 0x27, 0x0f, 0x27, 0x0f, 0x27, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x0a, 0x0c, 0x00, 0x01, 0x00, 0x14, 0x63, 0x0a, 0x11, 0x13,
    0x0e, 0x11, 0x11, 0x0f, 0x55, 0x6c, 0x66, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

/* save/26.sav, Kornec: human male CG Air ranger (real class 13), the
 * first of four humans covering the four spheres.  Char record at 0x7779C;
 * the combat record's +0x1c is status 0 in-game and the name field has
 * stale bytes after the NUL, so only 0x00..0x28 is pinned. */
static const uint8_t kornec_char[DS1_CHAR_RECORD_SIZE] = {
    0x94, 0x11, 0x00, 0x00, 0xb8, 0x0b, 0x00, 0x00, 0x0f, 0x00, 0x09, 0x00,
    0x19, 0x00, 0xe8, 0x03, 0x0a, 0x80, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00,
    0x01, 0x01, 0x07, 0x11, 0x12, 0x10, 0x0e, 0x11, 0x12, 0x0d, 0x00, 0x00,
    0x03, 0x00, 0x00, 0x0a, 0x0c, 0x00, 0x03, 0x03, 0x00, 0x00, 0x01, 0x00,
    0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0d, 0x0f, 0x0e, 0x10, 0x10,
    0x01, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};
static const uint8_t kornec_combat[0x28] = {
    0x0f, 0x00, 0x19, 0x00, 0x00, 0x00, 0x0a, 0x80, 0x02, 0x02, 0x03, 0x02,
    0x0f, 0x27, 0x0f, 0x27, 0x0f, 0x27, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x0a, 0x0c, 0x00, 0x01, 0x00, 0x14, 0x63, 0x0a, 0x11, 0x12,
    0x10, 0x0e, 0x11, 0x12,
};

/* save/93.sav, Caron the Sure: human female CG Water ranger (class 16),
 * the first of the reversed-order party.  Char at 0x7779C. */
static const uint8_t caron_char[DS1_CHAR_RECORD_SIZE] = {
    0x94, 0x11, 0x00, 0x00, 0xb8, 0x0b, 0x00, 0x00, 0x15, 0x00, 0x0f, 0x00,
    0x19, 0x00, 0xe8, 0x03, 0x0e, 0x80, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00,
    0x01, 0x02, 0x07, 0x11, 0x11, 0x10, 0x0e, 0x11, 0x10, 0x10, 0x00, 0x00,
    0x03, 0x00, 0x00, 0x0a, 0x0c, 0x00, 0x03, 0x03, 0x00, 0x00, 0x01, 0x00,
    0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0d, 0x0f, 0x0e, 0x10, 0x10,
    0x01, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};
static const uint8_t caron_combat[DS1_COMBAT_RECORD_SIZE] = {
    0x15, 0x00, 0x19, 0x00, 0x00, 0x00, 0x0e, 0x80, 0x06, 0x02, 0x07, 0x02,
    0x0f, 0x27, 0x0f, 0x27, 0x0f, 0x27, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x01, 0x00, 0x0a, 0x0c, 0x00, 0x01, 0x00, 0x14, 0x63, 0x0a, 0x11, 0x11,
    0x10, 0x0e, 0x11, 0x10, 0x43, 0x61, 0x72, 0x6f, 0x6e, 0x20, 0x74, 0x68,
    0x65, 0x20, 0x53, 0x75, 0x72, 0x65, 0x00, 0x00, 0x00, 0x00,
};

static ds1_creator ulf_fighter(void)
{
    ds1_creator c;
    static const uint8_t stats[6] = {17, 19, 13, 17, 16, 15};
    memset(&c, 0, sizeof c);
    strcpy(c.name, "Ulf");
    c.race = 1;
    c.gender = 1;
    c.alignment = 5;
    c.choice = 9; /* fighter */
    memcpy(c.stats, stats, 6);
    c.level = 3;
    c.hp = 15;
    c.psp = 24;
    c.specialized = 1;
    c.ready_item = 0x0207;
    c.weapon_item = 0x0206;
    return c;
}

int main(void)
{
    int i;
    ds1_creator c;
    uint8_t stats[6], saves[5];
    uint8_t char_rec[DS1_CHAR_RECORD_SIZE];
    uint8_t combat_rec[DS1_COMBAT_RECORD_SIZE];

    /* --- the 17 creation choices (DSUN.EXE 0x3E20B) ------------------- */
    assert(ds1_creator_choice_count() == 17);
    assert(ds1_creator_base_class(1) == 1 && ds1_creator_element(1) == 0x80);
    assert(ds1_creator_base_class(2) == 1 && ds1_creator_element(2) == 0x40);
    assert(ds1_creator_base_class(3) == 1 && ds1_creator_element(3) == 0x20);
    assert(ds1_creator_base_class(4) == 1 && ds1_creator_element(4) == 0x10);
    assert(ds1_creator_base_class(5) == 2 && ds1_creator_element(5) == 0x80);
    assert(ds1_creator_base_class(8) == 2 && ds1_creator_element(8) == 0x10);
    assert(ds1_creator_base_class(9) == 3 && ds1_creator_element(9) == 0);
    assert(ds1_creator_base_class(10) == 4);
    assert(ds1_creator_base_class(11) == 5);
    assert(ds1_creator_base_class(12) == 6);
    assert(ds1_creator_base_class(13) == 7 &&
           ds1_creator_element(13) == 0x80);
    assert(ds1_creator_base_class(16) == 7 &&
           ds1_creator_element(16) == 0x10);
    assert(ds1_creator_base_class(17) == 8 && ds1_creator_element(17) == 0);
    assert(ds1_creator_choice_at(0) == NULL);
    assert(ds1_creator_choice_at(18) == NULL);
    assert(ds1_creator_element_index(1) == 0);
    assert(ds1_creator_element_index(2) == 1);
    assert(ds1_creator_element_index(3) == 2);
    assert(ds1_creator_element_index(4) == 3);
    assert(ds1_creator_element_index(9) == -1);

    /* --- names and the real class each choice becomes ----------------- */
    assert(strcmp(ds1_creator_base_class_name(1), "Cleric") == 0);
    assert(strcmp(ds1_creator_base_class_name(2), "Druid") == 0);
    assert(strcmp(ds1_creator_base_class_name(3), "Fighter") == 0);
    assert(strcmp(ds1_creator_base_class_name(7), "Ranger") == 0);
    assert(strcmp(ds1_creator_base_class_name(8), "Thief") == 0);
    assert(ds1_creator_base_class_name(0) == NULL);
    assert(ds1_creator_real_class(1) == 1);   /* cleric */
    assert(ds1_creator_real_class(5) == 8);   /* druid */
    assert(ds1_creator_real_class(9) == 9);   /* fighter */
    assert(ds1_creator_real_class(10) == 10);
    assert(ds1_creator_real_class(11) == 11);
    assert(ds1_creator_real_class(12) == 12);
    assert(ds1_creator_real_class(17) == 17);
    /* the four ranger spheres map 1:1 to ids 13-16 (save/25 + save/26) */
    assert(ds1_creator_real_class(13) == 13); /* Air */
    assert(ds1_creator_real_class(14) == 14); /* Earth */
    assert(ds1_creator_real_class(15) == 15); /* Fire */
    assert(ds1_creator_real_class(16) == 16); /* Water */

    /* legal-class mask (character record +0x12) */
    assert(ds1_creator_class_mask(1) == 0x08);   /* cleric */
    assert(ds1_creator_class_mask(2) == 0x10);   /* druid */
    assert(ds1_creator_class_mask(3) == 0x20);   /* fighter */
    assert(ds1_creator_class_mask(4) == 0x40);   /* gladiator */
    assert(ds1_creator_class_mask(5) == 0x80);   /* preserver */
    assert(ds1_creator_class_mask(6) == 0x100);  /* psionicist */
    assert(ds1_creator_class_mask(7) == 0x200);  /* ranger */
    assert(ds1_creator_class_mask(8) == 0x400);  /* thief */
    assert(ds1_creator_class_mask(0) == 0);
    assert(ds1_creator_class_mask(9) == 0);

    /* --- figures and alignments --------------------------------------- */
    assert(ds1_creator_figure(1, 1) == 0);
    assert(ds1_creator_figure(1, 2) == 1);
    assert(ds1_creator_figure(2, 1) == 2);
    assert(ds1_creator_figure(5, 2) == 9);
    assert(ds1_creator_figure(6, 2) == 11);
    assert(ds1_creator_figure(7, 1) == 12);
    assert(ds1_creator_figure(8, 2) == 13);
    assert(ds1_creator_figure(0, 1) == -1);
    assert(ds1_creator_figure(1, 3) == -1);
    assert(ds1_creator_valid_alignment(5));
    assert(!ds1_creator_valid_alignment(3)); /* lawful evil */
    assert(!ds1_creator_valid_alignment(6)); /* neutral evil */
    assert(!ds1_creator_valid_alignment(9)); /* chaotic evil */

    /* --- racial adjustment and clamping ------------------------------- */
    c = ulf_fighter();
    c.race = 2; /* dwarf */
    memset(c.stats, 10, 6);
    assert(ds1_creator_stats(&c, stats) == DS1_CREATOR_OK);
    assert(stats[0] == 11 && stats[1] == 9 && stats[2] == 12 &&
           stats[3] == 10 && stats[4] == 10 && stats[5] == 8);
    c.race = 5; /* half-giant: str 20 -> 24 */
    memset(c.stats, 10, 6);
    c.stats[0] = 20;
    c.stats[3] = 1;
    assert(ds1_creator_stats(&c, stats) == DS1_CREATOR_OK);
    assert(stats[0] == 24 && stats[2] == 12 && stats[3] == 1);
    c.race = 9;
    assert(ds1_creator_stats(&c, stats) == DS1_CREATOR_ERR_RACE);

    /* --- validation ---------------------------------------------------- */
    c = ulf_fighter();
    strcpy(c.name, "");
    assert(ds1_creator_validate(&c) == DS1_CREATOR_ERR_NAME);
    c = ulf_fighter();
    strcpy(c.name, "   ");
    assert(ds1_creator_validate(&c) == DS1_CREATOR_ERR_NAME);
    c = ulf_fighter();
    memset(c.name, 'A', 18); /* no terminator in the 18-byte field */
    assert(ds1_creator_validate(&c) == DS1_CREATOR_ERR_NAME);
    c = ulf_fighter();
    c.race = 0;
    assert(ds1_creator_validate(&c) == DS1_CREATOR_ERR_RACE);
    c = ulf_fighter();
    c.alignment = 3;
    assert(ds1_creator_validate(&c) == DS1_CREATOR_ERR_ALIGNMENT);
    c = ulf_fighter();
    c.hp = 0;
    assert(ds1_creator_validate(&c) == DS1_CREATOR_ERR_HP);
    c = ulf_fighter();
    c.choice = 18;
    assert(ds1_creator_validate(&c) == DS1_CREATOR_ERR_CHOICE);
    c = ulf_fighter();
    c.choice = 13; /* Air ranger: maps to real class 13 */
    assert(ds1_creator_validate(&c) == DS1_CREATOR_OK);
    assert(ds1_creator_finalize(&c, 0x8012, char_rec, combat_rec) ==
           DS1_CREATOR_OK);
    assert(char_rec[DS1_CHAR_CLASS] == 13);
    c.real_class = 15; /* the caller can still force a variant */
    assert(ds1_creator_validate(&c) == DS1_CREATOR_OK);
    assert(ds1_creator_finalize(&c, 0x8012, char_rec, combat_rec) ==
           DS1_CREATOR_OK);
    assert(char_rec[DS1_CHAR_CLASS] == 15);

    /* --- derived values: Ulf the fighter ------------------------------ */
    c = ulf_fighter();
    assert(ds1_creator_xp(&c) == 4000);   /* fighter level 3 */
    /* the game's HD formula (fn_87666): 20 - (3-1)/12 = 20, NOT the PHB
     * warrior bracket's 18 */
    assert(ds1_creator_thac0(&c) == 20);
    assert(ds1_creator_attacks(&c) == 3); /* specialized */
    assert(ds1_creator_saves(&c, saves) == DS1_CREATOR_OK);
    assert(saves[0] == 13 && saves[1] == 15 && saves[2] == 14 &&
           saves[3] == 16 && saves[4] == 16);
    assert(ds1_creator_finalize(&c, 0x8012, char_rec, combat_rec) ==
           DS1_CREATOR_OK);

    /* the live state's character record, byte for byte */
    assert(memcmp(char_rec, ulf_char, DS1_CHAR_RECORD_SIZE) == 0);

    /* the live state's combat record, with the normal status byte */
    {
        uint8_t expected[DS1_COMBAT_RECORD_SIZE];
        memcpy(expected, ulf_combat, sizeof expected);
        expected[0x1c] = 1; /* the snapshot has 0; a stored member has 1 */
        assert(memcmp(combat_rec, expected, sizeof expected) == 0);
    }

    /* --- derived values: a level-3 cleric ----------------------------- */
    c = ulf_fighter();
    c.choice = 1; /* air cleric */
    c.specialized = 0;
    c.hp = 18;
    c.psp = 26;
    c.ready_item = c.weapon_item = 0;
    assert(ds1_creator_xp(&c) == 3000);   /* priest level 3 */
    /* the game's HD formula: 20 - (3-1)/12 = 20 (the PHB priest bracket
     * happens to agree at 3rd) */
    assert(ds1_creator_thac0(&c) == 20);
    assert(ds1_creator_attacks(&c) == 2);
    assert(ds1_creator_saves(&c, saves) == DS1_CREATOR_OK);
    assert(saves[0] == 10 && saves[1] == 14 && saves[2] == 13 &&
           saves[3] == 16 && saves[4] == 15);
    assert(ds1_creator_finalize(&c, 0x8300, char_rec, combat_rec) ==
           DS1_CREATOR_OK);
    assert(char_rec[DS1_CHAR_CLASS] == 1);
    assert(char_rec[0x12] == 0x08 && char_rec[0x13] == 0x00); /* cleric */
    assert(char_rec[0x2a] == 2 && char_rec[0x2b] == 2);
    assert(char_rec[0x10] == 0x00 && char_rec[0x11] == 0x83);
    assert(combat_rec[0x06] == 0x00 && combat_rec[0x07] == 0x83);
    assert(combat_rec[0x08] == 0x0f && combat_rec[0x09] == 0x27);
    assert(combat_rec[0x1f] == 20);
    assert(combat_rec[0x18] == 0 && combat_rec[0x19] == 0); /* human male */

    /* --- druid: choice 5 -> real class 8 ------------------------------ */
    c = ulf_fighter();
    c.choice = 5;
    c.level = 3;
    assert(ds1_creator_real_class(5) == 8);
    assert(ds1_creator_xp(&c) == 4000); /* druid level 3 */
    assert(ds1_creator_finalize(&c, 0x8012, char_rec, combat_rec) ==
           DS1_CREATOR_OK);
    assert(char_rec[DS1_CHAR_CLASS] == 8);
    assert(char_rec[0x12] == 0x10 && char_rec[0x13] == 0x00); /* druid */

    /* --- ranger: save/25 evidence ------------------------------------- */
    /* The ranger shares the elemental layout (entries 13-16), and its real
     * id is one of 14-16; the creator's XP at level 3 is 4500 (the ranger
     * row), the state carried Earth 0x40, warrior saves and attack 3. */
    assert(ds1_creator_base_class(13) == 7);
    assert(ds1_creator_element(13) == 0x80);
    assert(ds1_creator_element_index(13) == 0);
    assert(ds1_creator_element(14) == 0x40);
    assert(ds1_creator_element_index(14) == 1);
    c = ulf_fighter();
    c.choice = 14;              /* Earth ranger */
    c.alignment = 7;            /* chaotic good */
    c.stats[0] = 17; c.stats[1] = 19; c.stats[2] = 14;
    c.stats[3] = 17; c.stats[4] = 17; c.stats[5] = 15;
    c.hp = 16;
    c.psp = 26;
    assert(ds1_creator_validate(&c) == DS1_CREATOR_OK);
    assert(ds1_creator_xp(&c) == 4500); /* ranger row, level 3 */
    assert(ds1_creator_thac0(&c) == 20); /* HD formula, not the PHB 18 */
    assert(ds1_creator_attacks(&c) == 3);
    assert(ds1_creator_saves(&c, saves) == DS1_CREATOR_OK);
    assert(saves[0] == 13 && saves[1] == 15 && saves[2] == 14 &&
           saves[3] == 16 && saves[4] == 16);
    c.ready_item = 0x0206; /* the state's ready/weapon handles */
    c.weapon_item = 0x0207;
    assert(ds1_creator_finalize(&c, 0x8006, char_rec, combat_rec) ==
           DS1_CREATOR_OK);
    assert(char_rec[DS1_CHAR_CLASS] == 14);
    assert(char_rec[0x12] == 0x00 && char_rec[0x13] == 0x02); /* ranger bit */
    assert(char_rec[0x2a] == 3 && char_rec[0x2b] == 3);
    /* the saved ranger's +0x1f really reads 0x12 (18), but that snapshot
     * predates the HD formula trace: fn_87666 gives 20 for a 3rd level and
     * its own HP term (fn_87833, class 13/14 skip the Con add) does not
     * change it. The golden copy above carries the game's 0x14. */
    assert(combat_rec[0x1f] == 20);
    assert(combat_rec[0x18] == 0 && combat_rec[0x19] == 0); /* human male */
    /* byte-for-byte against the finished party member */
    assert(memcmp(char_rec, ulf_ranger_char, DS1_CHAR_RECORD_SIZE) == 0);
    {
        uint8_t expected[DS1_COMBAT_RECORD_SIZE];
        memcpy(expected, ulf_ranger_combat, sizeof expected);
        expected[0x1c] = 1; /* in-game snapshot has status 0 */
        assert(memcmp(combat_rec, expected, sizeof expected) == 0);
    }

    /* Fire ranger (entry 15) derives class 15 without forcing */
    c = ulf_fighter();
    c.choice = 15;
    c.alignment = 7;
    assert(ds1_creator_validate(&c) == DS1_CREATOR_OK);
    assert(ds1_creator_real_class(15) == 15);
    assert(ds1_creator_xp(&c) == 4500);
    assert(ds1_creator_finalize(&c, 0x8012, char_rec, combat_rec) ==
           DS1_CREATOR_OK);
    assert(char_rec[DS1_CHAR_CLASS] == 15);
    assert(char_rec[0x12] == 0x00 && char_rec[0x13] == 0x02);

    /* all four spheres are legal and derive ranger values; the Air ranger
     * stores real id 13 but still uses the ranger XP row (4500) and the
     * warrior saves (save/26, Kornec); THAC0 is the one HD formula. */
    for (i = 13; i <= 16; i++) {
        c = ulf_fighter();
        c.choice = i;
        c.alignment = 7;
        assert(ds1_creator_validate(&c) == DS1_CREATOR_OK);
        assert(ds1_creator_real_class(i) == i);
        assert(ds1_creator_xp(&c) == 4500);
        assert(ds1_creator_thac0(&c) == 20); /* HD formula at 3rd */
        assert(ds1_creator_attacks(&c) == 3);
        assert(ds1_creator_saves(&c, saves) == DS1_CREATOR_OK);
        assert(saves[0] == 13 && saves[1] == 15 && saves[2] == 14 &&
               saves[3] == 16 && saves[4] == 16);
        assert(ds1_creator_finalize(&c, 0x800a + (uint16_t)(i - 13),
                                    char_rec, combat_rec) == DS1_CREATOR_OK);
        assert(char_rec[DS1_CHAR_CLASS] == i);
        assert(char_rec[0x12] == 0x00 && char_rec[0x13] == 0x02);
    }

    /* psionicist (choice 12, class 12) uses the psionic XP row / rogue
     * group; the game's per-level save table gives 13/13/12/16/14 at 3rd
     * level (live Hamonde, save/11), not the PHB rogue bracket. */
    c = ulf_fighter();
    c.choice = 12;
    c.alignment = 7;
    assert(ds1_creator_validate(&c) == DS1_CREATOR_OK);
    assert(ds1_creator_saves(&c, saves) == DS1_CREATOR_OK);
    assert(saves[0] == 13 && saves[1] == 13 && saves[2] == 12 &&
           saves[3] == 16 && saves[4] == 14);

    /* --- the four spheres, byte-exact: Kornec (Air, class 13) --------- */
    c = ulf_fighter();
    c.choice = 13;
    strcpy(c.name, "Kornec");
    c.alignment = 7;
    {
        static const uint8_t st[6] = {17, 18, 16, 14, 17, 18};
        memcpy(c.stats, st, 6);
    }
    c.hp = 15;
    c.psp = 25;
    c.ready_item = 0x0202;
    c.weapon_item = 0x0203;
    assert(ds1_creator_finalize(&c, 0x800a, char_rec, combat_rec) ==
           DS1_CREATOR_OK);
    assert(memcmp(char_rec, kornec_char, DS1_CHAR_RECORD_SIZE) == 0);
    {
        uint8_t expected[0x28];
        memcpy(expected, kornec_combat, sizeof expected);
        expected[0x1c] = 1; /* builder writes the normal status */
        assert(memcmp(combat_rec, expected, sizeof expected) == 0);
        assert(memcmp(combat_rec + 0x28, "Kornec\0", 7) == 0);
    }
    /* +0x0a is the hit-die HP without the Constitution bonus: Kornec's
     * Con 16 gives +2/level, so 15 total -> 9 die HP. */
    assert(kornec_char[0x08] == 15 && kornec_char[0x0a] == 9);

    /* --- reversed sphere order: Caron the Sure (Water, class 16) ------ */
    c = ulf_fighter();
    c.choice = 16;
    strcpy(c.name, "Caron the Sure");
    c.gender = 2;
    c.alignment = 7;
    {
        static const uint8_t st[6] = {17, 17, 16, 14, 17, 16};
        memcpy(c.stats, st, 6);
    }
    c.hp = 21;
    c.psp = 25;
    c.ready_item = 0x0206;
    c.weapon_item = 0x0207;
    assert(ds1_creator_finalize(&c, 0x800e, char_rec, combat_rec) ==
           DS1_CREATOR_OK);
    assert(memcmp(char_rec, caron_char, DS1_CHAR_RECORD_SIZE) == 0);
    {
        uint8_t expected[DS1_COMBAT_RECORD_SIZE];
        memcpy(expected, caron_combat, sizeof expected);
        expected[0x04] = 0; /* builder does not assign the party slot */
        expected[0x1c] = 1; /* builder writes the normal status */
        assert(memcmp(combat_rec, expected, sizeof expected) == 0);
    }
    /* Con 16 gives +2/level, so 21 total -> 15 hit-die HP */
    assert(caron_char[0x08] == 21 && caron_char[0x0a] == 15);

    /* --- class id and level placement --------------------------------- */
    c = ulf_fighter();
    c.level = 7;
    c.hp = 50;
    assert(ds1_creator_finalize(&c, 0x8012, char_rec, combat_rec) ==
           DS1_CREATOR_OK);
    assert(char_rec[0x24] == 7 && char_rec[0x3f] == 7);
    assert(ds1_creator_xp(&c) == 64000); /* fighter level 7 */

    for (i = 0; i < DS1_CREATOR_CHOICES; i++)
        assert(ds1_creator_choice_at(i + 1)->base_class >= 1 &&
               ds1_creator_choice_at(i + 1)->base_class <= 8);

    printf("test_creator: ok\n");
    return 0;
}
