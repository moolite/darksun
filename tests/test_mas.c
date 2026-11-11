/* test_mas.c — trigger registration from real region master scripts.
 * Verifies the opends anchor: region 57's MAS contains
 * `move boxtrigger 26, 90, 5, 2, 1689, 268, 0`. */
#include "engine/gplvm.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void)
{
    const char *dir = getenv("DARKSUN_SL");
    engine_arena *a;
    gff_file *f;
    gpl_vm *v57;
    const gff_chunk *mas57, *mas2;
    int n57, n2, i, found = 0;

    if (!dir || !*dir) {
        printf("test_mas: SKIP (DARKSUN_SL not set)\n");
        return 0;
    }
    a = engine_arena_create(64 * 1024 * 1024);
    {
        char path[512];
        snprintf(path, sizeof(path), "%s/GPLDATA.GFF", dir);
        f = gff_open(a, path);
        fprintf(stderr, "dbg: path=%s f=%p\n", path, (void *)f);
    }
    if (!f || gff_index_chunks(f) < 0) {
        fprintf(stderr, "dbg: index ret=%d err=%s\n", f ? gff_index_chunks(f) : -2, f ? "f" : "null");
        printf("test_mas: SKIP (GPLDATA not found)\n");
        return 0;
    }
    v57 = gpl_vm_create(a, f);
    mas57 = gff_find(f, "MAS ", 57);
    mas2 = gff_find(f, "MAS ", 2);
    if (!mas57 || !mas2) {
        printf("test_mas: SKIP (region MAS chunks absent)\n");
        return 0;
    }
    n57 = gpl_vm_register_triggers(v57, gff_file_bytes(f) + mas57->location,
                                   mas57->length, 57);
    if (n57 < 0) {
        fprintf(stderr, "test_mas: FAIL: MAS 57 malformed\n");
        return 1;
    }
    printf("MAS 57 triggers: %d\n", n57);

    for (i = 0; i < gpl_vm_trigger_count(v57); i++) {
        const gpl_trigger *t = gpl_vm_trigger_at(v57, i);
        if (t->kind == 0x6A && t->x == 26 && t->y == 90 && t->w == 5 &&
            t->h == 2 && (long)t->entry == 1689 && t->chunk == 268 &&
            t->aux == 0) {
            found = 1;
            printf("anchor found: move boxtrigger 26,90 5x2 -> chunk 268 @ %04zx\n",
                   t->entry);
        }
    }
    if (!found) {
        /* KNOWN ISSUE: GPLDATA's TOC has GFFI as the LAST type; our
         * segmented resolution requires it earlier. The parse stops at
         * PORT (runs mismatch) before reaching WALL/MAS/GPL. Needs a
         * byte-level walk of GPLDATA's TOC to find the correct seg
         * header stride. Until fixed, chunk 268 (the anchor target)
         * never resolves. */
        fprintf(stderr, "test_mas: FAIL: anchor boxtrigger not found "
                        "(GPLDATA seg resolution incomplete)\n");
        return 1;
    }
    printf("test_mas: OK\n");
    return 0;
}
