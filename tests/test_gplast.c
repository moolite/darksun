/* test_gplast.c — GPL AST codec tests.
 *
 * Synthetic chunk covers every literal encoding, variables, parens,
 * operators, retval, strings, complex access, LOG and a raw reserved byte.
 * Then: byte-identical compile, s-expression round-trip, operand edits,
 * branch relocation (insert/delete), GFF chunk rewriting, and (with
 * DARKSUN_SL) a full-corpus round-trip over GPL + MAS chunks.
 */
#define _POSIX_C_SOURCE 200809L

#include "engine/gff.h"
#include "engine/gpl.h"
#include "engine/gplast.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const uint8_t SYNTH[] = {
    0x19,                                     /* 0: global ret */
    0x18, 0x8f, 0x05,                         /* 1: accum = 5 (i8) */
    0x18, 0x00, 0x2a,                         /* 4: accum = 42 (u14) */
    0x18, 0x91, 0x00, 0x0a,                   /* 7: accum = NAME(-10) */
    0x18, 0x8b, 0xff, 0xf6, 0x00, 0x02,       /* 11: accum = -655358 */
    0x18, 0x90, 0x01, 0x02,                   /* 17: accum = 258 (i16) */
    0x18, 0xe2, 0x8f, 0x01, 0xd1, 0x8f, 0x02, 0xe1, /* 21: (1+2) */
    0x16, 0x8f, 0x03, 0x8d, 0x0d,             /* 29: GFLG[13] = 3 */
    0x18, 0x8c, 0x18, 0x8f, 0x07,             /* 34: accum = retval(7) */
    0x18, 0x92, 0x01,                         /* 39: accum = <name> */
    0x18, 0xb1, 0x00, 0x05, 0x02, 0x07, 0x09, /* 42: complex access */
    0x2c, 0x02, 0xc0,                       /* 49: log (empty uncompressed) */
    0x26,                                   /* 52: reserved/raw */
    0x00,                                   /* 53: zero */
};

#define SYNTH_LEN (sizeof(SYNTH))

static int roundtrip_synthetic(engine_arena *a)
{
    gpl_program *p;
    uint8_t *out;
    size_t olen = 0, i;

    p = gpl_ast_decompile(a, SYNTH, SYNTH_LEN);
    assert(p);
    assert(p->count == 14);
    assert(p->length == SYNTH_LEN);
    assert(p->insns[0].op == 0x19);
    assert(p->insns[1].op == 0x18);
    assert(p->insns[1].params[0]->kind == GPL_X_LIT);
    assert(p->insns[1].params[0]->enc == GPL_ENC_IMM8);
    assert(p->insns[1].params[0]->value == 5);
    assert(p->insns[2].params[0]->enc == GPL_ENC_U14);
    assert(p->insns[3].params[0]->enc == GPL_ENC_NAME);
    assert(p->insns[3].params[0]->value == -10);
    assert(p->insns[4].params[0]->enc == GPL_ENC_IMM32);
    assert(p->insns[4].params[0]->value == -655358);
    assert(p->insns[5].params[0]->enc == GPL_ENC_IMM16);
    assert(p->insns[5].params[0]->value == 258);
    assert(p->insns[6].params[0]->kind == GPL_X_PAREN);
    assert(p->insns[6].params[0]->e->kind == GPL_X_BIN);
    assert(p->insns[6].params[0]->e->op == 0xd1);
    assert(p->insns[7].op == 0x16);
    assert(p->insns[7].has_write);
    assert(p->insns[7].write_tag == 13);
    assert(p->insns[7].write_hi == 1);
    assert(p->insns[7].write_id == 13);
    assert(p->insns[8].params[0]->kind == GPL_X_RETVAL);
    assert(p->insns[8].params[0]->insn->op == 0x18);
    assert(p->insns[9].params[0]->kind == GPL_X_STRING);
    assert(p->insns[10].params[0]->kind == GPL_X_COMPLEX);
    assert(p->insns[10].params[0]->raw_len == 6);
    assert(p->insns[11].op == 0x2c);
    assert(p->insns[11].raw && p->insns[11].raw_len == 3);
    assert(p->insns[12].raw && p->insns[12].raw_len == 1);
    assert(p->insns[12].op == 0x26);

    out = gpl_ast_compile(p, &olen);
    assert(out);
    assert(olen == SYNTH_LEN);
    for (i = 0; i < SYNTH_LEN; i++)
        assert(out[i] == SYNTH[i]);
    return 0;
}

static int sexp_roundtrip(engine_arena *a)
{
    gpl_program *p, *q;
    uint8_t *out;
    size_t olen = 0;
    FILE *fp = tmpfile();
    long n;
    char *buf;

    assert(fp);
    p = gpl_ast_decompile(a, SYNTH, SYNTH_LEN);
    gpl_ast_write_sexp(fp, p);
    fflush(fp);
    n = ftell(fp);
    assert(n > 0);
    rewind(fp);
    buf = (char *)malloc((size_t)n);
    assert(buf && fread(buf, 1, (size_t)n, fp) == (size_t)n);
    fclose(fp);

    q = gpl_ast_read_sexp(a, buf, (size_t)n);
    free(buf);
    assert(q);
    assert(q->count == p->count);
    out = gpl_ast_compile(q, &olen);
    assert(out && olen == SYNTH_LEN);
    assert(memcmp(out, SYNTH, SYNTH_LEN) == 0);
    return 0;
}

static int edit_roundtrip(engine_arena *a)
{
    gpl_program *p;
    uint8_t *out;
    size_t olen = 0;

    p = gpl_ast_decompile(a, SYNTH, SYNTH_LEN);
    /* change i8 5 -> 9 and u14 42 -> 300: widths stay, offsets stay */
    p->insns[1].params[0]->value = 9;
    p->insns[2].params[0]->value = 300;
    /* change the write target GFLG[13] -> GFLG[12] */
    p->insns[7].write_id = 12;
    out = gpl_ast_compile(p, &olen);
    assert(out && olen == SYNTH_LEN);
    assert(out[3] == 9);
    assert(out[5] == 0x01 && out[6] == 0x2c);
    assert(out[33] == 12);
    /* and an out-of-range edit must fail cleanly */
    p->insns[1].params[0]->value = 1000;
    assert(gpl_ast_compile(p, &olen) == NULL);
    return 0;
}

static int reloc_tests(engine_arena *a)
{
    static const uint8_t code[] = {
        0x19,                         /* 0 */
        0x18, 0x8f, 0x00,             /* 1: accum = 0 */
        0x3e, 0x00, 0x0c,             /* 4: if false -> 12 */
        0x7a, 0x82, 0x03, 0x00, 0x07, /* 7: LNUM[3] += 7 */
        0x00,                         /* 12: zero */
    };
    gpl_program *p = gpl_ast_decompile(a, code, sizeof(code));
    gpl_program *ins;
    gpl_insn *insns;
    uint8_t *out;
    size_t olen = 0;

    /* identity relocation reproduces the input */
    out = gpl_ast_compile_reloc(p, &olen);
    assert(out && olen == sizeof(code));
    assert(memcmp(out, code, sizeof(code)) == 0);

    /* insert a 3-byte instruction before off 4; the if target 12 -> 15 */
    insns = (gpl_insn *)engine_arena_alloc(
        a, sizeof(gpl_insn) * 6, 8);
    memcpy(&insns[0], &p->insns[0], sizeof(gpl_insn));
    memcpy(&insns[1], &p->insns[1], sizeof(gpl_insn));
    memset(&insns[2], 0, sizeof(gpl_insn));
    insns[2].off = 100;
    insns[2].op = 0x18;
    insns[2].name = gpl_opcode_name(0x18);
    insns[2].kind = gpl_param_kind(0x18);
    insns[2].nparams = 1;
    {
        gpl_expr *lit = (gpl_expr *)engine_arena_alloc(a, sizeof(*lit), 8);
        memset(lit, 0, sizeof(*lit));
        lit->kind = GPL_X_LIT;
        lit->value = 1;
        lit->enc = GPL_ENC_IMM8;
        insns[2].params[0] = lit;
    }
    memcpy(&insns[3], &p->insns[2], sizeof(gpl_insn));
    memcpy(&insns[4], &p->insns[3], sizeof(gpl_insn));
    memcpy(&insns[5], &p->insns[4], sizeof(gpl_insn));
    ins = (gpl_program *)engine_arena_alloc(a, sizeof(*ins), 8);
    *ins = *p;
    ins->insns = insns;
    ins->count = 6;
    out = gpl_ast_compile_reloc(ins, &olen);
    assert(out && olen == sizeof(code) + 3);
    assert(out[4] == 0x18 && out[5] == 0x8F && out[6] == 1);
    assert(out[7] == 0x3e && out[8] == 0x00 && out[9] == 0x0f);

    /* delete the body instruction (5 bytes); the if target 12 -> 7 */
    insns = (gpl_insn *)engine_arena_alloc(
        a, sizeof(gpl_insn) * 4, 8);
    memcpy(&insns[0], &p->insns[0], sizeof(gpl_insn));
    memcpy(&insns[1], &p->insns[1], sizeof(gpl_insn));
    memcpy(&insns[2], &p->insns[2], sizeof(gpl_insn));
    memcpy(&insns[3], &p->insns[4], sizeof(gpl_insn));
    ins->insns = insns;
    ins->count = 4;
    out = gpl_ast_compile_reloc(ins, &olen);
    assert(out && olen == sizeof(code) - 5);
    assert(out[4] == 0x3e && out[5] == 0x00 && out[6] == 0x07);
    return 0;
}

static int gff_rewrite_test(void)
{
    const char *dir = getenv("DARKSUN_SL");
    char path[512], tmp[64];
    engine_arena *fa, *sa, *oa, *ra;
    gff_file *f, *g;
    const gff_chunk *c9, *d9;
    gpl_program *p, *ins;
    gpl_insn *arr;
    gpl_expr *lit;
    uint8_t *code;
    size_t clen = 0, nflen = 0, flen;
    const uint8_t *nb;
    int fd, i, at = -1, rc = 1;

    if (!dir || !*dir)
        return 0;
    snprintf(path, sizeof(path), "%s/GPLDATA.GFF", dir);
    fa = engine_arena_create(64 * 1024 * 1024);
    sa = engine_arena_create(32 * 1024 * 1024);
    oa = engine_arena_create(192 * 1024 * 1024);
    ra = engine_arena_create(64 * 1024 * 1024);
    f = gff_open(fa, path);
    if (!f || gff_index_chunks(f) < 0) {
        fprintf(stderr, "test_gplast: FAIL: cannot open %s\n", path);
        return 1;
    }
    flen = gff_get_header(f)->file_size;
    c9 = gff_find(f, "GPL ", 9);
    assert(c9);

    /* same-length replacement is a byte-identical file */
    nb = gff_replace_chunk(oa, f, "GPL ", 9,
                           gff_file_bytes(f) + c9->location, c9->length,
                           &nflen);
    assert(nb && nflen == flen);
    assert(memcmp(nb, gff_file_bytes(f), flen) == 0);

    /* insert a 3-byte instruction before off 17; the if at 14 targets 32,
     * which must be relocated to 35 */
    p = gpl_ast_decompile(sa, gff_file_bytes(f) + c9->location, c9->length);
    for (i = 0; i < p->count; i++)
        if (p->insns[i].off == 17) {
            at = i;
            break;
        }
    assert(at > 0);
    arr = (gpl_insn *)engine_arena_alloc(
        sa, sizeof(gpl_insn) * (size_t)(p->count + 1), 8);
    memcpy(arr, p->insns, sizeof(gpl_insn) * (size_t)at);
    memset(&arr[at], 0, sizeof(gpl_insn));
    arr[at].off = 9999;
    arr[at].op = 0x18;
    arr[at].name = gpl_opcode_name(0x18);
    arr[at].kind = gpl_param_kind(0x18);
    arr[at].nparams = 1;
    lit = (gpl_expr *)engine_arena_alloc(sa, sizeof(*lit), 8);
    memset(lit, 0, sizeof(*lit));
    lit->kind = GPL_X_LIT;
    lit->value = 0;
    lit->enc = GPL_ENC_IMM8;
    arr[at].params[0] = lit;
    memcpy(&arr[at + 1], &p->insns[at],
           sizeof(gpl_insn) * (size_t)(p->count - at));
    ins = (gpl_program *)engine_arena_alloc(sa, sizeof(*ins), 8);
    *ins = *p;
    ins->insns = arr;
    ins->count = p->count + 1;

    code = gpl_ast_compile_reloc(ins, &clen);
    assert(code && clen == c9->length + 3);
    /* off 14 is unchanged by the insert and now points at 35 (0x23) */
    assert(code[14] == 0x3e && code[15] == 0x00 && code[16] == 0x23);

    nb = gff_replace_chunk(oa, f, "GPL ", 9, code, clen, &nflen);
    assert(nb && nflen == flen + 3);

    snprintf(tmp, sizeof(tmp), "/tmp/darksun_patch_XXXXXX");
    fd = mkstemp(tmp);
    assert(fd >= 0);
    assert(write(fd, nb, nflen) == (ssize_t)nflen);
    close(fd);

    g = gff_open(ra, tmp);
    assert(g && gff_index_chunks(g) == gff_chunk_count(f));
    d9 = gff_find(g, "GPL ", 9);
    assert(d9 && d9->length == clen);
    assert(memcmp(gff_file_bytes(g) + d9->location, code, clen) == 0);
    /* every other chunk survives untouched; GFFI secondary tables are
     * updated by design (absolute locations shifted by +3) */
    for (i = 0; i < gff_chunk_count(f); i++) {
        const gff_chunk *ca = gff_chunk_at(f, i);
        const gff_chunk *cb;
        if (memcmp(ca->kind, "GPL ", 4) == 0 && ca->id == 9)
            continue;
        if (memcmp(ca->kind, "GFFI", 4) == 0)
            continue;
        cb = gff_find(g, ca->kind, ca->id);
        assert(cb && cb->length == ca->length);
        assert(memcmp(gff_file_bytes(f) + ca->location,
                      gff_file_bytes(g) + cb->location, ca->length) == 0);
    }
    unlink(tmp);
    rc = 0;
    engine_arena_destroy(ra);
    engine_arena_destroy(oa);
    engine_arena_destroy(sa);
    engine_arena_destroy(fa);
    return rc;
}

static int string_edit_test(engine_arena *a)
{
    uint8_t tok[128], code[256], *out;
    char txt[128];
    size_t n, o, olen = 0;
    gpl_program *p;
    gpl_expr *s;

    /* marker 5 (7-bit packed): decode, edit, re-encode */
    n = gpl_encode_text(0x05, "Hi!", tok, sizeof(tok));
    assert(n > 1);
    o = 0;
    code[o++] = 0x19;
    code[o++] = 0x18;
    code[o++] = 0x92;
    memcpy(code + o, tok, n);
    o += n;
    code[o++] = 0x00;
    p = gpl_ast_decompile(a, code, o);
    s = p->insns[1].params[0];
    assert(s->kind == GPL_X_STRING && s->marker == 0x05);
    assert(s->text && !strcmp(s->text, "Hi!"));
    out = gpl_ast_compile(p, &olen);
    assert(out && olen == o && !memcmp(out, code, o)); /* untouched: exact */
    s->text = strdup("Hello!");
    out = gpl_ast_compile(p, &olen);
    assert(out && out[1] == 0x18 && out[2] == 0x92);
    assert(gpl_read_text(out, olen, 3, txt, sizeof(txt)) > 0);
    assert(!strcmp(txt, "Hello!"));

    /* marker 2 (uncompressed/rotated): decode, edit, re-encode */
    n = gpl_encode_text(0x02, "Hey", tok, sizeof(tok));
    assert(n == 5);
    o = 0;
    code[o++] = 0x19;
    code[o++] = 0x18;
    code[o++] = 0x92;
    memcpy(code + o, tok, n);
    o += n;
    code[o++] = 0x00;
    p = gpl_ast_decompile(a, code, o);
    s = p->insns[1].params[0];
    assert(s->kind == GPL_X_STRING && s->marker == 0x02);
    assert(s->text && !strcmp(s->text, "Hey"));
    s->text = strdup("Ho");
    out = gpl_ast_compile(p, &olen);
    assert(out && out[1] == 0x18 && out[2] == 0x92);
    assert(gpl_read_text(out, olen, 3, txt, sizeof(txt)) > 0);
    assert(!strcmp(txt, "Ho"));
    return 0;
}

static int corpus_roundtrip(void)
{
    const char *dir = getenv("DARKSUN_SL");
    char path[512];
    engine_arena *file_arena;
    engine_arena *scratch;
    gff_file *f;
    const char *kinds[] = {"GPL ", "MAS "};
    int k, total = 0;

    if (!dir || !*dir) {
        printf("test_gplast: corpus skipped (DARKSUN_SL not set)\n");
        return 0;
    }
    snprintf(path, sizeof(path), "%s/GPLDATA.GFF", dir);
    file_arena = engine_arena_create(64 * 1024 * 1024);
    scratch = engine_arena_create(64 * 1024 * 1024);
    f = gff_open(file_arena, path);
    if (!f || gff_index_chunks(f) < 0) {
        fprintf(stderr, "test_gplast: FAIL: cannot open %s\n", path);
        return 1;
    }
    for (k = 0; k < 2; k++) {
        int i, n = 0;
        for (i = 0; i < gff_chunk_count(f); i++) {
            const gff_chunk *c = gff_chunk_at(f, i);
            const uint8_t *src;
            gpl_program *p;
            uint8_t *out;
            size_t olen = 0;
            if (memcmp(c->kind, kinds[k], 4) != 0)
                continue;
            n++;
            engine_arena_reset(scratch);
            src = gff_file_bytes(f) + c->location;
            p = gpl_ast_decompile(scratch, src, c->length);
            out = gpl_ast_compile(p, &olen);
            if (!out || olen != c->length || memcmp(out, src, olen) != 0) {
                fprintf(stderr,
                        "test_gplast: FAIL: %.4s/%d does not round-trip\n",
                        kinds[k], c->id);
                return 1;
            }
            out = gpl_ast_compile_reloc(p, &olen);
            if (!out || olen != c->length || memcmp(out, src, olen) != 0) {
                fprintf(stderr,
                        "test_gplast: FAIL: %.4s/%d reloc identity differs\n",
                        kinds[k], c->id);
                return 1;
            }
        }
        if (n == 0) {
            fprintf(stderr, "test_gplast: FAIL: no %.4s chunks\n", kinds[k]);
            return 1;
        }
        total += n;
        printf("test_gplast: %.4s %d chunks byte-identical\n", kinds[k], n);
    }
    printf("test_gplast: corpus OK (%d chunks)\n", total);
    engine_arena_destroy(scratch);
    engine_arena_destroy(file_arena);
    return 0;
}

/* Structured shapes for the BASIC-like listing: nested IF/ELSE/END IF,
 * WHILE/WEND, a variable write, GOSUB/GOTO with labels and a packed
 * string (marker 1, INTRODUCE: no payload). Branch targets are absolute
 * byte offsets, as the game encodes them (u14 big-endian). */
static const uint8_t BASIC_SYNTH[] = {
    0x19,                                     /*  0: END */
    0x18, 0x8f, 0x01,                         /*  1: ACC = 1 */
    0x3e, 0x00, 0x10,                         /*  4: IF -> 16 */
    0x22, 0x8f, 0x05, 0x8f, 0x00, 0x8f, 0x00,
    0x8f, 0x00,                               /*  7: REQUEST 5, 0, 0, 0 */
    0x3f, 0x00, 0x13,                         /* 16: ELSE -> 19 */
    0x51,                                     /* 19: PRINTNL */
    0x67,                                     /* 20: END IF */
    0x18, 0x8f, 0x02,                         /* 21: ACC = 2 */
    0x3e, 0x00, 0x20,                         /* 24: IF -> 32 */
    0x4f, 0x00, 0x73, 0x92, 0x01,             /* 27: PRINT 115, str(marker 1) */
    0x3f, 0x00, 0x23,                         /* 32: ELSE -> 35 */
    0x51,                                     /* 35: PRINTNL */
    0x67,                                     /* 36: END IF */
    0x18, 0x8f, 0x03,                         /* 37: ACC = 3 */
    0x63, 0x00, 0x2b,                         /* 40: WHILE -> 43 */
    0x18, 0x8f, 0x04,                         /* 43: ACC = 4 */
    0x64, 0x00, 0x28,                         /* 46: WEND -> 40 */
    0x16, 0x8f, 0x05, 0x8d, 0x2d,             /* 49: GFLG[45] = 5 (hi) */
    0x13, 0x00, 0x3c,                         /* 54: GOSUB -> 60 */
    0x12, 0x00, 0x3d,                         /* 57: GOTO -> 61 */
    0x15,                                     /* 60: RETURN */
    0x19,                                     /* 61: END */
};

#define BASIC_SYNTH_LEN (sizeof(BASIC_SYNTH))

static const char BASIC_EXPECTED[] =
    "END\n"
    "ACC = 1\n"
    "IF 1 THEN\n"
    "  REQUEST 5, 0, 0, 0\n"
    "ELSE\n"
    "  PRINTNL\n"
    "END IF\n"
    "ACC = 2\n"
    "IF 2 THEN\n"
    "  PRINT 115, \"<active_character_name>\"\n"
    "ELSE\n"
    "  PRINTNL\n"
    "END IF\n"
    "ACC = 3\n"
    "WHILE 3\n"
    "  ACC = 4\n"
    "WEND\n"
    "GFLG[45] = 5\n"
    "GOSUB L003C\n"
    "GOTO L003D\n"
    "L003C: RETURN\n"
    "L003D: END\n";

/* Regression: an instruction whose shape the AST does not model keeps
 * its raw bytes and must render through the generic path (a raw 0x14
 * used to deref NULL parameters in the CALL case). */
static int basic_raw_insn(engine_arena *a)
{
    static const uint8_t B[] = {0x19, 0x14, 0x15};
    gpl_program *p;
    FILE *fp = tmpfile();
    long n;
    char *buf;

    assert(fp);
    p = gpl_ast_decompile(a, B, sizeof(B));
    assert(p && p->count == 3);
    assert(p->insns[1].raw && p->insns[1].nparams == 0);
    gpl_ast_write_basic(fp, p);
    fflush(fp);
    n = ftell(fp);
    assert(n == (long)sizeof("END\nGLOBAL SUB REM 14\nRETURN\n") - 1);
    rewind(fp);
    buf = (char *)malloc((size_t)n);
    assert(buf && fread(buf, 1, (size_t)n, fp) == (size_t)n);
    assert(memcmp(buf, "END\nGLOBAL SUB REM 14\nRETURN\n", (size_t)n) == 0);
    free(buf);
    fclose(fp);
    return 0;
}

static int basic_listing(engine_arena *a)
{
    gpl_program *p;
    FILE *fp = tmpfile();
    long n;
    char *buf;
    uint8_t *out;
    size_t olen = 0, i;

    assert(fp);
    p = gpl_ast_decompile(a, BASIC_SYNTH, BASIC_SYNTH_LEN);
    assert(p && p->length == BASIC_SYNTH_LEN);
    /* the byte program above must itself be well-formed */
    out = gpl_ast_compile(p, &olen);
    assert(out && olen == BASIC_SYNTH_LEN);
    for (i = 0; i < BASIC_SYNTH_LEN; i++)
        assert(out[i] == BASIC_SYNTH[i]);

    gpl_ast_write_basic(fp, p);
    fflush(fp);
    n = ftell(fp);
    assert(n == (long)(sizeof(BASIC_EXPECTED) - 1));
    rewind(fp);
    buf = (char *)malloc((size_t)n);
    assert(buf && fread(buf, 1, (size_t)n, fp) == (size_t)n);
    assert(memcmp(buf, BASIC_EXPECTED, (size_t)n) == 0);
    free(buf);
    fclose(fp);
    return 0;
}

int main(void)
{
    engine_arena *a = engine_arena_create(8 * 1024 * 1024);
    int rc = 0;

    roundtrip_synthetic(a);
    sexp_roundtrip(a);
    basic_listing(a);
    basic_raw_insn(a);
    reloc_tests(a);
    string_edit_test(a);
    edit_roundtrip(a);
    engine_arena_destroy(a);
    rc |= gff_rewrite_test();
    rc |= corpus_roundtrip();
    if (rc)
        return 1;
    printf("test_gplast: OK\n");
    return 0;
}
