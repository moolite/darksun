/* engine/src/save/shop.c — the DS1 shop model. See engine/shop.h for the
 * contract, the GPL 0x24 evidence and the INFERRED price rule.
 *
 * Storage model: the engine's inventory is a flat list of world slots
 * (gpl_world.inv: object, item, quantity) shared by every object, and an
 * item stack is identified by the item instance's `id` (the negated OJFF
 * id). The SAVE-side handle table (ds1_items.handle) only decorates a slot
 * with its instance record (name, value, stats): the model never needs the
 * handle to move goods, it just reports the handle it matched when one
 * exists so a UI can show a name and price. */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#include "engine/shop.h"

#include "engine/gplworld.h" /* the world this shop trades with */

#include <string.h>

/* The inventory key for a shopkeeper operand. The scripts name the object
 * directly (`shop -106`, `shop -107`) and gpl_world_add_object registers the
 * entity under that same id, so the operand IS the key. INFERRED: the
 * original resolves the operand through the same object lookup the
 * give/take opcodes use (0x1a0a); modelling it as the identity keeps the two
 * spellings equal without a second table. */
static int32_t keeper_key(int32_t object) { return object; }

/* Price = base * scale_num / scale_den, floored. INFERRED: the original's
 * price routine lives in the shop FBOV overlay and is not byte-readable, so
 * the base is the instance value with a 1/1 scale (no markup invented). */
static long scale_price(const ds1_shop *s, long base)
{
    long num = s->price_scale_num, den = s->price_scale_den;
    if (base <= 0)
        return 0;
    if (den <= 0)
        den = 1;
    return num > 0 ? base * num / den : base / den;
}

/* Attach the item tables' decoration (instance, name, value, handle) to one
 * list entry whose world slot key is the item instance id `item`. A world
 * slot only stores that id; the SAVE handle table is the decoration. */
static void decorate(const ds1_shop *s, ds1_shop_goods *g, int32_t item)
{
    int h;
    g->item = NULL;
    g->name = "";
    g->value = 0;
    g->handle.type = 0;
    g->handle.index = DS1_HANDLE_NONE;
    if (!s->items)
        return;
    for (h = 0; h <= DS1_HANDLE_NONE; h++) {
        const ds1_item *it;
        /* ds1_items_resolve gates on nhandles; a table built by hand (tests,
         * a loader that did not fill it) may leave it 0/partial, so walk the
         * handle space and let resolve reject the empty slots. */
        if (h >= s->items->nhandles && s->items->nhandles > 0)
            break;
        if (s->items->handle[h].type != DS1_OBJ_ITEM)
            continue;
        it = ds1_items_resolve(s->items, h);
        if (!it || it->id != (int16_t)item)
            continue;
        g->handle = s->items->handle[h];
        g->handle.index = (uint16_t)h; /* the handle IS the slot index */
        g->item = it;
        g->name = ds1_items_name(s->items, it);
        g->value = it->value;
        return;
    }
}

/* Move `count` units between two world slots. Returns 1 on success, 0 when
 * the destination cannot take them (no slot/merge room). */
static int move_units(gpl_world *w, int32_t from, int32_t to, int32_t item,
                      long count)
{
    long have = gpl_world_quantity(w, from, item);
    int i;
    if (count <= 0 || have < count)
        return 0;
    /* refuse before touching anything: the destination must be a live slot
     * or there must be table room (w_set_quantity appends a new slot) */
    if (gpl_world_quantity(w, to, item) == 0 && w->ninv >= GPL_WORLD_MAX_INV) {
        for (i = 0; i < w->ninv; i++)
            if (w->inv[i].object == to && w->inv[i].item == item)
                break;
        if (i >= w->ninv)
            return 0;
    }
    gpl_world_set_quantity(w, from, item, have - count);
    gpl_world_set_quantity(w, to, item,
                           gpl_world_quantity(w, to, item) + count);
    return 1;
}

/* Recompute both lists from the world. */
static int refresh(ds1_shop *s)
{
    gpl_world *w = s->world;
    int i, k;
    long seen[DS1_SHOP_MAX_SELL];
    int nseen = 0;

    s->ngoods = 0;
    s->nsell = 0;

    /* Stock: the keeper's world slots, in slot order. */
    for (i = 0; i < w->ninv && s->ngoods < DS1_SHOP_MAX_GOODS; i++) {
        ds1_shop_goods *g;
        if (w->inv[i].object != s->keeper_entity)
            continue;
        if (w->inv[i].quantity <= 0)
            continue; /* an emptied stack is off the shelf */
        g = &s->goods[s->ngoods];
        memset(g, 0, sizeof(*g));
        g->quantity = w->inv[i].quantity;
        g->item_key = w->inv[i].item;
        decorate(s, g, w->inv[i].item);
        g->price = scale_price(s, g->value);
        s->ngoods++;
    }

    /* Sellable: every party member's slots (one entry per item id, the
     * party total). */
    for (k = 0; k < w->nparty; k++) {
        for (i = 0; i < w->ninv; i++) {
            ds1_shop_offer *o;
            int dup = 0, j;
            if (w->inv[i].object != w->party[k].object)
                continue;
            if (w->inv[i].quantity <= 0)
                continue;
            for (j = 0; j < nseen; j++)
                if (seen[j] == w->inv[i].item)
                    dup = 1;
            if (dup || s->nsell >= DS1_SHOP_MAX_SELL)
                continue;
            if (nseen < DS1_SHOP_MAX_SELL)
                seen[nseen++] = w->inv[i].item;
            o = &s->sell[s->nsell];
            memset(o, 0, sizeof(*o));
            o->quantity = 0;
            for (j = 0; j < w->nparty; j++)
                o->quantity += gpl_world_quantity(w, w->party[j].object,
                                                  w->inv[i].item);
            o->item_key = w->inv[i].item;
            decorate(s, (ds1_shop_goods *)o, w->inv[i].item);
            o->price = scale_price(s, o->value);
            s->nsell++;
        }
    }
    return 1;
}

int ds1_shop_refresh(ds1_shop *shop)
{
    if (!shop || !shop->open || !shop->world)
        return -1;
    return refresh(shop);
}

int ds1_shop_open(ds1_shop *shop, gpl_world *world, const ds1_items *items,
                  int32_t keeper_object)
{
    if (!shop || !world)
        return -1;
    memset(shop, 0, sizeof(*shop));
    shop->world = world;
    shop->items = items;
    shop->keeper = keeper_object;
    shop->keeper_entity = keeper_key(keeper_object);
    shop->price_scale_num = 1;
    shop->price_scale_den = 1;
    shop->open = 1;
    return refresh(shop);
}

static const ds1_shop_goods *find_goods(const ds1_shop *s, int32_t item)
{
    int i;
    for (i = 0; i < s->ngoods; i++)
        if (s->goods[i].item_key == item)
            return &s->goods[i];
    return NULL;
}

static const ds1_shop_offer *find_offer(const ds1_shop *s, int32_t item)
{
    int i;
    for (i = 0; i < s->nsell; i++)
        if (s->sell[i].item_key == item)
            return &s->sell[i];
    return NULL;
}

/* The base value of an item id: its instance value word when a handle
 * matches, else 0 (the tables are unavailable). */
static long base_value(const ds1_shop *s, int32_t item)
{
    const ds1_item *it;
    int h;
    if (!s->items)
        return 0;
    for (h = 0; h <= DS1_HANDLE_NONE; h++) {
        if (h >= s->items->nhandles && s->items->nhandles > 0)
            break;
        if (s->items->handle[h].type != DS1_OBJ_ITEM)
            continue;
        it = ds1_items_resolve(s->items, h);
        if (it && it->id == (int16_t)item)
            return it->value;
    }
    return 0;
}

long ds1_shop_price(const ds1_shop *shop, int32_t item, int buying)
{
    if (!shop)
        return 0;
    (void)buying; /* INFERRED: no separate buy/sell rate is decoded; the same
                   * 1/1 scale covers both directions */
    return scale_price(shop, base_value(shop, item));
}

long ds1_shop_cost(const ds1_shop *shop, int32_t item, long count, int buying)
{
    if (!shop || count <= 0)
        return 0;
    return ds1_shop_price(shop, item, buying) * count;
}

int ds1_shop_buy(ds1_shop *shop, int32_t item, long count)
{
    const ds1_shop_goods *g;
    long cost;
    if (!shop || !shop->open || !shop->world)
        return DS1_SHOP_NO_SHOP;
    if (count <= 0)
        return DS1_SHOP_NO_SHOP;
    g = find_goods(shop, item);
    if (!g)
        return DS1_SHOP_UNKNOWN_ITEM;
    if (g->quantity < count)
        return DS1_SHOP_NO_STOCK;
    cost = ds1_shop_price(shop, item, 0) * count;
    if (shop->world->money < cost)
        return DS1_SHOP_NO_MONEY;
    /* destination: the main member's slots (the party's purse-carrier). */
    {
        int32_t dst = shop->main_object;
        if (!dst && shop->world->nparty > 0)
            dst = shop->world->party[0].object;
        if (!move_units(shop->world, shop->keeper_entity, dst, item, count))
            return DS1_SHOP_FULL;
    }
    shop->world->money -= cost;
    shop->spent += cost;
    shop->traded = 1;
    refresh(shop);
    return DS1_SHOP_OK;
}

int ds1_shop_sell(ds1_shop *shop, int32_t item, long count)
{
    const ds1_shop_offer *o;
    long earned;
    if (!shop || !shop->open || !shop->world)
        return DS1_SHOP_NO_SHOP;
    if (count <= 0)
        return DS1_SHOP_NO_SHOP;
    o = find_offer(shop, item);
    if (!o)
        return DS1_SHOP_UNKNOWN_ITEM;
    if (o->quantity < count)
        return DS1_SHOP_NOT_CARRIED;
    /* a sale moves each member's share into the keeper's slots; every step
     * is all-or-nothing so a refused transfer leaves the order untouched */
    {
        long left = count;
        int k;
        for (k = 0; k < shop->world->nparty && left > 0; k++) {
            int32_t who = shop->world->party[k].object;
            long have = gpl_world_quantity(shop->world, who, item);
            long take = have < left ? have : left;
            if (take <= 0)
                continue;
            if (!move_units(shop->world, who, shop->keeper_entity, item, take))
                return DS1_SHOP_FULL;
            left -= take;
        }
        if (left > 0)
            return DS1_SHOP_NOT_CARRIED;
    }
    earned = ds1_shop_price(shop, item, 1) * count;
    shop->world->money += earned;
    shop->earned += earned;
    shop->traded = 1;
    refresh(shop);
    return DS1_SHOP_OK;
}

int ds1_shop_close(ds1_shop *shop)
{
    int result;
    if (!shop)
        return 0;
    /* the value GPL 0x24 reports: nonzero iff the player traded */
    result = shop->traded ? 1 : 0;
    shop->open = 0;
    return result;
}

/* --- world session hooks (gplworld.h) ---------------------------------- */

int gpl_world_shop_open(gpl_world *w, const ds1_items *items,
                        int32_t keeper_object)
{
    if (!w)
        return -1;
    if (!w->shop) {
        w->shop = (ds1_shop *)engine_arena_alloc(w->arena, sizeof(ds1_shop),
                                                sizeof(void *));
        if (!w->shop)
            return -1;
    }
    w->last_shop = keeper_object;
    if (items)
        w->items = items;
    return ds1_shop_open(w->shop, w, w->items, keeper_object);
}

int gpl_world_shop_close(gpl_world *w)
{
    int result = 0;
    if (!w)
        return 0;
    if (w->shop)
        result = ds1_shop_close(w->shop);
    w->shop = NULL;
    return result;
}
