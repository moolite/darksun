/* gffi.c — GFF inspection CLI (debug/analysis tool).
 *
 * Usage:
 *   gffi info FILE          header + struct table + fields (best effort)
 *   gffi hex FILE OFF LEN   raw hexdump
 *   gffi payload FILE       payload length / layout summary
 * Built on the engine's GFF reader; mirrors tools/gff.py for cross-checking.
 */
#include "engine/engine.h"
#include "engine/gff.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void hexdump(const uint8_t *b, uint32_t off, uint32_t len)
{
    uint32_t i;
    for (i = 0; i < len; i += 16) {
        uint32_t j, n = (len - i < 16) ? (len - i) : 16;
        printf("%08x  ", off + i);
        for (j = 0; j < n; j++)
            printf("%02x ", b[off + i + j]);
        printf(" |");
        for (j = 0; j < n; j++) {
            uint8_t c = b[off + i + j];
            putchar((c >= 0x20 && c < 0x7F) ? c : '.');
        }
        printf("|\n");
    }
}

static int cmd_info(const char *path)
{
    engine_arena *a = engine_arena_create(32 * 1024 * 1024);
    gff_file *f = gff_open(a, path);
    gff_header hdr;
    gff_def defs[GFF_FIELD_MAX];
    gff_field fields[GFF_FIELD_MAX];
    int ndefs, i;
    if (!f) {
        fprintf(stderr, "%s: not a GFF file (or unreadable)\n", path);
        return 1;
    }
    hdr = *gff_get_header(f);
    printf("%s\n", path);
    printf("  size=%zu version=%u.%u header=%u flags=%u type_counter=%u\n",
           hdr.file_size, hdr.version >> 16, hdr.version & 0xFFFF,
           hdr.header_size, hdr.file_flags, hdr.type_counter);
    printf("  struct table: off=0x%x size=0x%x (ends 0x%x, file 0x%zx)\n",
           hdr.table_off, hdr.table_size, hdr.table_off + hdr.table_size,
           hdr.file_size);
    printf("  payload: 0x%x..0x%x (%zu bytes)\n", hdr.payload_off,
           hdr.table_off, gff_payload_len(f));

    ndefs = gff_defs(f, defs, GFF_FIELD_MAX);
    printf("  defs: %d\n", ndefs);
    for (i = 0; i < ndefs; i++) {
        int nf = gff_def_fields(f, &defs[i], fields, GFF_FIELD_MAX);
        int j;
        printf("  def[%d] type=0x%x size=0x%x nfields=%u @0x%x\n", i,
               defs[i].type, defs[i].size, defs[i].nfields, defs[i].offset);
        for (j = 0; j < nf; j++) {
            printf("    %-4.4s type=%u count=%u off=0x%x size=0x%x\n",
                   fields[j].label, fields[j].type, fields[j].count,
                   fields[j].off, fields[j].size);
        }
        if (nf != (int)defs[i].nfields && defs[i].nfields > 0)
            printf("    (%u/%u simple fields; rest is a labeled-group "
                   "variant — use raw hex)\n", nf, defs[i].nfields);
    }
    engine_arena_destroy(a);
    return 0;
}

static int cmd_hex(const char *path, uint32_t off, uint32_t len)
{
    engine_arena *a = engine_arena_create(32 * 1024 * 1024);
    gff_file *f = gff_open(a, path);
    const gff_header *h;
    if (!f) {
        fprintf(stderr, "%s: not a GFF file\n", path);
        return 1;
    }
    h = gff_get_header(f);
    if (off > h->file_size || len > h->file_size - off) {
        fprintf(stderr, "range out of bounds\n");
        return 1;
    }
    hexdump(gff_file_bytes(f), off, len);
    engine_arena_destroy(a);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc >= 3 && strcmp(argv[1], "info") == 0)
        return cmd_info(argv[2]);
    if (argc >= 5 && strcmp(argv[1], "hex") == 0)
        return cmd_hex(argv[2],
                       (uint32_t)strtoul(argv[3], NULL, 0),
                       (uint32_t)strtoul(argv[4], NULL, 0));
    fprintf(stderr,
            "usage: gffi info FILE | gffi hex FILE OFF LEN\n");
    return 2;
}
