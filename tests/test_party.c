/* test_party.c — DS1 active party from DARKRUN.GFF (SAVE/5 combat records).
 *
 * The synthetic cases pin the record layout; the real-save case runs when
 * DARKSUN_SAVE names a save directory and the placeholder case when
 * DARKSUN_SL points at the game data. */
#include "engine/save.h"
#include "engine/rules.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void put_s16(uint8_t *b, int off, int v)
{
    b[off] = (uint8_t)(v & 0xff);
    b[off + 1] = (uint8_t)((v >> 8) & 0xff);
}

static void make_record(uint8_t *r, int hp, int psp, int char_index, int id,
                        const char *name)
{
    memset(r, 0, DS1_COMBAT_RECORD_SIZE);
    put_s16(r, 0, hp);
    put_s16(r, 2, psp);
    put_s16(r, 4, char_index);
    put_s16(r, 6, id);
    put_s16(r, 8, 9999);  /* ready item: none */
    put_s16(r, 10, 9999); /* weapon: none */
    put_s16(r, 12, 9999); /* pack: none */
    r[26] = 9;            /* ac */
    r[27] = 12;           /* move */
    r[34] = 18;           /* str */
    r[35] = 15;           /* dex */
    r[36] = 22;           /* con */
    r[37] = 13;           /* int */
    r[38] = 15;           /* wis */
    r[39] = 14;           /* cha */
    if (name)
        snprintf((char *)r + 40, DS1_NAME_LEN, "%s", name);
}

int main(void)
{
    uint8_t rec[DS1_COMBAT_RECORD_SIZE];
    ds1_party_record p;

    /* a party record decodes fully */
    make_record(rec, 34, 39, 0, -32000, "Gerakis");
    assert(ds1_party_parse(rec, sizeof(rec), &p) == 1);
    assert(p.id == -32000 && p.char_index == 0);
    assert(p.hp == 34 && p.psp == 39);
    assert(strcmp(p.name, "Gerakis") == 0);
    assert(p.stats[0] == 18 && p.stats[2] == 22 && p.stats[5] == 14);

    make_record(rec, 1, 52, 3, -32003, "Cilla");
    assert(ds1_party_parse(rec, sizeof(rec), &p) == 1);
    assert(p.id == -32003 && p.char_index == 3 && p.hp == 1);
    assert(strcmp(p.name, "Cilla") == 0);

    /* NPC records carry region handles and high slots */
    make_record(rec, 30, 0, 16, -90, "Arena Guard");
    assert(ds1_party_parse(rec, sizeof(rec), &p) == 0);
    make_record(rec, 35, 0, 14, -180, "Merzol");
    assert(ds1_party_parse(rec, sizeof(rec), &p) == 0);

    /* unused slots are zero */
    make_record(rec, 0, 0, 0, 0, NULL);
    assert(ds1_party_parse(rec, sizeof(rec), &p) == 0);

    /* a slot/handle mismatch is not a party member */
    make_record(rec, 34, 39, 1, -32000, "Wrong");
    assert(ds1_party_parse(rec, sizeof(rec), &p) == 0);
    make_record(rec, 34, 39, GPL_WORLD_MAX_PARTY, -32000 - 16, "TooHigh");
    assert(ds1_party_parse(rec, sizeof(rec), &p) == 0);

    /* dead or unnamed members are rejected */
    make_record(rec, 0, 39, 0, -32000, "Dead");
    assert(ds1_party_parse(rec, sizeof(rec), &p) == 0);
    make_record(rec, 34, 39, 0, -32000, NULL);
    assert(ds1_party_parse(rec, sizeof(rec), &p) == 0);

    /* short buffers and missing arguments fail */
    assert(ds1_party_parse(rec, DS1_COMBAT_RECORD_SIZE - 1, &p) == -1);
    assert(ds1_party_parse(NULL, sizeof(rec), &p) == -1);
    assert(ds1_party_parse(rec, sizeof(rec), NULL) == -1);

    /* non-printable name bytes are replaced, never overrun */
    make_record(rec, 34, 39, 0, -32000, "A\x01\x02" "B");
    assert(ds1_party_parse(rec, sizeof(rec), &p) == 1);
    assert(strcmp(p.name, "A??B") == 0);

    /* combat +24 is the base-figure index (race/gender appearance), not a
     * PORT id: 8 = half-giant male in the 14-entry figure set */
    make_record(rec, 34, 39, 0, -32000, "Face");
    rec[24] = 8;
    rec[25] = 0;
    assert(ds1_party_parse(rec, sizeof(rec), &p) == 1);
    assert(p.figure == 8);

    /* loaders reject bad arguments */
    assert(ds1_party_load(NULL, NULL) == -1);
    assert(ds1_party_main_index(NULL) == -1);

    /* the no-save fixture seeds four members and places the main character */
    {
        engine_arena *a = engine_arena_create(8 * 1024 * 1024);
        gpl_world *w;
        int n;
        assert(a);
        w = gpl_world_create(a, 16, 16);
        assert(w);
        n = ds1_party_fixture(w);
        assert(n == 4 && w->nparty == 4);
        assert(strcmp(w->party[0].name, "Gerakis") == 0);
        assert(w->party[0].object == DS1_PARTY_HANDLE_BASE);
        /* the fixture uses the live save's figure indices (half-giant male,
         * thri-kreen female, human male, half-elf female) */
        assert(w->party[0].figure == 8);
        assert(w->party[1].figure == 13);
        assert(w->party[2].figure == 0);
        assert(w->party[3].figure == 7);
        assert(w->party[0].psi_known[0] == 0x08);
        assert(w->party[0].psi_known[30] == 0x08);
        /* the synthesized 58-byte combat record: fields the scripts read
         * resolve through the decoded type-2 map (dsun_field_read) */
        {
            const uint8_t *r = w->party[0].combat;
            assert((r[0] | (r[1] << 8)) == 54);        /* hp */
            assert((r[2] | (r[3] << 8)) == 27);        /* psp (verified) */
            assert((int16_t)(r[6] | (r[7] << 8)) == -32000); /* handle */
            assert((r[8] | (r[9] << 8)) == 9999);      /* ready: none */
            assert((r[12] | (r[13] << 8)) == 9999);    /* pack: none */
            assert(r[26] == 10);                       /* ac */
            assert(memcmp(r + 34, w->party[0].stats, 6) == 0);
            assert(strcmp((const char *)r + 40, "Gerakis") == 0);
        }
        assert(w->party[3].object == DS1_PARTY_HANDLE_BASE - 3);
        {
            gpl_party_member *mainp = gpl_world_main(w);
            assert(mainp == &w->party[0]);
            assert(gpl_world_find_object(w, mainp->object) != NULL);
        }
        assert(ds1_party_fixture(NULL) == -1);
        engine_arena_destroy(a);
    }

    /* the placeholder DARKRUN.GFF (no SAVE/5) yields no party */
    {
        const char *sl = getenv("DARKSUN_SL");
        if (sl) {
            char path[512];
            engine_arena *a;
            gff_file *f;
            gpl_world *w;
            snprintf(path, sizeof(path), "%s/DARKRUN.GFF", sl);
            a = engine_arena_create(32 * 1024 * 1024);
            assert(a);
            f = gff_open(a, path);
            if (f && gff_index_chunks(f) >= 0) {
                w = gpl_world_create(a, 16, 16);
                assert(w);
                assert(ds1_party_load(f, w) == 0);
                assert(w->nparty == 0);
                assert(ds1_party_main_index(f) == -1); /* no SAVE/45 */
            }
        }
    }

    {
        const char *sl = getenv("DARKSUN_SL");
        if (sl) {
            char path[512];
            engine_arena *a;
            gff_file *f;
            gpl_world *w;
            snprintf(path, sizeof(path), "%s/CHARSAVE.GFF", sl);
            a = engine_arena_create(32 * 1024 * 1024);
            assert(a);
            f = gff_open(a, path);
            if (f && gff_index_chunks(f) >= 0) {
                w = gpl_world_create(a, 16, 16);
                assert(w);
                assert(ds1_charsave_load(f, w, 4) == 4);
                assert(w->nparty == 4);
                assert(strcmp(w->party[0].name, "Garn") == 0);
                assert(strcmp(w->party[1].name, "Aticus") == 0);
                assert(strcmp(w->party[2].name, "Seneca") == 0);
                assert(strcmp(w->party[3].name, "Deestan") == 0);
                /* the pool's race/gender figures: Garn/Aticus/Deestan are
                 * human males (0), Seneca a human female (1) */
                assert(w->party[0].figure == 0);
                assert(w->party[1].figure == 0);
                assert(w->party[2].figure == 1);
                assert(w->party[3].figure == 0);
                /* the pool's wild psionics: five known powers, no spells */
                assert(w->party[0].psi_known[0] == 0x08);
                assert(w->party[0].psi_known[3] == 0x08);
                assert(w->party[0].psi_known[4] == 0x08);
                assert(w->party[0].psi_known[5] == 0x08);
                assert(w->party[0].psi_known[30] == 0x08);
                assert(w->party[0].psi_known[1] == 0);
                assert(w->party[0].spell_known[0] == 0);
                assert(w->party[0].psi_spheres[0] == 0x01);
                assert(w->party[0].object == DS1_PARTY_HANDLE_BASE);
                assert(w->party[3].object == DS1_PARTY_HANDLE_BASE - 3);
                assert(w->party[0].hp == 27);
                assert((w->party[0].combat[2] |
                        (w->party[0].combat[3] << 8)) == 27);
                assert(gpl_world_main(w) == &w->party[0]);
                assert(gpl_world_find_object(w, w->party[0].object) != NULL);
                assert(ds1_charsave_load(f, NULL, 4) == -1);
            }
            engine_arena_destroy(a);
        }
    }

    /* a live save loads its party */
    {
        const char *dir = getenv("DARKSUN_SAVE");
        if (!dir) {
            printf("test_party: OK (synthetic; DARKSUN_SAVE unset)\n");
            return 0;
        }
        {
            char path[512];
            engine_arena *a;
            gff_file *f;
            gpl_world *w;
            int n, main_index;
            snprintf(path, sizeof(path), "%s/DARKRUN.GFF", dir);
            a = engine_arena_create(64 * 1024 * 1024);
            assert(a);
            f = gff_open(a, path);
            if (!f || gff_index_chunks(f) < 0) {
                printf("test_party: SKIP (cannot read %s)\n", path);
                return 0;
            }
            w = gpl_world_create(a, 112, 112);
            assert(w);
            main_index = ds1_party_main_index(f);
            assert(main_index >= 0);
            n = ds1_party_load(f, w);
            assert(n > 0);
            assert(n == w->nparty);
            assert(n <= GPL_WORLD_MAX_PARTY);
            /* handles are in the party range; outside combat only the main
             * character is placed on the map */
            {
                int placed = 0;
                gpl_party_member *mainp;
                for (int i = 0; i < w->nparty; i++) {
                    int32_t id = w->party[i].object;
                    assert(id <= DS1_PARTY_HANDLE_BASE);
                    assert(id > DS1_PARTY_HANDLE_BASE - GPL_WORLD_MAX_PARTY);
                    placed += gpl_world_find_object(w, id) != NULL;
                }
                assert(placed == 1);
                mainp = gpl_world_main(w);
                assert(mainp != NULL);
                /* SAVE/45 selects the main character's party slot */
                assert(mainp->object == DS1_PARTY_HANDLE_BASE - main_index);
                assert(mainp->name[0] != '\0');
                /* the leader's sheet prints 1.5*1D8+11: the loader marks
                 * it weapon-specialized and the rules turn that into 3/2
                 * (ds_rules_attacks), so the member itself carries no
                 * explicit rate */
                assert(mainp->specialized == 1);
                assert(mainp->attacks_num == 0 && mainp->attacks_den == 0);
                assert(ds_rules_attacks((ds_rules_group)mainp->group,
                                        mainp->level ? mainp->level : 1,
                                        mainp->specialized) == 3);
                assert(gpl_world_find_object(w, mainp->object) != NULL);
                /* combat gives every member a position */
                assert(gpl_world_combat_place(w) == n - 1);
                for (int i = 0; i < w->nparty; i++)
                    assert(gpl_world_find_object(w, w->party[i].object) != NULL);
                assert(gpl_world_combat_place(w) == 0); /* idempotent */
            }
            printf("test_party: OK (%d live members)\n", n);
        }
        return 0;
    }
}
