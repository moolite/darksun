/* test_gplast.c — GPL AST codec tests.
 *
 * Synthetic chunk covers every literal encoding, variables, parens,
 * operators, retval, strings, complex access, LOG and a raw reserved byte.
 * Then: byte-identical compile, s-expression round-trip, operand edits, and
 * (with DARKSUN_SL) a full-corpus round-trip over GPL + MAS chunks.
 */
#include "engine/gff.h"
#include "engine/gplast.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
    0x2c, 0x02,                               /* 49: log (raw payload) */
    0x26,                                     /* 51: reserved/raw */
    0x00,                                     /* 52: zero */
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
    assert(p->insns[11].raw && p->insns[11].raw_len == 2);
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

int main(void)
{
    engine_arena *a = engine_arena_create(8 * 1024 * 1024);
    int rc = 0;

    roundtrip_synthetic(a);
    sexp_roundtrip(a);
    edit_roundtrip(a);
    engine_arena_destroy(a);
    rc |= corpus_roundtrip();
    if (rc)
        return 1;
    printf("test_gplast: OK\n");
    return 0;
}
