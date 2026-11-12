/* test_toc.c — TOC chunk-index regression.
 *
 * Synthetic GFF fixture: segmented types listed BEFORE the indexed GFFI
 * chunk they resolve through (the GPLDATA layout), multiple runs per type,
 * a trailing-space kind ("PAL " vs caller "PAL"), plus malformed variants.
 * With DARKSUN_SL set, also checks the real GPLDATA.GFF chunk census.
 */
#define _POSIX_C_SOURCE 200809L

#include "engine/gff.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);   \
            return 1;                                                        \
        }                                                                    \
    } while (0)

static void put32(uint8_t *b, size_t off, uint32_t v)
{
    b[off + 0] = (uint8_t)(v & 0xff);
    b[off + 1] = (uint8_t)((v >> 8) & 0xff);
    b[off + 2] = (uint8_t)((v >> 16) & 0xff);
    b[off + 3] = (uint8_t)((v >> 24) & 0xff);
}

static void put16(uint8_t *b, size_t off, uint16_t v)
{
    b[off + 0] = (uint8_t)(v & 0xff);
    b[off + 1] = (uint8_t)((v >> 8) & 0xff);
}

/* TOC layout produced by build_fixture() (offsets inside the TOC):
 *   0x08  u16 num_types = 4
 *   0x0a  "AAAA" segmented: runs (1,2) (5,1) -> GFFI id 0
 *   0x2e  "PAL " indexed: id 1000
 *   0x42  "BBBB" indexed: ids 10, 11
 *   0x62  "GFFI" indexed: id 0 -> secondary table at 0xc0
 * table_size = 0x76
 */
static const uint32_t TOC_OFF = 0x100;
static const uint32_t TOC_SIZE = 0x76;

static void build_fixture(uint8_t *b)
{
    memset(b, 0, 0x200);
    memcpy(b, "GFFI", 4);
    put32(b, 4, 0x00030000u);
    put32(b, 8, 28);
    put32(b, 12, TOC_OFF);
    put32(b, 16, TOC_SIZE);
    put32(b, 20, 0);
    put32(b, 24, 1);

    /* chunk payloads */
    put32(b, 0x80, 0x11111111u); /* AAAA 1, len 8 */
    put32(b, 0x84, 0x11111111u);
    put32(b, 0x88, 0x22222222u); /* AAAA 2, len 8 */
    put32(b, 0x8c, 0x22222222u);
    put32(b, 0x90, 0x33333333u); /* AAAA 5, len 4 */
    memcpy(b + 0xa0, "bbbbbb", 6);  /* BBBB 10, len 6 */
    memcpy(b + 0xa6, "BBBBBB", 6);  /* BBBB 11, len 6 */
    memcpy(b + 0xb0, "pal!", 4);    /* PAL  1000, len 4 */
    /* GFFI secondary table: entry_count + {loc,len} entries */
    put32(b, 0xc0, 3);
    put32(b, 0xc4, 0x80);
    put32(b, 0xc8, 8);
    put32(b, 0xcc, 0x88);
    put32(b, 0xd0, 8);
    put32(b, 0xd4, 0x90);
    put32(b, 0xd8, 4);

    /* TOC */
    put32(b, TOC_OFF + 0, 8); /* types_offset */
    put32(b, TOC_OFF + 4, 0); /* free_list */
    put16(b, TOC_OFF + 8, 4); /* num_types */
    {
        uint32_t o = TOC_OFF + 10;
        /* AAAA segmented, GFFI id 0, two runs */
        memcpy(b + o, "AAAA", 4);
        put32(b, o + 4, 0x80000003u);
        put32(b, o + 8, 3);  /* seg_count */
        put32(b, o + 12, 0); /* seg_loc_id: GFFI id 0 */
        put32(b, o + 16, 2); /* num_entries (runs) */
        put32(b, o + 20, 1); /* run: first id 1 */
        put32(b, o + 24, 2); /* run: 2 chunks */
        put32(b, o + 28, 5); /* run: first id 5 */
        put32(b, o + 32, 1); /* run: 1 chunk */
        o += 36;
        /* PAL  indexed */
        memcpy(b + o, "PAL ", 4);
        put32(b, o + 4, 1);
        put32(b, o + 8, 1000);
        put32(b, o + 12, 0xb0);
        put32(b, o + 16, 4);
        o += 20;
        /* BBBB indexed */
        memcpy(b + o, "BBBB", 4);
        put32(b, o + 4, 2);
        put32(b, o + 8, 10);
        put32(b, o + 12, 0xa0);
        put32(b, o + 16, 6);
        put32(b, o + 20, 11);
        put32(b, o + 24, 0xa6);
        put32(b, o + 28, 6);
        o += 32;
        /* GFFI indexed (last, like GPLDATA) */
        memcpy(b + o, "GFFI", 4);
        put32(b, o + 4, 1);
        put32(b, o + 8, 0);
        put32(b, o + 12, 0xc0);
        put32(b, o + 16, 28);
        o += 20;
        if (o - TOC_OFF != TOC_SIZE)
            fprintf(stderr, "fixture: TOC size %u != %u\n", o - TOC_OFF,
                    TOC_SIZE);
    }
}

static int write_tmp(char *path, size_t cap, const uint8_t *buf, size_t n)
{
    int fd;
    snprintf(path, cap, "/tmp/darksun_toc_XXXXXX");
    fd = mkstemp(path);
    if (fd < 0)
        return -1;
    if (write(fd, buf, n) != (ssize_t)n) {
        close(fd);
        unlink(path);
        return -1;
    }
    close(fd);
    return 0;
}

static int count_kind(gff_file *f, const char *kind)
{
    int i, n = 0;
    for (i = 0; i < gff_chunk_count(f); i++) {
        const gff_chunk *c = gff_chunk_at(f, i);
        if (memcmp(c->kind, kind, 4) == 0)
            n++;
    }
    return n;
}

static int test_synthetic(void)
{
    uint8_t b[0x200];
    char path[64];
    engine_arena *a;
    gff_file *f;
    const gff_chunk *c;

    build_fixture(b);
    CHECK(write_tmp(path, sizeof(path), b, sizeof(b)) == 0);
    a = engine_arena_create(1 << 20);
    CHECK(a != NULL);
    f = gff_open(a, path);
    unlink(path);
    CHECK(f != NULL);
    /* 3 segmented + PAL + 2 BBBB + the GFFI chunk itself */
    CHECK(gff_index_chunks(f) == 7);
    CHECK(gff_chunk_count(f) == 7);

    /* segmented type resolved through GFFI id 0 (GFFI is last in the TOC) */
    c = gff_find(f, "AAAA", 1);
    CHECK(c && c->location == 0x80 && c->length == 8);
    c = gff_find(f, "AAAA", 2);
    CHECK(c && c->location == 0x88 && c->length == 8);
    c = gff_find(f, "AAAA", 5);
    CHECK(c && c->location == 0x90 && c->length == 4);
    CHECK(gff_find(f, "AAAA", 3) == NULL);

    c = gff_find(f, "BBBB", 10);
    CHECK(c && c->location == 0xa0 && c->length == 6);
    c = gff_find(f, "BBBB", 11);
    CHECK(c && c->location == 0xa6 && c->length == 6);

    /* short caller string must match the space-padded kind */
    c = gff_find(f, "PAL", 1000);
    CHECK(c && c->location == 0xb0 && c->length == 4);
    CHECK(gff_find(f, "GFFI", 0) != NULL);

    /* idempotent: a second index call must not duplicate chunks */
    CHECK(gff_index_chunks(f) == 7);
    engine_arena_destroy(a);

    /* malformed: GFFI entry_count disagrees with the runs */
    build_fixture(b);
    put32(b, 0xc0, 4);
    CHECK(write_tmp(path, sizeof(path), b, sizeof(b)) == 0);
    a = engine_arena_create(1 << 20);
    f = gff_open(a, path);
    unlink(path);
    CHECK(f != NULL);
    CHECK(gff_index_chunks(f) < 0);
    CHECK(gff_index_chunks(f) < 0); /* no partial index left behind */
    engine_arena_destroy(a);

    /* malformed: seg_count disagrees with the run list */
    build_fixture(b);
    put32(b, TOC_OFF + 18, 9); /* AAAA seg header begins at TOC+0x12 */
    CHECK(write_tmp(path, sizeof(path), b, sizeof(b)) == 0);
    a = engine_arena_create(1 << 20);
    f = gff_open(a, path);
    unlink(path);
    CHECK(f != NULL);
    CHECK(gff_index_chunks(f) < 0);
    engine_arena_destroy(a);

    /* malformed: TOC truncated inside the type list */
    build_fixture(b);
    put32(b, 16, 20);
    CHECK(write_tmp(path, sizeof(path), b, sizeof(b)) == 0);
    a = engine_arena_create(1 << 20);
    f = gff_open(a, path);
    unlink(path);
    CHECK(f != NULL);
    CHECK(gff_index_chunks(f) < 0);
    engine_arena_destroy(a);

    printf("test_toc: synthetic fixture OK\n");
    return 0;
}

static int test_real_gpldata(void)
{
    const char *dir = getenv("DARKSUN_SL");
    char path[512];
    engine_arena *a;
    gff_file *f;
    int i, j, n;

    if (!dir || !*dir) {
        printf("test_toc: real GPLDATA skipped (DARKSUN_SL not set)\n");
        return 0;
    }
    snprintf(path, sizeof(path), "%s/GPLDATA.GFF", dir);
    a = engine_arena_create(64 * 1024 * 1024);
    f = gff_open(a, path);
    if (!f || gff_index_chunks(f) < 0) {
        fprintf(stderr, "test_toc: FAIL: cannot index %s\n", path);
        return 1;
    }
    n = gff_chunk_count(f);
    CHECK(n == 1084);
    /* per-kind census (GFFI is the LAST TOC type in this file) */
    CHECK(count_kind(f, "GPLI") == 1);
    CHECK(count_kind(f, "GPLX") == 1);
    CHECK(count_kind(f, "NAME") == 1);
    CHECK(count_kind(f, "PORT") == 112);
    CHECK(count_kind(f, "PAL ") == 45);
    CHECK(count_kind(f, "WALL") == 664);
    CHECK(count_kind(f, "MAS ") == 33);
    CHECK(count_kind(f, "GPL ") == 217);
    CHECK(gff_find(f, "GPL", 1) != NULL);
    CHECK(gff_find(f, "GPL", 217) != NULL);
    CHECK(gff_find(f, "WALL", 100) != NULL);
    CHECK(gff_find(f, "MAS", 2) != NULL);
    CHECK(gff_find(f, "PORT", 100) != NULL);
    CHECK(gff_find(f, "PAL", 45) != NULL); /* 3-char lookup */

    /* chunk locations must not overlap */
    for (i = 0; i < n; i++) {
        const gff_chunk *ci = gff_chunk_at(f, i);
        for (j = i + 1; j < n; j++) {
            const gff_chunk *cj = gff_chunk_at(f, j);
            uint64_t ai = ci->location, bi = ai + ci->length;
            uint64_t aj = cj->location, bj = aj + cj->length;
            if (ai < bj && aj < bi) {
                fprintf(stderr, "test_toc: FAIL: %s/%d overlaps %s/%d\n",
                        ci->kind, ci->id, cj->kind, cj->id);
                return 1;
            }
        }
    }
    printf("test_toc: GPLDATA census OK (%d chunks)\n", n);
    engine_arena_destroy(a);
    return 0;
}

int main(void)
{
    if (test_synthetic() != 0)
        return 1;
    if (test_real_gpldata() != 0)
        return 1;
    return 0;
}
