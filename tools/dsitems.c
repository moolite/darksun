/* tools/dsitems.c — print the DS1 party inventory from a save.
 *
 * The decode is engine/src/save/items.c: SAVE/3 handle table, SAVE/7 item
 * instances, plus IT1R/NAME from GPLDATA.GFF when available. See
 * wiki/formats/saves.md and wiki/formats/objects.md.
 *
 *   dsitems SAVEDIR [--tables GPLDATA.GFF] [--all] [--dump]
 *
 * Without --tables the tool looks for GPLDATA.GFF next to DARKRUN.GFF.
 */
#include "engine/items.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *slot_name(int slot)
{
    switch (slot) {
    case 0: return "arm";
    case 1: return "ammo";
    case 2: return "missile";
    case 3: return "hand0";
    case 4: return "finger0";
    case 5: return "waist";
    case 6: return "legs";
    case 7: return "head";
    case 8: return "neck";
    case 9: return "chest";
    case 10: return "hand1";
    case 11: return "finger1";
    case 12: return "cloak";
    case 13: return "foot";
    case 255: return "loose";
    default:
        if (slot >= DS1_SLOT_PACK0 && slot <= DS1_SLOT_PACK_LAST)
            return "pack";
        return "?";
    }
}

static void print_item(const ds1_items *it, const ds1_item *item, int index,
                       int dump);

static void print_holds(const ds1_items *it, const ds1_item *item, int dump)
{
    ds1_item_chain contents;
    if (!dump || ds1_items_container(it, item, &contents) <= 0)
        return;
    printf("        holds:\n");
    for (int q = 0; q < contents.count; q++)
        print_item(it, &it->item[contents.index[q]], contents.index[q], 0);
}

static void print_item(const ds1_items *it, const ds1_item *item, int index,
                       int dump)
{
    const ds1_item1r *s = ds1_items_stats(it, item);
    const char *name = ds1_items_name(it, item);

    printf("    [%3d] %-20s slot=%-7s", index,
           name[0] ? name : "(unnamed)", slot_name(item->slot));
    if (item->quantity > 1)
        printf(" x%-3u", item->quantity);
    else
        printf("     ");
    if (item->value != 9999)
        printf(" value=%-5u", item->value);
    else
        printf("            ");
    if (item->enchant)
        printf(" +%u", item->enchant);
    if (s) {
        if (s->dice)
            printf(" %dx%dd%d%+d", s->attacks, s->dice, s->sides, s->bonus);
        if (s->base_ac)
            printf(" ac+%d", s->base_ac);
        if (s->weight)
            printf(" wt=%u.%u", s->weight / 10, s->weight % 10);
    }
    if (item->charges)
        printf(" charges=%u", item->charges);
    printf(" (id %d, it1r %d)\n", item->id, item->item_index);
    print_holds(it, item, dump);
}

int main(int argc, char **argv)
{
    const char *dir = NULL, *tables = NULL;
    int all = 0, dump = 0;
    char save_path[1024], table_path[1024];
    engine_arena *arena;
    gff_file *save, *data = NULL;
    static ds1_items items;
    const gff_chunk *ch;
    const uint8_t *b;
    size_t i, members = 0;

    for (int k = 1; k < argc; k++) {
        if (!strcmp(argv[k], "--all"))
            all = 1;
        else if (!strcmp(argv[k], "--dump"))
            dump = 1;
        else if (!strcmp(argv[k], "--tables") && k + 1 < argc)
            tables = argv[++k];
        else if (!strcmp(argv[k], "--help") || !strcmp(argv[k], "-h")) {
            printf("usage: dsitems SAVEDIR [--tables GPLDATA.GFF] "
                   "[--all] [--dump]\n");
            return 0;
        } else if (!dir)
            dir = argv[k];
        else {
            fprintf(stderr, "dsitems: unexpected argument '%s'\n", argv[k]);
            return 2;
        }
    }
    if (!dir) {
        fprintf(stderr, "usage: dsitems SAVEDIR [--tables GPLDATA.GFF] "
                        "[--all] [--dump]\n");
        return 2;
    }
    snprintf(save_path, sizeof(save_path), "%s/DARKRUN.GFF", dir);
    if (!tables) {
        snprintf(table_path, sizeof(table_path), "%s/GPLDATA.GFF", dir);
        tables = table_path;
    }

    arena = engine_arena_create(64 * 1024 * 1024);
    if (!arena) {
        fprintf(stderr, "dsitems: out of memory\n");
        return 1;
    }
    save = gff_open(arena, save_path);
    if (!save || gff_index_chunks(save) < 0) {
        fprintf(stderr, "dsitems: cannot read %s\n", save_path);
        engine_arena_destroy(arena);
        return 1;
    }
    data = gff_open(arena, tables);
    if (data && gff_index_chunks(data) < 0)
        data = NULL;

    {
        int layers = ds1_items_load(save, data, &items);
        printf("%s: %d layer(s), %d items, %d handles, %d IT1R, %d names\n",
               save_path, layers, items.nitems, items.nhandles,
               items.nit1r, items.nnames);
        if (!items.loaded_save) {
            printf("  no SAVE/3 + SAVE/7 (placeholder save)\n");
            engine_arena_destroy(arena);
            return 0;
        }
    }

    ch = gff_find(save, "SAVE", DS1_CHUNK_COMBAT);
    if (!ch) {
        printf("  no SAVE/5 combat block\n");
        engine_arena_destroy(arena);
        return 0;
    }
    b = gff_file_bytes(save) + ch->location;
    for (i = 0; i < ch->length / 58; i++) {
        const uint8_t *rec = b + i * 58;
        int16_t id = (int16_t)(rec[6] | (rec[7] << 8));
        int ci = (int16_t)(rec[4] | (rec[5] << 8));
        ds1_item_chain inv[DS1_CHAIN_COUNT];

        if (id != -32000 - ci || !rec[40])
            continue;
        members++;
        printf("\n%-12s hp=%-3d ac=%d", (const char *)rec + 40,
               (int16_t)(rec[0] | (rec[1] << 8)),
               ds1_party_ac(&items, rec));
        if (items.nit1r)
            printf(" (base %d)", (int8_t)rec[26]);
        printf("\n");
        ds1_party_inventory(&items, rec, inv);
        for (int k = 0; k < DS1_CHAIN_COUNT; k++) {
            static const char *labels[DS1_CHAIN_COUNT] = {
                "worn", "weapons", "pack"
            };
            printf("  %-8s", labels[k]);
            if (!inv[k].count) {
                printf(" -\n");
                continue;
            }
            printf("\n");
            for (int j = 0; j < inv[k].count; j++) {
                print_item(&items, &items.item[inv[k].index[j]],
                           inv[k].index[j], dump);
            }
        }
    }
    if (!members)
        printf("  (no live party records)\n");
    printf("\n%d live member(s)\n", (int)members);

    if (all) {
        printf("\n--- all live pool records ---\n");
        for (int k = 0; k < items.nitems; k++)
            if (items.item[k].id)
                print_item(&items, &items.item[k], k, dump);
    }
    engine_arena_destroy(arena);
    return members ? 0 : 1;
}
