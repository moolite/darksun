/* gplrun.c — run a compiled GPL chunk with the engine VM (debug tool).
 *
 * Usage: gplrun GPLDATA.GFF CHUNK [ENTRY] [MAXSTEPS] [OBJECTS.GFF]
 *
 * Effects and decoded LOG/string text are printed to stderr. Complex field
 * accesses are logged; when OBJECTS.GFF is supplied (SEGOBJEX.GFF or
 * OBJEX.GFF), each access is resolved against the RDFF record named by
 * `obj & 0x7fff` and candidate byte/word values are printed.
 * The exit status is 0 on a normal stop, 1 on a VM error, and 2 on bad
 * arguments. The step limit (default 1,000,000) makes running untrusted
 * scripts safe.
 */
#include "engine/engine.h"
#include "engine/field.h"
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

static int on_text(void *ud, unsigned opcode, long style, const char *text,
                    long pc)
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

struct field_ctx {
    gff_file *objects; /* optional RDFF/OBJEX source */
};

/* Complex 0xB1/0xBF access: log the live object and its field chain so field
 * numbering can be recovered without guessing from the static bytes. */
static long on_field(void *ud, unsigned object, const uint8_t *fields,
                     int depth, long pc)
{
    struct field_ctx *ctx = (struct field_ctx *)ud;
    int i;
    fprintf(stderr, "  field pc=%06lx obj=0x%04x depth=%d ids=", (long)pc,
            object, depth);
    for (i = 0; i < depth; i++)
        fprintf(stderr, "%02x%s", fields[i], i + 1 < depth ? ":" : "");
    if (ctx && ctx->objects) {
        unsigned rec = object & 0x7fffu;
        const gff_chunk *r = gff_find(ctx->objects, "RDFF", (int32_t)rec);
        if (r) {
            const uint8_t *p = gff_file_bytes(ctx->objects) + r->location;
            fprintf(stderr, " rec=%u len=%u", rec, r->length);
            /* Only the depth-1 case is a real resolution. A longer chain is
             * `obj[X].a:b` - id `a` picks another record and `b` addresses
             * it - and this dump does not follow it, so the bytes below are
             * read from the same record and are informational only. */
            if (depth > 1)
                fprintf(stderr, " chain(not followed)");
            for (i = 0; i < depth; i++) {
                unsigned off = fields[i];
                if (off < r->length)
                    fprintf(stderr,
                            " f%02x[b=%02x w=%04x]", off, p[off],
                            off + 1 < r->length
                                ? (unsigned)p[off] |
                                      ((unsigned)p[off + 1] << 8)
                                : 0u);
            }
        } else {
            fprintf(stderr, " rec=%u missing", rec);
        }
    }
    fputc('\n', stderr);
    return 0;
}

/* Complex string access: field 0x13 is the name (RDFF offset 50); print it
 * so string-operand traces show the resolved text next to the numeric log. */
static const char *on_strfield(void *ud, unsigned object,
                               const uint8_t *fields, int depth, long pc)
{
    struct field_ctx *ctx = (struct field_ctx *)ud;
    dsun_fields res;
    const char *name;

    if (!ctx || !ctx->objects)
        return "";
    res.obj = ctx->objects;
    name = dsun_field_resolve_str(&res, object, fields, depth, pc);
    if (depth == 1 && fields[0] == 0x13)
        fprintf(stderr, "  name  pc=%06lx obj=0x%04x -> \"%s\"\n", (long)pc,
                object, name);
    return name;
}

int main(int argc, char **argv)
{
    engine_arena *a;
    gff_file *f;
    gff_file *objects = NULL;
    struct field_ctx fctx;
    const gff_chunk *c;
    gpl_vm *v;
    long id, entry = 1, limit = 1000000;
    int rc;

    if (argc < 3 || argc > 6) {
        fprintf(stderr,
                "usage: gplrun GPLDATA.GFF CHUNK [ENTRY] [MAXSTEPS] "
                "[OBJECTS.GFF]\n");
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
    if (argc >= 6) {
        objects = gff_open(a, argv[5]);
        if (!objects || gff_index_chunks(objects) < 0) {
            fprintf(stderr, "gplrun: cannot read object file %s\n", argv[5]);
            return 1;
        }
    }
    memset(&fctx, 0, sizeof(fctx));
    fctx.objects = objects;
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
    gpl_vm_set_fields(v, &fctx, on_field);
    gpl_vm_set_strfields(v, &fctx, on_strfield);
    rc = gpl_vm_run(v, (int32_t)id, (size_t)entry);
    printf("GPL %ld entry %ld: %s after %ld steps\n", id, entry,
           rc == 0 ? "stopped" : "VM error/step limit", gpl_vm_steps(v));
    engine_arena_destroy(a);
    return rc == 0 ? 0 : 1;
}
