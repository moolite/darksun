/* gplast_basic.c — BASIC-like listing for the GPL AST.
 *
 * A presentation form: the structured opcode shapes read as a BASIC-ish
 * script (wiki/exe/subsystems.md, "BASIC-like reading"), easier to scan
 * than raw disassembly or s-expressions. It is NOT a source language and
 * cannot be compiled back — s-expressions (gpl_ast_write_sexp) remain
 * the exact round-trip form. Anything outside the mapped shapes renders
 * as one honest line per instruction, so a listing always covers the
 * whole chunk:
 *
 *   0x19 / 0x31      END / EXIT
 *   0x3e 0x3f 0x67   IF <acc> THEN / ELSE / END IF — the condition is
 *                    the accumulator value loaded immediately before
 *   0x63 0x64        WHILE <acc> / WEND
 *   0x12 0x13        GOTO Lxxxx / GOSUB Lxxxx (labels are byte offsets)
 *   0x14 0x15        CALL / RETURN
 *   0x22             REQUEST a, b, c, d
 *   0x4f 0x50 0x51   PRINT ... / PRINTNL
 *   0x42 0x43 0x44   INPUT STRING|NUMBER|MONEY
 *   0x18             ACC = expr;  0x16 write side: VAR = expr
 *                    (record writes render as <access> = expr)
 *   0x40             RECORD <access> = value
 *   0x48 0x33        MENU <title> ITEMS: ... / SEARCH <cond>
 *   anything else    UPPERCASE mnemonic + parameters (raw bytes kept
 *                    as a REM line when the shape is not modelled)
 *
 * Binary operator tokens (0xd1..0xdf) print infix; the semantics are the
 * VM's (engine/gplvm.c apply_op, from OpenDS).
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#include "engine/gplast.h"
#include "engine/gpl.h"

#include <string.h>

#define BASIC_INDENT "  "

typedef struct {
    FILE *fp;
    int indent;
    const unsigned *labels; /* GOTO/GOSUB targets, byte offsets */
    int nlabels;
    const gpl_expr *pending_acc; /* NULL unless an ACC load just ran */
} bw;

/* --- expression rendering ------------------------------------------ */

static void bw_expr(bw *w, const gpl_expr *e);

static void bw_hex(bw *w, const uint8_t *raw, size_t len)
{
    size_t i;
    for (i = 0; i < len; i++)
        fprintf(w->fp, "%s%02x", i ? " " : "", raw[i]);
}

static const char *bin_sym(unsigned op)
{
    switch (op) {
    case 0xD1: return "+";
    case 0xD2: return "-";
    case 0xD3: return "*";
    case 0xD4: return "/";
    case 0xD5: return "&"; /* bitwise And (gplvm.c apply_op) */
    case 0xD6: return "|"; /* bitwise Or */
    case 0xD7: return "=";
    case 0xD8: return "!=";
    case 0xD9: return ">";
    case 0xDA: return "<";
    case 0xDB: return ">=";
    case 0xDC: return "<=";
    case 0xDD: return "&";
    case 0xDE: return "|";
    case 0xDF: return "&~";
    }
    return NULL;
}

static void bw_bin(bw *w, const gpl_expr *e)
{
    int lp = e->l->kind == GPL_X_BIN, rp = e->r->kind == GPL_X_BIN;
    const char *sym = bin_sym(e->op);
    if (lp)
        fputc('(', w->fp);
    bw_expr(w, e->l);
    if (lp)
        fputc(')', w->fp);
    if (sym)
        fprintf(w->fp, " %s ", sym);
    else
        fprintf(w->fp, " op%02x ", e->op);
    if (rp)
        fputc('(', w->fp);
    bw_expr(w, e->r);
    if (rp)
        fputc(')', w->fp);
}

/* inner call of a 0x8c retval operand, rendered inline */
static void bw_retval(bw *w, const gpl_insn *in)
{
    int i;
    const char *name = in->name ? in->name + (in->name[0] == 'g' &&
                                              strncmp(in->name, "gpl ", 4) == 0
                                          ? 4 : 0)
                                : NULL;
    if (name) {
        for (; *name; name++)
            fputc(*name >= 'a' && *name <= 'z' ? *name - 32 : *name, w->fp);
        fputc(' ', w->fp);
    } else {
        fprintf(w->fp, "op%02x ", in->op);
    }
    for (i = 0; i < in->nparams; i++) {
        if (i)
            fputs(", ", w->fp);
        else
            fputc(' ', w->fp);
        bw_expr(w, in->params[i]);
    }
}

static void bw_expr(bw *w, const gpl_expr *e)
{
    switch (e->kind) {
    case GPL_X_LIT:
        fprintf(w->fp, "%ld", e->value);
        break;
    case GPL_X_VAR: {
        const char *kind = gpl_var_name(e->tag);
        if (kind)
            fprintf(w->fp, "%s[%u%s]", kind, e->id, e->ext ? "+" : "");
        else
            fprintf(w->fp, "var%u[%u]", e->tag, e->id);
        break;
    }
    case GPL_X_ACC:
        fputs("ACC", w->fp);
        break;
    case GPL_X_BIN:
        bw_bin(w, e);
        break;
    case GPL_X_PAREN:
        fputc('(', w->fp);
        bw_expr(w, e->e);
        fputc(')', w->fp);
        break;
    case GPL_X_STRING:
        fprintf(w->fp, "\"%s\"", e->text ? e->text : "");
        break;
    case GPL_X_RETVAL:
        fputs("RET(", w->fp);
        bw_retval(w, e->insn);
        fputc(')', w->fp);
        break;
    case GPL_X_CALL:
        fputc('(', w->fp);
        bw_retval(w, e->insn);
        fputc(')', w->fp);
        break;
    case GPL_X_COMPLEX:
        fputs("cx(", w->fp);
        bw_hex(w, e->raw, e->raw_len);
        fputc(')', w->fp);
        break;
    default: /* GPL_X_RAW */
        fputs("raw(", w->fp);
        bw_hex(w, e->raw, e->raw_len);
        fputc(')', w->fp);
        break;
    }
}

static void bw_params(bw *w, const gpl_insn *in)
{
    int i;
    for (i = 0; i < in->nparams; i++) {
        if (i)
            fputs(", ", w->fp);
        bw_expr(w, in->params[i]);
    }
}

/* --- statement rendering ------------------------------------------- */

static int is_label(bw *w, unsigned off)
{
    int i;
    for (i = 0; i < w->nlabels; i++)
        if (w->labels[i] == off)
            return 1;
    return 0;
}

static void bw_line(bw *w, const gpl_insn *in)
{
    int i;
    if (is_label(w, in->off))
        fprintf(w->fp, "L%04X: ", in->off);
    for (i = 0; i < w->indent; i++)
        fputs(BASIC_INDENT, w->fp);
}

/* uppercase mnemonic without the leading "gpl " */
static void bw_keyword(bw *w, const gpl_insn *in)
{
    const char *s = in->name;
    if (!s) {
        fprintf(w->fp, "op%02x", in->op);
        return;
    }
    if (strncmp(s, "gpl ", 4) == 0)
        s += 4;
    for (; *s; s++)
        fputc(*s >= 'a' && *s <= 'z' ? *s - 32 : *s, w->fp);
}

/* the operand a branch-structured op uses as its condition; "?" when the
 * accumulator was not loaded immediately before */
static void bw_cond(bw *w)
{
    if (w->pending_acc)
        bw_expr(w, w->pending_acc);
    else
        fputc('?', w->fp);
}

static void bw_insn(bw *w, const gpl_insn *in)
{
    int clear_acc = 1, post = 0;
    /* shapes the AST does not model (raw bytes) render generically: the
     * mapped cases below assume decoded parameters */
    int raw = in->raw != NULL;
    int mapped = !raw;

    /* ELSE/END IF/WEND sit at their opener's level: outdent first */
    if (!raw && (in->op == 0x3f || in->op == 0x67 || in->op == 0x64)) {
        if (w->indent > 0)
            w->indent--;
    }
    bw_line(w, in);

    if (!raw)
        switch (in->op) {
    case 0x18: /* load accum: the next IF/WHILE reads this expression */
        fputs("ACC = ", w->fp);
        bw_params(w, in);
        w->pending_acc = in->nparams > 0 ? in->params[0] : NULL;
        clear_acc = 0;
        break;
    case 0x19:
        fputs("END", w->fp);
        break;
    case 0x31:
        fputs("EXIT", w->fp);
        break;
    case 0x15:
        fputs("RETURN", w->fp);
        break;
    case 0x12:
    case 0x13:
        fputs(in->op == 0x12 ? "GOTO L" : "GOSUB L", w->fp);
        if (in->nparams > 0 && in->params[0]->kind == GPL_X_LIT)
            fprintf(w->fp, "%04lX", in->params[0]->value);
        else
            fputc('?', w->fp);
        break;
    case 0x14: /* global sub: param 0 = entry, param 1 = chunk */
        fprintf(w->fp, "CALL chunk=");
        bw_expr(w, in->params[1]);
        fputs(" entry=", w->fp);
        bw_expr(w, in->params[0]);
        break;
    case 0x3e:
        fputs("IF ", w->fp);
        bw_cond(w);
        fputs(" THEN", w->fp);
        post = 1;
        break;
    case 0x3f:
        fputs("ELSE", w->fp);
        post = 1;
        break;
    case 0x67:
        fputs("END IF", w->fp);
        break;
    case 0x63:
        fputs("WHILE ", w->fp);
        bw_cond(w);
        post = 1;
        break;
    case 0x64:
        fputs("WEND", w->fp);
        break;
    case 0x16:
        if (in->write_cx) {
            bw_expr(w, in->write_cx);
            fputs(" = ", w->fp);
            bw_params(w, in);
        } else if (in->has_write) {
            const char *kind = gpl_var_name(in->write_tag);
            if (kind)
                fprintf(w->fp, "%s[%u%s] = ", kind, in->write_id,
                        in->write_ext ? "+" : "");
            else
                fprintf(w->fp, "var%u[%u] = ", in->write_tag,
                        in->write_id);
            bw_params(w, in);
        } else {
            mapped = 0;
        }
        break;
    case 0x40: /* setrecord: bare record access = value */
        fputs("RECORD ", w->fp);
        bw_expr(w, in->params[0]);
        if (in->nparams > 1) {
            fputs(" = ", w->fp);
            bw_expr(w, in->params[1]);
        }
        break;
    case 0x48: /* menu: title + label summary from the parse */
        fputs("MENU ", w->fp);
        bw_expr(w, in->params[0]);
        if (in->text) {
            fputs(" ITEMS: ", w->fp);
            fputs(in->text, w->fp);
        }
        break;
    case 0x33: /* search: condition; the field tail stays byte-exact */
        fputs("SEARCH ", w->fp);
        bw_expr(w, in->params[0]);
        break;
    case 0x22:
        fputs("REQUEST ", w->fp);
        bw_params(w, in);
        break;
    case 0x4f:
        fputs("PRINT ", w->fp);
        bw_params(w, in);
        break;
    case 0x50:
        fputs("PRINT ", w->fp);
        bw_params(w, in);
        break;
    case 0x51:
        fputs("PRINTNL", w->fp);
        break;
    case 0x42:
        fputs("INPUT STRING ", w->fp);
        bw_params(w, in);
        break;
    case 0x43:
        fputs("INPUT NUMBER ", w->fp);
        bw_params(w, in);
        break;
    case 0x44:
        fputs("INPUT MONEY ", w->fp);
        bw_params(w, in);
        break;
    default:
        mapped = 0;
        break;
    }
    if (!mapped) {
        if (in->raw) {
            /* shape not modelled: keep the bytes visible */
            bw_keyword(w, in);
            fputs(" REM ", w->fp);
            bw_hex(w, in->raw, in->raw_len);
        } else {
            bw_keyword(w, in);
            if (in->nparams > 0) {
                fputc(' ', w->fp);
                bw_params(w, in);
            }
        }
    }
    w->indent += post;
    if (clear_acc)
        w->pending_acc = NULL; /* any statement invalidates the condition */
    fputc('\n', w->fp);
}

static void collect_labels(bw *w, const gpl_program *p)
{
    int i, n = 0;
    unsigned *out;
    for (i = 0; i < p->count; i++) {
        const gpl_insn *in = &p->insns[i];
        if ((in->op == 0x12 || in->op == 0x13) && !in->raw &&
            in->nparams > 0 && in->params[0]->kind == GPL_X_LIT &&
            in->params[0]->value >= 0 &&
            in->params[0]->value <= 0xffff)
            n++;
    }
    if (n == 0) {
        w->labels = NULL;
        w->nlabels = 0;
        return;
    }
    out = (unsigned *)engine_arena_alloc(p->arena, sizeof(*out) * (size_t)n,
                                         8);
    w->labels = out;
    w->nlabels = 0;
    for (i = 0; i < p->count; i++) {
        const gpl_insn *in = &p->insns[i];
        if ((in->op == 0x12 || in->op == 0x13) && !in->raw &&
            in->nparams > 0 && in->params[0]->kind == GPL_X_LIT &&
            in->params[0]->value >= 0 &&
            in->params[0]->value <= 0xffff)
            out[w->nlabels++] = (unsigned)in->params[0]->value;
    }
}

void gpl_ast_write_basic(FILE *fp, const gpl_program *p)
{
    bw w;
    int i;

    memset(&w, 0, sizeof(w));
    w.fp = fp;
    collect_labels(&w, p);
    for (i = 0; i < p->count; i++)
        bw_insn(&w, &p->insns[i]);
}
