/* gpldis.c — GPL disassembler CLI (M4).
 *   gpldis GPLDATA.GFF <chunk_id> [file_id]
 * Disassembles one GPL chunk, printing offsets, mnemonics, decoded
 * parameters and resolved branch targets. Stops at CUSTOM/unknown
 * opcodes (documented libgff-unknown handlers). */
#include "engine/engine.h"
#include "engine/gpl.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    engine_arena *a = engine_arena_create(64 * 1024 * 1024);
    gff_file *f;
    const gff_chunk *c;
    const char *kind = "GPL ";
    char kind_buf[5];
    int32_t id;
    const uint8_t *b;
    uint32_t len;
    size_t pos = 0;
    char txt[256];

    if (argc < 3) {
        fprintf(stderr, "usage: gpldis GPLDATA.GFF <chunk_id> [kind]\n");
        return 2;
    }
    id = (int32_t)strtol(argv[2], NULL, 0);
    if (argc >= 4) {
        memset(kind_buf, ' ', 4);
        kind_buf[4] = '\0';
        memcpy(kind_buf, argv[3], strlen(argv[3]) < 4 ? strlen(argv[3]) : 4);
        kind = kind_buf;
    }

    f = gff_open(a, argv[1]);
    if (!f || gff_index_chunks(f) < 0) {
        fprintf(stderr, "gff open/index failed\n");
        return 1;
    }
    c = gff_find(f, kind, id);
    if (!c) {
        fprintf(stderr, "%s %d not found\n", kind, id);
        return 1;
    }
    b = gff_file_bytes(f) + c->location;
    len = c->length;
    printf("%s %d: %u bytes\n", kind, id, len);

    while (pos < len) {
        long branch = -1;
        size_t used = gpl_disasm_insn(b, len, pos, &branch, txt, sizeof(txt));
        if (used == 0) {
            printf("%04zx  stop (undecodable)\n", pos);
            break;
        }
        if (branch >= 0)
            printf("%04zx  %s  -> %04lx\n", pos, txt, branch);
        else
            printf("%04zx  %s\n", pos, txt);
        pos += used;
    }
    return 0;
}
