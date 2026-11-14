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
#include "engine/gpl.h"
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

static long on_request(void *ud, int code, int32_t object, long a2, long a3)
{
    (void)ud;
    fprintf(stderr, "  request %d (%s) obj=%ld a2=%ld a3=%ld\n", code,
            gpl_request_name(code), (long)object, a2, a3);
    return 0;
}

static long on_service(void *ud, unsigned opcode, const long *params,
                       int nparams)
{
    int i;
    (void)ud;
    fprintf(stderr, "  service %02x %s", opcode,
            gpl_opcode_name(opcode) ? gpl_opcode_name(opcode) : "??");
    for (i = 0; i < nparams; i++)
        fprintf(stderr, " %ld", params[i]);
    fputc('\n', stderr);
    return 0;
}

static long on_search(void *ud, long target, const uint8_t *tail,
                      size_t tail_len)
{
    (void)ud;
    (void)tail;
    fprintf(stderr, "  search target=%ld tail=%zu bytes\n", target, tail_len);
    return 0;
}

static long on_setrecord(void *ud, unsigned object, const uint8_t *fields,
                         int depth, long value)
{
    (void)ud;
    (void)fields;
    fprintf(stderr, "  setrecord obj=0x%x depth=%d value=%ld\n", object,
            depth, value);
    return 0;
}

/* Complex 0xB1/0xBF access: log the live object and its field chain so field
 * numbering can be recovered without guessing from the static bytes. */
static long on_field(void *ud, unsigned object, const uint8_t *fields,
                     int depth, long pc)
{
    int i;
    (void)ud;
    fprintf(stderr, "  field pc=%06lx obj=0x%04x depth=%d ids=", (long)pc,
            object, depth);
    for (i = 0; i < depth; i++)
        fprintf(stderr, "%02x%s", fields[i], i + 1 < depth ? ":" : "");
    fputc('\n', stderr);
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
    {
        gpl_host host;
        memset(&host, 0, sizeof(host));
        host.request = on_request;
        host.service = on_service;
        host.search = on_search;
        host.setrecord = on_setrecord;
        gpl_vm_set_host(v, &host);
    }
    gpl_vm_set_step_limit(v, limit);
    gpl_vm_set_fields(v, NULL, on_field);
    rc = gpl_vm_run(v, (int32_t)id, (size_t)entry);
    printf("GPL %ld entry %ld: %s after %ld steps\n", id, entry,
           rc == 0 ? "stopped" : "VM error/step limit", gpl_vm_steps(v));
    engine_arena_destroy(a);
    return rc == 0 ? 0 : 1;
}
