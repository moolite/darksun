/* test_gff.c — golden assertions against real game files.
 * Skips (prints SKIP) when the GOG install is absent, fails loudly on
 * wrong decode when present. Paths via env DARKSUN_SL. */
#include "engine/gff.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
            return 1;                                                        \
        }                                                                    \
    } while (0)

static int test_backsave(engine_arena *a, const char *dir)
{
    char path[512];
    gff_file *f;
    gff_def defs[4];
    gff_field fld[4];
    int nf;
    snprintf(path, sizeof(path), "%s/BACKSAVE.GFF", dir);
    f = gff_open(a, path);
    CHECK(f != NULL);
    CHECK(gff_get_header(f)->table_off == 0x25);
    CHECK(gff_get_header(f)->table_size == 0x20);
    CHECK(gff_get_header(f)->file_flags == 0);
    CHECK(gff_defs(f, defs, 4) == 1);
    CHECK(defs[0].type == 8);
    CHECK(defs[0].size == 0x1e);
    CHECK(defs[0].nfields == 1);
    nf = gff_def_fields(f, &defs[0], fld, 4);
    CHECK(nf == 1);
    CHECK(memcmp(fld[0].label, "TEXT", 4) == 0);
    CHECK(fld[0].type == 1 && fld[0].off == 0x1c && fld[0].size == 9);
    gff_close(f);
    return 0;
}

static int test_charsave(engine_arena *a, const char *dir)
{
    char path[512];
    gff_file *f;
    gff_def defs[8];
    int ndefs;
    snprintf(path, sizeof(path), "%s/CHARSAVE.GFF", dir);
    f = gff_open(a, path);
    CHECK(f != NULL);
    CHECK(gff_get_header(f)->table_off == 0x9db);
    CHECK(gff_get_header(f)->table_size == 0x188);
    CHECK(gff_get_header(f)->file_flags == 8);
    CHECK(gff_defs(f, defs, 8) == 1);
    CHECK(defs[0].type == 8 && defs[0].size == 0x186 && defs[0].nfields == 7);
    gff_close(f);
    return 0;
}

static int test_rgn02(engine_arena *a, const char *dir)
{
    char path[512];
    gff_file *f;
    gff_def defs[4];
    gff_field fld[8];
    int nf, i, saw_etab = 0, saw_rmap = 0;
    snprintf(path, sizeof(path), "%s/RGN02.GFF", dir);
    f = gff_open(a, path);
    CHECK(f != NULL);
    CHECK(gff_get_header(f)->table_off == 0x1df4c);
    CHECK(gff_get_header(f)->table_size == 0x78);
    CHECK(gff_defs(f, defs, 4) == 1);
    CHECK(defs[0].type == 8 && defs[0].size == 0x76 && defs[0].nfields == 5);
    nf = gff_def_fields(f, &defs[0], fld, 8);
    for (i = 0; i < nf; i++) {
        if (strcmp(fld[i].label, "ETAB") == 0) {
            CHECK(fld[i].off == 0x1c5e8 && fld[i].size == 0x1170);
            saw_etab = 1;
        }
        if (strcmp(fld[i].label, "RMAP") == 0) {
            CHECK(fld[i].off == 0x163e8 && fld[i].size == 0x3100);
            saw_rmap = 1;
        }
    }
    CHECK(saw_etab && saw_rmap);
    gff_close(f);
    return 0;
}

int main(void)
{
    const char *dir = getenv("DARKSUN_SL");
    engine_arena *a;
    int rc = 0;
    if (!dir || !*dir) {
        printf("test_gff: SKIP (DARKSUN_SL not set)\n");
        return 0;
    }
    a = engine_arena_create(64 * 1024 * 1024);
    rc |= test_backsave(a, dir);
    rc |= test_charsave(a, dir);
    rc |= test_rgn02(a, dir);
    engine_arena_destroy(a);
    if (rc == 0)
        printf("test_gff: OK\n");
    return rc;
}
