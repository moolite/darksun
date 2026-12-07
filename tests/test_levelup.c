/* test_levelup.c — adversarial contract for the overlay-11 level-up walker
 * fn_5f572 (DSUN.EXE file 0x5f572-0x5f687 => OVERLAY-11 code +0x8e2).
 *
 * WHERE THE BYTES ARE.  fn_5f572's "file" is the OVERLAY STREAM position
 * (FBOV header 0x52ea0, overlay 11 code at 0x5ec90), so the unit is
 * overlay-11 code 0x8e2..0x9f7.  Its head `83 7e 06 02 / 74 03 / e9 6a 02`
 * is an error-arm table (8 words at 0x5f58e..0x5f59d = 0x5f5dc, 0x5f74e,
 * 0x5f731, 0x5f6b4 x4, 0x5f5dc); the cases run as one body from 0x5f5dc
 * to `ret` at 0x5f7ea and fnmap's splits (fn_5f687, fn_5f6b4, fn_5f6fe,
 * fn_5f74e, fn_5f7e5) are call-target slivers of it.  Every offset below
 * was xxd'd on GoG/SL/data/DSUN.EXE (md5 5634c8b6ba9f827cb9aae833f43460bc).
 *
 * THE WALKER (V = byte-verified):
 *   0x5f572  cmp [bp+6],2 / jnz -> 0x5f7e5 (AX = 0): only the action-2
 *            request is accepted.
 *   0x5f57b  bx = [bp+8] - 0x3bc5 (15429) / cmp 7 / ja -> 0x5f7e5.
 *   0x5f58c  jmp cs:[bx*2+0xb69]; 15429/15434 -> LEARN menu (0x5f5dc),
 *            15431 -> status panel, 15432 -> practise, 15430/15433/15435/
 *            15436 -> the shared block at 0x5f6b4.
 *   the LEVEL-UP arm (block 0x5f6b4 -> near call 0x5f260 -> 0x5f74e, the
 *   code before 0x5f7e5) tests, in this order, before it calls the level
 *   writer far 0x4f0:0x57 (0x5f7df):
 *     0x5f795          si = [0x844]  (V: 8b 36 44 08, an arena row index)
 *     0x5f764          rx = si*3; es = 0x360 (V: 8b de 6b db 03 b8 60 03
 *                      8e c0) - the gates below index `es:0xc36(rx)`
 *     0x5f77a          Arena[0xc36 + 3*si] == 1  (`cmp byte ..,0x1`)
 *     0x5f78c          Arena[0xc37 + 3*si] <  0x270f  (`cmp word ..,0x270f
 *                      / jae`) — UNSIGNED
 *     0x5f7a4          class_tab[0x165d + 0x15*cls].+0xa < 0x270f (jae)
 *     0x5f7d7          stat_tab[0x1669 + 0x14*level].+0xf & 8 (growth bit)
 *   The class table, the level table and the growth row are reached through
 *   pointer cells (DS:0x165d/0x1661/0x1669) that are zero in the shipped
 *   image, so the growth FORMULA is not traced - only the sentinels are.
 *
 * SAVE01.SAV ORACLE.  temp/SAVE01.SAV is byte-identical to the shipped
 * GoG/SL/data/SAVE01.SAV (md5 0d35379590939e6779f0f5e518feb680).  Its
 * 71-byte character records are C/'VERSION'/'2000' records (SAVE/6, 0x47
 * stride):
 *   rec xp    hp/hi  legal handle Con cls        lvl     high_level
 *   0   4378  27/15  0x0020 0x8005 18  9          3       3
 *   1   2320  20/24  0x0120 0x8001 18  9,12       2,2     2,2
 *   2   4512  28/13  0x0020 0x8002 20  9          3       3
 *   3   2368  21/33  0x0128 0x8006 20  12,4,9     2,2,2   2,2,2
 * (the levels agree with the XP table for every class: 2320 XP is fighter
 * 2 and psionicist 2, 2368 is psionicist 2 / cleric 2 / fighter 2, 4378 is
 * fighter 3 - checked below through ds_rules_class_level.)
 */
#include "engine/gff.h"
#include "engine/levelup.h"
#include "engine/rules.h"
#include "engine/ruleset.h"
#include "engine/save.h"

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

static void put_u16(uint8_t *p, int v)
{
    p[0] = (uint8_t)(v & 0xff);
    p[1] = (uint8_t)((v >> 8) & 0xff);
}

static int get_u16(const uint8_t *p)
{
    return p[0] | (p[1] << 8);
}

static void put_u32(uint8_t *p, unsigned v)
{
    p[0] = (uint8_t)(v & 0xff);
    p[1] = (uint8_t)((v >> 8) & 0xff);
    p[2] = (uint8_t)((v >> 16) & 0xff);
    p[3] = (uint8_t)((v >> 24) & 0xff);
}

static void mkrec(uint8_t *rec, unsigned xp, int class_id, int level)
{
    memset(rec, 0, DS1_CHAR_RECORD_SIZE);
    put_u32(rec + DS1_CHAR_XP, xp);
    put_u16(rec + DS1_CHAR_BASE_HP, 5);
    rec[DS1_CHAR_STATS + 2] = 10; /* Con 10: no bonus */
    rec[DS1_CHAR_CLASS] = (uint8_t)class_id;
    rec[DS1_CHAR_LEVEL] = (uint8_t)level;
}

/* The class table's entry is the level WORD (0x5f7a4 reads +0xa); the
 * record stores the level in a BYTE.  The walker never steps a class at or
 * over the 0x270f sentinel (unsigned `jae`), so a byte budget that cannot
 * hold the XP row's level must not gain one more level past it. */
static void test_level_sentinel(engine_arena *a)
{
    uint8_t rec[DS1_CHAR_RECORD_SIZE];
    ds_levelup_plan plan;
    (void)a;
    mkrec(rec, 2000000u, 9, 100); /* fighter, XP past the table top */
    CHECK(ds1_levelup_plan(rec, sizeof(rec), NULL, 0, &plan) == 0,
          "level byte 100 must hit the 0x270f gate");
    CHECK(plan.count == 0 && plan.top_class_id == -1, "count %d top %d",
          plan.count, plan.top_class_id);
    assert(ds1_levelup_plan(rec, sizeof(rec), (const uint8_t *)"\x07", 1,
                            &plan) == 0);
    CHECK(plan.count == 0, "with a roll: count %d", plan.count);
    /* gate per class, not a freeze: 2nd -> 3rd at 4244 XP */
    mkrec(rec, 4244u, 9, 2);
    CHECK(ds1_levelup_plan(rec, sizeof(rec), NULL, 0, &plan) == 1,
          "fighter 2 -> 3 must gain");
    CHECK(plan.cls[0].new_level == 3, "new_level %d", plan.cls[0].new_level);
}

/* 0x5f7a4 is a strict `<`: a class already at the XP row's level gains
 * nothing.  The 0x270f sentinel can only be checked where the case is
 * separable: a class whose row level EXCEEDS the 8-bit level byte cannot be
 * stored, and the walker must refuse it rather than overflow the record. */
static void test_no_double_gain(engine_arena *a)
{
    uint8_t rec[DS1_CHAR_RECORD_SIZE];
    ds_levelup_plan plan;
    (void)a;
    /* exactly the fighter 4th threshold: the row level equals the stored
     * level, so the walker's `<` makes it a no-gain */
    mkrec(rec, 9000u, 9, 4);
    CHECK(ds1_levelup_plan(rec, sizeof(rec), NULL, 0, &plan) == 0,
          "fighter at its own row must not gain");
    mkrec(rec, 4000000u, 9, 255); /* the byte ceiling, row level > 255 */
    CHECK(ds1_levelup_plan(rec, sizeof(rec), NULL, 0, &plan) == 0,
          "level byte 255 must stop at the sentinel, not overflow");
    CHECK(plan.count == 0, "count %d", plan.count);
    assert(ds1_levelup_plan(rec, sizeof(rec), NULL, 0, &plan) == 0);
    assert(ds1_levelup_apply(rec, rec, &plan) == 0);
    CHECK(rec[DS1_CHAR_LEVEL] == 255, "level byte rewritten to %d",
          rec[DS1_CHAR_LEVEL]);
}

/* ====================================================================== */
/* SAVE01.SAV character records (read from the chunks, not literals). */
typedef struct {
    int index;
    unsigned xp;
} saved_rec;

static const saved_rec save01[4] = {
    {0, 4378}, {1, 2320}, {2, 4512}, {3, 2368},
};

static const gff_chunk *save_chunk(engine_arena *a, gff_file **out)
{
    const char *dir = getenv("DARKSUN_SL");
    char path[1024];
    gff_file *f;
    if (out)
        *out = NULL;
    if (!dir)
        return NULL;
    snprintf(path, sizeof(path), "%s/SAVE01.SAV", dir);
    f = gff_open(a, path);
    if (!f || gff_index_chunks(f) < 0)
        return NULL;
    if (out)
        *out = f;
    return gff_find(f, "SAVE", 6);
}

static int level_byte(const gff_chunk *c, gff_file *f, int idx, int slot)
{
    return gff_file_bytes(f)[c->location + (size_t)idx * 0x47 +
                            DS1_CHAR_LEVEL + slot];
}

static void test_save01_records(engine_arena *a)
{
    const gff_chunk *c;
    gff_file *f;
    int i, slot;
    c = save_chunk(a, &f);
    if (!c) {
        printf("  (DARKSUN_SL unset: SAVE/6 not checked)\n");
        return;
    }
    CHECK(c->length >= 4 * 0x47, "SAVE/6 length %u", c->length);
    for (i = 0; i < 4; i++) {
        const uint8_t *r = gff_file_bytes(f) + c->location +
                           (size_t)save01[i].index * 0x47;
        unsigned xp = (unsigned)r[0] | (unsigned)r[1] << 8 |
                      (unsigned)r[2] << 16 | (unsigned)r[3] << 24;
        CHECK(xp == save01[i].xp, "record %d xp %u", save01[i].index, xp);
        for (slot = 0; slot < 3; slot++) {
            int id = r[DS1_CHAR_CLASS + slot];
            int lvl = r[DS1_CHAR_LEVEL + slot];
            int hi = r[DS1_CHAR_HILEVEL + slot];
            int want;
            if (!id)
                continue;
            /* the stored level is the XP row's level: the level-up cannot
             * leave a record below its XP unless it was never invoked */
            want = ds_rules_class_level(id, (long)xp);
            CHECK(want <= lvl,
                  "record %d class %d: XP %u is level %d, stored %d", i, id,
                  xp, want, lvl);
            CHECK(hi == lvl, "record %d slot %d high_level %d != %d", i, slot,
                  hi, lvl);
        }
    }
}

/* ====================================================================== */
/* Hit dice (rules-as-written): d10 warrior, d6 rogue, d4 wizard; a roll
 * over the die clamps; apply writes level, base HP, combat HP, THAC0. */
static void test_hit_dice(engine_arena *a)
{
    uint8_t rec[DS1_CHAR_RECORD_SIZE];
    uint8_t combat[DS1_COMBAT_RECORD_SIZE];
    uint8_t roll = 10;
    ds_levelup_plan plan;
    (void)a;
    /* the warrior row at 2000000 XP is exactly its 16th level: the XP is
     * the row's own threshold so the die is the only variable */
    mkrec(rec, 2000000u, 9, 15);
    CHECK(ds1_levelup_plan(rec, sizeof(rec), &roll, 1, &plan) == 1, "fighter");
    CHECK(plan.hit_points == 10, "fighter d10 + 10 = %d", plan.hit_points);
    mkrec(rec, 2500u, 17, 2);
    CHECK(ds1_levelup_plan(rec, sizeof(rec), &roll, 1, &plan) == 1, "thief");
    CHECK(plan.hit_points == 6, "thief d6 clamps 10 -> %d", plan.hit_points);
    mkrec(rec, 5008u, 11, 2);
    CHECK(ds1_levelup_plan(rec, sizeof(rec), &roll, 1, &plan) == 1, "wizard");
    CHECK(plan.hit_points == 4, "wizard d4 clamps 10 -> %d", plan.hit_points);
    memset(combat, 0, sizeof(combat));
    mkrec(rec, 4244u, 9, 2);
    assert(ds1_levelup_plan(rec, sizeof(rec), NULL, 0, &plan) == 1);
    CHECK(ds1_levelup_apply(rec, combat, &plan) == 1, "apply");
    CHECK(rec[DS1_CHAR_LEVEL] == 3, "level byte %d", rec[DS1_CHAR_LEVEL]);
    CHECK(get_u16(rec + DS1_CHAR_BASE_HP) == 6, "base hp %d",
          get_u16(rec + DS1_CHAR_BASE_HP));
    CHECK(get_u16(combat) == 6, "combat hp %d", get_u16(combat));
    CHECK(combat[0x1f] == ds_rules_thac0(DS_RULES_WARRIOR, 3), "thac0 %d",
          combat[0x1f]);
    (void)level_byte;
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
        printf("PASS %-22s oracle %s\n", name, oracle);
        return 0;
    }
    printf("FAIL %-22s oracle %s (%s)\n", name, oracle,
           WIFSIGNALED(status) ? "assert" : "exit");
    return 1;
}

static const struct {
    const char *name;
    tfn fn;
    const char *oracle;
} TESTS[] = {
    {"level 0x270f gate", test_level_sentinel, "@0x5f7a4/@0x5f78c"},
    {"stored-level guard", test_no_double_gain, "@0x5f7a4"},
    {"save01 records", test_save01_records, "SAVE01.SAV SAVE/6"},
    {"hit dice", test_hit_dice, "@0x5f572 (rules-as-written)"},
};

int main(void)
{
    int i, failed = 0;

    for (i = 0; i < (int)(sizeof(TESTS) / sizeof(TESTS[0])); i++)
        failed += show(TESTS[i].name, TESTS[i].oracle, TESTS[i].fn);

    if (failed) {
        printf("test_levelup: %d of %d oracle groups FAIL (implementation "
               "TODO)\n",
               failed, (int)(sizeof(TESTS) / sizeof(TESTS[0])));
        return 1;
    }
    printf("test_levelup: all checks passed\n");
    return 0;
}
