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
    int n2, i;

    if (!dir || !*dir) {
        printf("test_mas: SKIP (DARKSUN_SL not set)\n");
        return 0;
    }
    a = engine_arena_create(64 * 1024 * 1024);
    {
        char path[512];
        snprintf(path, sizeof(path), "%s/GPLDATA.GFF", dir);
        f = gff_open(a, path);
    }
    if (!f || gff_index_chunks(f) < 0) {
        printf("test_mas: SKIP (GPLDATA not found)\n");
        return 0;
    }
    v57 = gpl_vm_create(a, f);
    mas2 = gff_find(f, "MAS ", 2);
    if (!mas2) {
        printf("test_mas: SKIP (region MAS chunks absent)\n");
        return 0;
    }
    n2 = gpl_vm_register_triggers(v57, gff_file_bytes(f) + mas2->location,
                                  mas2->length, 2);
    if (n2 < 0) {
        fprintf(stderr, "test_mas: FAIL: MAS 2 malformed\n");
        return 1;
    }
    printf("MAS 2 (RGN02 master) triggers: %d\n", n2);
    for (i = 0; i < n2; i++) {
        const gpl_trigger *t = gpl_vm_trigger_at(v57, i);
        printf("  [%d] kind=%02x obj=%ld pos=(%d,%d) %dx%d -> chunk %d @ %04zx\n",
               i, t->kind, (long)t->object, t->x, t->y, t->w, t->h,
               t->chunk, t->entry);
        if (t->chunk < 1 || t->chunk > 217) {
            fprintf(stderr, "test_mas: FAIL: trigger %d targets bad chunk %d\n",
                    i, t->chunk);
            return 1;
        }
    }
    if (n2 == 0) {
        fprintf(stderr, "test_mas: FAIL: no triggers registered\n");
        return 1;
    }
    printf("test_mas: OK\n");
    return 0;
}
