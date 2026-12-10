/* test_region_palette.c — the per-region screen palette selector.
 *
 * Checks engine/src/map/region.c against the oracle routine:
 *  - the region number IS the `PAL ` id. The loader `fn_31ADB` (file 0x26EDB,
 *    code.bin 0x21ADB) is GffGetChunk("PAL ", 0, region) -> DAC write, with
 *    no table lookup and no remap (wiki/formats/palettes.md);
 *  - GPLDATA.GFF carries exactly `PAL ` ids 1..45, one per region, so every
 *    shipped region resolves to its own block at 0x1229b7 + id * 0x300;
 *  - a region with no block of its own (0, >45) yields 0 = "no region
 *    palette" and the view falls through to CPAL/boot;
 *  - region_view_palette hands back that chunk through the DAC scaling
 *    res_dac8 (v << 2) | (v >> 4).
 * The 46-byte table at DSUN.EXE:0x4ca20 is kept under test only as a
 * historical lead: its value for 0x1A (2) is not what the screen shows.
 * Skips when the game data is not available (DARKSUN_SL). */
#include "engine/arena.h"
#include "engine/gff.h"
#include "engine/map.h"
#include "engine/res.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* From region.c: the selector's answer for a region number (the table id,
 * 0 = no region palette).  Declared here, not in map.h: only
 * region_view_palette and this test call it. */
int region_view_palette_id(const dsun_region_view *v, int region);

static int fails;

#define CHECK(cond)                                                           \
    do {                                                                      \
        if (!(cond)) {                                                        \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);   \
            fails++;                                                          \
        }                                                                     \
    } while (0)

/* The dead lead table, read straight from the shipped executable. */
static int read_exe_table(const char *dir, uint8_t *tab)
{
    char path[512];
    FILE *f;
    int ok = 0;

    snprintf(path, sizeof(path), "%s/DSUN.EXE", dir);
    f = fopen(path, "rb");
    if (!f)
        return 0;
    if (fseek(f, 0x4ca20L, SEEK_SET) == 0 && fread(tab, 1, 46, f) == 46)
        ok = 1;
    fclose(f);
    return ok;
}

static dsun_region_view *open_region(engine_arena *arena, gff_file *res,
                                     gff_file *gpl, gff_file *obj,
                                     const char *dir, int region)
{
    char path[512];
    dsun_region_view *v;

    v = (dsun_region_view *)engine_arena_alloc(arena, sizeof(*v), 8);
    if (!v)
        return NULL;
    snprintf(path, sizeof(path), "%s/RGN%02X.GFF", dir, region);
    if (region_view_init_shared(v, arena, path, res, gpl, obj) != 0)
        return NULL;
    return v;
}

static void palette_from(const uint8_t *d, engine_palette *out)
{
    int i;
    for (i = 0; i < 256; i++) {
        out->r[i] = res_dac8(d[i * 3 + 0]);
        out->g[i] = res_dac8(d[i * 3 + 1]);
        out->b[i] = res_dac8(d[i * 3 + 2]);
    }
}

static void expect_region(engine_arena *arena, gff_file *res, gff_file *gpl,
                          gff_file *obj, const char *dir, int region,
                          int pal_id)
{
    dsun_region_view *v = open_region(arena, res, gpl, obj, dir, region);
    engine_palette pal, want;
    const gff_chunk *c;

    if (!v) {
        printf("test_region_palette: RGN%02X missing, skipped\n", region);
        return;
    }
    CHECK(region_view_palette_id(v, region) == pal_id);
    c = gff_find(v->gpl, "PAL", pal_id);
    if (!c || c->length < 768) {
        CHECK(0 && "PAL chunk present");
        return;
    }
    palette_from(gff_file_bytes(v->gpl) + c->location, &want);
    CHECK(region_view_palette(v, 300, &pal) == 0);
    CHECK(memcmp(pal.r, want.r, sizeof pal.r) == 0);
    CHECK(memcmp(pal.g, want.g, sizeof pal.g) == 0);
    CHECK(memcmp(pal.b, want.b, sizeof pal.b) == 0);
}

int main(void)
{
    const char *dir = getenv("DARKSUN_SL");
    char res_p[512], gpl_p[512], obj_p[512];
    engine_arena *arena;
    gff_file *res, *gpl, *obj;
    const gff_chunk *c;
    uint8_t exe_tab[46];
    int i, have_exe;

    if (!dir) {
        printf("test_region_palette: SKIP (DARKSUN_SL unset)\n");
        return 0;
    }
    snprintf(res_p, sizeof(res_p), "%s/RESOURCE.GFF", dir);
    snprintf(gpl_p, sizeof(gpl_p), "%s/GPLDATA.GFF", dir);
    snprintf(obj_p, sizeof(obj_p), "%s/SEGOBJEX.GFF", dir);
    arena = engine_arena_create(256 * 1024 * 1024);
    if (!arena) {
        printf("test_region_palette: SKIP (no arena)\n");
        return 0;
    }
    res = gff_open(arena, res_p);
    gpl = gff_open(arena, gpl_p);
    obj = gff_open(arena, obj_p);
    if (!res || !gpl || !obj || gff_index_chunks(gpl) < 0) {
        printf("test_region_palette: SKIP (game data unreadable)\n");
        return 0;
    }

    /* --- the lead table: it exists, and 0x1A reads 2 there ----------- */
    have_exe = read_exe_table(dir, exe_tab);
    if (have_exe) {
        /* exactly why it cannot be the selector: the outside desert is 42 */
        CHECK(exe_tab[0x1A] == 2);
        CHECK(region_view_palette_id(NULL, 0x1A) != exe_tab[0x1A]);
    } else {
        printf("test_region_palette: DSUN.EXE absent, lead table not "
               "cross-checked\n");
    }

    /* --- the selector: the region number is the PAL id ---------------- */
    for (i = 1; i <= 45; i++)
        CHECK(region_view_palette_id(NULL, i) == i);
    CHECK(region_view_palette_id(NULL, 0) == 0);   /* no region palette */
    CHECK(region_view_palette_id(NULL, 0x7F) == 0);
    CHECK(region_view_palette_id(NULL, -3) == 0);

    /* --- one contiguous block per region, PAL 1 first ---------------- */
    for (i = 1; i <= 45; i++) {
        c = gff_find(gpl, "PAL", i);
        CHECK(c != NULL && c->length == 768);
        if (c)
            CHECK(c->location == 0x1229b7u + (uint32_t)(i - 1) * 0x300);
    }
    c = gff_find(gpl, "PAL", 42); /* outside desert */
    CHECK(c != NULL && c->location == 0x12a4b7);
    c = gff_find(gpl, "PAL", 41); /* prison, arena */
    CHECK(c != NULL && c->location == 0x12a1b7);
    CHECK(gff_find(gpl, "PAL", 46) == NULL);

    /* --- region_view_palette per area ------------------------------- */
    expect_region(arena, res, gpl, obj, dir, 0x1A, 0x1A);
    expect_region(arena, res, gpl, obj, dir, 0x1C, 0x1C);
    expect_region(arena, res, gpl, obj, dir, 0x2A, 0x2A);
    expect_region(arena, res, gpl, obj, dir, 0x02, 0x02);

    /* the DAC scaling, on the region 0x1A chunk */
    c = gff_find(gpl, "PAL", 0x1A);
    if (c) {
        const uint8_t *d = gff_file_bytes(gpl) + c->location;
        CHECK(res_dac8(d[0]) == (uint8_t)((d[0] << 2) | (d[0] >> 4)));
        CHECK(res_dac8(63) == 255);
        CHECK(res_dac8(0) == 0);
    }

    if (fails)
        fprintf(stderr, "test_region_palette: %d failure(s)\n", fails);
    else
        printf("test_region_palette: OK\n");
    return fails ? 1 : 0;
}
