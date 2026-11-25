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
 *       Compile an edited AST and patch it into a copy of the GFF. Length
 *       changes are supported: instruction labels are relocated and the
 *       file's TOC/GFFI location tables are fixed up.
 *   gplast roundtrip GPLDATA.GFF [KIND]
 *       Decompile + recompile every chunk (default kind "GPL ") and
 *       verify byte-identical output.
 *
 * Workflow for a script fix: dump -> edit s-expression -> apply (operands
 * and instructions can be inserted/removed; targets referencing a label
 * are relocated) -> test.
 */
#include "engine/engine.h"
#include "engine/gff.h"
#include "engine/gpl.h"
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

static gpl_expr *lit_expr(engine_arena *a, long v)
{
    gpl_expr *e = (gpl_expr *)engine_arena_alloc(a, sizeof(*e), 8);
    if (!e)
        return NULL;
    memset(e, 0, sizeof(*e));
    e->kind = GPL_X_LIT;
    e->value = v;
    if (v >= -128 && v <= 127)
        e->enc = GPL_ENC_IMM8;
    else if (v >= -32768 && v <= 32767)
        e->enc = GPL_ENC_IMM16;
    else
        e->enc = GPL_ENC_IMM32;
    return e;
}

/* Prepend a request instruction to a chunk, relocating every branch whose
 * operand matches an existing label. This is the scripted probe path used
 * for runtime instrumentation. */
static int cmd_inject(const char *gffpath, const char *chunk_s,
                      const char *code_s, const char *obj_s,
                      const char *a2_s, const char *a3_s,
                      const char *outpath)
{
    engine_arena *a = engine_arena_create(64 * 1024 * 1024);
    gff_file *f = open_gff(a, gffpath);
    const gff_chunk *c;
    gpl_program *src, *p;
    gpl_insn req;
    gpl_insn *insns;
    uint8_t *code;
    size_t clen = 0, nflen = 0;
    const uint8_t *newfile;
    long id = strtol(chunk_s, NULL, 0);
    long req_code = strtol(code_s, NULL, 0);
    long obj = strtol(obj_s, NULL, 0);
    long a2 = strtol(a2_s, NULL, 0);
    long a3 = strtol(a3_s, NULL, 0);

    if (!f)
        return 1;
    c = gff_find(f, "GPL ", (int32_t)id);
    if (!c) {
        fprintf(stderr, "gplast: GPL chunk %ld not found\n", id);
        return 1;
    }
    src = gpl_ast_decompile(a, gff_file_bytes(f) + c->location, c->length);
    if (!src) {
        fprintf(stderr, "gplast: cannot decompile GPL %ld\n", id);
        return 1;
    }

    memset(&req, 0, sizeof(req));
    req.off = 0xFFFFFFFFu; /* never a real branch label */
    req.op = 0x22;         /* request */
    req.name = gpl_opcode_name(0x22);
    req.kind = gpl_param_kind(0x22);
    req.nparams = 4;
    req.params[0] = lit_expr(a, req_code);
    req.params[1] = lit_expr(a, obj);
    req.params[2] = lit_expr(a, a2);
    req.params[3] = lit_expr(a, a3);
    if (!req.params[0] || !req.params[1] || !req.params[2] || !req.params[3]) {
        fprintf(stderr, "gplast: out of memory\n");
        return 1;
    }

    p = (gpl_program *)engine_arena_alloc(a, sizeof(*p), 8);
    insns = (gpl_insn *)engine_arena_alloc(
        a, sizeof(gpl_insn) * (size_t)(src->count + 1), 8);
    if (!p || !insns) {
        fprintf(stderr, "gplast: out of memory\n");
        return 1;
    }
    p->arena = a;
    p->length = src->length;
    p->count = src->count + 1;
    p->insns = insns;
    {
        /* GPL chunks conventionally start at offset 1, after a placeholder
         * `global-ret` at offset 0. Keep that byte first so the injected
         * request becomes the real entry instruction. */
        int at = (src->count > 0 && src->insns[0].op == 0x19) ? 1 : 0;
        if (at)
            insns[0] = src->insns[0];
        insns[at] = req;
        if (src->count > at)
            memcpy(&insns[at + 1], &src->insns[at],
                   sizeof(gpl_insn) * (size_t)(src->count - at));
    }

    code = gpl_ast_compile_reloc(p, &clen);
    if (!code) {
        fprintf(stderr, "gplast: cannot relocate the injected chunk\n");
        return 1;
    }
    newfile = gff_replace_chunk(a, f, "GPL ", (int32_t)id, code, clen, &nflen);
    if (!newfile) {
        fprintf(stderr, "gplast: cannot rewrite the chunk in %s\n", gffpath);
        return 1;
    }
    if (write_file(outpath, newfile, nflen) != 0) {
        fprintf(stderr, "gplast: cannot write %s\n", outpath);
        return 1;
    }
    printf("injected request %ld, %ld, %ld, %ld into GPL %ld "
           "(%u -> %zu bytes) -> %s\n",
           req_code, obj, a2, a3, id, c->length, clen, outpath);
    engine_arena_destroy(a);
    return 0;
}

/* The corpus encodes award/immediate operands as U14 (two bytes, high
 * bit of the first byte clear), not the tagged IMM16 form the generic
 * lit_expr() picks. */
static gpl_expr *lit_u14(engine_arena *a, long v)
{
    gpl_expr *e = (gpl_expr *)engine_arena_alloc(a, sizeof(*e), 8);
    if (!e)
        return NULL;
    memset(e, 0, sizeof(*e));
    e->kind = GPL_X_LIT;
    e->value = v;
    e->enc = GPL_ENC_U14;
    return e;
}

/* Prepend an AWARD opcode (0x21, object, amount) to a chunk of any kind
 * (GPL or MAS). This is the runtime probe for the native award handler:
 * the original's award subroutine only calls the opcode, so level-up
 * behaviour lives in engine code and has to be observed live. */
static int cmd_inject_award(const char *gffpath, const char *kind_s,
                            const char *chunk_s, const char *obj_s,
                            const char *amount_s, const char *outpath)
{
    engine_arena *a = engine_arena_create(64 * 1024 * 1024);
    gff_file *f = open_gff(a, gffpath);
    const gff_chunk *c;
    gpl_program *src, *p;
    gpl_insn award;
    gpl_insn *insns;
    uint8_t *code;
    size_t clen = 0, nflen = 0;
    const uint8_t *newfile;
    long id = strtol(chunk_s, NULL, 0);
    long obj = strtol(obj_s, NULL, 0);
    long amount = strtol(amount_s, NULL, 0);
    char kind[5] = "    ";
    size_t klen = strlen(kind_s);

    if (klen > 4)
        klen = 4;
    memcpy(kind, kind_s, klen);
    if (!f)
        return 1;
    c = gff_find(f, kind, (int32_t)id);
    if (!c) {
        fprintf(stderr, "gplast: %s chunk %ld not found\n", kind, id);
        return 1;
    }
    src = gpl_ast_decompile(a, gff_file_bytes(f) + c->location, c->length);
    if (!src) {
        fprintf(stderr, "gplast: cannot decompile %s %ld\n", kind, id);
        return 1;
    }

    memset(&award, 0, sizeof(award));
    award.off = 0xFFFFFFFFu; /* never a real branch label */
    award.op = 0x21;         /* award object, experience */
    award.name = gpl_opcode_name(0x21);
    award.kind = gpl_param_kind(0x21);
    award.nparams = 2;
    award.params[0] = lit_u14(a, obj);
    award.params[1] = lit_u14(a, amount);
    if (!award.params[0] || !award.params[1]) {
        fprintf(stderr, "gplast: out of memory\n");
        return 1;
    }

    insns = (gpl_insn *)engine_arena_alloc(
        a, sizeof(gpl_insn) * (size_t)(src->count + 1), 8);
    if (!insns) {
        fprintf(stderr, "gplast: out of memory\n");
        return 1;
    }
    p = (gpl_program *)engine_arena_alloc(a, sizeof(*p), 8);
    if (!p) {
        fprintf(stderr, "gplast: out of memory\n");
        return 1;
    }
    p->arena = a;
    p->length = src->length;
    p->count = src->count + 1;
    p->insns = insns;
    {
        /* Chunks conventionally start at offset 1 after a placeholder
         * `global-ret`; keep it first so the award becomes the entry. */
        int at = (src->count > 0 && src->insns[0].op == 0x19) ? 1 : 0;
        if (at)
            insns[0] = src->insns[0];
        insns[at] = award;
        if (src->count > at)
            memcpy(&insns[at + 1], &src->insns[at],
                   sizeof(gpl_insn) * (size_t)(src->count - at));
    }

    code = gpl_ast_compile_reloc(p, &clen);
    if (!code) {
        fprintf(stderr, "gplast: cannot relocate the injected chunk\n");
        return 1;
    }
    newfile = gff_replace_chunk(a, f, kind, (int32_t)id, code, clen, &nflen);
    if (!newfile) {
        fprintf(stderr, "gplast: cannot rewrite the chunk in %s\n", gffpath);
        return 1;
    }
    if (write_file(outpath, newfile, nflen) != 0) {
        fprintf(stderr, "gplast: cannot write %s\n", outpath);
        return 1;
    }
    printf("injected award %ld, %ld into %s %ld (%u -> %zu bytes) -> %s\n",
           obj, amount, kind, id, c->length, clen, outpath);
    engine_arena_destroy(a);
    return 0;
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

/* BASIC-like listing of one chunk (presentation form, see
 * gpl_ast_write_basic). */
static int cmd_basic(const char *gffpath, const char *chunk_s)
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
    gpl_ast_write_basic(stdout, p);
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
    size_t alen = 0, clen = 0, nflen = 0;
    uint8_t *ast, *code;
    const uint8_t *newfile;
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
    code = gpl_ast_compile_reloc(p, &clen);
    if (!code) {
        fprintf(stderr, "gplast: AST does not encode (operand out of range, "
                        "duplicate label, or stale target)\n");
        return 1;
    }
    newfile = gff_replace_chunk(a, f, "GPL ", (int32_t)id, code, clen, &nflen);
    if (!newfile) {
        fprintf(stderr, "gplast: cannot rewrite the chunk in %s\n", gffpath);
        return 1;
    }
    if (write_file(outpath, newfile, nflen) != 0) {
        fprintf(stderr, "gplast: cannot write %s\n", outpath);
        return 1;
    }
    printf("patched GPL %ld (%u -> %zu bytes) -> %s\n", id, c->length, clen,
           outpath);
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
                "  gplast basic GPLDATA.GFF CHUNK\n"
                "  gplast extract GPLDATA.GFF CHUNK OUT.bin\n"
                "  gplast build AST.sexp OUT.bin\n"
                "  gplast apply GPLDATA.GFF CHUNK AST.sexp OUT.GFF\n"
                "  gplast inject GPLDATA.GFF CHUNK CODE OBJECT A2 A3 OUT.GFF\n"
                "  gplast inject-award GFF KIND CHUNK OBJECT AMOUNT OUT.GFF\n"
                "  gplast roundtrip GPLDATA.GFF [KIND]\n");
        return 2;
    }
    if (!strcmp(argv[1], "dump") && argc == 4)
        return cmd_dump(argv[2], argv[3]);
    if (!strcmp(argv[1], "basic") && argc == 4)
        return cmd_basic(argv[2], argv[3]);
    if (!strcmp(argv[1], "extract") && argc == 5)
        return cmd_extract(argv[2], argv[3], argv[4]);
    if (!strcmp(argv[1], "build") && argc == 4)
        return cmd_build(argv[2], argv[3]);
    if (!strcmp(argv[1], "apply") && argc == 6)
        return cmd_apply(argv[2], argv[3], argv[4], argv[5]);
    if (!strcmp(argv[1], "inject") && argc == 9)
        return cmd_inject(argv[2], argv[3], argv[4], argv[5], argv[6],
                          argv[7], argv[8]);
    if (!strcmp(argv[1], "inject-award") && argc == 8)
        return cmd_inject_award(argv[2], argv[3], argv[4], argv[5],
                                argv[6], argv[7]);
    if (!strcmp(argv[1], "roundtrip") && (argc == 3 || argc == 4))
        return cmd_roundtrip(argv[2], argc == 4 ? argv[3] : NULL);
    fprintf(stderr, "gplast: bad arguments (try no arguments for usage)\n");
    return 2;
}
