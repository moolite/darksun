/* engine/save.h — DS1 save-game party (DARKRUN.GFF).
 *
 * The active party lives in the SAVE chunk group: SAVE/5 is a flat array of
 * 58-byte combat records (wiki/formats/saves.md). Each record's hp, psp,
 * char_index, object handle, stats and name are enough to populate
 * gpl_world; the character block (SAVE/6) carries the maxima and is not
 * needed for that.
 *
 * Party records are self-identifying: `id == -32000 - char_index` with
 * char_index 0..3 and hp > 0. NPC combat records use region handles
 * (-29, -90, ...) with char_index 10..16, and unused slots are zero.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#ifndef ENGINE_SAVE_H
#define ENGINE_SAVE_H

#include <stddef.h>
#include <stdint.h>

#include "engine/gff.h"
#include "engine/gplworld.h"

#define DS1_COMBAT_RECORD_SIZE GPL_COMBAT_RECORD_LEN
/* 71-byte character record (SAVE/6). Fields (verified 2026-11-24 against a
 * hand-built multi-class party of known composition, cross-checked on the
 * shipped premade party - eight characters, every class level reproduced):
 *
 *   +0x00 u32 current XP        +0x18 u8  race      (1 human, 2 dwarf, 3 elf)
 *   +0x04 u32 high XP           +0x19 u8  gender    (1 male, 2 female)
 *   +0x08 u16 base HP           +0x1a u8  alignment
 *   +0x0a u16 high HP           +0x1b u8  stats[6]  (str dex con int wis cha)
 *   +0x10 u16 handle            +0x21 u8  real_class[3]
 *   +0x12 u16 legal_class       +0x24 u8  level[3]
 *   +0x2a u8  attack halves     +0x3f u8  high_level[3]
 *   +0x37     saving throws[5]  +0x27 u8  base AC    +0x28 u8 base move
 *
 * XP is SHARED by all of a character's classes; each class levels on its own
 * table when that value crosses the threshold (a fighter/thief at 2120 is a
 * 2nd-level fighter and a 2nd-level thief; a psionicist/preserver/thief at
 * 2522 is 2nd/2nd/3rd). The class ids are mapped to experience tables by
 * ds_rules_class_xp_row.
 */
#define DS1_CHAR_RECORD_SIZE 71

/* character-record offsets */
#define DS1_CHAR_XP       0x00
#define DS1_CHAR_HIGH_XP  0x04
#define DS1_CHAR_BASE_HP  0x08
#define DS1_CHAR_BASE_PSP 0x0c
#define DS1_CHAR_RACE     0x18
#define DS1_CHAR_GENDER   0x19
#define DS1_CHAR_ALIGN    0x1a
#define DS1_CHAR_STATS    0x1b
#define DS1_CHAR_CLASS    0x21
#define DS1_CHAR_LEVEL    0x24
#define DS1_CHAR_RATE     0x2a
#define DS1_CHAR_HILEVEL  0x3f
#define DS1_PARTY_HANDLE_BASE (-32000)
#define DS1_NAME_LEN 18

/* SAVE/45 holds the party-screen selection: a u16 index of the main
 * character (the only member placed on the map outside combat). Verified by
 * switching the leader Gerakis (0) -> Cilla (3): 0 -> 3 in DARKRUN.GFF and
 * the new save slot while older slots stay 0. */
#define DS1_MAIN_CHUNK_ID 45
/* SAVE/10 holds the party cursor: 2 bytes, u16 1..4 in the shipped saves
 * (SAVE01.SAV 0xa47a).  The overlay-11 level-up walker's actor-to-group
 * step (`imul bx,bx,3` on Arena[0x360:0xc44], 0x5f761) only works for a
 * 1..4 cursor, which is what this cell stores. */
#define DS1_CURSOR_CHUNK_ID 10
#define DS1_CURSOR_MAX 4

typedef struct ds1_party_record {
    int32_t id;   /* GPL object handle (-32000 - char_index) */
    int char_index;
    int hp, psp;
    int ac;
    uint8_t stats[6]; /* str, dex, con, int, wis, cha */
    int figure;       /* base-figure index 0..13: (race,gender) appearance */
    char name[DS1_NAME_LEN]; /* NUL-terminated within the 18 bytes */
    /* character record (ds1_char_record_parse) */
    uint32_t xp;      /* current experience, shared by every class */
    uint32_t high_xp; /* the record's high-XP field */
    int base_hp;      /* maximum HP from the character record (+0x08) */
    int base_psp;     /* maximum PSP from the character record (+0x0c) */
    uint8_t race;     /* 1 human, 2 dwarf, 3 elf, ... */
    uint8_t gender;   /* 1 male, 2 female */
    uint8_t alignment;
    uint8_t classes[3];      /* class ids; 0 = empty slot */
    uint8_t levels[3];       /* level per class slot */
    uint8_t high_levels[3];  /* high_level[3]: the same for every character
                              * observed so far (dual-class history) */
    int nclasses;            /* number of non-zero class slots */
} ds1_party_record;

/* Decode one 58-byte combat record. Returns 1 for a party member, 0 when the
 * record is an NPC/empty slot, -1 on bad arguments or a short buffer. */
int ds1_party_parse(const uint8_t *rec, size_t len, ds1_party_record *out);

/* Decode the 71-byte character record into the tail of `out` (xp, race,
 * classes and levels), leaving the combat-record fields alone. Returns 1 when
 * the values pass the sanity checks, 0 when the record does not look like a
 * character (all class slots empty), -1 on bad arguments or a short buffer. */
int ds1_char_record_parse(const uint8_t *rec, size_t len, ds1_party_record *out);

/* The main character's party slot from SAVE/45, or -1 when the save has no
 * such block or the value is out of range (older saves). */
int ds1_party_main_index(gff_file *darkrun);

/* Load the active party from a DARKRUN.GFF into `w` (as world objects plus
 * party members). Only the main character (SAVE/45) gets a map object;
 * combat placement is gpl_world_combat_place. Returns the number of members
 * added, 0 when the file has no SAVE/5 block (the placeholder written before
 * the first save), -1 on bad arguments. */
int ds1_party_load(gff_file *darkrun, gpl_world *w);
int ds1_charsave_load(gff_file *charsave, gpl_world *w, int max_members);

/* The level-up request's party cursor (SAVE/10, above): 0..3, or -1 when
 * the block is missing, empty or out of the 1..4 range. */
int ds1_party_cursor(gff_file *darkrun);

/* Seed a deterministic four-member party when no save exists (the shipped
 * DARKRUN.GFF is a placeholder before the first save). The records follow
 * the live-save values documented in wiki/formats/saves.md. Returns the
 * number of members added, -1 on bad arguments. */
int ds1_party_fixture(gpl_world *w);

#endif
