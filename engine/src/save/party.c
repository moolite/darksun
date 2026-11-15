/* engine/src/save/party.c — DS1 active party from DARKRUN.GFF. */
#include "engine/save.h"

#include <stdio.h>
#include <string.h>

static int32_t rd_s16(const uint8_t *b)
{
    return (int16_t)((uint32_t)b[0] | ((uint32_t)b[1] << 8));
}

int ds1_party_parse(const uint8_t *rec, size_t len, ds1_party_record *out)
{
    int32_t hp, psp, char_index, id;
    int i;

    if (!rec || !out || len < DS1_COMBAT_RECORD_SIZE)
        return -1;
    hp = rd_s16(rec + 0);
    psp = rd_s16(rec + 2);
    char_index = rd_s16(rec + 4);
    id = rd_s16(rec + 6);

    /* Party records are self-identifying: slot 0..15, handle -32000 - slot,
     * alive, named. NPC records use region handles and slot 10..16; unused
     * slots are all zero (wiki/formats/saves.md). */
    if (char_index < 0 || char_index >= GPL_WORLD_MAX_PARTY)
        return 0;
    if (id != DS1_PARTY_HANDLE_BASE - char_index)
        return 0;
    if (hp <= 0 || rec[40] == 0)
        return 0;

    memset(out, 0, sizeof(*out));
    out->id = id;
    out->char_index = char_index;
    out->hp = hp;
    out->psp = psp;
    memcpy(out->stats, rec + 34, sizeof(out->stats));
    for (i = 0; i < DS1_NAME_LEN - 1 && rec[40 + i]; i++) {
        unsigned char c = rec[40 + i];
        out->name[i] = (c >= 32 && c < 127) ? (char)c : '?';
    }
    out->name[DS1_NAME_LEN - 1] = '\0';
    return 1;
}

int ds1_party_load(gff_file *darkrun, gpl_world *w)
{
    const gff_chunk *c;
    const uint8_t *b;
    size_t n, i;
    int added = 0;

    if (!darkrun || !w)
        return -1;
    c = gff_find(darkrun, "SAVE", 5);
    if (!c)
        return 0; /* no combat block: the placeholder before the first save */
    b = gff_file_bytes(darkrun) + c->location;
    n = c->length / DS1_COMBAT_RECORD_SIZE;
    for (i = 0; i < n; i++) {
        ds1_party_record r;
        gpl_party_member *m;
        int is_main;
        if (ds1_party_parse(b + i * DS1_COMBAT_RECORD_SIZE,
                            DS1_COMBAT_RECORD_SIZE, &r) != 1)
            continue;
        /* The party-screen main-character flag is not decoded yet: slot 0 is
         * the main character (the game's default and this save's leader), and
         * only that member gets a map object outside combat — the party's
         * positions are a combat concept (gpl_world_combat_place). */
        is_main = r.char_index == 0;
        if (is_main && gpl_world_find_object(w, r.id) == NULL &&
            gpl_world_add_object(w, r.id, 0, 0, 0) == NULL)
            break;
        m = gpl_world_add_party(w, r.id, 0, 0, r.hp);
        if (!m)
            break;
        snprintf(m->name, sizeof(m->name), "%s", r.name);
        m->main = is_main ? 1 : 0;
        added++;
    }
    return added;
}
