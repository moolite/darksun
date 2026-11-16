/* dsfield.c — resolve object fields against SEGOBJEX/OBJEX (RDFF).
 *
 * Usage: dsfield DATADIR --object N [--fields A[:B[:C]]] [--record|--string]
 *
 * Resolves the field chain the way the VM's B1-BF operand resolver does
 * (object & 0x7fff names the RDFF record, the last id selects the offset) and
 * prints the value. --record dumps the RDFF record's length and hex bytes;
 * --string prints the field-0x13 name (the 16-byte area at offset 50).
 */
#include "engine/engine.h"
#include "engine/field.h"
#include "engine/gff.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    const char *datadir = NULL;
    const char *spec = "0";
    int have_object = 0, dump = 0, strmode = 0, i;
    long object = 0;
    uint8_t fields[16];
    int depth = 0;
    char path[512];
    engine_arena *arena;
    gff_file *f;
    dsun_fields ctx;
    const gff_chunk *r;
    const uint8_t *b;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--object") == 0 && i + 1 < argc) {
            object = strtol(argv[++i], NULL, 0);
            have_object = 1;
        } else if (strcmp(argv[i], "--fields") == 0 && i + 1 < argc)
            spec = argv[++i];
        else if (strcmp(argv[i], "--record") == 0)
            dump = 1;
        else if (strcmp(argv[i], "--string") == 0)
            strmode = 1;
        else if (argv[i][0] != '-')
            datadir = argv[i];
        else {
            fprintf(stderr, "dsfield: unknown option %s\n", argv[i]);
            return 2;
        }
    }
    if (!datadir || !have_object) {
        fprintf(stderr, "usage: dsfield DATADIR --object N "
                        "[--fields A[:B[:C]]] [--record|--string]\n");
        return 2;
    }

    /* parse the colon-separated field ids */
    {
        const char *p = spec;
        while (*p && depth < (int)sizeof(fields)) {
            char *end;
            long v = strtol(p, &end, 0);
            if (end == p || v < 0 || v > 255) {
                fprintf(stderr, "dsfield: bad field id in '%s'\n", spec);
                return 2;
            }
            fields[depth++] = (uint8_t)v;
            if (*end != ':')
                break;
            p = end + 1;
        }
        if (depth == 0) {
            fprintf(stderr, "dsfield: no field ids\n");
            return 2;
        }
    }

    snprintf(path, sizeof(path), "%s/SEGOBJEX.GFF", datadir);
    arena = engine_arena_create(64 * 1024 * 1024);
    if (!arena)
        return 2;
    f = gff_open(arena, path);
    if (!f || gff_index_chunks(f) < 0) {
        snprintf(path, sizeof(path), "%s/OBJEX.GFF", datadir);
        f = gff_open(arena, path);
    }
    if (!f || gff_index_chunks(f) < 0) {
        fprintf(stderr, "dsfield: cannot read %s\n", path);
        return 2;
    }
    ctx.obj = f;

    if (dump) {
        r = gff_find(f, "RDFF", (int32_t)(object & 0x7fff));
        if (!r) {
            printf("record %ld: missing\n", object & 0x7fff);
            return 0;
        }
        printf("record %ld: len=%u\n", object & 0x7fff, r->length);
        b = gff_file_bytes(f) + r->location;
        for (i = 0; i < (int)r->length; i++)
            printf("%s%02x", i && i % 16 == 0 ? "\n" : (i ? " " : ""), b[i]);
        printf("\n");
        return 0;
    }

    if (strmode) {
        uint8_t name_field[1] = {0x13};
        const char *name = dsun_field_resolve_str(&ctx, (unsigned)object,
                                                  name_field, 1, 0);
        printf("object %ld name: \"%s\"\n", object, name);
        return 0;
    }

    {
        long v = dsun_field_resolve(&ctx, (unsigned)object, fields, depth, 0);
        r = gff_find(f, "RDFF", (int32_t)(object & 0x7fff));
        if (!r) {
            printf("object %ld: unresolved (no RDFF record)\n", object);
            return 0;
        }
        printf("object %ld (RDFF len %u) field", object, r->length);
        for (i = 0; i < depth; i++)
            printf(" 0x%02x", fields[i]);
        printf(" -> %ld\n", v);
        if (fields[depth - 1] >= r->length)
            printf("  (field beyond the record)\n");
    }
    return 0;
}
