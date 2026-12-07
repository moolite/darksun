/* test_itemmod.c — adversarial contract for the material modifier
 * fn_5eba9 (DSUN.EXE file 0x5eba9-0x5ec13, overlay 10 code, stub 0x41f10).
 *
 * BYTE-VERIFIED FACTS (xxd of the GOG SL DSUN.EXE at 0x5ebad..0x5ec13; every
 * operand below was read off those bytes):
 *
 *   5ebad  8b 76 06        mov si,[bp+6]      ; A
 *   5ebae  8b 4e 08        mov cx,[bp+8]      ; B
 *   5ebb1  33 d2           xor dx,dx
 *   5ebb3  81 fe 0f 27     cmp si,0x270f      + 73 54  jnc done
 *   5ebb9  81 f9 0f 27     cmp cx,0x270f      + 73 4e  jnc done
 *           => UNSIGNED A >= 9999 or B >= 9999 returns 0 (the 0x270f
 *              "no item" sentinel; 0xffxx values count as >=). VERIFIED.
 *   5ebc1  mov ax,cx; imul ax,ax,0x14; les bx,[0x1669]; add bx,ax
 *   5ebcc  mov al,[es:bx+8]; cbw; test ax,0x80; jnz done
 *           => IT1R[B].+8 (opends `ds1_item1r.material`) with bit 0x80 set
 *              returns 0. VERIFIED (0x5ebc1..0x5ebd5).
 *   5ebd6  mov ax,si; imul ax,ax,0x15; les bx,[0x165d]; add bx,ax
 *   5ebe1  cmp byte [es:bx+0x14],0; jnz done
 *           => instance A (21-byte stride).+0x14 (opends `ds1_item.enchant`)
 *              NON-ZERO returns 0. VERIFIED (0x5ebd6..0x5ebe7). A and B
 *              index DIFFERENT tables (A = the 21-byte instance slot, B =
 *              the 20-byte IT1R row).
 *   5ebe8  re-read IT1R[B].+8, cbw, and ax,0x0f, cmp bx,3, ja done,
 *          shl bx,1, jmp [cs:bx+0x4f4]
 *           => switch value = (movsx byte) & 0x0f = the LOW NIBBLE; > 3
 *              returns 0. VERIFIED (0x5ebe8..0x5ec05).
 *   5ec09  83 ea 02        sub dx,2           ; nibble 0 -> -2   VERIFIED
 *   5ec0c  eb 01           jmp done
 *   5ec0e  4a              dec dx             ; nibble 1 -> -1   VERIFIED
 *   5ec0f  8b c2; pop si; pop bp; retf        ; unsigned? NO: dx is
 *          returned as AX, i.e. a SIGNED -2 / -1 / 0.
 *
 *   cs:[bx+0x4f4] jump table = overlay-10 file 0x5ec14: e9 04 ee 04 ee 04
 *   ee 04 -> slots {0x4e9, 0x4ee, 0x4ee, 0x4ee} = {sub dx,2@5ec09,
 *   dec dx@5ec0e, dec dx, dec dx}. VERIFIED -> nibble 0 = -2, nibble 1/2/3
 *   = -1. (earlier an INFERRED guess had 2/3 = 0.)
 *
 * INFERRED (NOT asserted as facts):
 *   - which of the two 115-B shape-identical bodies (file 0x5eb31 vs
 *     0x5eba9) is overlay 10's: their bytes are equal, same contract.
 *   - B is the item's IT1R index even though A is a raw instance slot
 *     (callers frame A and B separately; fn_5883a @0x588da).
 *   - the consumer: fn_5883a adds the result to the damage base before the
 *     dice roll, fn_72976 adds it to the environment AC.
 */
#include "engine/items.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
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

#define NIT1R 16
#define NITEMS 16

/* The original indexes both tables unchecked. Fill only the live prefix
 * (nitems / nit1r) so no write depends on a fixed pool size. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wstringop-overflow"
#pragma GCC diagnostic ignored "-Warray-bounds"
static void setup(ds1_items *it)
{
    int i;

    memset(it, 0, sizeof(*it));
    for (i = 0; i < NIT1R; i++)
        /* neutral: NO bit 0x80, nibble 4 (> 3 -> the `ja` -> 0 path) */
        it->it1r[i].material = 0x04;
    for (i = 0; i < NITEMS; i++)
        it->item[i].enchant = 0;
    it->nit1r = NIT1R;
    it->nitems = NITEMS;
}
#pragma GCC diagnostic pop

/* ====================================================================== */
/* Sentinels @0x5ebb3: unsigned A >= 0x270f or B >= 0x270f -> 0. */
static void test_sentinels(engine_arena *a)
{
    ds1_items it;
    (void)a;
    setup(&it);

    CHECK(ds1_item_material_mod(&it, 0, 0) == 0, "neutral row must be 0");
    /* exactly the sentinel returns 0 (B >= sentinel) */
    CHECK(ds1_item_material_mod(&it, 0, DS1_HANDLE_NONE) == 0,
          "B == 0x270f -> 0");
    /* and a meaningful row does NOT leak through an out-of-range B */
    it.it1r[0].material = 0x40; /* nibble 0 (-2) if it were looked up */
    CHECK(ds1_item_material_mod(&it, 0, DS1_HANDLE_NONE) == 0,
          "B >= 0x270f must not read IT1R[0]");
    CHECK(ds1_item_material_mod(&it, DS1_HANDLE_NONE, 0) == 0,
          "A >= 0x270f -> 0");
    /* unsigned comparison: -1 (0xffff) is >= 0x270f */
    CHECK(ds1_item_material_mod(&it, -1, 0) == 0, "A = -1 (0xffff) -> 0");
    CHECK(ds1_item_material_mod(&it, 0, -1) == 0, "B = -1 (0xffff) -> 0");
}

/* ====================================================================== */
/* material bit 0x80 @0x5ebd1 -> 0, even when the low nibble says -1/-2. */
static void test_high_bit(engine_arena *a)
{
    ds1_items it;
    (void)a;
    setup(&it);

    it.it1r[0].material = 0x81; /* 0x80 | case 1 */
    CHECK(ds1_item_material_mod(&it, 0, 0) == 0, "material 0x81 -> 0");
    it.it1r[0].material = 0x80; /* 0x80 | case 0 */
    CHECK(ds1_item_material_mod(&it, 0, 0) == 0, "material 0x80 -> 0");
    it.it1r[0].material = 0xff; /* 0x80 | 0x7f */
    CHECK(ds1_item_material_mod(&it, 0, 0) == 0, "material 0xff -> 0");
    /* without bit 7 the same low nibbles DO fire (the guard is the bit) */
    it.it1r[0].material = 0x01;
    CHECK(ds1_item_material_mod(&it, 0, 0) == -1, "material 0x01 -> -1");
    it.it1r[0].material = 0x40;
    CHECK(ds1_item_material_mod(&it, 0, 0) == -2, "material 0x40 (nibble 0) -> -2");
    /* VERIFIED jump table (overlay-10 file 0x5ec14: e9 04 ee 04 ee 04 ee 04):
     * slots 1,2,3 all target 0x5ec0e `dec dx` -> -1. */
    it.it1r[0].material = 0x01;
    CHECK(ds1_item_material_mod(&it, 0, 0) == -1, "nibble 1 -> -1");
    it.it1r[0].material = 0x02;
    CHECK(ds1_item_material_mod(&it, 0, 0) == -1, "nibble 2 -> -1");
    it.it1r[0].material = 0x03;
    CHECK(ds1_item_material_mod(&it, 0, 0) == -1, "nibble 3 -> -1");
}

/* ====================================================================== */
/* instance +0x14 (enchant) != 0 @0x5ebe1 -> 0. */
static void test_instance_field(engine_arena *a)
{
    ds1_items it;
    (void)a;
    setup(&it);

    it.it1r[0].material = 0x40; /* nibble 0 -> -2 unless gated */
    it.item[0].enchant = 1;
    CHECK(ds1_item_material_mod(&it, 0, 0) == 0,
          "instance +0x14 = 1 -> 0");
    it.item[0].enchant = 0xff;
    CHECK(ds1_item_material_mod(&it, 0, 0) == 0,
          "instance +0x14 = 0xff (byte, non-zero) -> 0");
    it.item[0].enchant = 0;
    CHECK(ds1_item_material_mod(&it, 0, 0) == -2,
          "instance +0x14 = 0 -> modifier applies");
    /* the guard reads INSTANCE[A], not INSTANCE[B] */
    it.item[1].enchant = 1;
    CHECK(ds1_item_material_mod(&it, 0, 0) == -2,
          "a different instance's +0x14 must not gate A");
    CHECK(ds1_item_material_mod(&it, 1, 0) == 0,
          "instance 1's +0x14 gates instance 1");
}

/* ====================================================================== */
/* the nibble map @0x5ebf8..0x5ec0e. Only 0 and 1 are byte-verified
 * (jump targets 0x5ec09 / 0x5ec0e); 2 and 3 are the inferred RET slots and
 * everything above 3 takes the `ja` -> 0 path. */
static void test_nibble_map(engine_arena *a)
{
    ds1_items it;
    int n;
    (void)a;
    setup(&it);

    it.it1r[0].material = 0x40;
    CHECK(ds1_item_material_mod(&it, 0, 0) == -2, "nibble 0 -> -2");
    it.it1r[0].material = 0x01;
    CHECK(ds1_item_material_mod(&it, 0, 0) == -1, "nibble 1 -> -1");
    it.it1r[0].material = 0x42;
    CHECK(ds1_item_material_mod(&it, 0, 0) == -1, "nibble 2 -> -1 (material 0x42)");
    it.it1r[0].material = 0x43;
    CHECK(ds1_item_material_mod(&it, 0, 0) == -1, "nibble 3 -> -1 (material 0x43)");
    for (n = 4; n <= 0x0f; n++) { /* bit 7 clear: the map, not the guard */
        it.it1r[0].material = (uint8_t)n;
        CHECK(ds1_item_material_mod(&it, 0, 0) == 0,
              "nibble 0x%02x > 3 -> 0 (the ja path)", n);
    }
}

/* ====================================================================== */
/* the row selected is IT1R[B], the instance selected is item[A]. */
static void test_indexing(engine_arena *a)
{
    ds1_items it;
    (void)a;
    setup(&it);

    it.it1r[0].material = 0x01;
    it.it1r[2].material = 0x00;
    CHECK(ds1_item_material_mod(&it, 0, 0) == -1, "B = 0 -> row 0");
    CHECK(ds1_item_material_mod(&it, 0, 2) == -2, "B = 2 -> row 2");
    it.item[3].enchant = 7;
    CHECK(ds1_item_material_mod(&it, 3, 2) == 0,
          "A = 3 (+0x14 set) -> 0 even with B = 2");
    CHECK(ds1_item_material_mod(&it, 4, 2) == -2,
          "A = 4 (clean) with B = 2 -> -2");
}

static void test_oob(engine_arena *a)
{
    ds1_items it;
    (void)a;
    setup(&it);

    it.it1r[0].material = 0x01;
    CHECK(ds1_item_material_mod(&it, 0, NIT1R + 5) == 0,
          "B >= nit1r (but < 0x270f): defensive 0, not a raw-table read");
    CHECK(ds1_item_material_mod(&it, 0, 0x270e) == 0,
          "B = 0x270e (one below the sentinel) with no row -> 0");
}

/* ====================================================================== */
/* The data path: material byte of the real IT1R table must drive the map
 * with opends' own loader (verified only: GPLDATA IT1R rows with bit 0x80
 * produce 0, clean rows are pinned to {-2,-1,0} by nibble). */
static void test_real_table(engine_arena *a)
{
    const char *dir = getenv("DARKSUN_SL");
    char path[512];
    gff_file *f;
    static ds1_items tables;
    int i;

    if (!dir) {
        printf("    (DARKSUN_SL unset: real IT1R table not checked)\n");
        return;
    }
    snprintf(path, sizeof(path), "%s/GPLDATA.GFF", dir);
    f = gff_open(a, path);
    CHECK(f != NULL, "open %s", path);
    memset(&tables, 0, sizeof(tables));
    CHECK(ds1_items_load_tables(f, &tables) == 1, "IT1R/NAME tables load");
    CHECK(tables.nit1r == DS1_ITEM1R_MAX, "115 IT1R rows");
    /* arg A names the instance TABLE SLOT: slot 0 is an empty pool record
     * here, and its +0x14 byte is what the +0x14 gate reads — zero it. */
    tables.item[0].enchant = 0;
    for (i = 0; i < tables.nit1r; i++) {
        int want = 0;
        unsigned m = (unsigned)tables.it1r[i].material;
        /* only the bit-0x80 guard is verified for real rows; the nibble map
         * applies only when bit 7 is clear */
        if (!(m & 0x80)) {
            unsigned nib = m & 0x0f;
            if (nib == 0)
                want = -2;
            else if (nib >= 1 && nib <= 3) /* slots 1,2,3 all -> -1 */
                want = -1;
        }
    CHECK(ds1_item_material_mod(&tables, 0, i) == want,
              "real IT1R[%d] material 0x%02x -> %d", i, m, want);
    }
}

/* ====================================================================== */

typedef void (*tfn)(engine_arena *);

static int show(const char *name, const char *oracle, tfn fn)
{
    pid_t pid;
    int status = 0;
    fflush(NULL);
    pid = fork();
    assert(pid >= 0);
    if (pid == 0) {
        fn(engine_arena_create(8 * 1024 * 1024));
        fflush(NULL);
        _exit(0);
    }
    if (waitpid(pid, &status, 0) != pid)
        status = -1;
    if (WIFEXITED(status) && WEXITSTATUS(status) == 0) {
        printf("PASS %-18s oracle %s\n", name, oracle);
        return 0;
    }
    printf("FAIL %-18s oracle %s (%s)\n", name, oracle,
           WIFSIGNALED(status) ? "assert" : "exit");
    return 1;
}

static const struct {
    const char *name;
    tfn fn;
    const char *oracle;
} TESTS[] = {
    {"sentinels", test_sentinels, "@0x5ebb3"},
    {"material bit7", test_high_bit, "@0x5ebd1"},
    {"instance +0x14", test_instance_field, "@0x5ebe1"},
    {"nibble map", test_nibble_map, "@0x5ebf8"},
    {"indexing", test_indexing, "@0x5ebc1/@0x5ebd6"},
    {"oob defensive", test_oob, "@0x5eba9 (INFERRED)"},
    {"real IT1R", test_real_table, "@0x5eba9 + GPLDATA"},
};

int main(void)
{
    int i, failed = 0;

    for (i = 0; i < (int)(sizeof(TESTS) / sizeof(TESTS[0])); i++)
        failed += show(TESTS[i].name, TESTS[i].oracle, TESTS[i].fn);

    if (failed) {
        printf("test_itemmod: %d of %d oracle groups FAIL (implementation "
               "TODO)\n",
               failed, (int)(sizeof(TESTS) / sizeof(TESTS[0])));
        return 1;
    }
    printf("test_itemmod: all checks passed\n");
    return 0;
}
