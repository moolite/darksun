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
#ifndef ENGINE_SAVE_H
#define ENGINE_SAVE_H

#include <stddef.h>
#include <stdint.h>

#include "engine/gff.h"
#include "engine/gplworld.h"

#define DS1_COMBAT_RECORD_SIZE GPL_COMBAT_RECORD_LEN
/* 71-byte character record (SAVE/6); the attack rate lives at +0x3f..+0x41 */
#define DS1_CHAR_RECORD_SIZE 71
#define DS1_PARTY_HANDLE_BASE (-32000)
#define DS1_NAME_LEN 18

/* SAVE/45 holds the party-screen selection: a u16 index of the main
 * character (the only member placed on the map outside combat). Verified by
 * switching the leader Gerakis (0) -> Cilla (3): 0 -> 3 in DARKRUN.GFF and
 * the new save slot while older slots stay 0. */
#define DS1_MAIN_CHUNK_ID 45

typedef struct ds1_party_record {
    int32_t id;   /* GPL object handle (-32000 - char_index) */
    int char_index;
    int hp, psp;
    int ac;
    uint8_t stats[6]; /* str, dex, con, int, wis, cha */
    int figure;       /* base-figure index 0..13: (race,gender) appearance */
    char name[DS1_NAME_LEN]; /* NUL-terminated within the 18 bytes */
} ds1_party_record;

/* Decode one 58-byte combat record. Returns 1 for a party member, 0 when the
 * record is an NPC/empty slot, -1 on bad arguments or a short buffer. */
int ds1_party_parse(const uint8_t *rec, size_t len, ds1_party_record *out);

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

/* Seed a deterministic four-member party when no save exists (the shipped
 * DARKRUN.GFF is a placeholder before the first save). The records follow
 * the live-save values documented in wiki/formats/saves.md. Returns the
 * number of members added, -1 on bad arguments. */
int ds1_party_fixture(gpl_world *w);

#endif
