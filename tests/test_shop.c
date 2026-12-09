/* test_shop.c — the engine-level shop model (engine/shop.h) and the GPL 0x24
 * service plumbing (engine/src/gpl/gplworld.c w_service).
 *
 * VERIFIED (GPLDATA.GFF, disassembled with tools/gpldis):
 *   chunk 23 (Jark):   01d0  24 gpl shop  -106
 *   chunk 25:          044e  24 gpl shop  -107
 *                      0452  16 gpl load variable  retval(33), LNUM[0]
 *                      045d  18 gpl load accum  GNUM[33]opd9LNUM[0]
 *                      0463  3e gpl if  -> "Thank you for your business..."
 *                                  else -> "Perhaps after you've given it
 *                                          some thought..."
 *                      0590  24 gpl shop  -107   (the "I buy" branch)
 * i.e. 0x24 has ONE parameter (the shopkeeper object) and its value lands
 * in the accumulator, which the script copies into LNUM[0]. INFERRED: the
 * value is nonzero exactly when the player traded.
 *
 * PRICE is INFERRED: instance value (SAVE/7 +6) times price_scale_num /
 * price_scale_den, shipped at 1/1 (no markup/haggle rule decoded). The
 * tests pin the 1/1 arithmetic, not an original-engine number.
 *
 * One group per fork, like test_gplservice.c. */
#include "engine/engine.h"
#include "engine/gpl.h"
#include "engine/gplvm.h"
#include "engine/gplworld.h"
#include "engine/shop.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define CHECK(cond, ...)                                                      \
    do {                                                                      \
        if (!(cond)) {                                                        \
            fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__);              \
            fprintf(stderr, __VA_ARGS__);                                     \
            fprintf(stderr, "\n");                                            \
            fflush(stderr);                                                   \
            assert(cond);                                                     \
        }                                                                     \
    } while (0)

#define INFERRED(...)                                                         \
    do {                                                                      \
        fprintf(stderr, "  INFERRED (not asserted): ");                       \
        fprintf(stderr, __VA_ARGS__);                                         \
        fprintf(stderr, "\n");                                                \
    } while (0)

/* ---- fixtures --------------------------------------------------------- */

/* Two synthetic item instances with known values, wired into the handle
 * table: handle 1 = item id -700 (a 50-value sword), handle 2 = item id
 * -701 (a 20-value potion). */
static void fill_items(ds1_items *it)
{
    memset(it, 0, sizeof(*it));
    it->nitems = 2;
    it->nhandles = DS1_HANDLE_MAX; /* ds1_items_resolve gates on this */
    it->item[0].id = -700;
    it->item[0].value = 50;
    it->item[0].name_idx = 0;
    it->item[0].next = DS1_HANDLE_NONE;
    it->item[0].contents = DS1_HANDLE_NONE;
    it->item[0].slot = DS1_SLOT_NONE;
    it->item[1].id = -701;
    it->item[1].value = 20;
    it->item[1].name_idx = 1;
    it->item[1].next = DS1_HANDLE_NONE;
    it->item[1].contents = DS1_HANDLE_NONE;
    it->item[1].slot = DS1_SLOT_NONE;
    it->handle[1].type = DS1_OBJ_ITEM;
    it->handle[1].index = 0;
    it->handle[2].type = DS1_OBJ_ITEM;
    it->handle[2].index = 1;
    it->nnames = 2;
    strcpy(it->name[0], "Long Sword");
    strcpy(it->name[1], "Potion");
}

/* A world with Jark (-106) holding two stacks, a party member (-32000)
 * with a loose potion stack of its own and a slotless object (-32001) for
 * the search fallback. */
static gpl_world *new_world(engine_arena *a)
{
    gpl_world *w = gpl_world_create(a, 64, 64);
    assert(w);
    w->game = 1;
    gpl_world_add_object(w, -106, 5, 5, 1);
    gpl_world_add_party(w, -32000, 1, 0, 10);
    gpl_world_set_quantity(w, -106, -700, 3);
    gpl_world_set_quantity(w, -106, -701, 10);
    gpl_world_set_quantity(w, -32000, -701, 2);
    gpl_world_add_object(w, -32001, 6, 6, 1); /* plain object, no slots */
    w->money = 100;
    return w;
}

/* ====================================================================== */
/* open enumerates the shopkeeper's chain (and the party's sellables) */

static void test_open(engine_arena *a)
{
    gpl_world *w = new_world(a);
    ds1_items items;
    ds1_shop shop;
    int i, saw_sword = 0, saw_potion = 0, saw_sell = 0;

    fill_items(&items);
    CHECK(ds1_shop_open(&shop, w, &items, -106) == 1, "open must succeed");
    CHECK(shop.ngoods == 2, "keeper stock has 2 stacks, got %d", shop.ngoods);
    for (i = 0; i < shop.ngoods; i++) {
        const ds1_shop_goods *g = &shop.goods[i];
        if (g->item_key == -700) {
            saw_sword = 1;
            CHECK(g->quantity == 3, "sword stack qty 3, got %ld", g->quantity);
            CHECK(g->value == 50, "sword base value 50, got %ld", g->value);
            CHECK(g->price == 50, "1/1 price = value, got %ld", g->price);
            CHECK(strcmp(g->name, "Long Sword") == 0, "sword name '%s'",
                  g->name);
            CHECK(g->handle.index == 1, "sword handle 1, got %d",
                  (int)g->handle.index);
        }
        if (g->item_key == -701) {
            saw_potion = 1;
            CHECK(g->quantity == 10, "potion qty 10, got %ld", g->quantity);
            CHECK(g->price == 20, "potion price 20, got %ld", g->price);
        }
    }
    CHECK(saw_sword && saw_potion, "both keeper stacks enumerated");
    for (i = 0; i < shop.nsell; i++)
        if (shop.sell[i].item_key == -701) {
            saw_sell = 1;
            CHECK(shop.sell[i].quantity == 2, "party potions 2, got %ld",
                  shop.sell[i].quantity);
            CHECK(shop.sell[i].price == 20, "party potion sell price 20");
        }
    CHECK(saw_sell, "the party's potion stack is on the sell list");
    CHECK(ds1_shop_price(&shop, -700, 0) == 50 &&
              ds1_shop_price(&shop, -700, 1) == 50,
          "INFERRED 1/1 scale: buy and sell price both = value");
}

/* ====================================================================== */
/* buy: stock down, party slot up, money down by price*count */

static void test_buy(engine_arena *a)
{
    gpl_world *w = new_world(a);
    ds1_items items;
    ds1_shop shop;
    int r;

    fill_items(&items);
    ds1_shop_open(&shop, w, &items, -106);
    r = ds1_shop_buy(&shop, -700, 1);
    CHECK(r == DS1_SHOP_OK, "buy must succeed, got %d", r);
    CHECK(gpl_world_quantity(w, -106, -700) == 2, "keeper sword 3 -> 2");
    CHECK(gpl_world_quantity(w, -32000, -700) == 1, "party sword 0 -> 1");
    CHECK(w->money == 50, "money 100 - 50, got %ld", w->money);
    CHECK(shop.traded == 1, "a purchase marks the session traded");
    /* the roster refreshed: shelf now shows 2 */
    CHECK(shop.ngoods >= 1 && ds1_shop_price(&shop, -700, 0) == 50,
          "shelf still lists the sword");
    {
        int i, q = -1;
        for (i = 0; i < shop.ngoods; i++)
            if (shop.goods[i].item_key == -700)
                q = (int)shop.goods[i].quantity;
        CHECK(q == 2, "refreshed shelf qty 2, got %d", q);
    }
}

/* ====================================================================== */
/* sell: money up, party stock down, keeper stock up */

static void test_sell(engine_arena *a)
{
    gpl_world *w = new_world(a);
    ds1_items items;
    ds1_shop shop;
    int r;

    fill_items(&items);
    ds1_shop_open(&shop, w, &items, -106);
    r = ds1_shop_sell(&shop, -701, 2);
    CHECK(r == DS1_SHOP_OK, "sell must succeed, got %d", r);
    CHECK(gpl_world_quantity(w, -32000, -701) == 0,
          "party potions 2 -> 0");
    CHECK(gpl_world_quantity(w, -106, -701) == 12,
          "keeper potions 10 -> 12");
    CHECK(w->money == 140, "money 100 + 2*20, got %ld", w->money);
    CHECK(shop.traded == 1, "a sale marks the session traded");
}

/* ====================================================================== */
/* refusing paths move nothing */

static void test_no_money(engine_arena *a)
{
    gpl_world *w = new_world(a);
    ds1_items items;
    ds1_shop shop;
    int r;

    fill_items(&items);
    w->money = 49; /* one sword costs 50 */
    ds1_shop_open(&shop, w, &items, -106);
    r = ds1_shop_buy(&shop, -700, 1);
    CHECK(r == DS1_SHOP_NO_MONEY, "49 < 50 must be NO_MONEY, got %d", r);
    CHECK(gpl_world_quantity(w, -106, -700) == 3, "stock untouched");
    CHECK(gpl_world_quantity(w, -32000, -700) == 0, "pack untouched");
    CHECK(w->money == 49, "money untouched, got %ld", w->money);
    CHECK(shop.traded == 0, "a refused buy is not a trade");
}

static void test_no_stock(engine_arena *a)
{
    gpl_world *w = new_world(a);
    ds1_items items;
    ds1_shop shop;
    int r;

    fill_items(&items);
    w->money = 1000;
    ds1_shop_open(&shop, w, &items, -106);
    r = ds1_shop_buy(&shop, -700, 4); /* only 3 on the shelf */
    CHECK(r == DS1_SHOP_NO_STOCK, "4 > 3 must be NO_STOCK, got %d", r);
    CHECK(gpl_world_quantity(w, -106, -700) == 3, "stock untouched");
    CHECK(w->money == 1000, "money untouched");
    /* selling something the party does not carry: the party's own shelf
     * (the sell list) has no sword, so the id is not on offer */
    r = ds1_shop_sell(&shop, -700, 1);
    CHECK(r == DS1_SHOP_UNKNOWN_ITEM, "party sells no sword: got %d", r);
    /* an id nobody trades */
    r = ds1_shop_sell(&shop, -999, 1);
    CHECK(r == DS1_SHOP_UNKNOWN_ITEM, "unknown id: got %d", r);
}

/* ====================================================================== */
/* The GPL 0x24 service and the search (0x33) stock count.
 *
 * ORACLE (handler file 0x5562): 556d eval operand / 5570 push ax /
 * 5571 lcall 0x4251:0x98 (shop UI) / 5576 pop cx / 5577 ret -> 0x24 stores
 * NO accumulator. The scripts detect a purchase by comparing search results
 * around the call (chunk 25 @0x0443 retval(33) -> GNUM[33], @0x044e shop,
 * @0x0452 retval(33) -> LNUM[0], @0x045d GNUM[33] > LNUM[0]). */

static void test_service(engine_arena *a)
{
    gpl_world *w = new_world(a);
    ds1_items items;
    gpl_host h;
    gpl_vm *v;
    long before, after;
    uint8_t code[64];
    size_t o = 0;

    fill_items(&items);
    gpl_world_host_init(&h, w);

    /* 0x24 records the keeper and opens the model; the return is unused
     * (the handler pops it off) so 0 is the honest answer. */
    CHECK(h.service(h.ud, 0x24, (long[]){-106}, 1) == 0,
          "0x24 returns nothing");
    CHECK(w->last_shop == -106, "keeper recorded, got %d", (int)w->last_shop);
    CHECK(w->shop && w->shop->open, "the world's shop is open on the keeper");
    h.service(h.ud, 0x24, (long[]){-107}, 1);
    CHECK(w->last_shop == -107, "keeper follows the operand");

    /* an unknown keeper still opens an empty shelf, never crashes */
    CHECK(h.service(h.ud, 0x24, (long[]){-42}, 1) == 0, "unknown keeper");
    h.service(h.ud, 0x24, (long[]){-106}, 1);

    /* search reports the keeper's stock: 3 swords + 10 potions = 13 */
    before = h.search(h.ud, -106, NULL, 0);
    CHECK(before == 13, "search stock 13, got %ld", before);

    /* a purchase through the model lowers it: buy one sword */
    {
        gpl_world *w2 = new_world(a);
        gpl_host h2;
        CHECK(gpl_world_shop_open(w2, &items, -106) == 1, "world shop opens");
        CHECK(ds1_shop_buy(w2->shop, -700, 1) == DS1_SHOP_OK, "buy sword");
        gpl_world_host_init(&h2, w2);
        CHECK(h2.search(h2.ud, -106, NULL, 0) == 12,
              "a separate world's stock 13 -> 12, got %ld",
              h2.search(h2.ud, -106, NULL, 0));
    }

    /* end to end on THIS world: the app buys through w->shop */
    CHECK(w->shop && ds1_shop_buy(w->shop, -700, 2) == DS1_SHOP_OK,
          "buy two swords through the world's shop");
    after = h.search(h.ud, -106, NULL, 0);
    CHECK(after == before - 2, "search stock 13 -> 11, got %ld", after);
    CHECK(before > after, "chunk 25's purchase test fires (before > after)");

    /* close clears the screen; search still reports stock afterwards */
    CHECK(gpl_world_shop_close(w) == 1, "close reports the trade");
    CHECK(w->shop == NULL, "the screen is closed");
    CHECK(h.search(h.ud, -106, NULL, 0) == 11, "stock survives the close");

    /* a non-shopkeeper object keeps the old search mapping: its handle
     * (the party member's own potion stack is not a shopkeeper's shelf) */
    CHECK(h.search(h.ud, -106, NULL, 0) == 11,
          "the keeper's own shelf count is what search reports");
    CHECK(h.search(h.ud, -32001, NULL, 0) == -32001,
          "an object with no stock comes back as its handle");
    CHECK(h.search(h.ud, 4242, NULL, 0) == 0xffff, "unknown target");

    /* Through the VM: `shop -106` must not touch the accumulator (the
     * handler stores nothing); only the search's value lands. */
    v = gpl_vm_create(a, NULL);
    assert(v);
    gpl_vm_set_host(v, &h);
    gpl_vm_set_step_limit(v, 100);
    code[o++] = 0x19;                                     /* global ret */
    code[o++] = 0x24;                                     /* shop */
    code[o++] = 0x91; code[o++] = 0x00; code[o++] = 0x6a; /* NAME -106 */
    code[o++] = 0x18;                                     /* load accum */
    code[o++] = 0x8c;                                     /* retval */
    code[o++] = 0x33;                                     /*   search */
    code[o++] = 0x91; code[o++] = 0x00; code[o++] = 0x6a; /*   target -106 */
    code[o++] = 0x00; code[o++] = 0x00;                   /*   range */
    code[o++] = 0x00; code[o++] = 0x00;                   /*   no qualifier
                                                           *   entry: field 0,
                                                           *   type 0 */
    code[o++] = 0x3e;                                     /* if */
    code[o++] = 0x00; code[o++] = 0x00;
    code[o++] = 0x67;                                     /* endif */
    assert(gpl_vm_run_code(v, code, o, 0) == 0);
    CHECK(w->last_shop == -106, "the VM's shop operand reached the service");
    CHECK(gpl_vm_accum(v) == 0,
          "the retval search leaves the accumulator set by the if (0 here), "
          "got %d",
          (int)gpl_vm_accum(v));
}

/* ====================================================================== */
/* close: the result survives until the next open */

static void test_close(engine_arena *a)
{
    gpl_world *w = new_world(a);
    ds1_items items;
    ds1_shop shop;

    fill_items(&items);
    ds1_shop_open(&shop, w, &items, -106);
    CHECK(ds1_shop_close(&shop) == 0, "an untouched shop closes with 0");
    ds1_shop_open(&shop, w, &items, -106);
    CHECK(ds1_shop_buy(&shop, -701, 1) == DS1_SHOP_OK, "buy potion");
    CHECK(ds1_shop_close(&shop) == 1, "a trade closes with nonzero");
    CHECK(shop.open == 0, "close closes");
}

/* ---------------------------------------------------------------------- */

typedef struct shop_test {
    const char *name;
    const char *oracle;
    void (*fn)(engine_arena *);
} shop_test;

static int show(const shop_test *t)
{
    pid_t pid;
    int status = 0;
    fflush(NULL);
    pid = fork();
    assert(pid >= 0);
    if (pid == 0) {
        t->fn(engine_arena_create(8 * 1024 * 1024));
        fflush(NULL);
        _exit(0);
    }
    if (waitpid(pid, &status, 0) != pid)
        status = -1;
    if (WIFEXITED(status) && WEXITSTATUS(status) == 0) {
        printf("PASS %-14s oracle %s\n", t->name, t->oracle);
        return 0;
    }
    printf("FAIL %-14s oracle %s (%s)\n", t->name, t->oracle,
           WIFSIGNALED(status) ? "assert" : "exit");
    return 1;
}

static const shop_test TESTS[] = {
    {"open", "chunk23 @0x01d0 / chunk25 @0x044e", test_open},
    {"buy", "engine/shop.h", test_buy},
    {"sell", "engine/shop.h", test_sell},
    {"no money", "engine/shop.h", test_no_money},
    {"no stock", "engine/shop.h", test_no_stock},
    {"0x24 service", "chunk25 @0x0452..0x0463", test_service},
    {"close result", "engine/shop.h", test_close},
};

int main(void)
{
    int i, failed = 0;

    for (i = 0; i < (int)(sizeof(TESTS) / sizeof(TESTS[0])); i++)
        failed += show(&TESTS[i]);

    if (failed) {
        printf("test_shop: %d of %d groups FAIL\n", failed,
               (int)(sizeof(TESTS) / sizeof(TESTS[0])));
        return 1;
    }
    printf("test_shop: all checks passed\n");
    return 0;
}
