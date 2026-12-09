/* engine/src/save/party.c — DS1 active party from DARKRUN.GFF. */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#include "engine/save.h"
#include "engine/rules.h"

#include <stdio.h>
#include <string.h>

static int32_t rd_s16(const uint8_t *b)
{
    return (int16_t)((uint32_t)b[0] | ((uint32_t)b[1] << 8));
}

static uint32_t rd_u16(const uint8_t *b)
{
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8);
}

static uint32_t rd_u32(const uint8_t *b)
{
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) |
           ((uint32_t)b[3] << 24);
}

static void wr16(uint8_t *b, int v)
{
    b[0] = (uint8_t)(v & 0xff);
    b[1] = (uint8_t)((unsigned)v >> 8);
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
    out->ac = rec[26];
    /* combat +24 is the base-figure index (0..13 = race/gender appearance),
     * not a PORT id: RESOURCE BMP 20000+figure is the standing portrait the
     * View Character screen shows (docs/port-digs-2026-10-06.md 6). */
    out->figure = (int)(uint16_t)(rec[24] | (rec[25] << 8));
    if (out->figure < 0 || out->figure > 13)
        out->figure = 0;
    memcpy(out->stats, rec + 34, sizeof(out->stats));
    for (i = 0; i < DS1_NAME_LEN - 1 && rec[40 + i]; i++) {
        unsigned char c = rec[40 + i];
        out->name[i] = (c >= 32 && c < 127) ? (char)c : '?';
    }
    out->name[DS1_NAME_LEN - 1] = '\0';
    return 1;
}

int ds1_party_main_index(gff_file *darkrun)
{
    const gff_chunk *c;
    const uint8_t *b;
    int idx;

    if (!darkrun)
        return -1;
    c = gff_find(darkrun, "SAVE", DS1_MAIN_CHUNK_ID);
    if (!c || c->length < 2)
        return -1; /* older save without the selection block */
    b = gff_file_bytes(darkrun) + c->location;
    idx = (int)(b[0] | (b[1] << 8));
    return (idx >= 0 && idx < GPL_WORLD_MAX_PARTY) ? idx : -1;
}

int ds1_char_record_parse(const uint8_t *rec, size_t len, ds1_party_record *out)
{
    int i, n = 0;

    if (!rec || !out || len < DS1_CHAR_RECORD_SIZE)
        return -1;

    out->xp = rd_u32(rec + DS1_CHAR_XP);
    out->high_xp = rd_u32(rec + DS1_CHAR_HIGH_XP);
    out->base_hp = (int)rd_u16(rec + DS1_CHAR_BASE_HP);
    out->base_psp = (int)rd_u16(rec + DS1_CHAR_BASE_PSP);
    out->race = rec[DS1_CHAR_RACE];
    out->gender = rec[DS1_CHAR_GENDER];
    out->alignment = rec[DS1_CHAR_ALIGN];
    for (i = 0; i < 3; i++) {
        out->classes[i] = rec[DS1_CHAR_CLASS + i];
        out->levels[i] = rec[DS1_CHAR_LEVEL + i];
        out->high_levels[i] = rec[DS1_CHAR_HILEVEL + i];
        if (out->classes[i] && out->levels[i] > 0 && out->levels[i] <= 20)
            n++;
    }
    out->nclasses = n;

    /* The sanity checks that hold for every character we have seen: a real
     * race and gender, an alignment in the 1..9 range, and at least one class
     * with a level. Anything else is a stray 71-byte window. */
    if (n == 0)
        return 0;
    if (out->race < 1 || out->race > 20)
        return 0;
    if (out->gender < 1 || out->gender > 2)
        return 0;
    if (out->alignment < 1 || out->alignment > 9)
        return 0;
    return 1;
}

static int apply_char_record(gpl_party_member *m, const uint8_t *rec)
{
    ds1_party_record r;
    int i, top = 0;

    memset(&r, 0, sizeof(r));
    if (ds1_char_record_parse(rec, DS1_CHAR_RECORD_SIZE, &r) != 1)
        return 0;
    m->xp = (long)r.xp;
    m->xp_high = r.high_xp;
    m->max_hp = r.base_hp;
    m->max_psp = r.base_psp;
    m->race = r.race;
    m->gender = r.gender;
    m->alignment = r.alignment;
    memcpy(m->classes, r.classes, sizeof(m->classes));
    memcpy(m->levels, r.levels, sizeof(m->levels));
    memcpy(m->high_levels, r.high_levels, sizeof(m->high_levels));
    m->nclasses = r.nclasses;
    for (i = 0; i < 3; i++)
        if (r.levels[i] > top)
            top = r.levels[i];
    if (top > 0)
        m->level = top;
    if (m->nclasses > 0)
        m->group = (uint8_t)ds_rules_class_group(r.classes[0]);
    return 1;
}

static int party_add_record(gpl_world *w, const ds1_party_record *r,
                            const uint8_t *raw, int is_main)
{
    gpl_party_member *m;
    if (is_main && gpl_world_find_object(w, r->id) == NULL &&
        gpl_world_add_object(w, r->id, 0, 0, 0) == NULL)
        return 0;
    m = gpl_world_add_party(w, r->id, 0, 0, r->hp);
    if (!m)
        return 0;
    m->figure = r->figure;
    snprintf(m->name, sizeof(m->name), "%s", r->name);
    m->ac = r->ac;
    memcpy(m->stats, r->stats, sizeof(m->stats));
    memcpy(m->combat, raw, DS1_COMBAT_RECORD_SIZE);
    m->psp = r->psp;
    m->main = is_main ? 1 : 0;
    return 1;
}

int ds1_party_load(gff_file *darkrun, gpl_world *w)
{
    const gff_chunk *c;
    const uint8_t *b;
    size_t n, i;
    int added = 0, main_index;

    if (!darkrun || !w)
        return -1;
    main_index = ds1_party_main_index(darkrun);
    if (main_index < 0)
        main_index = 0; /* older saves: the game's default is slot 0 */
    c = gff_find(darkrun, "SAVE", 5);
    if (!c)
        return 0; /* no combat block: the placeholder before the first save */
    b = gff_file_bytes(darkrun) + c->location;
    n = c->length / DS1_COMBAT_RECORD_SIZE;
    for (i = 0; i < n; i++) {
        ds1_party_record r;
        int is_main;
        if (ds1_party_parse(b + i * DS1_COMBAT_RECORD_SIZE,
                            DS1_COMBAT_RECORD_SIZE, &r) != 1)
            continue;
        is_main = r.char_index == main_index;
        if (!party_add_record(w, &r, b + i * DS1_COMBAT_RECORD_SIZE, is_main))
            break;
        added++;
    }
    /* SAVE/6 holds the 71-byte character records, indexed by the combat
     * record's char_index (verified live: charrec[i]'s max HP/psp match
     * combat[i]'s current HP/psp). The sheet renderer reads the attack
     * rate in HALVES from charrec +0x2a (DSUN.EXE 0x72a77: char_index ->
     * *0x47 into the charrec pool, byte [bx+0x2a], then the "%d%s*%dD%d"
     * formatter prints n and an optional ".5"). The live cast reads 3 for
     * the leader (1.5), 3 for K'ratchek, 2 for Cermak and Cilla. */
    c = gff_find(darkrun, "SAVE", 6);
    if (c) {
        const uint8_t *cb = gff_file_bytes(darkrun) + c->location;
        size_t cn = c->length / DS1_CHAR_RECORD_SIZE;
        int k;
        for (k = 0; k < w->nparty; k++) {
            int idx = w->party[k].combat[4] | (w->party[k].combat[5] << 8);
            int halves;
            if ((size_t)idx >= cn)
                continue;
            halves = cb[idx * DS1_CHAR_RECORD_SIZE + DS1_CHAR_RATE];
            if (halves > 0) {
                w->party[k].attacks_num = (uint8_t)halves;
                w->party[k].attacks_den = 2;
            }
            apply_char_record(&w->party[k],
                              cb + idx * DS1_CHAR_RECORD_SIZE);
        }
    }
    /* the recorded main character may be missing from the combat block (or an
     * older save has no SAVE/45): fall back to the first member so exploration
     * still has an actor */
    if (gpl_world_main(w) == NULL && w->nparty > 0) {
        gpl_party_member *m = &w->party[0];
        if (gpl_world_find_object(w, m->object) == NULL)
            gpl_world_add_object(w, m->object, 0, 0, m->type);
        gpl_world_set_main(w, m->object);
    }
    return added;
}

int ds1_charsave_load(gff_file *charsave, gpl_world *w, int max_members)
{
    int i, n, added = 0;
    if (!charsave || !w || max_members < 0)
        return -1;
    n = gff_index_chunks(charsave);
    if (n < 0)
        return -1;
    for (i = 0; i < n && added < max_members; i++) {
        const gff_chunk *c = gff_chunk_at(charsave, i);
        const uint8_t *b;
        uint8_t rec[DS1_COMBAT_RECORD_SIZE];
        ds1_party_record r;
        if (!c || memcmp(c->kind, "CHAR", 4) != 0 ||
            c->length < 10 + DS1_COMBAT_RECORD_SIZE)
            continue;
        b = gff_file_bytes(charsave) + c->location + 10;
        memcpy(rec, b, sizeof(rec));
        wr16(rec + 4, added);
        wr16(rec + 6, DS1_PARTY_HANDLE_BASE - added);
        if (ds1_party_parse(rec, sizeof(rec), &r) != 1)
            continue;
        {
            size_t end = strlen(r.name);
            while (end > 0 && r.name[end - 1] == ' ')
                r.name[--end] = '\0';
        }
        if (!party_add_record(w, &r, rec, added == 0))
            break;
        {
            /* the same slot id names SPST/PSST/PSIN in the pool */
            gpl_party_member *m = &w->party[w->nparty - 1];
            const gff_chunk *sp = gff_find(charsave, "SPST", c->id);
            const gff_chunk *ps = gff_find(charsave, "PSST", c->id);
            const gff_chunk *pn = gff_find(charsave, "PSIN", c->id);
            /* the 71-byte character record follows the combat record and a
             * 10-byte sub-header: chunk + 10 + 58 + 10 */
            if (c->length >= 10 + DS1_COMBAT_RECORD_SIZE + 10 +
                                  DS1_CHAR_RECORD_SIZE)
                apply_char_record(m, gff_file_bytes(charsave) + c->location +
                                         10 + DS1_COMBAT_RECORD_SIZE + 10);
            if (sp && sp->length >= GPL_SPELL_SLOTS)
                memcpy(m->spell_known,
                       gff_file_bytes(charsave) + sp->location,
                       GPL_SPELL_SLOTS);
            if (ps && ps->length >= GPL_PSI_SLOTS)
                memcpy(m->psi_known,
                       gff_file_bytes(charsave) + ps->location,
                       GPL_PSI_SLOTS);
            if (pn && pn->length >= GPL_PSI_SPHERES)
                memcpy(m->psi_spheres,
                       gff_file_bytes(charsave) + pn->location,
                       GPL_PSI_SPHERES);
        }
        added++;
    }
    return added;
}

int ds1_party_cursor(gff_file *darkrun)
{
    const gff_chunk *c;
    const uint8_t *b;
    int v;
    if (!darkrun)
        return -1;
    c = gff_find(darkrun, "SAVE", DS1_CURSOR_CHUNK_ID);
    if (!c || c->length < 2)
        return -1;
    b = gff_file_bytes(darkrun) + c->location;
    v = b[0] | (b[1] << 8);
    if (v < 1 || v > DS1_CURSOR_MAX)
        return -1;
    return v - 1;
}

int ds1_party_fixture(gpl_world *w)
{
    static const struct {
        const char *name;
        int hp, ac;
        uint8_t stats[6];
        int psp; /* 0 = not recorded in the wiki's save decode */
    } members[] = {
        {"Gerakis", 54, 10, {18, 15, 22, 13, 15, 14}, 27},
        {"K'ratchek", 18, 9, {17, 16, 15, 10, 12, 8}, 0},
        {"Cermak", 45, 11, {16, 14, 17, 11, 13, 9}, 0},
        {"Cilla", 7, 8, {12, 18, 9, 16, 15, 17}, 0},
    };
    size_t i;
    int n = (int)(sizeof(members) / sizeof(members[0]));

    if (!w)
        return -1;
    for (i = 0; i < (size_t)n; i++) {
        gpl_party_member *m =
            gpl_world_add_party(w, DS1_PARTY_HANDLE_BASE - (int32_t)i, 0, 0,
                                members[i].hp);
        if (!m)
            break;
        snprintf(m->name, sizeof(m->name), "%s", members[i].name);
        if (i == 0)
            m->specialized = 1; /* the leader's "1.5*1D8+11" */
        m->ac = members[i].ac;
        m->max_hp = members[i].hp;
        m->psp = m->max_psp = members[i].psp;
        memcpy(m->stats, members[i].stats, sizeof(m->stats));
        /* the fixture is the live save's party: its icons are base-figure
         * indices (half-giant male, thri-kreen female, human male,
         * half-elf female) */
        {
            static const int fixture_figures[] = {8, 13, 0, 7};
            m->figure = fixture_figures[i];
        }
        /* the template pool's wild psionics: DETONATE (139), BALLISTIC
         * ATTACK (142), CONTROL BODY (143), INERTIAL BARRIER (144), MIND
         * BLANK (169); the byte value 0x08 marks a known power */
        {
            static const int psi[] = {0, 3, 4, 5, 30};
            size_t k;
            for (k = 0; k < sizeof(psi) / sizeof(psi[0]); k++)
                m->psi_known[psi[k]] = 0x08;
            m->psi_spheres[0] = 0x01;
            m->psi_spheres[GPL_PSI_SPHERES - 1] = 0xff;
        }
        /* synthesize the 58-byte combat record at the save-schema offsets so
         * party field reads resolve (names/docs: wiki/formats/saves.md; the
         * PSP is the one verified live: Gerakis 27) */
        {
            uint8_t *r = m->combat;
            memset(r, 0, GPL_COMBAT_RECORD_LEN);
            wr16(r + 0, members[i].hp);
            wr16(r + 2, members[i].psp);
            wr16(r + 4, (int)i);
            wr16(r + 6, DS1_PARTY_HANDLE_BASE - (int)i);
            wr16(r + 8, 9999);  /* ready item: none */
            wr16(r + 10, 9999); /* weapon: none */
            wr16(r + 12, 9999); /* pack: none */
            r[26] = (uint8_t)members[i].ac;
            memcpy(r + 34, members[i].stats, 6);
            strncpy((char *)r + 40, members[i].name, DS1_NAME_LEN - 1);
        }
        m->main = i == 0 ? 1 : 0;
    }
    if (w->nparty > 0) {
        gpl_party_member *m = gpl_world_main(w);
        if (!m) {
            m = &w->party[0];
            gpl_world_set_main(w, m->object);
        }
        if (gpl_world_find_object(w, m->object) == NULL)
            gpl_world_add_object(w, m->object, 0, 0, m->type);
    }
    return w->nparty;
}
