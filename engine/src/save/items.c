/* engine/src/save/items.c — DS1 item instances, handle table, IT1R/NAME.
 * See engine/items.h for the three-layer model. */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#include "engine/items.h"

#include <string.h>

static int32_t rd_s16(const uint8_t *b)
{
    return (int16_t)((uint32_t)b[0] | ((uint32_t)b[1] << 8));
}

static uint32_t rd_u16(const uint8_t *b)
{
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8);
}

int ds1_item_parse(const uint8_t *rec, size_t len, ds1_item *out)
{
    if (!rec || !out || len < DS1_ITEM_RECORD_SIZE)
        return -1;
    if (rd_s16(rec + 0) == 0) {
        memset(out, 0, sizeof(*out));
        return 0;
    }
    memset(out, 0, sizeof(*out));
    out->id = (int16_t)rd_s16(rec + 0);
    out->quantity = (uint16_t)rd_u16(rec + 2);
    out->next = (int16_t)rd_s16(rec + 4);
    out->value = (uint16_t)rd_u16(rec + 6);
    out->contents = (int16_t)rd_s16(rec + 8);
    out->item_index = (int16_t)rd_s16(rec + 10);
    out->icon = (int16_t)rd_s16(rec + 12);
    out->charges = rec[14];
    out->quantity_mirror = rec[15];
    out->special = rec[16];
    out->slot = rec[17];
    out->name_idx = rec[18];
    out->bonus = (int8_t)rec[19];
    out->enchant = rec[20];
    return 1;
}

int ds1_item1r_parse(const uint8_t *rec, size_t len, ds1_item1r *out)
{
    if (!rec || !out || len < DS1_ITEM1R_RECORD_SIZE)
        return -1;
    memset(out, 0, sizeof(*out));
    out->class_bits = (uint16_t)rd_u16(rec + 0);
    out->damage_type = (uint16_t)rd_u16(rec + 2);
    out->weight = (uint16_t)rd_u16(rec + 4);
    out->breakage = rec[6];
    out->material = rec[8];
    out->placement = rec[9];
    out->range = rec[10];
    out->attacks = rec[11];
    out->sides = rec[12];
    out->dice = rec[13];
    out->bonus = (int8_t)rec[14];
    /* +0xf flags (rec[15]). fn_79bf9's 0x79c46 tests a 0x04 bit of the
     * arg5 record's +0x4 word (unwired) and 0x79c7d a 0x10 bit of byte +0
     * of that record, which fn_78c1a fills from the readied weapon's class
     * word (IT1R +0) - so that rung is class_bits bit 4, not this flags
     * byte. `swing_flags` is kept as a shadow of flags for existing
     * callers. */
    out->flags = rec[15];
    out->swing_flags = rec[15];
    out->legal_class = (uint16_t)rd_u16(rec + 16);
    out->base_ac = (int8_t)rec[18];
    return 1;
}

int ds1_items_load_save(gff_file *darkrun, ds1_items *out)
{
    const gff_chunk *ch;
    const uint8_t *b;
    size_t n, i;

    if (!darkrun || !out)
        return -1;
    out->nitems = 0;
    out->nhandles = 0;
    out->loaded_save = 0;

    ch = gff_find(darkrun, "SAVE", DS1_CHUNK_HANDLES);
    if (ch && ch->length >= 3) {
        b = gff_file_bytes(darkrun) + ch->location;
        n = ch->length / 3;
        if (n > DS1_HANDLE_MAX)
            n = DS1_HANDLE_MAX;
        for (i = 0; i < n; i++) {
            out->handle[i].type = b[i * 3];
            out->handle[i].index = (uint16_t)rd_u16(b + i * 3 + 1);
        }
        out->nhandles = (int)n;
    }

    ch = gff_find(darkrun, "SAVE", DS1_CHUNK_ITEMS);
    if (ch && ch->length >= DS1_ITEM_RECORD_SIZE) {
        b = gff_file_bytes(darkrun) + ch->location;
        n = ch->length / DS1_ITEM_RECORD_SIZE;
        if (n > DS1_ITEM_POOL_MAX)
            n = DS1_ITEM_POOL_MAX;
        for (i = 0; i < n; i++)
            (void)ds1_item_parse(b + i * DS1_ITEM_RECORD_SIZE,
                                 DS1_ITEM_RECORD_SIZE, &out->item[i]);
        out->nitems = (int)n;
    }

    if (!out->nitems && !out->nhandles)
        return 0;
    out->loaded_save = 1;
    return 1;
}

int ds1_items_load_tables(gff_file *gpldata, ds1_items *out)
{
    const gff_chunk *ch;
    const uint8_t *b;
    size_t n, i;

    if (!gpldata || !out)
        return -1;
    out->nit1r = 0;
    out->nnames = 0;
    out->loaded_tables = 0;

    ch = gff_find(gpldata, "IT1R", 1);
    if (ch && ch->length >= DS1_ITEM1R_RECORD_SIZE) {
        b = gff_file_bytes(gpldata) + ch->location;
        n = ch->length / DS1_ITEM1R_RECORD_SIZE;
        if (n > DS1_ITEM1R_MAX)
            n = DS1_ITEM1R_MAX;
        for (i = 0; i < n; i++)
            (void)ds1_item1r_parse(b + i * DS1_ITEM1R_RECORD_SIZE,
                                   DS1_ITEM1R_RECORD_SIZE, &out->it1r[i]);
        out->nit1r = (int)n;
    }

    ch = gff_find(gpldata, "NAME", 1);
    if (ch && ch->length >= DS1_NAME_RECORD_SIZE) {
        b = gff_file_bytes(gpldata) + ch->location;
        n = ch->length / DS1_NAME_RECORD_SIZE;
        if (n > DS1_NAME_MAX)
            n = DS1_NAME_MAX;
        for (i = 0; i < n; i++) {
            size_t k;
            for (k = 0; k + 1 < DS1_ITEM_NAME_LEN; k++) {
                unsigned char c = b[i * DS1_NAME_RECORD_SIZE + k];
                if (!c)
                    break;
                out->name[i][k] = (c >= 32 && c < 127) ? (char)c : '?';
            }
            out->name[i][k] = '\0';
        }
        out->nnames = (int)n;
    }

    if (!out->nit1r && !out->nnames)
        return 0;
    out->loaded_tables = 1;
    return 1;
}

int ds1_items_load(gff_file *darkrun, gff_file *gpldata, ds1_items *out)
{
    int layers = 0;

    if (!darkrun || !out)
        return -1;
    memset(out, 0, sizeof(*out));
    if (ds1_items_load_save(darkrun, out) == 1)
        layers++;
    if (gpldata && ds1_items_load_tables(gpldata, out) == 1)
        layers++;
    return layers;
}

int ds1_items_target(const ds1_items *it, int handle, uint8_t *type,
                     int *index)
{
    const ds1_handle *h;

    if (!it || !it->nhandles || handle < 0 || handle >= DS1_HANDLE_MAX ||
        handle == DS1_HANDLE_NONE || handle >= it->nhandles)
        return 0;
    h = &it->handle[handle];
    if (type)
        *type = h->type;
    if (index)
        *index = (int)h->index;
    return 1;
}

const ds1_item *ds1_items_resolve(const ds1_items *it, int handle)
{
    uint8_t type;
    int index;

    if (!ds1_items_target(it, handle, &type, &index))
        return NULL;
    if (type != DS1_OBJ_ITEM || index < 0 || index >= it->nitems)
        return NULL;
    if (it->item[index].id == 0)
        return NULL;
    return &it->item[index];
}

static int item_index_of(const ds1_items *it, const ds1_item *item)
{
    ptrdiff_t d = item - it->item;
    if (d < 0 || d >= it->nitems)
        return -1;
    return (int)d;
}

int ds1_items_chain(const ds1_items *it, int handle, ds1_item_chain *out)
{
    const ds1_item *item;
    int guard = 0;

    if (!it || !out)
        return -1;
    out->count = 0;
    item = ds1_items_resolve(it, handle);
    while (item && out->count < DS1_ITEM_CHAIN_MAX) {
        int index = item_index_of(it, item);
        if (index < 0)
            break;
        out->index[out->count++] = index;
        if (item->next == DS1_HANDLE_NONE || guard++ > DS1_ITEM_CHAIN_MAX)
            break;
        if (item->next < 0 || item->next >= it->nitems)
            break;
        item = &it->item[item->next];
        if (item->id == 0)
            break;
    }
    return out->count;
}

int ds1_items_container(const ds1_items *it, const ds1_item *container,
                        ds1_item_chain *out)
{
    if (!it || !container || !out)
        return -1;
    if (container->contents == DS1_HANDLE_NONE) {
        out->count = 0;
        return 0;
    }
    return ds1_items_chain(it, container->contents, out);
}

int ds1_party_inventory(const ds1_items *it, const uint8_t *combat,
                        ds1_item_chain out[DS1_CHAIN_COUNT])
{
    static const int off[DS1_CHAIN_COUNT] = {
        DS1_COMBAT_WORN, DS1_COMBAT_WEAPONS, DS1_COMBAT_PACK
    };
    int i, nonempty = 0;

    if (!it || !combat || !out)
        return -1;
    for (i = 0; i < DS1_CHAIN_COUNT; i++) {
        int handle = (int)rd_s16(combat + off[i]);
        if (ds1_items_chain(it, handle, &out[i]) < 0) {
            out[i].count = 0;
            continue;
        }
        if (out[i].count)
            nonempty++;
    }
    return nonempty;
}

const char *ds1_items_name(const ds1_items *it, const ds1_item *item)
{
    if (!it || !item)
        return "";
    if (item->name_idx >= it->nnames)
        return "";
    return it->name[item->name_idx];
}

const ds1_item1r *ds1_items_stats(const ds1_items *it, const ds1_item *item)
{
    if (!it || !item)
        return NULL;
    if (item->item_index < 0 || item->item_index >= it->nit1r)
        return NULL;
    return &it->it1r[item->item_index];
}

int ds1_items_worn_ac(const ds1_items *it, int worn_handle)
{
    ds1_item_chain chain;
    int i, ac = 0;

    if (!it)
        return 0;
    if (ds1_items_chain(it, worn_handle, &chain) < 0)
        return 0;
    for (i = 0; i < chain.count; i++) {
        const ds1_item *item = &it->item[chain.index[i]];
        const ds1_item1r *stats = ds1_items_stats(it, item);
        if (stats)
            ac += stats->base_ac;
    }
    return ac;
}

int ds1_party_ac(const ds1_items *it, const uint8_t *combat)
{
    if (!it || !combat)
        return -1;
    return (int)(int8_t)combat[26] - ds1_items_worn_ac(
        it, (int)rd_s16(combat + DS1_COMBAT_WORN));
}

int ds1_items_unlink(ds1_items *it, uint8_t *combat, int chain, int index)
{
    static const int off[DS1_CHAIN_COUNT] = {
        DS1_COMBAT_WORN, DS1_COMBAT_WEAPONS, DS1_COMBAT_PACK};
    uint8_t type;
    int head, cur, prev = -1, guard = 0;

    if (!it || !combat || chain < 0 || chain >= DS1_CHAIN_COUNT || index < 0 ||
        index >= it->nitems || it->item[index].id == 0)
        return 0;
    head = (int)rd_s16(combat + off[chain]);
    if (!ds1_items_target(it, head, &type, &cur) || type != DS1_OBJ_ITEM)
        return 0;
    while (cur >= 0 && cur < it->nitems && guard++ < DS1_ITEM_CHAIN_MAX) {
        ds1_item *c = &it->item[cur];
        if (cur == index) {
            int next = c->next;
            if (prev < 0) {
                int nh = DS1_HANDLE_NONE;
                int h;
                if (next != DS1_HANDLE_NONE) {
                    for (h = 0; h < it->nhandles; h++)
                        if (it->handle[h].type == DS1_OBJ_ITEM &&
                            it->handle[h].index == next) {
                            nh = h;
                            break;
                        }
                    if (nh == DS1_HANDLE_NONE &&
                        it->nhandles < DS1_HANDLE_MAX) {
                        nh = it->nhandles++;
                        it->handle[nh].type = DS1_OBJ_ITEM;
                        it->handle[nh].index = (uint16_t)next;
                    }
                }
                combat[off[chain]] = (uint8_t)(nh & 0xFF);
                combat[off[chain] + 1] = (uint8_t)((nh >> 8) & 0xFF);
            } else {
                it->item[prev].next = (int16_t)next;
            }
            c->next = DS1_HANDLE_NONE;
            c->slot = DS1_SLOT_NONE;
            return 1;
        }
        prev = cur;
        if (c->next == DS1_HANDLE_NONE)
            break;
        cur = c->next;
    }
    return 0;
}

int ds1_item_material_mod(const ds1_items *it, int a, int b)
{
    unsigned ua = (unsigned)a, ub = (unsigned)b;
    unsigned mat;

    /* 0x5ebb3/0x5ebb9: `cmp ...,0x270f; jnc done` — UNSIGNED, so negative
     * indices (0xffxx) take the "no item" path too. */
    if (!it || ua >= 0x270f || ub >= 0x270f)
        return 0;
    if ((int)ub >= it->nit1r)
        return 0; /* defensive: no row to read (OOB, INFERRED) */
    mat = it->it1r[ub].material;
    /* 0x5ebcc: mov al,+8; cbw; test ax,0x80 -> done */
    if (mat & 0x80)
        return 0;
    /* 0x5ebe1: cmp byte [instance + 0x14],0; jnz done
     * A names the HANDLE-TABLE slot (stride 21), so the original reads that
     * raw slot with no pool-bounds gate; keep the same shape. */
    if (it->item[ua].enchant != 0)
        return 0;
    /* 0x5ebf8: and ax,0xf; ja 3 -> done; jmp cs:[bx*2+0x4f4] */
    switch (mat & 0x0f) {
    case 0: /* 0x5ec09 sub dx,2 */
        return -2;
    case 1: /* 0x5ec0e dec dx */
    case 2: /* same target 0x5ec0e (overlay-10 table e9 04 ee 04 ee 04) */
    case 3: /* same target 0x5ec0e */
        return -1;
    default:
        return 0;
    }
}
