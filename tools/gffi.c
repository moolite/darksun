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
#include "engine/res.h"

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

    {
        int nch = gff_index_chunks(f), ci;
        printf("  chunk index: %d chunks\n", nch);
        for (ci = 0; ci < nch; ci++) {
            const gff_chunk *c = gff_chunk_at(f, ci);
            if (strcmp(c->kind, "MAS ") == 0 || strcmp(c->kind, "GPL ") == 0 ||
                strcmp(c->kind, "WALL") == 0 || strcmp(c->kind, "PORT") == 0)
                printf("    %.4s id=%d loc=0x%x len=0x%x\n", c->kind, c->id,
                       c->location, c->length);
        }
    }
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

static int cmd_tile(const char *path, int idx)
{
    engine_arena *a = engine_arena_create(64 * 1024 * 1024);
    gff_file *f = gff_open(a, path);
    res_heap heap;
    res_bitmap bm;
    const gff_chunk *c;
    int x, y;
    if (!f) return 1;
    if (gff_index_chunks(f) < 0) return 1;
    if (res_heap_parse(f, &heap) != 0) { printf("heap fail\n"); return 1; }
    if (idx >= heap.count) { printf("bad index\n"); return 1; }
    c = gff_find(f, "TILE", idx + 1);
    fprintf(stderr, "chunk path used: %d\n", c != NULL);
    if (c) {
        if (res_bitmap_decode(f, c, &bm) != 0) { printf("decode fail (chunk path)\n"); return 1; }
    } else {
        gff_chunk tmp;
        tmp.location = heap.entries[idx].off;
        tmp.length = heap.entries[idx].size;
        memcpy(tmp.kind, "TILE", 5);
        if (res_bitmap_decode(f, &tmp, &bm) != 0) { printf("decode fail (heap path)\n"); return 1; }
    }
    printf("TILE %d: %ux%u\n", idx, bm.w, bm.h);
    for (y = 0; y < bm.h; y++) {
        for (x = 0; x < bm.w; x++)
            printf("%02x", bm.px[y * bm.w + x]);
        printf("\n");
    }
    return 0;
}

static int cmd_wall(const char *path, int id)
{
    engine_arena *a = engine_arena_create(64 * 1024 * 1024);
    gff_file *f = gff_open(a, path);
    const gff_chunk *c;
    res_bitmap bm;
    int x, y;
    if (!f) return 1;
    if (gff_index_chunks(f) < 0) return 1;
    c = gff_find(f, "WALL", id);
    if (!c) { printf("WALL %d not found\n", id); return 1; }
    if (res_bitmap_decode(f, c, &bm) != 0) { printf("decode failed\n"); return 1; }
    printf("WALL %d: %ux%u\n", id, bm.w, bm.h);
    for (y = 0; y < bm.h; y++) {
        for (x = 0; x < bm.w; x++)
            printf("%02x", bm.px[y * bm.w + x]);
        printf("\n");
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc >= 3 && strcmp(argv[1], "info") == 0)
        return cmd_info(argv[2]);
    if (argc >= 4 && strcmp(argv[1], "tile") == 0)
        return cmd_tile(argv[2], (int)strtol(argv[3], NULL, 0));
    if (argc >= 4 && strcmp(argv[1], "wall") == 0)
        return cmd_wall(argv[2], (int)strtol(argv[3], NULL, 0));
    if (argc >= 5 && strcmp(argv[1], "hex") == 0)
        return cmd_hex(argv[2],
                       (uint32_t)strtoul(argv[3], NULL, 0),
                       (uint32_t)strtoul(argv[4], NULL, 0));
    fprintf(stderr,
            "usage: gffi info FILE | gffi hex FILE OFF LEN\n");
    return 2;
}
