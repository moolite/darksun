/* engine/shop.h — the DS1 shop: a UI-agnostic trading model.
 *
 * GPL opcode 0x24 `shop` takes ONE argument, a shopkeeper OBJECT. The shipped
 * uses are chunk 23 (`01d0  24 gpl shop  -106`, Jark) and chunk 25
 * (`044e  24 gpl shop  -107`, and `0590  24 gpl shop  -107` on the "I buy"
 * branch, Taraskus). The keeper's stock is the item chain it carries: every
 * item in the world's inventory slots whose object is the keeper's key.
 *
 * THE OPCODE RETURNS NOTHING (verified: handler file 0x5562,
 * `call 0x7d5f / push ax / lcall 0x4251:0x98 / pop cx / ret` -- the UI's
 * return is popped and discarded, no accumulator store). Purchase detection
 * is the SEARCH result: chunk 25 reads `retval(33)` (search, 0x33) into
 * GNUM[33] BEFORE the shop, the same into LNUM[0] after it, and says
 * "Thank you for your business" iff GNUM[33] > LNUM[0]. retval(33) is
 * therefore a STOCK COUNT for the keeper, which a purchase decreases (see
 * gpl_world_shop_stock / the 0x33 arm of w_search; the qualifier tail is
 * INFERRED). ds1_shop_close still reports whether anything was traded so the
 * APP can drive its own dialogue; the scripts never read it.
 *
 * PRICES ARE UNMODELLED. The original's price routine lives in the shop FBOV
 * overlay (not byte-readable): the base is the instance's `value` word
 * (SAVE/7 +6) and the single knob price_scale_num/den defaults to 1/1. No
 * markup is invented. See ds1_shop_price.
 *
 * This module is engine-level ONLY: it never touches Clay, the UI command
 * layer or the app. A screen renders ds1_shop once ds1_shop_open succeeded
 * and closes it with ds1_shop_close.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#ifndef ENGINE_SHOP_H
#define ENGINE_SHOP_H

#include <stddef.h>
#include <stdint.h>

#include "engine/items.h"

/* Stock and sellable-list capacity. A shipped shopkeeper carries at most
 * DS1_ITEM_CHAIN_MAX entries; the party side is all four members' chains. */
#define DS1_SHOP_MAX_GOODS 32
#define DS1_SHOP_MAX_SELL 32

/* One line of the screen. `item_key` is the WORLD slot key (the item
 * instance id, i.e. the negated OJFF id the inventory list stores) and is
 * what ds1_shop_price/buy/sell take. `handle` is the SAVE/3 handle of the
 * matching instance when the item tables loaded (type 0 / index 9999 when
 * not); it decorates the line with name/value/stats only. */
typedef struct ds1_shop_goods {
    int32_t item_key;
    ds1_handle handle;
    const ds1_item *item;
    const char *name;
    long quantity;
    long value; /* the instance value word (unit base price), 0 if unknown */
    long price; /* ds1_shop_price(item, buying = 0) */
} ds1_shop_goods;

typedef struct ds1_shop_offer {
    int32_t item_key;
    ds1_handle handle;
    const ds1_item *item;
    const char *name;
    long quantity; /* the party total */
    long value;
    long price; /* ds1_shop_price(item, buying = 1) */
} ds1_shop_offer;

/* Trade outcome. 0 (DS1_SHOP_OK) is the only success code. */
enum {
    DS1_SHOP_OK = 0,
    DS1_SHOP_NO_MONEY = 1,  /* the party cannot pay (buy) */
    DS1_SHOP_NO_STOCK = 2,  /* the shopkeeper has fewer than `count` (buy) */
    DS1_SHOP_NOT_CARRIED = 3, /* the party has fewer than `count` (sell) */
    DS1_SHOP_FULL = 4,      /* no inventory slot to merge the goods into */
    DS1_SHOP_NO_SHOP = 5,   /* not open / no such handle / bad count */
    DS1_SHOP_UNKNOWN_ITEM = 6 /* the id is not in the open shop's list */
};

struct gpl_world; /* engine/gplworld.h; borrowed, never owned here */

typedef struct ds1_shop {
    int open;
    int32_t keeper; /* the shopkeeper OBJECT operand (chunk-relative id) */
    int32_t keeper_entity; /* its inventory-key spelling (the handle) */
    struct gpl_world *world; /* borrowed, not owned */
    const ds1_items *items; /* optional; NULL lists names/values as empty */
    int32_t main_object;    /* buy destination (first party member when 0) */

    /* Price scale: price = value * num / den, rounded down. 1/1 = the raw
     * instance value. INFERRED placeholder (see the file comment). */
    long price_scale_num, price_scale_den;

    ds1_shop_goods goods[DS1_SHOP_MAX_GOODS];
    int ngoods;
    ds1_shop_offer sell[DS1_SHOP_MAX_SELL];
    int nsell;

    /* Running totals for the screen's header (money moved this session). */
    long spent, earned;

    /* Accumulated trade result reported by ds1_shop_close: the OR of the
     * per-transfer flags, i.e. nonzero iff anything bought or sold. */
    int traded;
} ds1_shop;

/* Enumerate `keeper_object`'s stock (its world inventory slots) and the
 * party's sellable items (every member's slots, one line per item id).
 * `items` is optional decoration; NULL still lists quantities with a NULL
 * item pointer, no name and a base value of 0. Returns 1 on success, -1 on
 * bad arguments. A keeper with no stock opens an empty shelf (the shipped
 * keepers carry theirs as world slots). */
int ds1_shop_open(ds1_shop *shop, struct gpl_world *world,
                  const ds1_items *items, int32_t keeper_object);

/* Re-run the enumeration (after a transfer the world slots change). */
int ds1_shop_refresh(ds1_shop *shop);

/* Unit price of an item id: buying = what the party pays the keeper,
 * selling = what the keeper pays the party. Both are value*num/den with the
 * 1/1 default (no separate rate is decoded). An id with no matching
 * instance prices at 0. */
long ds1_shop_price(const ds1_shop *shop, int32_t item, int buying);

/* Total price for `count` units (price * count). */
long ds1_shop_cost(const ds1_shop *shop, int32_t item, long count, int buying);

/* Transfer.  buy: keeper stock -count, party +count, money -cost.
 *             sell: party -count, keeper +count, money +total.
 * Both refuse partial fills: nothing moves unless the whole order can be
 * filled (money, stock, space). A successful transfer sets shop->traded. */
int ds1_shop_buy(ds1_shop *shop, int32_t item, long count);
int ds1_shop_sell(ds1_shop *shop, int32_t item, long count);

/* Close the screen. Returns the session result: nonzero iff the player
 * bought or sold something. The GPL scripts do NOT read it (0x24 stores no
 * accumulator; they compare search results -- see the file comment); it is
 * the app's own "did they buy?" flag. Clears the open latch; the result
 * survives on `traded` until the next open. */
int ds1_shop_close(ds1_shop *shop);

#endif
