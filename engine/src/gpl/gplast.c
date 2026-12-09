/* gplast.c — GPL bytecode <-> AST codec.
 *
 * Decompilation is total: every byte of the chunk ends up in exactly one
 * instruction, so compile(decompile(x)) == x for any input. Instructions
 * with an unmodelled parameter shape (custom/reserved opcodes, menu /
 * search / setrecord, malformed operands) keep their raw bytes.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#include "engine/gplast.h"
#include "engine/gpl.h"

#define EXTENDED_VAR 0x40 /* var-read tag bit, gpl.c */

#include <string.h>

static void *xalloc(engine_arena *a, size_t n)
{
    return engine_arena_alloc(a, n ? n : 1, 8);
}

static uint8_t *dup_bytes(engine_arena *a, const uint8_t *b, size_t n)
{
    uint8_t *d = (uint8_t *)xalloc(a, n);
    memcpy(d, b, n);
    return d;
}

static char *dup_str(engine_arena *a, const char *s)
{
    size_t n = strlen(s) + 1;
    char *d = (char *)xalloc(a, n);
    memcpy(d, s, n);
    return d;
}

static unsigned rd_u16be(const uint8_t *b)
{
    return ((unsigned)b[0] << 8) | b[1];
}

/* --- expression parsing --- */

static gpl_expr *new_expr(engine_arena *a, gpl_expr_kind k)
{
    gpl_expr *e = (gpl_expr *)xalloc(a, sizeof(*e));
    memset(e, 0, sizeof(*e));
    e->kind = k;
    return e;
}

static gpl_expr *mk_lit(engine_arena *a, long v, gpl_enc enc)
{
    gpl_expr *e = new_expr(a, GPL_X_LIT);
    e->value = v;
    e->enc = enc;
    return e;
}

static gpl_expr *mk_var(engine_arena *a, unsigned tag, unsigned id, int ext)
{
    gpl_expr *e = new_expr(a, GPL_X_VAR);
    e->tag = tag;
    e->id = id;
    e->ext = ext;
    return e;
}

static gpl_expr *mk_raw_expr(engine_arena *a, const uint8_t *b, size_t n)
{
    gpl_expr *e = new_expr(a, GPL_X_RAW);
    e->raw = dup_bytes(a, b, n);
    e->raw_len = n;
    return e;
}

static int parse_insn(engine_arena *a, const uint8_t *b, size_t len,
                      size_t start, size_t *end, gpl_insn *out);

static gpl_expr *parse_term(engine_arena *a, const uint8_t *b, size_t len,
                            size_t *pos)
{
    size_t p = *pos;
    unsigned c;

    if (p >= len)
        return NULL;
    c = b[p];
    if (c < 0x80) { /* 14-bit immediate: high byte carries bit 7 = 0 */
        if (p + 1 >= len)
            return NULL;
        *pos = p + 2;
        return mk_lit(a, (long)((c << 8) | b[p + 1]), GPL_ENC_U14);
    }
    if (c == 0x80) { /* accumulator */
        *pos = p + 1;
        return new_expr(a, GPL_X_ACC);
    }
    if (c == 0xE2) { /* ( expr ) -- or ( opcode args ) function call */
        gpl_expr *inner, *e;
        *pos = p + 1;
        if (p + 1 < len && gpl_param_kind(b[p + 1]) >= 0) {
            /* `e2 OP+operands e1` is the same C-style call the expression
             * decoder reports as `( OP(...) )` (gpl.c gpl_read_number):
             * the accumulator receives the call's value. A nested RETVAL
             * (`e2 8c OP ... e1`, how the corpus encodes SEARCH with an
             * expression condition) is accepted as those operands too. */
            gpl_insn *call;
            size_t inner_at = p + 1, q = p + 1;
            call = (gpl_insn *)xalloc(a, sizeof(*call));
            if (b[q] == 0x8C && q + 1 < len &&
                gpl_param_kind(b[q + 1]) >= 0)
                q++; /* RETVAL wrapper: operands follow the inner opcode */
            if (parse_insn(a, b, len, q, &q, call) && q < len &&
                b[q] == 0xE1) {
                e = new_expr(a, GPL_X_CALL);
                e->insn = call;
                *pos = q + 1;
                return e;
            }
            (void)inner_at;
        }
        inner = parse_term(a, b, len, pos);
        /* the inner expression may continue with operators */
        while (inner && *pos < len && b[*pos] >= 0xD1 && b[*pos] <= 0xDF) {
            unsigned op = b[(*pos)++];
            gpl_expr *rhs = parse_term(a, b, len, pos);
            gpl_expr *bin;
            if (!rhs)
                return NULL;
            bin = new_expr(a, GPL_X_BIN);
            bin->op = op;
            bin->l = inner;
            bin->r = rhs;
            inner = bin;
        }
        if (!inner || *pos >= len || b[*pos] != 0xE1)
            return NULL;
        (*pos)++;
        e = new_expr(a, GPL_X_PAREN);
        e->e = inner;
        return e;
    }
    if (c == 0xE1 || (c >= 0xD1 && c <= 0xDF))
        return NULL; /* operator/close in operand position */
    if (c == 0x8B) { /* bignum: sign-16 << 16 | u16 */
        long hi, lo;
        if (p + 5 > len)
            return NULL;
        hi = (long)(int16_t)rd_u16be(b + p + 1);
        lo = (long)rd_u16be(b + p + 3);
        *pos = p + 5;
        return mk_lit(a, hi * 65536 + lo, GPL_ENC_IMM32);
    }
    if (c == 0x8C) { /* retval: one nested instruction */
        gpl_expr *e = new_expr(a, GPL_X_RETVAL);
        size_t end;
        e->insn = (gpl_insn *)xalloc(a, sizeof(*e->insn));
        *pos = p + 1;
        if (*pos >= len || !parse_insn(a, b, len, *pos, &end, e->insn))
            return mk_raw_expr(a, b + p, len - p);
        *pos = end;
        return e;
    }
    if (c == 0x8F) { /* immediate byte, signed */
        if (p + 2 > len)
            return NULL;
        *pos = p + 2;
        return mk_lit(a, (long)(signed char)b[p + 1], GPL_ENC_IMM8);
    }
    if (c == 0x90) { /* immediate word, signed, big-endian */
        if (p + 3 > len)
            return NULL;
        *pos = p + 3;
        return mk_lit(a, (long)(int16_t)rd_u16be(b + p + 1), GPL_ENC_IMM16);
    }
    if (c == 0x91) { /* immediate name: -u16 */
        if (p + 3 > len)
            return NULL;
        *pos = p + 3;
        return mk_lit(a, -(long)rd_u16be(b + p + 1), GPL_ENC_NAME);
    }
    if (c == 0x92) { /* packed string */
        char tmp[512];
        size_t used;
        gpl_expr *e;
        used = gpl_read_text(b, len, p + 1, tmp, sizeof(tmp));
        if (!used)
            return NULL;
        e = new_expr(a, GPL_X_STRING);
        e->marker = b[p + 1];
        e->raw = dup_bytes(a, b + p, 1 + used);
        e->raw_len = 1 + used;
        e->text = dup_str(a, tmp);
        e->orig_text = dup_str(a, tmp);
        *pos = p + 1 + used;
        return e;
    }
    if (c >= 0xB1 && c <= 0xBF) { /* complex access: u16 obj, u8 depth, fields */
        unsigned depth;
        if (p + 4 > len)
            return NULL;
        depth = b[p + 3];
        if (p + 4 + depth > len)
            return NULL;
        {
            gpl_expr *e = new_expr(a, GPL_X_COMPLEX);
            e->raw = dup_bytes(a, b + p, 4 + depth);
            e->raw_len = 4 + depth;
            *pos = p + 4 + depth;
            return e;
        }
    }
    { /* variable read: tag 1..10, 13, 14; optional extended id */
        int ext = (c & 0x40) != 0;
        unsigned dispatch = ext ? (c & ~0x40u) : c;
        unsigned tag = dispatch & 0x7F;
        unsigned id;
        if (!((tag >= 1 && tag <= 10) || tag == 13 || tag == 14))
            return NULL;
        if (p + 1 >= len)
            return NULL;
        id = b[p + 1];
        p += 2;
        if (ext) {
            if (p >= len)
                return NULL;
            id = id * 0x100 + b[p];
            p++;
        }
        *pos = p;
        return mk_var(a, tag, id, ext);
    }
}

static gpl_expr *parse_expr(engine_arena *a, const uint8_t *b, size_t len,
                            size_t *pos)
{
    gpl_expr *l = parse_term(a, b, len, pos);
    if (!l)
        return NULL;
    while (*pos < len && b[*pos] >= 0xD1 && b[*pos] <= 0xDF) {
        unsigned op = b[(*pos)++];
        gpl_expr *rhs = parse_term(a, b, len, pos);
        gpl_expr *bin;
        if (!rhs)
            return NULL;
        bin = new_expr(a, GPL_X_BIN);
        bin->op = op;
        bin->l = l;
        bin->r = rhs;
        l = bin;
    }
    return l;
}

static void insn_raw(engine_arena *a, gpl_insn *in, const uint8_t *b,
                     size_t start)
{
    in->nparams = 0;
    in->has_write = 0;
    in->raw = dup_bytes(a, b + start, 1);
    in->raw_len = 1;
}

/* Length of a string operand at pos: a packed string (0x92), the
 * accumulator, or an LSTR/GSTR variable read (gplvm eval_string_operand).
 * 0 when the byte does not start a string operand. */
static size_t string_operand_len(const uint8_t *b, size_t len, size_t pos)
{
    unsigned c;
    if (pos >= len)
        return 0;
    c = b[pos];
    if (c == 0x92) {
        char tmp[512];
        size_t used = gpl_read_text(b, len, pos + 1, tmp, sizeof(tmp));
        return used ? 1 + used : 0;
    }
    if (c == 0x80)
        return 1;
    {
        int ext = c < 0xD0 && (c & EXTENDED_VAR) != 0;
        unsigned tag = (ext ? (c & ~EXTENDED_VAR) : c) & 0x7F;
        size_t need;
        if (tag != 1 && tag != 6)
            return 0;
        need = ext ? 3 : 2;
        return pos + need <= len ? need : 0;
    }
}

/* An expression holding exact bytes (menu/search tails: decoded for the
 * listings, re-emitted verbatim). */
static gpl_expr *raw_expr(engine_arena *a, const uint8_t *b, size_t n)
{
    gpl_expr *e = new_expr(a, GPL_X_RAW);
    e->raw = dup_bytes(a, b, n);
    e->raw_len = n;
    return e;
}

/* Append a menu label to the summary: packed strings decode, variable
 * reads render as GSTR[n] / LSTR[n], the accumulator as ACC. */
static void menu_label_summary(char *out, size_t cap, const uint8_t *b,
                               size_t len, size_t q, int first)
{
    char tmp[128];
    unsigned c = b[q];
    if (c == 0x92 &&
        gpl_read_text(b, len, q + 1, tmp, sizeof(tmp)) &&
        strlen(tmp) < cap - 6) {
        snprintf(out + strlen(out), cap - strlen(out), "%s\"%s\"",
                 first ? "" : " / ", tmp);
    } else if (c == 0x80) {
        snprintf(out + strlen(out), cap - strlen(out), "%sACC",
                 first ? "" : " / ");
    } else {
        int ext = c < 0xD0 && (c & EXTENDED_VAR) != 0;
        unsigned tag = (ext ? (c & ~EXTENDED_VAR) : c) & 0x7F;
        unsigned id = q + 1 < len ? b[q + 1] : 0;
        if (ext && q + 2 < len)
            id = id * 0x100 + b[q + 2];
        snprintf(out + strlen(out), cap - strlen(out), "%s%s[%u]",
                 first ? "" : " / ",
                 gpl_var_name(tag) ? gpl_var_name(tag) : "?", id);
    }
}

static int parse_insn(engine_arena *a, const uint8_t *b, size_t len,
                      size_t start, size_t *end, gpl_insn *out)
{
    size_t p = start + 1;
    int i, n;

    memset(out, 0, sizeof(*out));
    out->off = (uint32_t)start;
    if (start >= len) {
        *end = start;
        return 0;
    }
    out->op = b[start];
    out->name = gpl_opcode_name(out->op);
    out->kind = gpl_param_kind(out->op);

    if (out->kind == GPL_P_NONE) {
        *end = p;
        return 1;
    }
    if (out->kind == GPL_P_FIXED) {
        n = gpl_param_count(out->op);
        if (n < 0 || n > 8)
            goto raw;
        for (i = 0; i < n; i++) {
            gpl_expr *e = parse_expr(a, b, len, &p);
            if (!e)
                goto raw;
            out->params[i] = e;
        }
        out->nparams = n;
        *end = p;
        return 1;
    }
    if (out->kind == GPL_P_LOADVAR) {
        gpl_expr *e = parse_expr(a, b, len, &p);
        unsigned rawb, stripped, dt, id;
        int ext;
        if (!e)
            goto raw;
        out->params[0] = e;
        if (p >= len)
            goto raw;
        rawb = b[p++];
        stripped = rawb & 0x7Fu;
        ext = (stripped & 0x40) != 0;
        dt = stripped & ~0x40u;
        if (dt < 0x10) {
            if (p >= len)
                goto raw;
            id = b[p++];
            if (ext) {
                if (p >= len)
                    goto raw;
                id = id * 0x100 + b[p++];
            }
            out->has_write = 1;
            out->write_tag = dt;
            out->write_id = id;
            out->write_ext = ext;
            out->write_hi = (rawb & 0x80) != 0;
        } else {
            /* complex write: the value goes to a bare record block
             * [obj16][depth][field ids] after the datatype byte
             * (gplvm exec_setrecord's complex_block_len) */
            size_t depth;
            gpl_expr *cx;
            if (p + 3 > len)
                goto raw;
            depth = b[p + 2];
            if (p + 3 + depth > len)
                goto raw;
            cx = new_expr(a, GPL_X_COMPLEX);
            cx->raw = dup_bytes(a, b + p, 3 + depth);
            cx->raw_len = 3 + depth;
            p += 3 + depth;
            out->write_cx = cx;
            out->write_dt = rawb;
        }
        out->nparams = 1;
        *end = p;
        return 1;
    }
    if (out->kind == GPL_P_MENU) {
        /* title string operand, then (label, target, enabled)* until the
         * 0x4A terminator or chunk end (gplvm exec_menu). The tail stays
         * as exact bytes; a label summary goes to out->text. */
        char sum[192];
        size_t tail0, q;
        int nitems = 0;
        gpl_expr *title = parse_expr(a, b, len, &p);
        if (!title)
            goto raw;
        out->params[0] = title;
        sum[0] = '\0';
        tail0 = q = p;
        while (q < len && b[q] != 0x4A) {
            size_t used = string_operand_len(b, len, q);
            if (!used)
                break; /* VM: not a label, stop the item list */
            if (nitems < 8)
                menu_label_summary(sum, sizeof(sum), b, len, q,
                                   nitems == 0);
            /* decode the label operand itself (the tail bytes stay
             * authoritative): a packed payload must never re-enter the
             * expression walker as operators/instructions */
            if (nitems < (int)(sizeof(out->menu_label) /
                               sizeof(out->menu_label[0]))) {
                size_t q0 = q;
                out->menu_label[nitems] = parse_term(a, b, len, &q);
                if (!out->menu_label[nitems])
                        q = q0 + used; /* not decodable: skip the operand */
            } else {
                q += used;
            }
            /* target and enabled expressions */
            if (!parse_expr(a, b, len, &q) || !parse_expr(a, b, len, &q))
                break;
            nitems++;
        }
        if (q < len && b[q] == 0x4A)
            q++;
        out->params[1] = raw_expr(a, b + tail0, q - tail0);
        out->menu_count = nitems;
        out->nparams = 2;
        if (sum[0])
            out->text = dup_str(a, sum);
        *end = q;
        return 1;
    }
    if (out->kind == GPL_P_SEARCH) {
        /* condition expression, then the exact tail: range word, then
         * 0x53-qualified field entries (gplvm exec_search) */
        size_t tail0, q;
        gpl_expr *cond = parse_expr(a, b, len, &p);
        if (!cond)
            goto raw;
        out->params[0] = cond;
        tail0 = q = p;
        if (q + 2 <= len)
            q += 2;
        for (;;) {
            unsigned type;
            if (q < len && b[q] == 0x53)
                q++; /* SEARCH_QUAL; the first entry has none */
            if (q + 2 > len)
                break;
            q++; /* field id */
            type = b[q++];
            if (type >= 4 && type <= 6) {
                gpl_expr *c2 = parse_expr(a, b, len, &q);
                if (!c2)
                    break;
            }
            if (!(q < len && b[q] == 0x53))
                break;
        }
        out->params[1] = raw_expr(a, b + tail0, q - tail0);
        out->nparams = 2;
        *end = q;
        return 1;
    }
    if (out->kind == GPL_P_SETRECORD) {
        /* record access = value (gplvm exec_setrecord; the value is
         * optional — its absence leaves nparams at 1). The access is a
         * bare [obj16][depth][field ids] block, no cx token. */
        size_t depth;
        gpl_expr *cx, *val;
        if (p + 3 > len)
            goto raw;
        depth = b[p + 2];
        if (p + 3 + depth > len)
            goto raw;
        cx = new_expr(a, GPL_X_COMPLEX);
        cx->raw = dup_bytes(a, b + p, 3 + depth);
        cx->raw_len = 3 + depth;
        p += 3 + depth;
        out->params[0] = cx;
        out->nparams = 1;
        val = parse_expr(a, b, len, &p);
        if (val) {
            out->params[1] = val;
            out->nparams = 2;
        }
        *end = p;
        return 1;
    }
    if (out->kind == GPL_P_LOG) {
        char tmp[512];
        size_t used = gpl_read_text(b, len, p, tmp, sizeof(tmp));
        if (!used)
            goto raw;
        p += used;
        out->raw = dup_bytes(a, b + start, p - start);
        out->raw_len = p - start;
        out->text = dup_str(a, tmp);
        *end = p;
        return 1;
    }

raw:
    insn_raw(a, out, b, start);
    *end = start + 1;
    return 1;
}

gpl_program *gpl_ast_decompile(engine_arena *arena, const uint8_t *code,
                               size_t len)
{
    gpl_program *p = (gpl_program *)xalloc(arena, sizeof(*p));
    size_t pos = 0;

    p->arena = arena;
    p->length = len;
    p->insns = (gpl_insn *)xalloc(arena, sizeof(gpl_insn) * (len ? len : 1));
    p->count = 0;
    while (pos < len) {
        size_t end = pos;
        parse_insn(arena, code, len, pos, &end, &p->insns[p->count]);
        if (end <= pos) /* defensive: always make progress */
            end = pos + 1;
        p->count++;
        pos = end;
    }
    return p;
}

/* --- compiling --- */

static int enc_width(gpl_enc enc)
{
    switch (enc) {
    case GPL_ENC_U14: return 2;
    case GPL_ENC_IMM8: return 2;
    case GPL_ENC_IMM16: return 3;
    case GPL_ENC_IMM32: return 5;
    case GPL_ENC_NAME: return 3;
    }
    return 0;
}

static size_t expr_size(const gpl_expr *e);
static size_t insn_size(const gpl_insn *in);

static int str_changed(const gpl_expr *e)
{
    /* marker 1 (INTRODUCE) has no payload to edit */
    return e->marker != 0x01 && e->text && e->orig_text &&
           strcmp(e->text, e->orig_text) != 0;
}

static size_t str_token_len(const gpl_expr *e)
{
    size_t n;
    if (e->kind != GPL_X_STRING || !str_changed(e))
        return e->raw_len;
    n = strlen(e->text);
    switch (e->marker) {
    case 0x02: /* 0x92, marker, rotated chars, 0xC0 */
        return 2 + n + 1;
    case 0x05: { /* 0x92, marker, 7-bit packed (chars + 0x03), padded */
        size_t bits = (n + 1) * 7;
        return 2 + (bits + 7) / 8;
    }
    }
    return e->raw_len;
}

static size_t expr_size(const gpl_expr *e)
{
    switch (e->kind) {
    case GPL_X_LIT: return (size_t)enc_width(e->enc);
    case GPL_X_VAR: return e->ext ? 3 : 2;
    case GPL_X_ACC: return 1;
    case GPL_X_BIN: return expr_size(e->l) + 1 + expr_size(e->r);
    case GPL_X_PAREN: return 1 + expr_size(e->e) + 1;
    case GPL_X_RETVAL: return 1 + insn_size(e->insn);
    case GPL_X_STRING: return str_token_len(e);
    default: return e->raw_len;
    }
}

static size_t insn_size(const gpl_insn *in)
{
    size_t n = 1;
    int i;
    if (in->raw)
        return in->raw_len;
    for (i = 0; i < in->nparams; i++)
        n += expr_size(in->params[i]);
    if (in->write_cx)
        n += 1 + expr_size(in->write_cx);
    else if (in->has_write)
        n += (size_t)(1 + (in->write_ext ? 2 : 1));
    return n;
}

typedef struct reloc {
    const gpl_insn *insns;
    const size_t *new_off;
    int n;
} reloc;

/* Branch-target operand slots (absolute chunk offsets). Triggers carry a
 * handler entry as well; those are local-sub targets. */
static int target_slot(unsigned op, int i)
{
    switch (op) {
    case 0x12: /* jump */
    case 0x13: /* local sub */
    case 0x14: /* global sub (param 0 = entry, param 1 = chunk) */
    case 0x3E: /* if */
    case 0x3F: /* else */
    case 0x63: /* while */
    case 0x64: /* wend */
    case 0x1B: /* inlostrigger */
    case 0x1C: /* notinlostrigger */
    case 0x65: /* attacktrigger */
    case 0x66: /* looktrigger */
    case 0x6C: /* pickup itemtrigger */
    case 0x6D: /* usetrigger */
    case 0x6E: /* talktotrigger */
    case 0x6F: /* noorderstrigger */
        return i == 0;
    case 0x27: /* ifcompare (param 1 = jump target) */
        return i == 1;
    case 0x70: /* usewithtrigger (obj1, obj2, handler, chunk) */
        return i == 2;
    case 0x68: /* move tiletrigger (x, y, handler, chunk, flag) */
    case 0x69: /* door tiletrigger */
        return i == 2;
    case 0x6A: /* move boxtrigger (x, y, w, h, handler, chunk, flag) */
    case 0x6B: /* door boxtrigger */
        return i == 4;
    }
    return 0;
}

static int reloc_lookup(const reloc *r, long label, size_t *out)
{
    int i;
    for (i = 0; i < r->n; i++)
        if ((long)r->insns[i].off == label) {
            *out = r->new_off[i];
            return 1;
        }
    return 0;
}

static int emit_expr(const gpl_expr *e, uint8_t *out, size_t *o,
                     const reloc *r, int target);
static int emit_insn(const gpl_insn *in, uint8_t *out, size_t *o,
                     const reloc *r);

static int emit_expr(const gpl_expr *e, uint8_t *out, size_t *o,
                     const reloc *r, int target)
{
    switch (e->kind) {
    case GPL_X_LIT: {
        long v = e->value;
        if (target && r) {
            const gpl_expr *t = e;
            size_t no;
            while (t && t->kind == GPL_X_PAREN)
                t = t->e;
            if (t && t->kind == GPL_X_LIT &&
                reloc_lookup(r, t->value, &no))
                v = (long)no;
        }
        switch (e->enc) {
        case GPL_ENC_U14:
            if (v < 0 || v > 0x7FFF)
                return 0;
            out[(*o)++] = (uint8_t)((v >> 8) & 0x7F);
            out[(*o)++] = (uint8_t)(v & 0xFF);
            return 1;
        case GPL_ENC_IMM8:
            if (v < -128 || v > 127)
                return 0;
            out[(*o)++] = 0x8F;
            out[(*o)++] = (uint8_t)(signed char)v;
            return 1;
        case GPL_ENC_IMM16:
            if (v < -32768 || v > 32767)
                return 0;
            out[(*o)++] = 0x90;
            out[(*o)++] = (uint8_t)((v >> 8) & 0xFF);
            out[(*o)++] = (uint8_t)(v & 0xFF);
            return 1;
        case GPL_ENC_IMM32:
            if (v < -2147483648L || v > 2147483647L)
                return 0;
            out[(*o)++] = 0x8B;
            out[(*o)++] = (uint8_t)((v >> 24) & 0xFF);
            out[(*o)++] = (uint8_t)((v >> 16) & 0xFF);
            out[(*o)++] = (uint8_t)((v >> 8) & 0xFF);
            out[(*o)++] = (uint8_t)(v & 0xFF);
            return 1;
        case GPL_ENC_NAME:
            if (v > 0 || v < -65535)
                return 0;
            out[(*o)++] = 0x91;
            out[(*o)++] = (uint8_t)(((-v) >> 8) & 0xFF);
            out[(*o)++] = (uint8_t)((-v) & 0xFF);
            return 1;
        }
        return 0;
    }
    case GPL_X_VAR:
        if (e->tag < 1 || e->tag > 14)
            return 0;
        if (e->id > (e->ext ? 0xFFFFu : 0xFFu))
            return 0;
        out[(*o)++] = (uint8_t)(0x80 | e->tag | (e->ext ? 0x40 : 0));
        if (e->ext)
            out[(*o)++] = (uint8_t)((e->id >> 8) & 0xFF);
        out[(*o)++] = (uint8_t)(e->id & 0xFF);
        return 1;
    case GPL_X_ACC:
        out[(*o)++] = 0x80;
        return 1;
    case GPL_X_BIN:
        if (!emit_expr(e->l, out, o, r, 0))
            return 0;
        out[(*o)++] = e->op;
        return emit_expr(e->r, out, o, r, 0);
    case GPL_X_PAREN:
        out[(*o)++] = 0xE2;
        if (!emit_expr(e->e, out, o, r, target))
            return 0;
        out[(*o)++] = 0xE1;
        return 1;
    case GPL_X_RETVAL:
        out[(*o)++] = 0x8C;
        return emit_insn(e->insn, out, o, r);
    case GPL_X_CALL:
        out[(*o)++] = 0xE2;
        if (!emit_insn(e->insn, out, o, r))
            return 0;
        out[(*o)++] = 0xE1;
        return 1;
    case GPL_X_STRING:
        if (str_changed(e)) {
            size_t enc = str_token_len(e) - 1; /* exclude the 0x92 token */
            out[(*o)++] = 0x92;
            if (!gpl_encode_text((unsigned)e->marker, e->text, out + *o, enc))
                return 0;
            *o += enc;
            return 1;
        }
        if (!e->raw && e->raw_len)
            return 0;
        memcpy(out + *o, e->raw, e->raw_len);
        *o += e->raw_len;
        return 1;
    default: /* COMPLEX / RAW: exact token bytes */
        if (!e->raw && e->raw_len)
            return 0;
        memcpy(out + *o, e->raw, e->raw_len);
        *o += e->raw_len;
        return 1;
    }
}

static int emit_insn(const gpl_insn *in, uint8_t *out, size_t *o,
                     const reloc *r)
{
    int i;
    if (in->raw) {
        memcpy(out + *o, in->raw, in->raw_len);
        *o += in->raw_len;
        return 1;
    }
    out[(*o)++] = in->op;
    for (i = 0; i < in->nparams; i++)
        if (!emit_expr(in->params[i], out, o, r,
                       target_slot(in->op, i)))
            return 0;
    if (in->write_cx) {
        out[(*o)++] = in->write_dt;
        if (!emit_expr(in->write_cx, out, o, r, 0))
            return 0;
    } else if (in->has_write) {
        /* datatype byte: 0x0d/0x0e are GFLAG/LFLAG; tags 0..15 are emitted
         * as-is (the VM only masks 0x7f; 0x0f occurs in the corpus). */
        if (in->write_tag > 15)
            return 0;
        if (in->write_id > (in->write_ext ? 0xFFFFu : 0xFFu))
            return 0;
        out[(*o)++] = (uint8_t)((in->write_hi ? 0x80 : 0) | in->write_tag |
                                (in->write_ext ? 0x40 : 0));
        if (in->write_ext)
            out[(*o)++] = (uint8_t)((in->write_id >> 8) & 0xFF);
        out[(*o)++] = (uint8_t)(in->write_id & 0xFF);
    }
    return 1;
}

uint8_t *gpl_ast_compile(gpl_program *p, size_t *out_len)
{
    size_t total = 0, o = 0;
    uint8_t *out;
    int i;

    for (i = 0; i < p->count; i++)
        total += insn_size(&p->insns[i]);
    *out_len = 0;
    out = (uint8_t *)xalloc(p->arena, total);
    for (i = 0; i < p->count; i++) {
        if (!emit_insn(&p->insns[i], out, &o, NULL))
            return NULL;
    }
    *out_len = o;
    return out;
}

uint8_t *gpl_ast_compile_reloc(gpl_program *p, size_t *out_len)
{
    size_t total = 0, o = 0;
    size_t *new_off;
    uint8_t *out;
    reloc r;
    int i, j;

    *out_len = 0;
    if (p->count <= 0)
        return xalloc(p->arena, 0);
    new_off = (size_t *)xalloc(p->arena,
                               sizeof(*new_off) * (size_t)p->count);
    for (i = 0; i < p->count; i++) {
        new_off[i] = total;
        total += insn_size(&p->insns[i]);
        for (j = 0; j < i; j++)
            if (p->insns[j].off == p->insns[i].off)
                return NULL; /* duplicate label: ambiguous target */
    }
    r.insns = p->insns;
    r.new_off = new_off;
    r.n = p->count;
    out = (uint8_t *)xalloc(p->arena, total);
    for (i = 0; i < p->count; i++) {
        if (!emit_insn(&p->insns[i], out, &o, &r))
            return NULL;
    }
    *out_len = o;
    return out;
}
