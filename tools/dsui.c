/* dsui.c — inspect the UI resource chunks in RESOURCE.GFF.
 *
 * Usage: dsui DATADIR [--kind KIND] [--limit N] [--hex N] [--all]
 *                     [--decode KIND:ID]
 *
 * The UI art lives in RESOURCE.GFF (FONT/WIND/BUTN/EBOX/ICON/APFM/BMP).
 * This tool counts and dumps the first bytes of each chunk so the decoders
 * can be written from data. KIND is one of those four-character names.
 *
 * --decode bmp:14000 decodes one art chunk through the engine's art table
 * and prints it as ASCII, which is how a sprite id is checked by eye.
 */
#include "engine/engine.h"
#include "engine/gff.h"
#include "engine/uiart.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *UI_KINDS[] = {
    "FONT", "WIND", "BUTN", "EBOX", "ICON", "APFM", "BMP "};

static int is_ui_kind(const char *k)
{
    size_t i;
    for (i = 0; i < sizeof(UI_KINDS) / sizeof(UI_KINDS[0]); i++)
        if (strcmp(k, UI_KINDS[i]) == 0)
            return 1;
    return 0;
}

/* One decoded sprite as ASCII: any non-zero palette index is ink. */
static void preview(const uiart *art, int kind, int id)
{
    const uiart_sprite *sp = uiart_get(art, kind, id);
    int x, y, step;
    if (!sp) {
        printf("dsui: %s id=%d: not found or did not decode\n",
               kind == UIART_ICON ? "ICON" : "BMP", id);
        return;
    }
    printf("%s id=%d %dx%d frames=%d\n",
           kind == UIART_ICON ? "ICON" : "BMP", id, sp->bm.w, sp->bm.h,
           sp->frames);
    step = sp->bm.w > 160 || sp->bm.h > 100 ? 2 : 1;
    for (y = 0; y < sp->bm.h; y += step) {
        printf("    ");
        for (x = 0; x < sp->bm.w; x += step)
            printf("%c", sp->bm.px[y * sp->bm.w + x] ? '#' : '.');
        printf("\n");
    }
}

static void hexdump(const uint8_t *b, uint32_t len)
{
    uint32_t i, j;
    for (i = 0; i < len; i += 16) {
        uint32_t n = len - i < 16 ? len - i : 16;
        printf("        ");
        for (j = 0; j < n; j++)
            printf("%02x ", b[i + j]);
        printf("\n");
    }
}

int main(int argc, char **argv)
{
    const char *dir = NULL, *filter = NULL;
    char path[512];
    engine_arena *arena;
    gff_file *f;
    int nchunks, i, limit = 3, hex = 32, all = 0;
    int decode_kind = -1, decode_id = -1;
    int counts[sizeof(UI_KINDS) / sizeof(UI_KINDS[0])];

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--kind") == 0 && i + 1 < argc)
            filter = argv[++i];
        else if (strcmp(argv[i], "--limit") == 0 && i + 1 < argc)
            limit = atoi(argv[++i]);
        else if (strcmp(argv[i], "--hex") == 0 && i + 1 < argc)
            hex = atoi(argv[++i]);
        else if (strcmp(argv[i], "--all") == 0)
            all = 1;
        else if (strcmp(argv[i], "--decode") == 0 && i + 1 < argc) {
            const char *spec = argv[++i];
            const char *colon = strchr(spec, ':');
            if (!colon) {
                fprintf(stderr, "dsui: --decode needs KIND:ID\n");
                return 2;
            }
            decode_kind = (colon - spec) >= 4 &&
                                  memcmp(spec, "icon", 4) == 0
                              ? UIART_ICON
                              : UIART_BMP;
            decode_id = atoi(colon + 1);
        }
        else if (argv[i][0] != '-')
            dir = argv[i];
        else {
            fprintf(stderr, "dsui: unknown option %s\n", argv[i]);
            return 2;
        }
    }
    if (!dir) {
        fprintf(stderr, "usage: dsui DATADIR [--kind KIND] [--limit N] "
                        "[--hex N] [--all] [--decode KIND:ID]\n");
        return 2;
    }
    snprintf(path, sizeof(path), "%s/RESOURCE.GFF", dir);
    arena = engine_arena_create(64 * 1024 * 1024);
    f = gff_open(arena, path);
    if (!f) {
        fprintf(stderr, "dsui: cannot open %s\n", path);
        return 1;
    }
    nchunks = gff_index_chunks(f);
    if (nchunks < 0) {
        fprintf(stderr, "dsui: cannot index %s\n", path);
        return 1;
    }
    memset(counts, 0, sizeof(counts));
    for (i = 0; i < nchunks; i++) {
        const gff_chunk *c = gff_chunk_at(f, i);
        size_t k;
        if (!c || !is_ui_kind(c->kind))
            continue;
        for (k = 0; k < sizeof(UI_KINDS) / sizeof(UI_KINDS[0]); k++)
            if (strcmp(c->kind, UI_KINDS[k]) == 0)
                counts[k]++;
    }
    if (decode_kind >= 0) {
        uiart art;
        int decoded = uiart_load(&art, arena, f);
        if (decoded < 0) {
            fprintf(stderr, "dsui: cannot decode the art\n");
            return 1;
        }
        printf("%s: %d art chunks decoded\n", path, decoded);
        preview(&art, decode_kind, decode_id);
        engine_arena_destroy(arena);
        return 0;
    }
    printf("%s: %d chunks\n", path, nchunks);
    for (i = 0; i < (int)(sizeof(UI_KINDS) / sizeof(UI_KINDS[0])); i++)
        printf("  %.4s %d\n", UI_KINDS[i], counts[i]);
    for (i = 0; i < nchunks; i++) {
        const gff_chunk *c = gff_chunk_at(f, i);
        const uint8_t *b;
        int dumped;
        if (!c || !is_ui_kind(c->kind))
            continue;
        if (filter && strcmp(c->kind, filter) != 0)
            continue;
        if (!all) {
            /* per-kind first `limit` chunks */
            size_t k;
            int seen = 0, idx = -1;
            for (k = 0; k < sizeof(UI_KINDS) / sizeof(UI_KINDS[0]); k++)
                if (strcmp(c->kind, UI_KINDS[k]) == 0)
                    idx = (int)k;
            if (idx >= 0) {
                int j;
                for (j = 0; j < i; j++) {
                    const gff_chunk *p = gff_chunk_at(f, j);
                    if (p && strcmp(p->kind, c->kind) == 0)
                        seen++;
                }
                if (seen >= limit)
                    continue;
            }
        }
        printf("%.4s id=%d loc=0x%x len=%u\n", c->kind, c->id,
               c->location, c->length);
        b = gff_file_bytes(f) + c->location;
        dumped = c->length < (uint32_t)hex ? (int)c->length : hex;
        hexdump(b, (uint32_t)dumped);
    }
    engine_arena_destroy(arena);
    return 0;
}
