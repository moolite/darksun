/* gplinject.c — copy a GFF container with one chunk replaced by raw bytes.
 *
 * Usage: gplinject TEMPLATE OUT KIND ID PAYLOAD [--pad-to LEN]
 *
 *   TEMPLATE  a GFF the engine can open (e.g. the game's GPLDATA.GFF)
 *   OUT       written file (never modifies TEMPLATE — file-safe by design)
 *   KIND      the 4-char chunk kind, e.g. "GPL "
 *   ID        decimal or 0x-hex chunk id
 *   PAYLOAD   a host file whose bytes become the chunk (its whole contents)
 *   --pad-to  optional: pad the injected bytes with 0x00 up to LEN (the
 *             original has room only if LEN <= the chunk's current length;
 *             padding is a convenience, not a guarantee)
 *
 * Reuses the engine's own gff_replace_chunk (engine/src/gff/gff.c), so the
 * TOC / GFFI secondary table are patched exactly as the runtime expects.
 * This is the file-safe injection step for the GPL behaviour harness
 * (tools/gplh): the original game data is read once and never written.
 *
 * Exit: 0 ok, 1 error, 2 usage.
 */
#include "engine/engine.h"
#include "engine/gff.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int read_file(const char *path, uint8_t **out, size_t *len)
{
    FILE *fp = fopen(path, "rb");
    long n;
    if (!fp) {
        fprintf(stderr, "gplinject: cannot open %s\n", path);
        return -1;
    }
    if (fseek(fp, 0, SEEK_END) != 0 || (n = ftell(fp)) < 0 ||
        fseek(fp, 0, SEEK_SET) != 0) {
        fclose(fp);
        fprintf(stderr, "gplinject: cannot size %s\n", path);
        return -1;
    }
    *out = (uint8_t *)malloc((size_t)n ? (size_t)n : 1);
    if (!*out || fread(*out, 1, (size_t)n, fp) != (size_t)n) {
        fclose(fp);
        fprintf(stderr, "gplinject: cannot read %s\n", path);
        return -1;
    }
    fclose(fp);
    *len = (size_t)n;
    return 0;
}

int main(int argc, char **argv)
{
    engine_arena *a;
    gff_file *f;
    uint8_t *payload = NULL, *out = NULL;
    size_t plen = 0;
    const char *template_path, *out_path, *kind, *payload_path;
    long id, pad_to = -1;
    const uint8_t *res;
    size_t res_len;
    FILE *fp;
    int i;

    if (argc < 6) {
        fprintf(stderr, "usage: gplinject TEMPLATE OUT KIND ID PAYLOAD "
                        "[--pad-to LEN]\n");
        return 2;
    }
    template_path = argv[1];
    out_path = argv[2];
    kind = argv[3];
    id = strtol(argv[4], NULL, 0);
    payload_path = argv[5];
    for (i = 6; i < argc; i++) {
        if (!strcmp(argv[i], "--pad-to") && i + 1 < argc)
            pad_to = strtol(argv[++i], NULL, 0);
        else {
            fprintf(stderr, "gplinject: unknown argument %s\n", argv[i]);
            return 2;
        }
    }
    if (read_file(payload_path, &payload, &plen) != 0)
        return 1;
    if (pad_to > 0 && (size_t)pad_to > plen) {
        uint8_t *p = (uint8_t *)realloc(payload, (size_t)pad_to);
        if (!p) {
            free(payload);
            return 1;
        }
        memset(p + plen, 0, (size_t)pad_to - plen);
        payload = p;
        plen = (size_t)pad_to;
    }

    a = engine_arena_create(64 * 1024 * 1024);
    f = gff_open(a, template_path);
    if (!f || gff_index_chunks(f) < 0) {
        fprintf(stderr, "gplinject: cannot read template %s\n", template_path);
        return 1;
    }
    res = gff_replace_chunk(a, f, kind, (int32_t)id, payload, plen, &res_len);
    if (!res) {
        fprintf(stderr, "gplinject: replace of %s %ld failed (no room or "
                        "chunk absent)\n", kind, id);
        return 1;
    }
    fp = fopen(out_path, "wb");
    if (!fp) {
        fprintf(stderr, "gplinject: cannot write %s\n", out_path);
        return 1;
    }
    if (fwrite(res, 1, res_len, fp) != res_len) {
        fclose(fp);
        fprintf(stderr, "gplinject: short write %s\n", out_path);
        return 1;
    }
    fclose(fp);
    printf("gplinject: %s %ld <- %s (%zu B) -> %s (%zu B)\n", kind, id,
           payload_path, plen, out_path, res_len);
    free(payload);
    engine_arena_destroy(a);
    return 0;
}
