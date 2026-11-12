/* gplast.c — GPL AST tooling: dump/edit/compile compiled scripts.
 *
 * Usage:
 *   gplast dump GPLDATA.GFF CHUNK
 *       Decompile GPL chunk CHUNK to an s-expression AST on stdout.
 *   gplast extract GPLDATA.GFF CHUNK OUT.bin
 *       Write the raw chunk bytes.
 *   gplast build AST.sexp OUT.bin
 *       Compile an s-expression AST to raw chunk bytes.
 *   gplast apply GPLDATA.GFF CHUNK AST.sexp OUT.GFF
 *       Compile an edited AST and patch it into a copy of the GFF.
 *       The encoded chunk must keep its original length (offsets are
 *       absolute); otherwise the command fails without writing.
 *   gplast roundtrip GPLDATA.GFF [KIND]
 *       Decompile + recompile every chunk (default kind "GPL ") and
 *       verify byte-identical output.
 *
 * Workflow for a script fix: dump -> edit s-expression -> apply (same-size
 * edits, e.g. literals, flags, request codes, branch targets) -> test.
 */
#include "engine/engine.h"
#include "engine/gff.h"
#include "engine/gplast.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *slurp(const char *path, size_t *len)
{
    FILE *fp = fopen(path, "rb");
    long n;
    uint8_t *b;
    if (!fp)
        return NULL;
    fseek(fp, 0, SEEK_END);
    n = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (n < 0) {
        fclose(fp);
        return NULL;
    }
    b = (uint8_t *)malloc((size_t)n ? (size_t)n : 1);
    if (!b || fread(b, 1, (size_t)n, fp) != (size_t)n) {
        free(b);
        fclose(fp);
        return NULL;
    }
    fclose(fp);
    *len = (size_t)n;
    return b;
}

static int write_file(const char *path, const uint8_t *b, size_t len)
{
    FILE *fp = fopen(path, "wb");
    if (!fp)
        return -1;
    if (fwrite(b, 1, len, fp) != len) {
        fclose(fp);
        return -1;
    }
    return fclose(fp) == 0 ? 0 : -1;
}

static gff_file *open_gff(engine_arena *a, const char *path)
{
    gff_file *f = gff_open(a, path);
    if (!f) {
        fprintf(stderr, "gplast: %s: not a GFF file\n", path);
        return NULL;
    }
    if (gff_index_chunks(f) < 0) {
        fprintf(stderr, "gplast: %s: malformed TOC\n", path);
        return NULL;
    }
    return f;
}

static int cmd_dump(const char *gffpath, const char *chunk_s)
{
    engine_arena *a = engine_arena_create(64 * 1024 * 1024);
    gff_file *f = open_gff(a, gffpath);
    const gff_chunk *c;
    gpl_program *p;
    long id = strtol(chunk_s, NULL, 0);

    if (!f)
        return 1;
    c = gff_find(f, "GPL ", (int32_t)id);
    if (!c) {
        fprintf(stderr, "gplast: GPL chunk %ld not found\n", id);
        return 1;
    }
    p = gpl_ast_decompile(a, gff_file_bytes(f) + c->location, c->length);
    gpl_ast_write_sexp(stdout, p);
    engine_arena_destroy(a);
    return 0;
}

static int cmd_extract(const char *gffpath, const char *chunk_s,
                       const char *outpath)
{
    engine_arena *a = engine_arena_create(64 * 1024 * 1024);
    gff_file *f = open_gff(a, gffpath);
    const gff_chunk *c;
    long id = strtol(chunk_s, NULL, 0);
    int rc = 1;

    if (!f)
        return 1;
    c = gff_find(f, "GPL ", (int32_t)id);
    if (!c) {
        fprintf(stderr, "gplast: GPL chunk %ld not found\n", id);
        return 1;
    }
    if (write_file(outpath, gff_file_bytes(f) + c->location, c->length) == 0) {
        printf("wrote %s (%u bytes)\n", outpath, c->length);
        rc = 0;
    } else {
        fprintf(stderr, "gplast: cannot write %s\n", outpath);
    }
    engine_arena_destroy(a);
    return rc;
}

static int cmd_build(const char *astpath, const char *outpath)
{
    engine_arena *a = engine_arena_create(64 * 1024 * 1024);
    size_t alen = 0, clen = 0;
    uint8_t *ast = slurp(astpath, &alen);
    gpl_program *p;
    uint8_t *code;
    int rc = 1;

    if (!ast) {
        fprintf(stderr, "gplast: cannot read %s\n", astpath);
        return 1;
    }
    p = gpl_ast_read_sexp(a, (const char *)ast, alen);
    free(ast);
    if (!p) {
        fprintf(stderr, "gplast: invalid AST s-expression in %s\n", astpath);
        return 1;
    }
    code = gpl_ast_compile(p, &clen);
    if (!code) {
        fprintf(stderr, "gplast: AST does not encode (operand out of range)\n");
        return 1;
    }
    if (write_file(outpath, code, clen) == 0) {
        printf("wrote %s (%zu bytes)\n", outpath, clen);
        rc = 0;
    } else {
        fprintf(stderr, "gplast: cannot write %s\n", outpath);
    }
    engine_arena_destroy(a);
    return rc;
}

static int cmd_apply(const char *gffpath, const char *chunk_s,
                     const char *astpath, const char *outpath)
{
    engine_arena *a = engine_arena_create(64 * 1024 * 1024);
    gff_file *f = open_gff(a, gffpath);
    const gff_chunk *c;
    const gff_header *h;
    size_t alen = 0, clen = 0;
    uint8_t *ast, *code, *copy;
    gpl_program *p;
    long id = strtol(chunk_s, NULL, 0);

    if (!f)
        return 1;
    c = gff_find(f, "GPL ", (int32_t)id);
    if (!c) {
        fprintf(stderr, "gplast: GPL chunk %ld not found\n", id);
        return 1;
    }
    ast = slurp(astpath, &alen);
    if (!ast) {
        fprintf(stderr, "gplast: cannot read %s\n", astpath);
        return 1;
    }
    p = gpl_ast_read_sexp(a, (const char *)ast, alen);
    free(ast);
    if (!p) {
        fprintf(stderr, "gplast: invalid AST s-expression in %s\n", astpath);
        return 1;
    }
    code = gpl_ast_compile(p, &clen);
    if (!code) {
        fprintf(stderr, "gplast: AST does not encode (operand out of range)\n");
        return 1;
    }
    if (clen != c->length) {
        fprintf(stderr,
                "gplast: chunk length changed (%u -> %zu); absolute jump "
                "targets would need relayout (not supported yet)\n",
                c->length, clen);
        return 1;
    }
    h = gff_get_header(f);
    copy = (uint8_t *)malloc(h->file_size);
    if (!copy) {
        fprintf(stderr, "gplast: out of memory\n");
        return 1;
    }
    memcpy(copy, gff_file_bytes(f), h->file_size);
    memcpy(copy + c->location, code, clen);
    if (write_file(outpath, copy, h->file_size) != 0) {
        fprintf(stderr, "gplast: cannot write %s\n", outpath);
        free(copy);
        return 1;
    }
    free(copy);
    printf("patched GPL %ld (%zu bytes) -> %s\n", id, clen, outpath);
    engine_arena_destroy(a);
    return 0;
}

static int cmd_roundtrip(const char *gffpath, const char *kind_s)
{
    engine_arena *file_arena = engine_arena_create(128 * 1024 * 1024);
    engine_arena *scratch = engine_arena_create(64 * 1024 * 1024);
    gff_file *f = open_gff(file_arena, gffpath);
    char kind[5] = "GPL ";
    int i, n = 0, bad = 0;

    if (!f)
        return 1;
    if (kind_s) {
        size_t kl = strlen(kind_s);
        memset(kind, ' ', 4);
        memcpy(kind, kind_s, kl > 4 ? 4 : kl);
    }
    for (i = 0; i < gff_chunk_count(f); i++) {
        const gff_chunk *c = gff_chunk_at(f, i);
        const uint8_t *src;
        gpl_program *p;
        uint8_t *out;
        size_t olen = 0;
        if (memcmp(c->kind, kind, 4) != 0)
            continue;
        n++;
        engine_arena_reset(scratch);
        src = gff_file_bytes(f) + c->location;
        p = gpl_ast_decompile(scratch, src, c->length);
        out = gpl_ast_compile(p, &olen);
        if (!out || olen != c->length || memcmp(out, src, olen) != 0) {
            fprintf(stderr, "gplast: round-trip mismatch at %s/%d (%u bytes)\n",
                    kind, c->id, c->length);
            bad++;
        }
    }
    printf("roundtrip %.4s: %d chunks, %d mismatches\n", kind, n, bad);
    engine_arena_destroy(scratch);
    engine_arena_destroy(file_arena);
    return bad ? 1 : 0;
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr,
                "usage:\n"
                "  gplast dump GPLDATA.GFF CHUNK\n"
                "  gplast extract GPLDATA.GFF CHUNK OUT.bin\n"
                "  gplast build AST.sexp OUT.bin\n"
                "  gplast apply GPLDATA.GFF CHUNK AST.sexp OUT.GFF\n"
                "  gplast roundtrip GPLDATA.GFF [KIND]\n");
        return 2;
    }
    if (!strcmp(argv[1], "dump") && argc == 4)
        return cmd_dump(argv[2], argv[3]);
    if (!strcmp(argv[1], "extract") && argc == 5)
        return cmd_extract(argv[2], argv[3], argv[4]);
    if (!strcmp(argv[1], "build") && argc == 4)
        return cmd_build(argv[2], argv[3]);
    if (!strcmp(argv[1], "apply") && argc == 6)
        return cmd_apply(argv[2], argv[3], argv[4], argv[5]);
    if (!strcmp(argv[1], "roundtrip") && (argc == 3 || argc == 4))
        return cmd_roundtrip(argv[2], argc == 4 ? argv[3] : NULL);
    fprintf(stderr, "gplast: bad arguments (try no arguments for usage)\n");
    return 2;
}
