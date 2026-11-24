/* test_items.c — DS1 item instances, handle table and IT1R/NAME tables.
 *
 * Synthetic cases pin the record layouts and the chain walk; the real-save
 * and real-table cases run when DARKSUN_SAVE / DARKSUN_SL are set. */
#include "engine/items.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void put16(uint8_t *b, int off, unsigned v)
{
    b[off] = (uint8_t)(v & 0xff);
    b[off + 1] = (uint8_t)((v >> 8) & 0xff);
}

static void make_item(uint8_t *r, int id, int qty, int next, int value,
                      int contents, int item_index, int icon, int charges,
                      int special, int slot, int name_idx, int bonus,
                      int enchant)
{
    memset(r, 0, DS1_ITEM_RECORD_SIZE);
    put16(r, 0, (unsigned)id);
    put16(r, 2, (unsigned)qty);
    put16(r, 4, (unsigned)next);
    put16(r, 6, (unsigned)value);
    put16(r, 8, (unsigned)contents);
    put16(r, 10, (unsigned)item_index);
    put16(r, 12, (unsigned)icon);
    r[14] = (uint8_t)charges;
    r[15] = (uint8_t)qty;
    r[16] = (uint8_t)special;
    r[17] = (uint8_t)slot;
    r[18] = (uint8_t)name_idx;
    r[19] = (uint8_t)(int8_t)bonus;
    r[20] = (uint8_t)enchant;
}

static void set_handle(ds1_items *it, int handle, int type, int index)
{
    it->handle[handle].type = (uint8_t)type;
    it->handle[handle].index = (uint16_t)index;
    if (handle >= it->nhandles)
        it->nhandles = handle + 1;
}

int main(void)
{
    uint8_t rec[DS1_ITEM_RECORD_SIZE], base[DS1_ITEM1R_RECORD_SIZE];
    ds1_item item;
    ds1_item1r stats;
    static ds1_items it;
    ds1_item_chain chain;
    ds1_item_chain inv[DS1_CHAIN_COUNT];
    uint8_t combat[58];

    /* --- instance record -------------------------------------------------- */
    memset(rec, 0, sizeof(rec));
    assert(ds1_item_parse(rec, sizeof(rec), &item) == 0);
    assert(item.id == 0);

    make_item(rec, -1022, 3, 44, 10, 7, 6, 2382, 2, 4, 9, 7, 39, 1);
    assert(ds1_item_parse(rec, sizeof(rec), &item) == 1);
    assert(item.id == -1022);
    assert(item.quantity == 3);
    assert(item.next == 44);
    assert(item.value == 10);
    assert(item.contents == 7);
    assert(item.item_index == 6);
    assert(item.icon == 2382);
    assert(item.charges == 2);
    assert(item.quantity_mirror == 3);
    assert(item.special == 4);
    assert(item.slot == DS1_SLOT_CHEST);
    assert(item.name_idx == 7);
    assert(item.bonus == 39);
    assert(item.enchant == 1);

    /* 9999 sentinels come back as-is; negative ids stay negative */
    make_item(rec, -1015, 0, 9999, 1, 9999, 64, 0, 0, 4, 255, 0, 0, 0);
    assert(ds1_item_parse(rec, sizeof(rec), &item) == 1);
    assert(item.id == -1015 && item.next == 9999 && item.contents == 9999);
    assert(item.slot == DS1_SLOT_NONE);

    assert(ds1_item_parse(rec, DS1_ITEM_RECORD_SIZE - 1, &item) == -1);
    assert(ds1_item_parse(NULL, sizeof(rec), &item) == -1);
    assert(ds1_item_parse(rec, sizeof(rec), NULL) == -1);

    /* --- IT1R row -------------------------------------------------------- */
    memset(base, 0, sizeof(base));
    put16(base, 0, 0x0002);  /* missile */
    put16(base, 2, 0x0008);  /* blunt */
    put16(base, 4, 5);       /* 0.5 lb */
    base[6] = 50;            /* breakage */
    base[8] = 133;           /* material */
    base[9] = 12;            /* missile weapon */
    base[10] = 16;
    base[11] = 2;            /* 2 attacks */
    base[12] = 4;            /* sides */
    base[13] = 1;            /* dice */
    base[14] = 1;            /* bonus */
    base[15] = 0x40;         /* two-handed */
    put16(base, 16, 7929);
    base[18] = 1;            /* base AC */
    assert(ds1_item1r_parse(base, sizeof(base), &stats) == 1);
    assert(stats.class_bits == 2 && stats.damage_type == 8);
    assert(stats.weight == 5 && stats.breakage == 50);
    assert(stats.material == 133 && stats.placement == 12);
    assert(stats.range == 16 && stats.attacks == 2);
    assert(stats.sides == 4 && stats.dice == 1);
    assert(stats.bonus == 1 && stats.flags == 0x40);
    assert(stats.legal_class == 7929 && stats.base_ac == 1);
    assert(ds1_item1r_parse(base, DS1_ITEM1R_RECORD_SIZE - 1, &stats) == -1);
    assert(ds1_item1r_parse(NULL, sizeof(base), &stats) == -1);
    assert(ds1_item1r_parse(base, sizeof(base), NULL) == -1);

    /* --- handle table + chains ------------------------------------------- */
    memset(&it, 0, sizeof(it));
    it.nitems = 8;
    it.nit1r = 3;
    /* 0 bag holding 4; 1 sling -> 2 long sword; 3 chest armor; 4 club */
    make_item(rec, -1571, 0, 9999, 1, 10, 0, 0, 0, 6, 255, 0, 0, 0);
    ds1_item_parse(rec, sizeof(rec), &it.item[0]);
    make_item(rec, -1015, 0, 2, 1, 9999, 1, 0, 0, 4, 2, 1, 0, 0);
    ds1_item_parse(rec, sizeof(rec), &it.item[1]);
    make_item(rec, -1012, 0, 9999, 45, 9999, 2, 0, 0, 4, 3, 2, 0, 0);
    ds1_item_parse(rec, sizeof(rec), &it.item[2]);
    make_item(rec, -1022, 0, 9999, 10, 9999, 0, 0, 0, 4, 9, 3, 0, 0);
    ds1_item_parse(rec, sizeof(rec), &it.item[3]);
    make_item(rec, -1185, 0, 9999, 1, 9999, 1, 0, 0, 4, 14, 4, 0, 0);
    ds1_item_parse(rec, sizeof(rec), &it.item[4]);

    it.it1r[0].base_ac = 1;   /* chest armor */
    it.it1r[1].attacks = 2;
    it.it1r[1].sides = 4;
    it.it1r[1].dice = 1;
    it.it1r[2].attacks = 1;
    it.it1r[2].sides = 8;
    it.it1r[2].dice = 1;

    snprintf(it.name[0], DS1_ITEM_NAME_LEN, "Bag");
    snprintf(it.name[1], DS1_ITEM_NAME_LEN, "Sling");
    snprintf(it.name[2], DS1_ITEM_NAME_LEN, "Long Sword");
    snprintf(it.name[3], DS1_ITEM_NAME_LEN, "Chest Armor");
    snprintf(it.name[4], DS1_ITEM_NAME_LEN, "Club");
    it.nnames = 5;

    set_handle(&it, 5, DS1_OBJ_ITEM, 1);  /* weapons: sling -> long sword */
    set_handle(&it, 6, DS1_OBJ_ITEM, 3);  /* worn: chest armor */
    set_handle(&it, 7, DS1_OBJ_ITEM, 4);  /* pack: club */
    set_handle(&it, 10, DS1_OBJ_ITEM, 4); /* bag contents */
    set_handle(&it, 11, DS1_OBJ_COMBAT, 0);
    set_handle(&it, 12, DS1_OBJ_ITEM1R, 2);

    assert(ds1_items_resolve(&it, 5) == &it.item[1]);
    assert(ds1_items_resolve(&it, DS1_HANDLE_NONE) == NULL);
    assert(ds1_items_resolve(&it, 11) == NULL);  /* combat handle */
    assert(ds1_items_resolve(&it, 12) == NULL);  /* IT1R template */
    assert(ds1_items_resolve(&it, 6) == &it.item[3]);
    {
        uint8_t type;
        int index;
        assert(ds1_items_target(&it, 11, &type, &index) == 1);
        assert(type == DS1_OBJ_COMBAT && index == 0);
        assert(ds1_items_target(&it, 12, &type, &index) == 1);
        assert(type == DS1_OBJ_ITEM1R && index == 2);
    }

    assert(ds1_items_chain(&it, 5, &chain) == 2);
    assert(chain.index[0] == 1 && chain.index[1] == 2);
    assert(ds1_items_chain(&it, 6, &chain) == 1 && chain.index[0] == 3);
    assert(ds1_items_chain(&it, DS1_HANDLE_NONE, &chain) == 0);
    assert(ds1_items_chain(&it, 11, &chain) == 0);

    assert(ds1_items_container(&it, &it.item[0], &chain) == 1);
    assert(chain.index[0] == 4);
    assert(ds1_items_container(&it, &it.item[1], &chain) == 0);
    assert(ds1_items_container(NULL, &it.item[0], &chain) == -1);

    assert(strcmp(ds1_items_name(&it, &it.item[2]), "Long Sword") == 0);
    it.item[5].name_idx = 250;
    assert(strcmp(ds1_items_name(&it, &it.item[5]), "") == 0);
    assert(ds1_items_stats(&it, &it.item[2]) == &it.it1r[2]);
    assert(ds1_items_stats(&it, &it.item[0]) == &it.it1r[0]);

    /* three chains off one combat record */
    memset(combat, 0, sizeof(combat));
    put16(combat, DS1_COMBAT_WORN, 6);
    put16(combat, DS1_COMBAT_WEAPONS, 5);
    put16(combat, DS1_COMBAT_PACK, 7);
    combat[26] = 9;
    assert(ds1_party_inventory(&it, combat, inv) == 3);
    assert(inv[DS1_CHAIN_WORN].count == 1);
    assert(inv[DS1_CHAIN_WEAPONS].count == 2);
    assert(inv[DS1_CHAIN_PACK].count == 1);
    assert(ds1_party_inventory(NULL, combat, inv) == -1);

    /* sheet AC = base - worn base AC (Gerakis: 9 - 1 = 8) */
    assert(ds1_items_worn_ac(&it, 6) == 1);
    assert(ds1_party_ac(&it, combat) == 8);
    assert(ds1_party_ac(NULL, combat) == -1);

    /* corrupt links stop instead of walking off the pool */
    it.item[1].next = 7; /* empty slot */
    assert(ds1_items_chain(&it, 5, &chain) == 1);
    it.item[1].next = (int16_t)(DS1_ITEM_POOL_MAX + 3);
    assert(ds1_items_chain(&it, 5, &chain) == 1);
    it.item[1].next = 1; /* self-cycle is capped */
    assert(ds1_items_chain(&it, 5, &chain) == DS1_ITEM_CHAIN_MAX);

    /* --- real tables (GPLDATA.GFF) --------------------------------------- */
    {
        const char *dir = getenv("DARKSUN_SL");
        if (dir) {
            char path[512];
            engine_arena *a = engine_arena_create(64 * 1024 * 1024);
            gff_file *f;
            static ds1_items tables;
            snprintf(path, sizeof(path), "%s/GPLDATA.GFF", dir);
            assert(a);
            f = gff_open(a, path);
            if (f && gff_index_chunks(f) >= 0) {
                memset(&tables, 0, sizeof(tables));
                assert(ds1_items_load_tables(f, &tables) == 1);
                assert(tables.nit1r == DS1_ITEM1R_MAX);
                assert(tables.nnames == DS1_NAME_MAX);
                assert(strcmp(tables.name[0], "Sling") == 0);
                assert(strcmp(tables.name[7], "Chest Armor") == 0);
                /* the sling row: missile, 0.5 lb, 2 attacks, 1d4 */
                assert(tables.it1r[64].class_bits == 0x0002);
                assert(tables.it1r[64].weight == 5);
                assert(tables.it1r[64].attacks == 2);
                assert(tables.it1r[64].dice == 1);
                assert(tables.it1r[64].sides == 4);
                assert(tables.name[0][0] != '\0');
            }
            engine_arena_destroy(a);
        }
    }

    /* --- real save (DARKRUN.GFF) ----------------------------------------- */
    {
        const char *dir = getenv("DARKSUN_SAVE");
        if (!dir) {
            printf("test_items: OK (synthetic; DARKSUN_SAVE unset)\n");
            return 0;
        }
        {
            char path[512];
            engine_arena *a = engine_arena_create(64 * 1024 * 1024);
            gff_file *f;
            const gff_chunk *c5;
            const uint8_t *b;
            static ds1_items save;
            int members;

            snprintf(path, sizeof(path), "%s/DARKRUN.GFF", dir);
            assert(a);
            f = gff_open(a, path);
            if (!f || gff_index_chunks(f) < 0) {
                printf("test_items: SKIP (cannot read %s)\n", path);
                return 0;
            }
            memset(&save, 0, sizeof(save));
            assert(ds1_items_load_save(f, &save) == 1);
            assert(save.nitems == DS1_ITEM_POOL_MAX);
            assert(save.nhandles == DS1_HANDLE_MAX);

            c5 = gff_find(f, "SAVE", DS1_CHUNK_COMBAT);
            assert(c5 && c5->length >= 58);
            b = gff_file_bytes(f) + c5->location;
            members = 0;
            for (size_t i = 0; i < c5->length / 58; i++) {
                const uint8_t *rec58 = b + i * 58;
                int16_t id = (int16_t)(rec58[6] | (rec58[7] << 8));
                int ci = (int16_t)(rec58[4] | (rec58[5] << 8));
                if (id != -32000 - ci || rec58[40] == 0)
                    continue;
                members++;
                assert(ds1_party_inventory(&save, rec58, inv) >= 0);
                for (int k = 0; k < DS1_CHAIN_COUNT; k++) {
                    for (int j = 0; j < inv[k].count; j++) {
                        const ds1_item *item = &save.item[inv[k].index[j]];
                        ds1_item_chain cc;
                        assert(item->id != 0);
                        /* every carried record has a name index */
                        assert(item->name_idx < DS1_NAME_MAX);
                        /* container links resolve to live records */
                        assert(ds1_items_container(&save, item, &cc) >= 0);
                        for (int q = 0; q < cc.count; q++)
                            assert(save.item[cc.index[q]].id != 0);
                    }
                }
                if (inv[DS1_CHAIN_WEAPONS].count) {
                    const ds1_item *first =
                        &save.item[inv[DS1_CHAIN_WEAPONS].index[0]];
                    /* the first readied weapon is a missile or hand weapon */
                    assert(first->slot <= DS1_SLOT_HAND1 ||
                           first->slot == DS1_SLOT_NONE);
                }
            }
            assert(members > 0);
            printf("test_items: OK (%d live members, %d items)\n",
                   members, save.nitems);
        }
        return 0;
    }
}
