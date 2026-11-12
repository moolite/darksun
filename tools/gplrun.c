/* gplrun.c — run a compiled GPL chunk with the engine VM (debug tool).
 *
 * Usage: gplrun GPLDATA.GFF CHUNK [ENTRY] [MAXSTEPS]
 *
 * Effects and decoded LOG/string text are printed to stderr; the exit
 * status is 0 on a normal stop, 1 on a VM error, and 2 on bad arguments.
 * The step limit (default 1,000,000) makes running untrusted scripts safe.
 */
#include "engine/engine.h"
#include "engine/gff.h"
#include "engine/gplvm.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int on_effect(void *ud, unsigned opcode, const char *name, long pc)
{
    (void)ud;
    fprintf(stderr, "  %06lx effect %02x %s\n", (long)pc, opcode,
            name ? name : "??");
    return 0;
}

static int on_text(void *ud, unsigned opcode, const char *text, long pc)
{
    (void)ud;
    fprintf(stderr, "  %06lx text[%02x]: %s\n", (long)pc, opcode, text);
    return 0;
}

int main(int argc, char **argv)
{
    engine_arena *a;
    gff_file *f;
    const gff_chunk *c;
    gpl_vm *v;
    long id, entry = 1, limit = 1000000;
    int rc;

    if (argc < 3 || argc > 5) {
        fprintf(stderr, "usage: gplrun GPLDATA.GFF CHUNK [ENTRY] [MAXSTEPS]\n");
        return 2;
    }
    id = strtol(argv[2], NULL, 0);
    if (argc >= 4)
        entry = strtol(argv[3], NULL, 0);
    if (argc >= 5)
        limit = strtol(argv[4], NULL, 0);

    a = engine_arena_create(64 * 1024 * 1024);
    f = gff_open(a, argv[1]);
    if (!f || gff_index_chunks(f) < 0) {
        fprintf(stderr, "gplrun: cannot read %s\n", argv[1]);
        return 1;
    }
    c = gff_find(f, "GPL ", (int32_t)id);
    if (!c) {
        fprintf(stderr, "gplrun: GPL chunk %ld not found\n", id);
        return 1;
    }
    v = gpl_vm_create(a, f);
    if (!v)
        return 1;
    gpl_vm_set_effects(v, NULL, on_effect);
    gpl_vm_set_text(v, NULL, on_text);
    gpl_vm_set_step_limit(v, limit);
    rc = gpl_vm_run(v, (int32_t)id, (size_t)entry);
    printf("GPL %ld entry %ld: %s after %ld steps\n", id, entry,
           rc == 0 ? "stopped" : "VM error/step limit", gpl_vm_steps(v));
    engine_arena_destroy(a);
    return rc == 0 ? 0 : 1;
}
