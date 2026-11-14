/* test_gpl.c — golden test against OpenDS's DS1 GPLDATA chunk-9 hand-trace:
 * branch instructions and their absolute targets. */
#include "engine/gpl.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct expectation {
    size_t offset;
    long target;
};

int main(void)
{
    const char *dir = getenv("DARKSUN_SL");
    engine_arena *a;
    gff_file *f;
    const gff_chunk *c;
    const uint8_t *b;
    uint32_t len;
    size_t pos = 0;
    /* opends gpl-bytecode.md §5a hand-trace of DS1 GPLDATA GPL chunk 9 */
    struct expectation want[] = {
        /* With the corpus param table (tport=5, sound=1) the stream decodes
         * cleanly and matches their eight branches. The earlier table had
         * tport=1, which shifted the stream and invented a while@0x11C. */
        {0x000E, 0x020}, {0x0031, 0x062}, {0x003F, 0x050}, {0x0050, 0x061},
        {0x0069, 0x06D}, {0x0128, 0x12C}, {0x013B, 0x144}, {0x0156, 0x1DE},
    };
    size_t wi = 0, nbranches = 0;
    char txt[256];

    /* Synthetic complex access: B1 8025 01 48 must print the actual field id,
     * not the depth.  This is independent of the game-data checks below. */
    {
        uint8_t ccode[] = {0x18, 0xb1, 0x80, 0x25, 0x01, 0x48, 0x19};
        long branch = -1;
        size_t used = gpl_disasm_insn(ccode, sizeof(ccode), 0, &branch, txt,
                                      sizeof(txt));
        if (used == 0 || strstr(txt, "obj[32805].48") == NULL) {
            fprintf(stderr, "FAIL: complex field disasm: %s\n", txt);
            return 1;
        }
    }

    if (!dir || !*dir) {
        printf("test_gpl: SKIP (DARKSUN_SL not set)\n");
        return 0;
    }
    a = engine_arena_create(64 * 1024 * 1024);
    {
        char path[512];
        snprintf(path, sizeof(path), "%s/GPLDATA.GFF", dir);
        f = gff_open(a, path);
    }
    if (!f) {
        printf("test_gpl: SKIP (GPLDATA.GFF not found)\n");
        return 0;
    }
    if (gff_index_chunks(f) < 0) {
        fprintf(stderr, "FAIL: TOC parse\n");
        return 1;
    }
    c = gff_find(f, "GPL ", 9);
    if (!c) {
        printf("test_gpl: SKIP (GPL chunk 9 not present)\n");
        return 0;
    }
    b = gff_file_bytes(f) + c->location;
    len = c->length;

    while (pos < len) {
        long branch = -1;
        size_t used = gpl_disasm_insn(b, len, pos, &branch, txt, sizeof(txt));
        if (used == 0)
            break;
        if (branch >= 0) {
            nbranches++;
            if (wi < sizeof(want) / sizeof(want[0]) &&
                want[wi].offset == pos && want[wi].target == branch) {
                /* match */
            } else if (wi >= sizeof(want) / sizeof(want[0])) {
                fprintf(stderr, "FAIL: extra branch at %04zx -> %04lx\n",
                        pos, branch);
                return 1;
            } else {
                fprintf(stderr,
                        "FAIL: branch at %04zx -> %04lx, expected %04zx -> %04lx\n",
                        pos, branch, want[wi].offset, want[wi].target);
                return 1;
            }
            wi++;
        }
        pos += used;
    }
    if (wi != sizeof(want) / sizeof(want[0])) {
        fprintf(stderr, "FAIL: got %zu of %zu expected branches\n",
                wi, sizeof(want) / sizeof(want[0]));
        return 1;
    }
    printf("test_gpl: OK (%zu branches match the reference trace)\n",
           nbranches);
    return 0;
}
