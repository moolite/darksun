/* gplast_sexp.c — Scheme-style s-expression I/O for the GPL AST.
 *
 * The AST is a tree; s-expressions express it with much less punctuation
 * than JSON and stay hand-editable. Grammar (see tools/gplast.c):
 *
 *   program := (gplast (length N) (insns INSN*))
 *   INSN    := (OFF OP [NAME] CLAUSE*)
 *   CLAUSE  := (params EXPR*) | (write TAG ID EXT HI) | (wcx EXPR)
 *            | (raw "HEX") | (text "TEXT")
 *   EXPR    := (lit V u14|i8|i16|i32|name) | (var TAG ID EXT)
 *            | (acc) | (bin OP L R) | (paren E)
 *            | (str "TEXT" "HEX") | (cx "HEX") | (raw "HEX")
 *            | (ret (OP [NAME] CLAUSE*))
 *
 * NAME is informational (derived from the opcode) and ignored on read.
 * `;` starts a comment to end of line. The reader is deliberately small:
 * atoms are symbols/numbers, strings use C-ish escapes.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#include "engine/gplast.h"
#include "engine/gpl.h"

#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* writer                                                              */
/* ------------------------------------------------------------------ */

static const char *enc_name(gpl_enc e)
{
    switch (e) {
    case GPL_ENC_U14: return "u14";
    case GPL_ENC_IMM8: return "i8";
    case GPL_ENC_IMM16: return "i16";
    case GPL_ENC_IMM32: return "i32";
    case GPL_ENC_NAME: return "name";
    }
    return "u14";
}

static int enc_from_name(const char *s, gpl_enc *out)
{
    if (!s)
        return 0;
    if (!strcmp(s, "u14")) *out = GPL_ENC_U14;
    else if (!strcmp(s, "i8")) *out = GPL_ENC_IMM8;
    else if (!strcmp(s, "i16")) *out = GPL_ENC_IMM16;
    else if (!strcmp(s, "i32")) *out = GPL_ENC_IMM32;
    else if (!strcmp(s, "name")) *out = GPL_ENC_NAME;
    else return 0;
    return 1;
}

static void sw_string(FILE *fp, const char *s)
{
    fputc('"', fp);
    for (; s && *s; s++) {
        unsigned char c = (unsigned char)*s;
        switch (c) {
        case '"': fputs("\\\"", fp); break;
        case '\\': fputs("\\\\", fp); break;
        case '\n': fputs("\\n", fp); break;
        case '\r': fputs("\\r", fp); break;
        case '\t': fputs("\\t", fp); break;
        default:
            if (c < 0x20 || c == 0x7F)
                fprintf(fp, "\\x%02x", c);
            else
                fputc(c, fp);
        }
    }
    fputc('"', fp);
}

static void sw_hex(FILE *fp, const uint8_t *b, size_t n)
{
    size_t i;
    fputc('"', fp);
    for (i = 0; i < n; i++)
        fprintf(fp, "%02x", b[i]);
    fputc('"', fp);
}

/* "gpl load accum" -> "load-accum" */
static void sw_name(FILE *fp, const char *name)
{
    const char *p = name;
    if (!strncmp(p, "gpl ", 4))
        p += 4;
    for (; *p; p++)
        fputc(*p == ' ' ? '-' : *p, fp);
}

static void sw_expr(FILE *fp, const gpl_expr *e);
static void sw_insn_core(FILE *fp, const gpl_insn *in, int with_off);

static void sw_expr(FILE *fp, const gpl_expr *e)
{
    switch (e->kind) {
    case GPL_X_LIT:
        fprintf(fp, "(lit %ld %s)", e->value, enc_name(e->enc));
        break;
    case GPL_X_VAR:
        fprintf(fp, "(var %u %u %d)", e->tag, e->id, e->ext ? 1 : 0);
        break;
    case GPL_X_ACC:
        fputs("(acc)", fp);
        break;
    case GPL_X_BIN:
        fprintf(fp, "(bin %u ", e->op);
        sw_expr(fp, e->l);
        fputc(' ', fp);
        sw_expr(fp, e->r);
        fputc(')', fp);
        break;
    case GPL_X_PAREN:
        fputs("(paren ", fp);
        sw_expr(fp, e->e);
        fputc(')', fp);
        break;
    case GPL_X_RETVAL:
        fputs("(ret ", fp);
        sw_insn_core(fp, e->insn, 0);
        fputc(')', fp);
        break;
    case GPL_X_CALL:
        fputs("(call ", fp);
        sw_insn_core(fp, e->insn, 0);
        fputc(')', fp);
        break;
    case GPL_X_STRING:
        fputs("(str ", fp);
        sw_string(fp, e->text ? e->text : "");
        fputc(' ', fp);
        sw_hex(fp, e->raw, e->raw_len);
        fputc(')', fp);
        break;
    case GPL_X_COMPLEX:
        fputs("(cx ", fp);
        sw_hex(fp, e->raw, e->raw_len);
        fputc(')', fp);
        break;
    default:
        fputs("(raw ", fp);
        sw_hex(fp, e->raw, e->raw_len);
        fputc(')', fp);
        break;
    }
}

static void sw_insn_core(FILE *fp, const gpl_insn *in, int with_off)
{
    int i;
    if (with_off)
        fprintf(fp, "(%u %u", in->off, in->op);
    else
        fprintf(fp, "(%u", in->op);
    if (in->name) {
        fputc(' ', fp);
        sw_name(fp, in->name);
    }
    if (in->raw) {
        fputs(" (raw ", fp);
        sw_hex(fp, in->raw, in->raw_len);
        fputc(')', fp);
        if (in->text) {
            fputs(" (text ", fp);
            sw_string(fp, in->text);
            fputc(')', fp);
        }
    } else {
        if (in->nparams > 0) {
            fputs(" (params", fp);
            for (i = 0; i < in->nparams; i++) {
                fputc(' ', fp);
                sw_expr(fp, in->params[i]);
            }
            fputc(')', fp);
        }
        if (in->write_cx) {
            fprintf(fp, " (wcx ");
            sw_expr(fp, in->write_cx);
            fputc(')', fp);
        } else if (in->has_write)
            fprintf(fp, " (write %u %u %d %d)", in->write_tag,
                    in->write_id, in->write_ext ? 1 : 0, in->write_hi ? 1 : 0);
        if (in->menu_count > 0) {
            /* informational: the compiler emits params[1] (the exact tail) */
            fputs(" (labels", fp);
            for (i = 0; i < in->menu_count; i++) {
                fputc(' ', fp);
                sw_expr(fp, in->menu_label[i]);
            }
            fputc(')', fp);
        }
    }
    fputc(')', fp);
}

void gpl_ast_write_sexp(FILE *fp, const gpl_program *p)
{
    int i;
    fprintf(fp, "(gplast\n  (length %zu)\n  (insns\n", p->length);
    for (i = 0; i < p->count; i++) {
        fputs("    ", fp);
        sw_insn_core(fp, &p->insns[i], 1);
        fputc('\n', fp);
    }
    fputs("  ))\n", fp);
}

/* ------------------------------------------------------------------ */
/* reader                                                              */
/* ------------------------------------------------------------------ */

typedef enum { SX_ATOM, SX_STRING, SX_LIST } sx_kind;

typedef struct sx {
    sx_kind k;
    char *text;
    struct sx **items;
    int n;
} sx;

typedef struct {
    engine_arena *arena;
    const char *p, *end;
} sxp;

static void sx_ws(sxp *s)
{
    for (;;) {
        while (s->p < s->end &&
               (*s->p == ' ' || *s->p == '\t' || *s->p == '\n' ||
                *s->p == '\r'))
            s->p++;
        if (s->p < s->end && *s->p == ';') {
            while (s->p < s->end && *s->p != '\n')
                s->p++;
            continue;
        }
        break;
    }
}

static int sx_hexval(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static char *sx_string(engine_arena *a, sxp *s)
{
    size_t cap = 16, n = 0;
    char *out;
    if (s->p >= s->end || *s->p != '"')
        return NULL;
    s->p++;
    out = (char *)malloc(cap);
    if (!out)
        return NULL;
    while (s->p < s->end) {
        char c = *s->p++;
        if (c == '"') {
            char *r;
            out[n] = '\0';
            r = (char *)engine_arena_alloc(a, n + 1, 8);
            if (r)
                memcpy(r, out, n + 1);
            free(out);
            return r;
        }
        if (c == '\\') {
            if (s->p >= s->end)
                break;
            c = *s->p++;
            switch (c) {
            case 'n': c = '\n'; break;
            case 'r': c = '\r'; break;
            case 't': c = '\t'; break;
            case 'x': {
                int hi, lo;
                if (s->p + 2 > s->end)
                    goto fail;
                hi = sx_hexval(s->p[0]);
                lo = sx_hexval(s->p[1]);
                if (hi < 0 || lo < 0)
                    goto fail;
                s->p += 2;
                c = (char)(hi * 16 + lo);
                break;
            }
            default: break; /* \" \\ */
            }
        }
        if (n + 1 >= cap) {
            char *t;
            cap *= 2;
            t = (char *)realloc(out, cap);
            if (!t)
                goto fail;
            out = t;
        }
        out[n++] = c;
    }
fail:
    free(out);
    return NULL;
}

static sx *sx_new(engine_arena *a, sx_kind k)
{
    sx *v = (sx *)engine_arena_alloc(a, sizeof(*v), 8);
    if (!v)
        return NULL;
    memset(v, 0, sizeof(*v));
    v->k = k;
    return v;
}

static sx *sx_parse(sxp *s)
{
    sx_ws(s);
    if (s->p >= s->end)
        return NULL;
    if (*s->p == '(') {
        size_t cap = 8, n = 0;
        sx **tmp = (sx **)malloc(cap * sizeof(*tmp));
        sx *l;
        s->p++;
        for (;;) {
            sx *item;
            sx_ws(s);
            if (s->p >= s->end) {
                free(tmp);
                return NULL;
            }
            if (*s->p == ')') {
                s->p++;
                break;
            }
            item = sx_parse(s);
            if (!item) {
                free(tmp);
                return NULL;
            }
            if (n == cap) {
                sx **t;
                cap *= 2;
                t = (sx **)realloc(tmp, cap * sizeof(*tmp));
                if (!t) {
                    free(tmp);
                    return NULL;
                }
                tmp = t;
            }
            tmp[n++] = item;
        }
        l = sx_new(s->arena, SX_LIST);
        if (!l) {
            free(tmp);
            return NULL;
        }
        l->n = (int)n;
        if (n) {
            size_t i;
            l->items = (sx **)engine_arena_alloc(s->arena,
                                                 n * sizeof(*l->items), 8);
            if (!l->items) {
                free(tmp);
                return NULL;
            }
            for (i = 0; i < n; i++)
                l->items[i] = tmp[i];
        }
        free(tmp);
        return l;
    }
    if (*s->p == '"') {
        sx *v = sx_new(s->arena, SX_STRING);
        if (!v)
            return NULL;
        v->text = sx_string(s->arena, s);
        if (!v->text)
            return NULL;
        return v;
    }
    { /* atom: symbol or number */
        const char *start = s->p;
        sx *v;
        size_t n;
        while (s->p < s->end && *s->p != '(' && *s->p != ')' &&
               *s->p != ' ' && *s->p != '\t' && *s->p != '\n' &&
               *s->p != '\r' && *s->p != ';')
            s->p++;
        if (s->p == start)
            return NULL;
        n = (size_t)(s->p - start);
        v = sx_new(s->arena, SX_ATOM);
        if (!v)
            return NULL;
        v->text = (char *)engine_arena_alloc(s->arena, n + 1, 8);
        if (!v->text)
            return NULL;
        memcpy(v->text, start, n);
        v->text[n] = '\0';
        return v;
    }
}

static sx *sx_at(const sx *l, int i)
{
    return (l && l->k == SX_LIST && i >= 0 && i < l->n) ? l->items[i] : NULL;
}

static int sx_is_sym(const sx *v, const char *s)
{
    return v && v->k == SX_ATOM && !strcmp(v->text, s);
}

static int sx_num(const sx *v, long *out)
{
    char *end;
    long n;
    if (!v || v->k != SX_ATOM || !v->text[0])
        return 0;
    n = strtol(v->text, &end, 10);
    if (*end)
        return 0;
    *out = n;
    return 1;
}

static long sx_num_or(const sx *v, long def)
{
    long n;
    return sx_num(v, &n) ? n : def;
}

static uint8_t *sx_hex_bytes(engine_arena *a, const char *s, size_t *n)
{
    size_t len, i;
    uint8_t *b;
    if (!s)
        return NULL;
    len = strlen(s);
    if (len % 2)
        return NULL;
    b = (uint8_t *)engine_arena_alloc(a, len / 2 ? len / 2 : 1, 8);
    if (!b)
        return NULL;
    for (i = 0; i < len / 2; i++) {
        int hi = sx_hexval(s[i * 2]);
        int lo = sx_hexval(s[i * 2 + 1]);
        if (hi < 0 || lo < 0)
            return NULL;
        b[i] = (uint8_t)(hi * 16 + lo);
    }
    *n = len / 2;
    return b;
}

static char *sx_dup(engine_arena *a, const char *s)
{
    size_t n = strlen(s) + 1;
    char *d = (char *)engine_arena_alloc(a, n, 8);
    if (d)
        memcpy(d, s, n);
    return d;
}

static gpl_expr *expr_from_sexp(engine_arena *a, const sx *v);
static int insn_from_sexp(engine_arena *a, const sx *v, gpl_insn *out,
                          int with_off);

static gpl_expr *expr_from_sexp(engine_arena *a, const sx *v)
{
    const sx *h = sx_at(v, 0);
    gpl_expr *e;
    long n;

    if (!h || h->k != SX_ATOM)
        return NULL;
    if (sx_is_sym(h, "lit")) {
        const sx *es = sx_at(v, 2);
        gpl_enc enc;
        if (!sx_num(sx_at(v, 1), &n))
            return NULL;
        if (!es || es->k != SX_ATOM || !enc_from_name(es->text, &enc))
            return NULL;
        e = (gpl_expr *)engine_arena_alloc(a, sizeof(*e), 8);
        memset(e, 0, sizeof(*e));
        e->kind = GPL_X_LIT;
        e->value = n;
        e->enc = enc;
        return e;
    }
    if (sx_is_sym(h, "var")) {
        long tag, id, ext;
        if (!sx_num(sx_at(v, 1), &tag) || !sx_num(sx_at(v, 2), &id))
            return NULL;
        ext = sx_num_or(sx_at(v, 3), 0);
        e = (gpl_expr *)engine_arena_alloc(a, sizeof(*e), 8);
        memset(e, 0, sizeof(*e));
        e->kind = GPL_X_VAR;
        e->tag = (unsigned)tag;
        e->id = (unsigned)id;
        e->ext = ext != 0;
        return e;
    }
    if (sx_is_sym(h, "acc")) {
        e = (gpl_expr *)engine_arena_alloc(a, sizeof(*e), 8);
        memset(e, 0, sizeof(*e));
        e->kind = GPL_X_ACC;
        return e;
    }
    if (sx_is_sym(h, "bin")) {
        long op;
        gpl_expr *l, *r;
        if (!sx_num(sx_at(v, 1), &op))
            return NULL;
        l = expr_from_sexp(a, sx_at(v, 2));
        r = expr_from_sexp(a, sx_at(v, 3));
        if (!l || !r)
            return NULL;
        e = (gpl_expr *)engine_arena_alloc(a, sizeof(*e), 8);
        memset(e, 0, sizeof(*e));
        e->kind = GPL_X_BIN;
        e->op = (unsigned char)op;
        e->l = l;
        e->r = r;
        return e;
    }
    if (sx_is_sym(h, "paren")) {
        gpl_expr *inner = expr_from_sexp(a, sx_at(v, 1));
        if (!inner)
            return NULL;
        e = (gpl_expr *)engine_arena_alloc(a, sizeof(*e), 8);
        memset(e, 0, sizeof(*e));
        e->kind = GPL_X_PAREN;
        e->e = inner;
        return e;
    }
    if (sx_is_sym(h, "ret")) {
        e = (gpl_expr *)engine_arena_alloc(a, sizeof(*e), 8);
        memset(e, 0, sizeof(*e));
        e->kind = GPL_X_RETVAL;
        e->insn = (gpl_insn *)engine_arena_alloc(a, sizeof(*e->insn), 8);
        memset(e->insn, 0, sizeof(*e->insn));
        if (!insn_from_sexp(a, sx_at(v, 1), e->insn, 0))
            return NULL;
        return e;
    }
    if (sx_is_sym(h, "call")) {
        e = (gpl_expr *)engine_arena_alloc(a, sizeof(*e), 8);
        memset(e, 0, sizeof(*e));
        e->kind = GPL_X_CALL;
        e->insn = (gpl_insn *)engine_arena_alloc(a, sizeof(*e->insn), 8);
        memset(e->insn, 0, sizeof(*e->insn));
        if (!insn_from_sexp(a, sx_at(v, 1), e->insn, 0))
            return NULL;
        return e;
    }
    if (sx_is_sym(h, "cx") || sx_is_sym(h, "raw")) {
        const sx *rv = sx_at(v, 1);
        size_t nb = 0;
        uint8_t *raw;
        if (!rv || rv->k != SX_STRING ||
            !(raw = sx_hex_bytes(a, rv->text, &nb)))
            return NULL;
        e = (gpl_expr *)engine_arena_alloc(a, sizeof(*e), 8);
        memset(e, 0, sizeof(*e));
        e->kind = sx_is_sym(h, "cx") ? GPL_X_COMPLEX : GPL_X_RAW;
        e->raw = raw;
        e->raw_len = nb;
        return e;
    }
    if (sx_is_sym(h, "str")) {
        const sx *tv = sx_at(v, 1);
        const sx *rv = sx_at(v, 2);
        size_t nb = 0;
        uint8_t *raw = NULL;
        if (!tv || tv->k != SX_STRING)
            return NULL;
        if (rv && rv->k == SX_STRING && rv->text[0])
            raw = sx_hex_bytes(a, rv->text, &nb);
        if (rv && rv->k == SX_STRING && rv->text[0] && !raw)
            return NULL;
        e = (gpl_expr *)engine_arena_alloc(a, sizeof(*e), 8);
        memset(e, 0, sizeof(*e));
        e->kind = GPL_X_STRING;
        e->raw = raw;
        e->raw_len = nb;
        e->text = sx_dup(a, tv->text);
        if (nb >= 2) {
            char tmp[512];
            size_t used;
            e->marker = raw[1];
            used = gpl_read_text(raw, nb, 1, tmp, sizeof(tmp));
            e->orig_text = sx_dup(a, used ? tmp : "");
        } else {
            /* synthesized string: default to the 7-bit codec */
            e->marker = 0x05;
            e->orig_text = sx_dup(a, "");
        }
        return e;
    }
    return NULL;
}

static int insn_from_sexp(engine_arena *a, const sx *v, gpl_insn *out,
                          int with_off)
{
    int i, idx;
    long n;

    if (!v || v->k != SX_LIST)
        return 0;
    memset(out, 0, sizeof(*out));
    idx = 0;
    if (with_off) {
        if (!sx_num(sx_at(v, 0), &n))
            return 0;
        out->off = (uint32_t)n;
        idx = 1;
    }
    if (!sx_num(sx_at(v, idx), &n))
        return 0;
    out->op = (uint8_t)n;
    out->name = gpl_opcode_name(out->op);
    out->kind = gpl_param_kind(out->op);
    idx++;

    for (i = idx; i < v->n; i++) {
        const sx *item = v->items[i];
        const sx *h;
        if (!item || item->k != SX_LIST)
            continue; /* informational mnemonic symbol */
        h = sx_at(item, 0);
        if (sx_is_sym(h, "params")) {
            int j;
            if (item->n - 1 > 8)
                return 0;
            for (j = 1; j < item->n; j++) {
                out->params[out->nparams] = expr_from_sexp(a, item->items[j]);
                if (!out->params[out->nparams])
                    return 0;
                out->nparams++;
            }
        } else if (sx_is_sym(h, "write")) {
            long tag, id, ext, hi;
            if (!sx_num(sx_at(item, 1), &tag) ||
                !sx_num(sx_at(item, 2), &id))
                return 0;
            ext = sx_num_or(sx_at(item, 3), 0);
            hi = sx_num_or(sx_at(item, 4), 1);
            out->has_write = 1;
            out->write_tag = (unsigned)tag;
            out->write_id = (unsigned)id;
            out->write_ext = ext != 0;
            out->write_hi = hi != 0;
        } else if (sx_is_sym(h, "wcx")) {
            gpl_expr *cx = expr_from_sexp(a, sx_at(item, 1));
            if (!cx)
                return 0;
            out->write_cx = cx;
        } else if (sx_is_sym(h, "raw")) {
            const sx *rv = sx_at(item, 1);
            size_t nb = 0;
            uint8_t *raw;
            if (!rv || rv->k != SX_STRING ||
                !(raw = sx_hex_bytes(a, rv->text, &nb)))
                return 0;
            out->raw = raw;
            out->raw_len = nb;
        } else if (sx_is_sym(h, "text")) {
            const sx *tv = sx_at(item, 1);
            if (!tv || tv->k != SX_STRING)
                return 0;
            out->text = sx_dup(a, tv->text);
        }
        /* unknown clauses are ignored for forward compatibility */
    }
    if (out->raw)
        out->nparams = 0;
    return 1;
}

gpl_program *gpl_ast_read_sexp(engine_arena *arena, const char *src,
                               size_t len)
{
    sxp s;
    sx *root, *insns;
    gpl_program *prog;
    int i;

    s.arena = arena;
    s.p = src;
    s.end = src + len;
    root = sx_parse(&s);
    if (!root || root->k != SX_LIST || !sx_is_sym(sx_at(root, 0), "gplast"))
        return NULL;
    insns = NULL;
    for (i = 1; i < root->n; i++) {
        const sx *cl = root->items[i];
        if (cl && cl->k == SX_LIST && sx_is_sym(sx_at(cl, 0), "insns")) {
            insns = (sx *)cl;
            break;
        }
    }
    if (!insns)
        return NULL;

    prog = (gpl_program *)engine_arena_alloc(arena, sizeof(*prog), 8);
    if (!prog)
        return NULL;
    memset(prog, 0, sizeof(*prog));
    prog->arena = arena;
    prog->count = 0;
    prog->insns = (gpl_insn *)engine_arena_alloc(
        arena, sizeof(gpl_insn) * (size_t)(insns->n > 1 ? insns->n - 1 : 1), 8);
    if (!prog->insns)
        return NULL;
    for (i = 1; i < insns->n; i++) {
        gpl_insn *in = &prog->insns[prog->count];
        if (!insn_from_sexp(arena, insns->items[i], in, 1))
            return NULL;
        prog->count++;
    }
    for (i = 1; i < root->n; i++) {
        const sx *cl = root->items[i];
        if (cl && cl->k == SX_LIST && sx_is_sym(sx_at(cl, 0), "length")) {
            long n;
            if (sx_num(sx_at(cl, 1), &n))
                prog->length = (size_t)n;
        }
    }
    return prog;
}
