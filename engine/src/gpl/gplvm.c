/* gplvm.c — minimal GPL interpreter.
 * Branch semantics: OpenDS gpl-bytecode.md §5a (absolute byte offsets).
 * Operators (0xD1..0xDF): Add, Minus, Times, Divide, And, Or, Equal,
 * NotEqual, Greater, Less, GreaterEqual, LessEqual, Band, Bor, Bclr
 * (names per opends; arithmetic verified on synthetic programs).
 * Expressions: value { operator value }; parens recurse. */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#include "engine/gplvm.h"
#include "engine/gpl.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_VARS 8192
#define MAX_STACK 256
#define MAX_TRIGGERS 512
#define MAX_IF_DEPTH 32
#define MAX_CMP_DEPTH 7

#define EXTENDED_VAR 0x40
#define OPERATOR_OFFSET 0xD0
#define OPERATOR_LAST 0xDF
#define HI_OPEN_PAREN 0xE2
#define HI_CLOSE_PAREN 0xE1

enum {
    GPL_SUSPEND_NONE = 0,
    GPL_SUSPEND_YN,
    GPL_SUSPEND_MENU,
    GPL_SUSPEND_INPUT,
    GPL_SUSPEND_WAIT,
    GPL_SUSPEND_PAGE,
    GPL_SUSPEND_HOST
};

struct gpl_vm {
    engine_arena *arena;
    gff_file *gpldata;
    /* store: [slot 0=G 1=L][id]; flags and numbers kept separately */
    uint8_t flags[2][MAX_VARS];
    int32_t nums[2][MAX_VARS];
    char *strings[2][MAX_VARS]; /* LSTR/GSTR values, arena-owned */
    int32_t accum;
    /* 0x3E/0x3F/0x67: per-nesting truth byte (OpenDS gpl-vm.md §4) */
    uint8_t if_truth[MAX_IF_DEPTH];
    int if_depth;
    /* 0x17/0x27/0x29/0x61: compare chain */
    int32_t cmp_stack[MAX_CMP_DEPTH];
    uint8_t cmp_mark[MAX_CMP_DEPTH];
    int cmp_depth;
    /* 0x52 rand: Borland LCG (seed*0x15A4E35+1, output bits 16..30) */
    uint32_t rng_seed;
    int retval_depth; /* RETVAL nesting limit is 2 (gpl-vm.md §5) */
    uint32_t game_clock; /* 0x30 passtime: seconds */
    int32_t gstate[6]; /* engine cells: GNAM 32..36, 36 = es:0xc0 x/y word */
    int32_t gname_object[6];
    long gname_money;
    int32_t other_obj;   /* 0x41 setother register (VM:0x361) */
    int lockdoor;        /* 0x47 lockdoor flag (VM:0x325) */
    long steps, step_limit; /* execution guard (0 = unlimited) */
    gpl_vm_effect_fn effect;
    void *effect_ud;
    gpl_vm_text_fn text_fn;
    void *text_ud;
    gpl_vm_field_fn field_fn;
    void *field_ud;
    gpl_vm_strfield_fn strfield_fn;
    void *strfield_ud;
    gpl_vm_menu_fn menu_fn;
    void *menu_ud;
    gpl_vm_input_fn input_fn;
    void *input_ud;
    gpl_vm_picture_fn picture_fn;
    void *picture_ud;
    gpl_vm_media_fn media_fn;
    void *media_ud;
    gpl_vm_yn_fn yn_fn;
    void *yn_ud;
    gpl_vm_fight_fn fight_fn;
    void *fight_ud;
    gpl_vm_gate_fn gate_fn;
    void *gate_ud;
    int suspend_kind;      /* GPL_SUSPEND_*: none/yn/menu/input/wait/page */
    int yn_nested;
    int yn_answer_ready;
    int yn_resume_answer;
    int host_suspend;
    size_t suspend_pc;     /* resume PC after the suspended instruction */
    size_t menu_after;     /* return PC for a suspended menu */
    int menu_n;
    int menu_target[24];
    uint8_t menu_enabled[24];
    long wait_ticks;      /* engine ticks spent waiting (safety cap) */
    int32_t wait_object;  /* AI/order target the script waits on */
    /* Deferred input (0x42..0x44): remembered sink, written by
     * gpl_vm_supply_input once the UI has the value. */
    int in_pending;
    int in_string;      /* string sink (LSTR/GSTR) vs numeric variable */
    int in_slot;        /* 0 = G, 1 = L */
    unsigned in_id;
    const char *in_kind; /* KIND_NAMES entry for numeric sinks */
    unsigned in_opcode;
    const gpl_host *host;
    int trace;
    struct {
        int32_t chunk;
        size_t pc;
        const uint8_t *code;
        size_t code_len;
    } stack[MAX_STACK];
    int sp;
    int32_t chunk;
    const uint8_t *code;
    size_t code_len, pc;
    gpl_trigger triggers[MAX_TRIGGERS];
    int ntriggers;
};

static int vm_exec(gpl_vm *v, size_t entry);

gpl_vm *gpl_vm_create(engine_arena *arena, gff_file *gpldata)
{
    gpl_vm *v = (gpl_vm *)engine_arena_alloc(arena, sizeof(*v), 16);
    if (!v)
        return NULL;
    memset(v, 0, sizeof(*v));
    v->arena = arena;
    v->gpldata = gpldata;
    v->rng_seed = 1;
    return v;
}

int32_t gpl_vm_accum(const gpl_vm *v)
{
    return v->accum;
}

uint32_t gpl_vm_clock(const gpl_vm *v)
{
    return v->game_clock;
}

void gpl_vm_set_step_limit(gpl_vm *v, long max)
{
    v->step_limit = max > 0 ? max : 0;
}

long gpl_vm_steps(const gpl_vm *v)
{
    return v->steps;
}

long gpl_vm_pc(const gpl_vm *v)
{
    return v ? (long)v->pc : -1;
}

void gpl_vm_set_effects(gpl_vm *v, void *ud, gpl_vm_effect_fn fn)
{
    v->effect = fn;
    v->effect_ud = ud;
}

void gpl_vm_set_text(gpl_vm *v, void *ud, gpl_vm_text_fn fn)
{
    v->text_fn = fn;
    v->text_ud = ud;
}

void gpl_vm_set_fields(gpl_vm *v, void *ud, gpl_vm_field_fn fn)
{
    v->field_fn = fn;
    v->field_ud = ud;
}

void gpl_vm_set_strfields(gpl_vm *v, void *ud, gpl_vm_strfield_fn fn)
{
    v->strfield_fn = fn;
    v->strfield_ud = ud;
}

void gpl_vm_set_menu(gpl_vm *v, void *ud, gpl_vm_menu_fn fn)
{
    v->menu_fn = fn;
    v->menu_ud = ud;
}

void gpl_vm_set_yn(gpl_vm *v, void *ud, gpl_vm_yn_fn fn)
{
    v->yn_fn = fn;
    v->yn_ud = ud;
}

void gpl_vm_set_fight(gpl_vm *v, void *ud, gpl_vm_fight_fn fn)
{
    v->fight_fn = fn;
    v->fight_ud = ud;
}

void gpl_vm_set_gate(gpl_vm *v, void *ud, gpl_vm_gate_fn fn)
{
    v->gate_fn = fn;
    v->gate_ud = ud;
}

/* The immediate-mode dialogue beat: ask the UI whether the reader must
 * advance before the script continues; if so, stop at the instruction
 * after this one (the resume pc). */
static void gate_stop(gpl_vm *v, unsigned reason, size_t pc, size_t next,
                      int *halt)
{
    if (!v->gate_fn || !v->gate_fn(v->gate_ud, reason, (long)pc))
        return;
    v->suspend_kind = GPL_SUSPEND_PAGE;
    v->suspend_pc = next;
    *halt = 2;
}

void gpl_vm_set_media(gpl_vm *v, void *ud, gpl_vm_media_fn fn)
{
    v->media_fn = fn;
    v->media_ud = ud;
}

void gpl_vm_set_picture(gpl_vm *v, void *ud, gpl_vm_picture_fn fn)
{
    v->picture_fn = fn;
    v->picture_ud = ud;
}

void gpl_vm_set_input(gpl_vm *v, void *ud, gpl_vm_input_fn fn)
{
    v->input_fn = fn;
    v->input_ud = ud;
}

void gpl_vm_set_host(gpl_vm *v, const gpl_host *host)
{
    v->host = host;
}

void gpl_vm_set_trace(gpl_vm *v, int enable)
{
    v->trace = enable;
}

long gpl_vm_get(gpl_vm *v, const char *kind, unsigned id)
{
    int slot = kind[0] == 'L' ? 1 : 0;
    int flag = strcmp(kind, "GFLG") == 0 || strcmp(kind, "LFLG") == 0;
    if (strcmp(kind, "GNAM") == 0) {
        if (id >= 32 && id <= 36)
            return v->gstate[id - 32];
        if (id >= 37 && id <= 40)
            return v->gname_object[id - 37];
        if (id == 41)
            return (long)v->game_clock;
        if (id == 42)
            return v->gname_money;
        if (id == 43 || id == 44)
            return v->gname_object[id - 39];
    }
    if (id >= MAX_VARS)
        return 0;
    return flag ? (v->flags[slot][id] ? 1 : 0) : v->nums[slot][id];
}

void gpl_vm_set(gpl_vm *v, const char *kind, unsigned id, long value)
{
    int slot = kind[0] == 'L' ? 1 : 0;
    int flag = strcmp(kind, "GFLG") == 0 || strcmp(kind, "LFLG") == 0;
    if (strcmp(kind, "GNAM") == 0) {
        if (id >= 32 && id <= 36)
            v->gstate[id - 32] = (int32_t)value;
        else if (id >= 37 && id <= 40)
            v->gname_object[id - 37] = (int32_t)value;
        else if (id == 41)
            v->game_clock = (uint32_t)value;
        else if (id == 42)
            v->gname_money = value;
        else if (id == 43 || id == 44)
            v->gname_object[id - 39] = (int32_t)value;
        return;
    }
    if (id >= MAX_VARS)
        return;
    if (flag)
        v->flags[slot][id] = value ? 1 : 0;
    else
        v->nums[slot][id] = (int32_t)value;
}

const char *gpl_vm_get_str(gpl_vm *v, const char *kind, unsigned id)
{
    int slot = kind[0] == 'L' ? 1 : 0;
    if (id >= MAX_VARS || !v->strings[slot][id])
        return "";
    return v->strings[slot][id];
}

void gpl_vm_set_str(gpl_vm *v, const char *kind, unsigned id,
                    const char *value)
{
    int slot = kind[0] == 'L' ? 1 : 0;
    size_t n;
    char *d;
    if (id >= MAX_VARS)
        return;
    n = strlen(value ? value : "") + 1;
    d = (char *)engine_arena_alloc(v->arena, n, 8);
    if (!d)
        return;
    memcpy(d, value ? value : "", n);
    v->strings[slot][id] = d;
}

/* --- expression evaluation --- */

static int is_operator(unsigned b)
{
    return b >= 0xD1 && b <= 0xDF;
}

static long apply_op(unsigned cop, long a, long b)
{
    switch (cop) {
    case 0xD1: return a + b;
    case 0xD2: return a - b;
    case 0xD3: return a * b;
    case 0xD4: return b ? a / b : 0;
    case 0xD7: return a == b;
    case 0xD8: return a != b;
    case 0xD9: return a > b;
    case 0xDA: return a < b;
    case 0xDB: return a >= b;
    case 0xDC: return a <= b;
    case 0xDD: return a & b;
    case 0xDE: return a | b;
    case 0xDF: return a & ~b;
    /* "And"/"Or" are the C bitwise operators on the 16-bit VM register pair,
     * not short-circuit booleans: the scripts combine masked status words
     * with them (`load accum obj[..].49 And 0x92`, `load accum obj[..].48
     * Or 0x81`) and the result is the masked value. On the 0/1 truth values
     * of flag chains they behave exactly like && and ||, so the old
     * logical reading matched every flag test and only diverged on masks.
     * Inferred (left/right association and order are uncertain; the
     * bitwise operator is the one that makes the corpus masks meaningful). */
    case 0xD5: return a & b;   /* "And" */
    case 0xD6: return a | b;   /* "Or"  */
    default: return 0;
    }
}

static const char *const KIND_NAMES[] = {
    "LSTR", "LNUM", "LBYT", "LNAM", "LBIG", "GSTR", "GNUM", "GBYT",
    "GNAM", "GBIG", NULL, NULL, "GFLG", "LFLG",
};

/* full evaluator: value { op value }, parens recurse */
static long eval_retval(gpl_vm *v, const uint8_t *b, size_t len, size_t *pos);
static int host_value_query(gpl_vm *v, unsigned op, const long *p, int n,
                            long *out);
static int opcode_value_result(unsigned op);

static size_t exec_setrecord(gpl_vm *v, const uint8_t *b, size_t len,
                             size_t pc);
static size_t exec_search(gpl_vm *v, const uint8_t *b, size_t len,
                          size_t pc);

static size_t eval_expr(gpl_vm *v, const uint8_t *b, size_t len,
                        size_t pos, long *out)
{
    long acc = 0;
    unsigned pending = 0;
    int have = 0;
    size_t start = pos;

    for (;;) {
        unsigned cop;
        long val = 0;
        int have_val = 0;
        if (pos >= len)
            break;
        cop = b[pos];
        pos++;

        if (cop == HI_CLOSE_PAREN) {
            /* end of a parenthesized sub-expression */
            pos--;
            break;
        }
        if (cop == HI_OPEN_PAREN) {
            size_t used = eval_expr(v, b, len, pos, &val);
            if (!used)
                break;
            pos += used;
            have_val = 1;
            /* consume the matching close paren */
            if (pos < len && b[pos] == HI_CLOSE_PAREN)
                pos++;
        } else if (cop < 0x80) { /* 14-bit immediate */
            if (pos >= len)
                break;
            val = (long)((cop << 8) | b[pos]);
            pos++;
            have_val = 1;
        } else {
            int extended = cop < OPERATOR_OFFSET && (cop & EXTENDED_VAR) != 0;
            unsigned dispatch = extended ? (cop & ~EXTENDED_VAR) : cop;
            unsigned tag = dispatch & 0x7F;

            if (tag >= 1 && tag <= 14 && KIND_NAMES[tag - 1] &&
                tag != 0x0B && tag != 0x0C) {
                unsigned id;
                if (pos >= len)
                    break;
                id = b[pos];
                pos++;
                if (extended && pos < len) {
                    id = id * 0x100 + b[pos];
                    pos++;
                }
                val = gpl_vm_get(v, KIND_NAMES[tag - 1], id);
                have_val = 1;
            } else if (dispatch == 0x8B) { /* bignum: 2 x u16 */
                unsigned hi, lo;
                if (pos + 4 > len)
                    break;
                hi = (unsigned)((b[pos] << 8) | b[pos + 1]);
                lo = (unsigned)((b[pos + 2] << 8) | b[pos + 3]);
                pos += 4;
                val = ((long)hi << 16) + (long)lo;
                have_val = 1;
            } else if (dispatch == 0x8F) { /* immediate byte (signed) */
                if (pos >= len)
                    break;
                val = (long)(signed char)b[pos];
                pos++;
                have_val = 1;
            } else if (dispatch == 0x91) { /* immediate name: -halfword */
                unsigned h;
                if (pos + 2 > len)
                    break;
                h = (unsigned)((b[pos] << 8) | b[pos + 1]);
                pos += 2;
                val = -(long)h;
                have_val = 1;
            } else if (dispatch == 0x8C) { /* retval: one nested opcode */
                val = eval_retval(v, b, len, &pos);
                have_val = 1;
            } else if (dispatch == 0x80) { /* accumulator operand */
                val = v->accum;
                have_val = 1;
            } else if (dispatch == 0x90) { /* immediate word (signed) */
                if (pos + 2 > len)
                    break;
                val = (long)(int16_t)((b[pos] << 8) | b[pos + 1]);
                pos += 2;
                have_val = 1;
            } else if (dispatch == 0x92) { /* packed string operand */
                char tmp[512];
                size_t used = gpl_read_text(b, len, pos, tmp, sizeof(tmp));
                if (!used)
                    break;
                pos += used;
                val = 0;
                have_val = 1;
            } else if (dispatch >= 0xB1 && dispatch <= 0xBF) {
                /* complex access: u16 object, u8 depth, depth field ids */
                unsigned depth, obj;
                if (pos + 3 > len)
                    break;
                obj = ((unsigned)b[pos] << 8) | b[pos + 1];
                depth = b[pos + 2];
                if ((uint64_t)pos + 3 + depth > len)
                    break;
                pos += 3 + depth;
                val = v->field_fn
                          ? v->field_fn(v->field_ud, obj, b + pos - depth,
                                        (int)depth, (long)v->pc)
                          : 0;
                have_val = 1;
            } else {
                pos--; /* unknown byte: not part of this expression */
                break;
            }
        }

        if (have_val) {
            if (!have) {
                acc = val;
                have = 1;
            } else if (pending) {
                acc = apply_op(pending, acc, val);
                pending = 0;
            } else {
                acc = val;
            }
        }

        /* continue only while an operator follows */
        if (pos < len && is_operator(b[pos])) {
            pending = b[pos];
            pos++;
            continue;
        }
        break;
    }
    *out = have ? acc : 0;
    return pos == start ? 0 : pos - start;
}

/* --- string operands (0x0A StringCopy / 0x5A compare / 0x5B match) --- */

static char *vm_dup(gpl_vm *v, const char *s)
{
    size_t n = strlen(s ? s : "") + 1;
    char *d = (char *)engine_arena_alloc(v->arena, n, 8);
    if (!d)
        return "";
    memcpy(d, s ? s : "", n);
    return d;
}

typedef struct gpl_strop {
    char *text;    /* decoded value, "" if none */
    int has_sink;  /* operand is a string variable (assignable) */
    int sink_slot; /* 0 = G, 1 = L */
    unsigned sink_id;
    int is_acc;    /* operand was the accumulator */
} gpl_strop;

/* Parse one string-ish operand. Immediate strings and LSTR/GSTR variables
 * yield text (and a sink for variables); anything else is consumed through
 * the numeric evaluator. */
static size_t eval_string_operand(gpl_vm *v, const uint8_t *b, size_t len,
                                  size_t pos, gpl_strop *out)
{
    unsigned c;
    memset(out, 0, sizeof(*out));
    out->text = "";
    if (pos >= len)
        return 0;
    c = b[pos];
    if (c == 0x92) {
        char tmp[512];
        size_t used = gpl_read_text(b, len, pos + 1, tmp, sizeof(tmp));
        if (!used)
            return 0;
        out->text = vm_dup(v, tmp);
        return 1 + used;
    }
    if (c == 0x80) {
        out->is_acc = 1;
        return 1;
    }
    {
        int ext = (c & EXTENDED_VAR) != 0 && c < OPERATOR_OFFSET;
        unsigned dispatch = ext ? (c & ~EXTENDED_VAR) : c;
        unsigned tag = dispatch & 0x7F;
        if (tag == 1 || tag == 6) { /* LSTR / GSTR */
            unsigned id;
            size_t used;
            if (pos + 1 >= len)
                return 0;
            id = b[pos + 1];
            used = 2;
            if (ext) {
                if (pos + 2 >= len)
                    return 0;
                id = id * 0x100 + b[pos + 2];
                used = 3;
            }
            out->has_sink = 1;
            out->sink_slot = tag == 1 ? 1 : 0;
            out->sink_id = id;
            out->text = vm_dup(v, gpl_vm_get_str(
                                      v, tag == 1 ? "LSTR" : "GSTR", id));
            return used;
        }
    }
    if (c >= 0xB1 && c <= 0xBF) {
        /* Complex access in a string context: the operand parses exactly as
         * the numeric evaluator reads it (u16 object, u8 depth, depth field
         * ids) so both paths consume it identically; the string resolver
         * turns the field ids into text. Unresolved fields yield "" rather
         * than garbage — a wrong name in dialogue is worse than a blank. */
        unsigned depth, obj;
        if (pos + 4 > len)
            return 0;
        obj = ((unsigned)b[pos + 1] << 8) | b[pos + 2];
        depth = b[pos + 3];
        if ((uint64_t)pos + 4 + depth > len)
            return 0;
        if (v->strfield_fn) {
            const char *text =
                v->strfield_fn(v->strfield_ud, obj, b + pos + 4, (int)depth,
                               (long)v->pc);
            if (text && text[0])
                out->text = vm_dup(v, text);
        }
        return 4 + depth;
    }
    {
        long val;
        size_t used = eval_expr(v, b, len, pos, &val);
        if (!used)
            return 0;
        return used;
    }
}

typedef struct gpl_menu_item {
    char *label;
    long target;
    int enabled;
} gpl_menu_item;

/* Parse a Menu instruction's title + entries (does not choose or jump).
 * Returns bytes consumed including the opcode; 0 on malformed input. */
static size_t parse_menu(gpl_vm *v, const uint8_t *b, size_t len, size_t pc,
                         char **title, gpl_menu_item *items, int *n)
{
    size_t q = pc + 1, used;
    gpl_strop t;

    used = eval_string_operand(v, b, len, q, &t);
    if (!used)
        return 0;
    q += used;
    *title = t.text;
    *n = 0;
    while (*n < 24 && q < len && b[q] != 0x4A) {
        gpl_strop lab;
        long tgt = 0, en = 0;
        used = eval_string_operand(v, b, len, q, &lab);
        if (!used)
            break;
        q += used;
        used = eval_expr(v, b, len, q, &tgt);
        if (!used)
            break;
        q += used;
        used = eval_expr(v, b, len, q, &en);
        if (!used)
            break;
        q += used;
        items[*n].label = lab.text;
        items[*n].target = tgt;
        items[*n].enabled = en != 0;
        (*n)++;
    }
    if (q < len && b[q] == 0x4A)
        q++;
    return q - pc;
}


/* RETVAL (0x8C): execute one inline opcode and use the accumulator as the
 * operand (gpl-vm.md §5). Value-producing handlers are implemented; other
 * game-side opcodes go through the effects callback and yield 0. Nested
 * RETVAL is limited to 2 levels, as in the original VM. */
static long eval_retval(gpl_vm *v, const uint8_t *b, size_t len, size_t *pos)
{
    unsigned inner;
    int pk, np, i;
    long pv[8], result = 0;

    memset(pv, 0, sizeof(pv));
    if (*pos >= len)
        return 0;
    inner = b[(*pos)++];
    pk = gpl_param_kind(inner);
    np = pk == GPL_P_FIXED ? gpl_param_count(inner) : 0;
    if (v->retval_depth >= 2)
        return 0;

    v->retval_depth++;
    for (i = 0; i < np && i < 8; i++) {
        size_t used = eval_expr(v, b, len, *pos, &pv[i]);
        if (!used)
            break;
        *pos += used;
    }
    if (pk == GPL_P_LOADVAR) {
        long src = 0;
        size_t used = eval_expr(v, b, len, *pos, &src);
        if (used) {
            *pos += used;
            result = src;
        }
        if (*pos < len) {
            unsigned rawb = b[(*pos)++];
            unsigned dt = rawb & 0x7Fu;
            int ext = (dt & EXTENDED_VAR) != 0;
            dt &= ~EXTENDED_VAR;
            if (dt < 0x10 && *pos < len) {
                (*pos)++;
                if (ext && *pos < len)
                    (*pos)++;
            }
        }
    } else if (pk == GPL_P_LOG) {
        char tmp[512];
        size_t used = gpl_read_text(b, len, *pos, tmp, sizeof(tmp));
        if (used)
            *pos += used;
    } else if (pk == GPL_P_SEARCH) {
        size_t used = exec_search(v, b, len, *pos - 1);
        if (used > 0)
            *pos += used - 1;
        result = 0;
    } else if (pk == GPL_P_SETRECORD) {
        size_t used = exec_setrecord(v, b, len, *pos - 1);
        if (used > 0)
            *pos += used - 1;
        result = 0;
    } else if (pk == GPL_P_MENU) {
        char *title = "";
        gpl_menu_item items[24];
        int n = 0;
        size_t used = parse_menu(v, b, len, *pos - 1, &title, items, &n);
        if (used > 0)
            *pos += used - 1;
        if (v->text_fn)
            v->text_fn(v->text_ud, 0x48, 0, title, (long)(*pos - 1));
        result = 0;
    } else {
        long typed;
        switch (inner) {
        case 0x18: /* load accum */
            result = pv[0];
            break;
        case 0x0E: /* toggle accum */
            result = v->accum ? 0 : 1;
            break;
        case 0x1E: /* nametonum */
        case 0x1F: /* numtoname */
            result = -pv[0];
            break;
        case 0x20: /* bitsnoop */
            result = ((pv[0] & pv[1]) == pv[1]) ? 1 : 0;
            break;
        case 0x38: /* getyn inside an enclosing expression */
            if (v->yn_answer_ready) {
                result = v->yn_resume_answer;
                v->yn_answer_ready = 0;
            } else if (v->yn_fn) {
                int answer = v->yn_fn(v->yn_ud, (long)v->pc);
                if (answer < 0) {
                    v->suspend_kind = GPL_SUSPEND_YN;
                    v->yn_nested = 1;
                    v->suspend_pc = v->pc;
                    result = 0;
                } else {
                    result = answer ? 1 : 0;
                }
            } else if (v->effect) {
                v->effect(v->effect_ud, inner, "gpl getyn", (long)v->pc);
            }
            break;
        case 0x52: { /* rand N: 0..N inclusive (Borland LCG) */
            uint32_t r;
            v->rng_seed = v->rng_seed * 0x015A4E35u + 1u;
            r = (v->rng_seed >> 16) & 0x7FFFu;
            result = pv[0] >= 0
                         ? (long)(((long)r * (pv[0] + 1)) / 32768)
                         : 0;
            break;
        }

        default:
            /* value queries reach the host exactly like their statement
             * forms (get range in chunk 3's fight flow: retval(80) reads
             * inline); everything else stays an effect with result 0 */
            if (host_value_query(v, inner, pv, np, &typed)) {
                result = typed;
            } else if (v->host && v->host->service) {
                result = v->host->service(v->host->ud, inner, pv, np);
                if (!opcode_value_result(inner))
                    result = 0;
                if (inner == 0x34)
                    v->gname_object[3] = (int32_t)result;
                if (inner == 0x0C)
                    v->gname_money = result;
            } else if (v->effect) {
                v->effect(v->effect_ud, inner,
                          gpl_opcode_name(inner) ? gpl_opcode_name(inner)
                                                 : "??",
                          *pos);
                result = 0;
            }
            break;
        }
    }
    v->retval_depth--;
    v->accum = (int32_t)result;
    return result;
}

typedef struct gpl_sink {
    int has;
    int slot; /* 0 = G, 1 = L */
    unsigned tag;
    unsigned id;
    int is_string;
} gpl_sink;

/* Parse a simple variable token as an assignment sink; anything else is
 * consumed through the numeric evaluator (no sink). */
static size_t eval_sink(gpl_vm *v, const uint8_t *b, size_t len, size_t pos,
                        gpl_sink *out)
{
    unsigned c;
    memset(out, 0, sizeof(*out));
    if (pos >= len)
        return 0;
    c = b[pos];
    {
        int ext = (c & EXTENDED_VAR) != 0 && c < OPERATOR_OFFSET;
        unsigned dispatch = ext ? (c & ~EXTENDED_VAR) : c;
        unsigned tag = dispatch & 0x7F;
        if ((tag >= 1 && tag <= 10) || tag == 13 || tag == 14) {
            unsigned id;
            size_t used = 2;
            if (pos + 1 >= len)
                return 0;
            id = b[pos + 1];
            if (ext) {
                if (pos + 2 >= len)
                    return 0;
                id = id * 0x100 + b[pos + 2];
                used = 3;
            }
            out->has = 1;
            out->tag = tag;
            out->id = id;
            out->slot = (tag <= 5 || tag == 14) ? 1 : 0;
            out->is_string = (tag == 1 || tag == 6);
            return used;
        }
    }
    {
        long val;
        size_t used = eval_expr(v, b, len, pos, &val);
        if (!used)
            return 0;
        return used;
    }
}



static size_t complex_block_len(const uint8_t *b, size_t len, size_t pos)
{
    size_t depth;
    if (pos + 3 > len)
        return 0;
    depth = b[pos + 2];
    if ((uint64_t)pos + 3 + depth > len)
        return 0;
    return 3 + depth;
}

/* Glob-style match: `*` any run, `?` one character (case-sensitive). The
 * exact MatchString syntax is not documented; equality still works. */
static int glob_match(const char *pat, const char *s)
{
    while (*pat) {
        if (*pat == '*') {
            while (*pat == '*')
                pat++;
            if (!*pat)
                return 1;
            while (*s) {
                if (glob_match(pat, s))
                    return 1;
                s++;
            }
            return glob_match(pat, s);
        }
        if (*pat == '?') {
            if (!*s)
                return 0;
        } else if (*pat != *s) {
            return 0;
        }
        pat++;
        s++;
    }
    return *s == '\0';
}

static size_t exec_setrecord(gpl_vm *v, const uint8_t *b, size_t len,
                             size_t pc)
{
    size_t q = pc + 1, cb;
    unsigned obj = 0, depth = 0;
    const uint8_t *fields = NULL;
    long val = 0;

    cb = complex_block_len(b, len, q);
    if (!cb)
        return 1;
    obj = ((unsigned)b[q] << 8) | b[q + 1];
    depth = b[q + 2];
    fields = b + q + 3;
    q += cb;
    {
        size_t used = eval_expr(v, b, len, q, &val);
        if (used)
            q += used;
    }
    if (v->host && v->host->setrecord) {
        v->accum = (int32_t)v->host->setrecord(v->host->ud, obj, fields,
                                               (int)depth, val);
    } else if (v->effect) {
        v->effect(v->effect_ud, 0x40, "gpl setrecord", (long)pc);
    }
    return q - pc;
}

static size_t exec_search(gpl_vm *v, const uint8_t *b, size_t len, size_t pc)
{
    size_t q = pc + 1, tail_start;
    long val;

    {
        size_t used = eval_expr(v, b, len, q, &val);
        if (!used)
            return 1;
        q += used;
    }
    tail_start = q;
    if (q + 2 > len)
        return q - pc;
    q += 2; /* range argument */
    for (;;) {
        unsigned type;
        if (q < len && b[q] == 0x53) /* SEARCH_QUAL */
            q++;
        if (q + 2 > len)
            break;
        q++; /* field id */
        type = b[q++];
        if (type >= 4 && type <= 6) {
            long cond;
            size_t used = eval_expr(v, b, len, q, &cond);
            if (!used)
                break;
            q += used;
        }
        if (!(q < len && b[q] == 0x53))
            break;
    }
    if (v->host && v->host->search) {
        v->accum = (int32_t)v->host->search(v->host->ud, val, b + tail_start,
                                            q - tail_start);
    } else if (v->effect) {
        v->effect(v->effect_ud, 0x33, "gpl search", (long)pc);
    }
    return q - pc;
}

static size_t exec_menu(gpl_vm *v, const uint8_t *b, size_t len, size_t pc,
                        int *halt, size_t *jump)
{
    gpl_menu_item items[24];
    const char *labels[24];
    long targets[24];
    char *title = "";
    int n = 0, visible = 0, i, pick = -1;
    size_t used;

    used = parse_menu(v, b, len, pc, &title, items, &n);
    if (!used)
        return 1;
    for (i = 0; i < n; i++) {
        if (!items[i].enabled)
            continue;
        labels[visible] = items[i].label;
        targets[visible] = items[i].target;
        visible++;
    }
    if (v->text_fn)
        v->text_fn(v->text_ud, 0x48, 0, title, (long)pc);
    if (v->menu_fn && visible > 0) {
        pick = v->menu_fn(v->menu_ud, title, labels, visible, (long)pc);
        if (pick == GPL_VM_MENU_SUSPEND) {
            /* the UI owns the choice: stop here and resume through
             * gpl_vm_supply_menu once the player picks */
            v->suspend_kind = GPL_SUSPEND_MENU;
            v->menu_after = pc + used;
            v->menu_n = visible;
            for (i = 0; i < visible; i++) {
                v->menu_target[i] = targets[i];
                v->menu_enabled[i] = 1;
            }
            *halt = 2;
            return used;
        }
    } else if (visible > 0) {
        pick = 0;
    }
    if (pick >= 0 && pick < visible) {
        if (v->sp >= MAX_STACK) {
            *halt = 1;
            return used;
        }
        v->stack[v->sp].chunk = v->chunk;
        v->stack[v->sp].code = v->code;
        v->stack[v->sp].code_len = v->code_len;
        v->stack[v->sp].pc = pc + used; /* menu returns here, LocalSub-style */
        v->sp++;
        *jump = (size_t)targets[pick];
    }
    return used;
}

static void remember_input(gpl_vm *v, unsigned opcode, int is_string,
                           int slot, unsigned id, const char *kind)
{
    v->in_pending = 1;
    v->in_opcode = opcode;
    v->in_string = is_string;
    v->in_slot = slot;
    v->in_id = id;
    v->in_kind = kind;
}

int gpl_vm_input_pending(const gpl_vm *v)
{
    return v->in_pending;
}

int gpl_vm_supply_input(gpl_vm *v, const char *text)
{
    if (!v || v->suspend_kind != GPL_SUSPEND_INPUT || !v->in_pending)
        return -1;
    if (v->in_string)
        gpl_vm_set_str(v, v->in_slot ? "LSTR" : "GSTR", v->in_id,
                       text ? text : "");
    else
        gpl_vm_set(v, v->in_kind, v->in_id,
                   text ? strtol(text, NULL, 10) : 0);
    v->in_pending = 0;
    v->suspend_kind = GPL_SUSPEND_NONE;
    return vm_exec(v, v->suspend_pc);
}

/* Opcodes whose host-service return value becomes the accumulator. */
static int opcode_value_result(unsigned op)
{
    switch (op) {
    case 0x0F: /* getstatus */
    case 0x10: /* getlos */
    case 0x1A: /* nextto */
    case 0x34: /* getparty */
    case 0x3D: /* readorders */
    case 0x41: /* setother */
    case 0x49: /* setthing */
    case 0x25: /* clone */
    case 0x80: /* get range */
        return 1;
    }
    return 0;
}

/* Typed value queries.  A host may implement these directly; when it does
 * not, the generic service callback keeps working unchanged. */
static int host_value_query(gpl_vm *v, unsigned op, const long *p, int n,
                            long *out)
{
    const gpl_host *h = v->host;
    if (!h)
        return 0;
    switch (op) {
    case 0x0F: /* getstatus object */
        if (h->get_status && n >= 1) {
            *out = h->get_status(h->ud, p[0]);
            return 1;
        }
        break;
    case 0x10: /* getlos object, x, y */
        if (h->get_los && n >= 3) {
            *out = h->get_los(h->ud, p[0], p[1], p[2]);
            return 1;
        }
        break;
    case 0x1A: /* nextto a, b */
        if (h->next_to && n >= 2) {
            *out = h->next_to(h->ud, p[0], p[1]);
            return 1;
        }
        break;
    case 0x80: /* get range a, b */
        if (h->get_range && n >= 2) {
            *out = h->get_range(h->ud, p[0], p[1]);
            return 1;
        }
        break;
    }
    return 0;
}

/* --- instruction execution --- */

/* Execute one instruction at pc. Returns bytes consumed; sets *halt when
 * the program ends (exit gpl / ret with empty stack), *jump to the target
 * when the instruction branches. Effects dispatched to the callback. */
static size_t step_insn(gpl_vm *v, size_t pc, int *halt, size_t *jump)
{
    const uint8_t *b = v->code;
    size_t len = v->code_len;
    unsigned op = b[pc];
    int kind = gpl_param_kind(op);
    long vals[8];
    size_t p = pc + 1;
    int i, np = 0;
    *jump = (size_t)-1;

    if (kind == GPL_P_CUSTOM || kind < 0) {
        fprintf(stderr, "gplvm: %04zx unknown opcode %02x\n", pc, op);
        *halt = 1;
        return 1;
    }

    memset(vals, 0, sizeof(vals));
    if (kind == GPL_P_FIXED) {
        np = gpl_param_count(op);
        for (i = 0; i < np && i < 8; i++) {
            size_t used = eval_expr(v, b, len, p, &vals[i]);
            if (!used) {
                fprintf(stderr, "gplvm: %04zx %s param %d malformed\n",
                        pc, gpl_opcode_name(op), i);
                *halt = 1;
                return 1;
            }
            p += used;
        }
    } else if (kind == GPL_P_LOADVAR) {
        /* Expression + datatype byte + (extended) var id. The datatype byte
         * is always consumed; it only selects a variable kind when it is one
         * (compare gpl.c's GPL_P_LOADVAR decoder). Without a variable kind the
         * instruction loads the expression value, which is what the
         * disassembler prints as `load variable <expr>` — e.g. chunk 42's
         * `16 8F 09 B2` loads 9 from expression 0x8F 0x09 and consumes 4
         * bytes. Treating that byte as a decode error used to consume one
         * byte and desync the stream. */
        size_t used = eval_expr(v, b, len, p, &vals[0]);
        unsigned raw, datatype, extended, id;
        const char *kn = NULL;
        if (!used || p + used >= len)
            return 0; /* malformed: fail instead of advancing one byte */
        p += used;
        raw = b[p];
        datatype = raw & 0x7F;
        extended = (datatype & EXTENDED_VAR) != 0;
        datatype &= ~EXTENDED_VAR;
        p++;
        if (datatype >= 1 && datatype <= 14)
            kn = KIND_NAMES[datatype - 1];
        if (kn) {
            id = p < len ? b[p] : 0;
            p++;
            if (extended && p < len) {
                id = id * 0x100 + b[p];
                p++;
            }
            gpl_vm_set(v, kn, id, vals[0]);
            v->accum = (int32_t)vals[0];
        } else if (datatype >= 0x10) {
            size_t cb = complex_block_len(b, len, p);
            unsigned obj, depth;
            const uint8_t *fields;
            if (!cb) {
                *halt = 1;
                return 0;
            }
            obj = ((unsigned)b[p] << 8) | b[p + 1];
            depth = b[p + 2];
            fields = b + p + 3;
            p += cb;
            if (v->host && v->host->setrecord)
                v->accum = (int32_t)v->host->setrecord(
                    v->host->ud, obj, fields, (int)depth, vals[0]);
            else
                v->accum = (int32_t)vals[0];
        } else {
            v->accum = (int32_t)vals[0]; /* bare expression operand */
        }
        if (v->trace)
            fprintf(stderr, "gplvm: %04zx load variable -> accum=%ld\n",
                    pc, (long)v->accum);
        return p - pc;
    } else if (kind == GPL_P_LOG) {
        char tmp[512];
        size_t used = gpl_read_text(b, len, p, tmp, sizeof(tmp));
        if (!used)
            return 0; /* malformed text operand */
        p += used;
        if (v->text_fn)
            v->text_fn(v->text_ud, op, 0, tmp, (long)pc);
        else if (v->effect)
            v->effect(v->effect_ud, op, "gpl log", pc);
        return p - pc;
    } else if (kind == GPL_P_SETRECORD) {
        return exec_setrecord(v, b, len, pc);
    } else if (kind == GPL_P_SEARCH) {
        return exec_search(v, b, len, pc);
    } else if (kind == GPL_P_MENU) {
        return exec_menu(v, b, len, pc, halt, jump);
    } else {
        fprintf(stderr, "gplvm: %04zx op=%02x %s: unsupported param kind\n",
                pc, op, gpl_opcode_name(op) ? gpl_opcode_name(op) : "??");
        *halt = 1;
        return 1;
    }

    if (v->suspend_kind == GPL_SUSPEND_YN && v->yn_nested) {
        *halt = 2;
        return p - pc;
    }

    /* fixed-param opcodes: dispatch */
    switch (op) {
    case 0x00: /* gpl zero: stops the run (OpenDS gpl-vm.md §4) */
    case 0x31: /* exit gpl */
        *halt = 1;
        break;
    case 0x19: /* global ret */
    case 0x15: /* local ret */
        if (v->sp == 0) {
            *halt = 1;
        } else {
            v->sp--;
            v->chunk = v->stack[v->sp].chunk;
            v->code = v->stack[v->sp].code;
            v->code_len = v->stack[v->sp].code_len;
            *jump = v->stack[v->sp].pc;
        }
        break;
    case 0x12: /* jump */
        *jump = (size_t)vals[0];
        break;
    case 0x13: /* local sub */
        if (v->sp >= MAX_STACK) { *halt = 1; break; }
        v->stack[v->sp].chunk = v->chunk;
        v->stack[v->sp].code = v->code;
        v->stack[v->sp].code_len = v->code_len;
        v->stack[v->sp].pc = p;
        v->sp++;
        *jump = (size_t)vals[0];
        break;
    case 0x14: /* global sub: vals[0]=entry in chunk vals[1] */
        if (v->sp >= MAX_STACK) { *halt = 1; break; }
        v->stack[v->sp].chunk = v->chunk;
        v->stack[v->sp].code = v->code;
        v->stack[v->sp].code_len = v->code_len;
        v->stack[v->sp].pc = p;
        v->sp++;
        if (v->effect)
            v->effect(v->effect_ud, op, "global sub", vals[1]);
        {
            const gff_chunk *c = v->gpldata
                                     ? gff_find(v->gpldata, "GPL ", vals[1])
                                     : NULL;
            if (c) {
                v->chunk = vals[1];
                v->code = gff_file_bytes(v->gpldata) + c->location;
                v->code_len = c->length;
                *jump = (size_t)vals[0];
            } else {
                *halt = 1;
            }
        }
        break;
    case 0x3E: /* if: save truth, jump to else/endif when accum is false */
        if (v->if_depth < MAX_IF_DEPTH)
            v->if_truth[v->if_depth++] = v->accum ? 1 : 0;
        if (!v->accum)
            *jump = (size_t)vals[0];
        break;
    case 0x3F: /* else: jump to endif if the matching if was true */
        if (v->if_depth > 0 && v->if_truth[v->if_depth - 1])
            *jump = (size_t)vals[0];
        break;
    case 0x67: /* endif: pop the truth byte */
        if (v->if_depth > 0)
            v->if_depth--;
        break;
    case 0x63: /* while: fallthrough target when accum is false */
        if (!v->accum)
            *jump = (size_t)vals[0];
        break;
    case 0x64: /* wend: same handler as jump (back to the while) */
        *jump = (size_t)vals[0];
        break;
    case 0x17: /* compare: push the compared value, start a case chain */
        if (v->cmp_depth < MAX_CMP_DEPTH) {
            v->cmp_stack[v->cmp_depth] = (int32_t)vals[0];
            v->cmp_mark[v->cmp_depth] = 0;
            v->cmp_depth++;
        }
        v->accum = (int32_t)vals[0];
        break;
    case 0x27: /* ifcompare: jump on mismatch, else mark the case matched */
        if (v->cmp_depth > 0 && v->cmp_stack[v->cmp_depth - 1] == vals[0]) {
            v->cmp_mark[v->cmp_depth - 1] = 1;
        } else {
            *jump = (size_t)vals[1];
        }
        break;
    case 0x29: /* orelse: jump once a case matched */
        if (v->cmp_depth > 0 && v->cmp_mark[v->cmp_depth - 1])
            *jump = (size_t)vals[0];
        break;
    case 0x61: /* cmpend: pop the compare chain */
        if (v->cmp_depth > 0)
            v->cmp_depth--;
        break;
    case 0x18: /* load accum */
        v->accum = vals[0];
        break;
    case 0x0E: /* toggle accum */
        v->accum = !v->accum;
        break;
    case 0x1E: /* nametonum: A = -eval() (gpl-vm.md §4) */
    case 0x1F: /* numtoname: same handler as nametonum */
        v->accum = (int32_t)-vals[0];
        break;
    case 0x20: /* bitsnoop a, b: A = ((a & b) == b) */
        v->accum = ((vals[0] & vals[1]) == vals[1]) ? 1 : 0;
        break;
    case 0x0A: { /* StringCopy dst, src */
        gpl_strop dst, src;
        size_t q = pc + 1, u;
        u = eval_string_operand(v, b, len, q, &dst);
        if (!u) {
            *halt = 1;
            break;
        }
        q += u;
        u = eval_string_operand(v, b, len, q, &src);
        if (!u) {
            *halt = 1;
            break;
        }
        if (dst.has_sink)
            gpl_vm_set_str(v, dst.sink_slot ? "LSTR" : "GSTR", dst.sink_id,
                           src.text);
        break;
    }
    case 0x5A: { /* StringCompare a, b: 0/1, 0 when either is accum */
        gpl_strop a1, b1;
        size_t q = pc + 1, u;
        u = eval_string_operand(v, b, len, q, &a1);
        if (!u) {
            *halt = 1;
            break;
        }
        q += u;
        u = eval_string_operand(v, b, len, q, &b1);
        if (!u) {
            *halt = 1;
            break;
        }
        v->accum = (a1.is_acc || b1.is_acc) ? 0 : (strcmp(a1.text, b1.text) == 0);
        break;
    }
    case 0x42: { /* input string into a string-variable sink */
        gpl_strop s;
        size_t u = eval_string_operand(v, b, len, pc + 1, &s);
        if (!u) {
            *halt = 1;
            break;
        }
        if (s.has_sink && v->input_fn) {
            char buf[64];
            buf[0] = '\0';
            unsigned opc = op;
            if (v->input_fn(v->input_ud, op, buf, sizeof(buf), (long)pc))
                gpl_vm_set_str(v, s.sink_slot ? "LSTR" : "GSTR",
                               s.sink_id, buf);
            else {
                remember_input(v, opc, 1, s.sink_slot, s.sink_id, NULL);
                v->suspend_kind = GPL_SUSPEND_INPUT;
                v->suspend_pc = pc + 1 + u;
                *halt = 2;
            }
        }
        break;
    }
    case 0x43: /* input number */
    case 0x44: { /* input money */
        gpl_sink s;
        size_t u = eval_sink(v, b, len, pc + 1, &s);
        if (!u) {
            *halt = 1;
            break;
        }
        if (s.has && !s.is_string && v->input_fn) {
            char buf[64];
            buf[0] = '\0';
            unsigned opc = op;
            if (v->input_fn(v->input_ud, op, buf, sizeof(buf), (long)pc))
                gpl_vm_set(v, KIND_NAMES[s.tag - 1], s.id,
                           strtol(buf, NULL, 10));
            else {
                remember_input(v, opc, 0, s.slot, s.id,
                               KIND_NAMES[s.tag - 1]);
                v->suspend_kind = GPL_SUSPEND_INPUT;
                v->suspend_pc = pc + 1 + u;
                *halt = 2;
            }
        }
        break;
    }
    case 0x4F: { /* print string: style, text */
        size_t q = pc + 1;
        long style;
        gpl_strop s;
        size_t used = eval_expr(v, b, len, q, &style);
        if (!used) {
            *halt = 1;
            break;
        }
        q += used;
        if (!eval_string_operand(v, b, len, q, &s)) {
            *halt = 1;
            break;
        }
        if (v->text_fn)
            v->text_fn(v->text_ud, op, style, s.text, (long)pc);
        gate_stop(v, s.text && strcmp(s.text, "END") == 0 ? GPL_GATE_END
                                                         : GPL_GATE_TEXT,
                  pc, p, halt);
        break;
    }
    case 0x50: { /* print number: style, value */
        char buf[32];
        snprintf(buf, sizeof(buf), "%ld", vals[1]);
        if (v->text_fn)
            v->text_fn(v->text_ud, op, vals[0], buf, (long)pc);
        gate_stop(v, GPL_GATE_TEXT, pc, p, halt);
        break;
    }
    case 0x51: /* printnl */
        if (v->text_fn)
            v->text_fn(v->text_ud, op, 0, "\n", (long)pc);
        gate_stop(v, GPL_GATE_TEXT, pc, p, halt);
        break;
    case 0x54: /* showpic picture: the card panel shows the id */
        if (v->picture_fn)
            v->picture_fn(v->picture_ud, (int32_t)vals[0], (long)pc);
        else if (v->effect)
            v->effect(v->effect_ud, op, "gpl showpic", (long)pc);
        /* the speech change is the reader's beat: stop while the previous
         * speech is still up; the next print opens the fresh box */
        gate_stop(v, GPL_GATE_SPEECH, pc, p, halt);
        break;
    case 0x38: { /* getyn: yes/no answer written to the accumulator */
        int answer;
        if (!v->yn_fn) {
            if (v->effect)
                v->effect(v->effect_ud, op, "gpl getyn", (long)pc);
            break;
        }
        answer = v->yn_fn(v->yn_ud, (long)pc);
        if (answer < 0) {
            /* modal: stop here; the app answers and resumes the run */
            v->suspend_kind = GPL_SUSPEND_YN;
            v->yn_nested = 0;
            v->suspend_pc = pc + 1; /* getyn has no operands */
            *halt = 2;
        } else {
            v->accum = answer ? 1 : 0;
        }
        break;
    }
    case 0x62: /* wait X: hand the pass to object X's AI/order and yield.
                * The original decrements a pass counter and calls the AI
                * when it goes negative; the operand names the object. */
        if (v->effect)
            v->effect(v->effect_ud, op, "gpl wait", (long)pc);
        v->wait_object = (int32_t)vals[0];
        v->wait_ticks = 0;
        v->suspend_kind = GPL_SUSPEND_WAIT;
        v->suspend_pc = p; /* the operand was consumed above */
        *halt = 2;
        break;
    case 0x5D: /* sound: one id */
    case 0x5F: /* music: one id */
        /* The media id is a SIGN-EXTENDED BYTE (DSUN.EXE 0x5D @file 0xb33b,
         * 0x5F @0xb351: movsx of the byte register). */
        if (np >= 1)
            vals[0] = (long)(int8_t)(uint8_t)(vals[0] & 0xff);
        if (v->media_fn)
            v->media_fn(v->media_ud, op, vals, np, (long)pc);
        else if (v->effect)
            v->effect(v->effect_ud, op,
                      gpl_opcode_name(op) ? gpl_opcode_name(op) : "??", pc);
        break;
    case 0x5E: /* tport: destination parameters */
        if (v->media_fn)
            v->media_fn(v->media_ud, op, vals, np, (long)pc);
        else if (v->effect)
            v->effect(v->effect_ud, op,
                      gpl_opcode_name(op) ? gpl_opcode_name(op) : "??", pc);
        break;
    case 0x2A: /* clearpic: drop the card */
        if (v->picture_fn)
            v->picture_fn(v->picture_ud, -1, (long)pc);
        else if (v->effect)
            v->effect(v->effect_ud, op, "gpl clearpic", (long)pc);
        break;
    case 0x5B: { /* match string a, b (pattern match, glob-style) */
        gpl_strop a1, b1;
        size_t q = pc + 1, u;
        u = eval_string_operand(v, b, len, q, &a1);
        if (!u) {
            *halt = 1;
            break;
        }
        q += u;
        u = eval_string_operand(v, b, len, q, &b1);
        if (!u) {
            *halt = 1;
            break;
        }
        if (a1.is_acc || b1.is_acc)
            v->accum = 0;
        else
            v->accum = glob_match(a1.text, b1.text) ||
                       glob_match(b1.text, a1.text);
        break;
    }
    case 0x22: /* request code, object, arg2, arg3 */
        if (v->host && v->host->request) {
            v->accum = (int32_t)v->host->request(
                v->host->ud, (int)vals[0], (int32_t)vals[1], vals[2],
                vals[3]);
        } else if (v->host && v->host->service) {
            v->accum = (int32_t)v->host->service(v->host->ud, op, vals, np);
        } else if (v->effect) {
            v->effect(v->effect_ud, op, "gpl request", pc);
        }
        break;
    case 0x09: { /* getxy: fill the engine x/y cells, leave accum.
                  * ORACLE @file 0xadb8: the resolved x word goes to es:0xc0
                  * (VM 0x36d, gstate[2]) and y to es:0xb8 (VM 0x36b,
                  * gstate[1]); no accumulator store. The service hands back
                  * (x & 0xffff) | (y << 16). */
        long xy = 0;
        if (v->host && v->host->service)
            xy = v->host->service(v->host->ud, op, vals, np);
        else if (v->effect)
            v->effect(v->effect_ud, op, "gpl getxy", (long)pc);
        /* Chunk 2 reads GNAM[33] as x and GNAM[34] as y (gate-position
         * test at 0x39a); gstate[1]=GNAM[33], gstate[2]=GNAM[34]. The
         * service returns x | (y << 8) (the working convention). */
        v->gstate[1] = (int32_t)(xy & 0xff);
        v->gstate[2] = (int32_t)((xy >> 8) & 0xff);
        break;
    }
    case 0x2B: /* continue: press-any-key page break */
        gate_stop(v, GPL_GATE_CONTINUE, pc, p, halt);
        if (!*halt && v->effect)
            v->effect(v->effect_ud, op, "gpl continue", (long)pc);
        break;
    case 0x30: /* passtime N: add N*60 seconds to the game clock */
        v->game_clock += (uint32_t)(vals[0] * 60);
        break;
    case 0x41: /* setother v: OTHER-object register (VM 0x361), accum =
                * success. The movement orders do NOT read this register:
                * their object is param0 (es:0xb4 / VM 0x369). */
        v->other_obj = (int32_t)vals[0];
        v->gname_object[4] = (int32_t)vals[0];
        if (v->host && v->host->service)
            v->accum = (int32_t)v->host->service(v->host->ud, op, vals, np);
        else /* no engine behind the VM: the register store succeeds */
            v->accum = 1;
        break;
    case 0x35: /* fight: hand control to the combat engine */
        if (v->fight_fn) {
            v->fight_fn(v->fight_ud, (long)pc);
        } else if (v->host && v->host->service) {
            /* no app callback: record the fight request in the world */
            v->host->service(v->host->ud, op, vals, np);
        } else if (v->effect) {
            v->effect(v->effect_ud, op, "gpl fight", (long)pc);
        }
        break;
    case 0x65: /* attacktrigger handler, chunk, NAME */
    case 0x66: /* looktrigger */
    case 0x6C: /* pickup itemtrigger */
    case 0x6D: /* usetrigger */
    case 0x6E: /* talktotrigger */
    case 0x6F: /* noorderstrigger */
    case 0x70: /* usewithtrigger obj1, obj2, handler, chunk */
    case 0x1B: /* inlostrigger handler, chunk, NAME, radius */
    case 0x1C: /* notinlostrigger */
    case 0x68: /* move tiletrigger x, y, handler, chunk, flag */
    case 0x69: /* door tiletrigger */
    case 0x6A: /* move boxtrigger x, y, w, h, handler, chunk, flag */
    case 0x6B: /* door boxtrigger */
        /* trigger-defining statements register at runtime: the fight flow
         * arms its handlers this way (chunk 3's inlostrigger 89, 74, -87, 5
         * starts the arena fight when the gladiators close in) */
        if (gpl_vm_trigger_register(v, op, vals) >= 0 && v->effect)
            v->effect(v->effect_ud, op, "gpl trigger armed", (long)pc);
        break;
    case 0x58: /* skillroll obj, stat, difficulty @file 0x10767 */
    case 0x59: /* statroll, same frame @file 0x10813 */
        /* ORACLE: the handler stores 0 into the accumulator first and then
         * `mov ah,0; movsx eax,ax` of the helper's AX -> the accumulator
         * is a SIGNED BYTE (0 for the 0x270f enumeration terminator). */
        if (v->host && v->host->service)
            v->accum = (int32_t)(int8_t)(uint8_t)(
                v->host->service(v->host->ud, op, vals, np) & 0xff);
        else if (v->effect)
            v->effect(v->effect_ud, op,
                      gpl_opcode_name(op) ? gpl_opcode_name(op) : "??", pc);
        break;
    case 0x0B: /* p damage @file 0xf836 */
    case 0x2D: /* damage @file 0xf848 */
        /* ORACLE: both wrappers only push the 1/0 flag and call 0xa45a,
         * which has NO accumulator store (its AX at the end is di) -> the
         * accumulator survives. */
        if (v->host && v->host->service)
            v->host->service(v->host->ud, op, vals, np);
        else if (v->effect)
            v->effect(v->effect_ud, op,
                      gpl_opcode_name(op) ? gpl_opcode_name(op) : "??", pc);
        break;
    case 0x47: /* lockdoor: set the VM lockdoor flag */
        v->lockdoor = 1;
        break;
    case 0x52: { /* rand N: 0..N inclusive (Borland LCG) */
        uint32_t r;
        v->rng_seed = v->rng_seed * 0x015A4E35u + 1u;
        r = (v->rng_seed >> 16) & 0x7FFFu;
        v->accum = vals[0] >= 0
                       ? (int32_t)(((long)r * (vals[0] + 1)) / 32768)
                       : 0;
        break;
    }
    default: {
        long typed;
        if (host_value_query(v, op, vals, np, &typed)) {
            v->accum = (int32_t)typed;
        } else if (v->host && v->host->service) {
            long r = v->host->service(v->host->ud, op, vals, np);
            if (opcode_value_result(op))
                v->accum = (int32_t)r;
            if (op == 0x34)
                v->gname_object[3] = (int32_t)r;
            if (op == 0x0C)
                v->gname_money = r;
        } else if (v->effect) {
            v->effect(v->effect_ud, op,
                      gpl_opcode_name(op) ? gpl_opcode_name(op) : "??", pc);
        }
        break;
    }
    }

    /* variable arithmetic ops (0x01..0x07, 0x11, 0x76..0x7F): first
     * expression is a variable reference, second a value */
    if ((op >= 0x01 && op <= 0x07) || op == 0x11 ||
        (op >= 0x76 && op <= 0x7F)) {
        /* re-evaluate: expr0 is a variable token; apply op to stored var */
        long varval = 0, delta = vals[1];
        unsigned tag;
        size_t q = pc + 1;
        unsigned cop = b[q];
        int ext;
        const char *kn;
        unsigned id;
        q++;
        ext = (cop < 0xD0) && (cop & EXTENDED_VAR) != 0;
        tag = (cop & 0x7F);
        kn = (tag >= 1 && tag <= 14) ? KIND_NAMES[tag - 1] : NULL;
        if (!kn) {
            *halt = 1;
            return p - pc;
        }
        id = q < len ? b[q] : 0;
        q++;
        if (ext && q < len) {
            id = id * 0x100 + b[q];
            q++;
        }
        varval = gpl_vm_get(v, kn, id);
        switch (op) {
        case 0x02: varval = varval > 0 ? varval - 1 : varval; break;
        case 0x03: case 0x06: varval -= 1; break;
        case 0x04: case 0x07: varval -= 1; break;
        case 0x05: varval += 1; break;
        case 0x01: varval = delta ? varval / delta : varval; break;
        case 0x11: varval *= delta; break;
        case 0x76: varval += delta; break;
        case 0x77: varval -= delta; break;
        case 0x78: varval *= delta; break;
        case 0x79: varval = delta ? varval / delta : varval; break;
        case 0x7A: varval += delta; break;
        case 0x7B: varval -= delta; break;
        case 0x7C: varval *= delta; break;
        case 0x7D: varval = delta ? varval / delta : varval; break;
        case 0x7E: varval += delta; break;
        case 0x7F: varval -= delta; break;
        }
        gpl_vm_set(v, kn, id, varval);
        (void)ext; (void)tag;
    }
    if (v->host_suspend) {
        v->host_suspend = 0;
        v->suspend_kind = GPL_SUSPEND_HOST;
        v->suspend_pc = p;
        *halt = 2;
    }
    return p - pc;
}

/* Execute from `entry` on the currently loaded code. Returns 0 on exit,
 * 1 when suspended on getyn, -1 on error. Keeps the call stack so a
 * suspended run can resume. */
static int vm_exec(gpl_vm *v, size_t entry)
{
    v->pc = entry;
    for (;;) {
        int halt = 0;
        size_t jump = (size_t)-1, used;
        if (v->step_limit && v->steps >= v->step_limit)
            return -1;
        v->steps++;
        if (v->pc >= v->code_len)
            break; /* ran off the end: treat as exit */
        {
            size_t pc_now = v->pc;
            unsigned op_now = v->code[pc_now];
            used = step_insn(v, v->pc, &halt, &jump);
            if (v->trace)
                fprintf(stderr, "gplvm: %04zx %02x %-28s +%zu%s%zx\n", pc_now,
                        op_now,
                        gpl_opcode_name(op_now) ? gpl_opcode_name(op_now) : "??",
                        used, jump != (size_t)-1 ? " -> " : " ",
                        jump != (size_t)-1 ? jump : 0);
        }
        if (!used)
            return -1;
        if (halt)
            return halt == 2 ? 1 : 0; /* 2 = suspended on getyn */
        v->pc = jump != (size_t)-1 ? jump : v->pc + used;
    }
    return 0;
}

int gpl_vm_run_code(gpl_vm *v, const uint8_t *code, size_t len,
                    size_t entry)
{
    v->code = code;
    v->code_len = len;
    v->sp = 0;
    v->steps = 0;
    v->suspend_kind = GPL_SUSPEND_NONE;
    v->yn_nested = 0;
    v->yn_answer_ready = 0;
    v->host_suspend = 0;
    v->in_pending = 0;
    return vm_exec(v, entry);
}

void gpl_vm_request_suspend(gpl_vm *v)
{
    if (v)
        v->host_suspend = 1;
}

int gpl_vm_host_suspend_pending(const gpl_vm *v)
{
    return v && v->suspend_kind == GPL_SUSPEND_HOST;
}

int gpl_vm_supply_host(gpl_vm *v, long result)
{
    if (!v || v->suspend_kind != GPL_SUSPEND_HOST)
        return -1;
    v->suspend_kind = GPL_SUSPEND_NONE;
    v->accum = (int32_t)result;
    return vm_exec(v, v->suspend_pc);
}

int gpl_vm_suspended(const gpl_vm *v)
{
    return v->suspend_kind != GPL_SUSPEND_NONE;
}

int gpl_vm_supply_yn(gpl_vm *v, int answer)
{
    if (!v || v->suspend_kind != GPL_SUSPEND_YN)
        return -1;
    v->suspend_kind = GPL_SUSPEND_NONE;
    v->accum = answer ? 1 : 0;
    if (v->yn_nested) {
        v->yn_resume_answer = answer ? 1 : 0;
        v->yn_answer_ready = 1;
        v->yn_nested = 0;
    }
    return vm_exec(v, v->suspend_pc);
}

int gpl_vm_supply_menu(gpl_vm *v, int pick)
{
    size_t target;
    if (!v || v->suspend_kind != GPL_SUSPEND_MENU)
        return -1;
    v->suspend_kind = GPL_SUSPEND_NONE;
    if (pick >= 0 && pick < v->menu_n && v->menu_enabled[pick]) {
        if (v->sp >= MAX_STACK)
            return -1;
        v->stack[v->sp].chunk = v->chunk;
        v->stack[v->sp].code = v->code;
        v->stack[v->sp].code_len = v->code_len;
        v->stack[v->sp].pc = v->menu_after;
        v->sp++;
        target = (size_t)v->menu_target[pick];
    } else {
        target = v->menu_after; /* cancel: continue after the menu block */
    }
    return vm_exec(v, target);
}

int gpl_vm_wait_pending(const gpl_vm *v)
{
    return v && v->suspend_kind == GPL_SUSPEND_WAIT;
}

long gpl_vm_wait_ticks(const gpl_vm *v)
{
    return gpl_vm_wait_pending(v) ? v->wait_ticks : 0;
}

int gpl_vm_tick_wait(gpl_vm *v)
{
    /* Wait on the referenced object's AI/order: the script resumes once the
     * object has no order left (arrived/stopped), with one scheduler pass as
     * the minimum. Unknown objects move on immediately; a long cap keeps a
     * stuck order from hanging the script. */
    if (!v || v->suspend_kind != GPL_SUSPEND_WAIT)
        return -1;
    v->wait_ticks++;
    if (v->wait_object != 0 && v->wait_ticks < 600 && v->host &&
        v->host->service) {
        long param = v->wait_object;
        if (v->host->service(v->host->ud, 0x3D, &param, 1) != 0)
            return 1; /* still moving */
    }
    v->suspend_kind = GPL_SUSPEND_NONE;
    return vm_exec(v, v->suspend_pc);
}

int gpl_vm_page_pending(const gpl_vm *v)
{
    return v && v->suspend_kind == GPL_SUSPEND_PAGE;
}

int gpl_vm_supply_page(gpl_vm *v)
{
    if (!v || v->suspend_kind != GPL_SUSPEND_PAGE)
        return -1;
    v->suspend_kind = GPL_SUSPEND_NONE;
    return vm_exec(v, v->suspend_pc);
}

static int run_chunk(gpl_vm *v, const char *kind, int32_t chunk_id,
                     size_t entry)
{
    const gff_chunk *c;
    if (!v || !v->gpldata)
        return -1;
    c = gff_find(v->gpldata, kind, chunk_id);
    if (!c)
        return -1;
    v->chunk = chunk_id;
    v->code = gff_file_bytes(v->gpldata) + c->location;
    v->code_len = c->length;
    return gpl_vm_run_code(v, v->code, v->code_len, entry);
}

int gpl_vm_run(gpl_vm *v, int32_t chunk_id, size_t entry)
{
    return run_chunk(v, "GPL ", chunk_id, entry);
}

int gpl_vm_run_master(gpl_vm *v, int32_t region_number)
{
    return run_chunk(v, "MAS ", region_number, 0);
}

/* --- triggers (region MAS master script) ---
 *
 * Trigger-registering opcodes per OpenDS region-formats.md:
 * entity: 0x65 attack, 0x66 look, 0x6C pickup, 0x6D use, 0x6E talkto,
 * 0x6F noorders (handler, chunk, NAME), 0x70 usewith (+2nd object),
 * 0x1B/0x1C inlos/notinlos (handler, chunk, NAME, radius);
 * area: 0x68/0x69 move/door tile (x, y, handler, chunk, flag),
 * 0x6A/0x6B move/door box (x, y, w, h, handler, chunk, flag). */
static struct {
    unsigned op;
    int nparams;
    int area;
} const TRIGGER_OPS[] = {
    {0x65, 3, 0}, {0x66, 3, 0}, {0x6C, 3, 0}, {0x6D, 3, 0}, {0x6E, 3, 0},
    {0x6F, 3, 0}, {0x70, 4, 0}, {0x1B, 4, 0}, {0x1C, 4, 0}, {0x68, 5, 1},
    {0x69, 5, 1}, {0x6A, 7, 1}, {0x6B, 7, 1},
};

/* Append one runtime trigger from a statement's evaluated operands.
 * Operand layouts (OpenDS region-formats.md, same as the MAS encodings):
 * entity 0x65/0x66/0x6C/0x6D/0x6E/0x6F (handler, chunk, NAME),
 * 0x70 usewith (NAME_obj1, NAME_obj2, handler, chunk),
 * 0x1B/0x1C inlos/notinlos (handler, chunk, NAME, radius);
 * area 0x68/0x69 (x, y, handler, chunk, flag),
 * 0x6A/0x6B (x, y, w, h, handler, chunk, flag). */
int gpl_vm_trigger_register(gpl_vm *v, unsigned op, const long *vals)
{
    gpl_trigger *t;
    int area = op == 0x68 || op == 0x69 || op == 0x6A || op == 0x6B;
    if (!v || v->ntriggers >= MAX_TRIGGERS)
        return -1;
    t = &v->triggers[v->ntriggers];
    memset(t, 0, sizeof(*t));
    t->kind = op;
    t->object = -1;
    if (area) {
        if (op == 0x6A || op == 0x6B) {
            t->x = (int)vals[0];
            t->y = (int)vals[1];
            t->w = (int)vals[2];
            t->h = (int)vals[3];
            t->entry = (size_t)vals[4];
            t->chunk = vals[5];
            t->aux = vals[6];
        } else {
            t->x = (int)vals[0];
            t->y = (int)vals[1];
            t->entry = (size_t)vals[2];
            t->chunk = vals[3];
            t->aux = vals[4];
        }
    } else if (op == 0x70) {
        t->object = vals[0];
        t->aux = vals[1];
        t->entry = (size_t)vals[2];
        t->chunk = vals[3];
    } else {
        t->entry = (size_t)vals[0];
        t->chunk = vals[1];
        t->object = vals[2];
        if (op == 0x1B || op == 0x1C)
            t->aux = vals[3]; /* the LOS radius */
    }
    if (getenv("GPLVM_DEBUG"))
        fprintf(stderr, "trig: op=%02x vals=[%ld %ld %ld %ld]\n", op, vals[0],
                vals[1], vals[2], vals[3]);
    return v->ntriggers++;
}

int gpl_vm_register_triggers(gpl_vm *v, const uint8_t *mas, size_t len,
                             int region_number)
{
    size_t pos = 0;
    int registered = 0;
    (void)region_number;
    while (pos < len) {
        unsigned op = mas[pos];
        size_t np = 0, i;
        long vals[8];
        int is_trigger = 0, area = 0;
        for (i = 0; i < (int)(sizeof(TRIGGER_OPS) / sizeof(TRIGGER_OPS[0]));
             i++) {
            if (TRIGGER_OPS[i].op == op) {
                np = (size_t)TRIGGER_OPS[i].nparams;
                area = TRIGGER_OPS[i].area;
                is_trigger = 1;
                break;
            }
        }
        pos++;
        if (!is_trigger) {
            int kind = gpl_param_kind(op);
            if (kind == GPL_P_CUSTOM)
                continue;
            if (kind == GPL_P_FIXED) {
                int n = gpl_param_count(op);
                for (i = 0; i < (size_t)n; i++) {
                    long val;
                    size_t used = eval_expr(v, mas, len, pos, &val);
                    if (!used)
                        return registered;
                    pos += used;
                }
            } else if (kind == GPL_P_LOADVAR) {
                long val;
                size_t used = eval_expr(v, mas, len, pos, &val);
                if (!used)
                    break;
                pos += used + 2;
            } else if (kind == GPL_P_LOG) {
                char tmp[512];
                size_t used = gpl_read_text(mas, len, pos, tmp, sizeof(tmp));
                if (!used)
                    break;
                pos += used;
            }
            continue;
        }
        memset(vals, 0, sizeof(vals));
        for (i = 0; i < np; i++) {
            size_t used = eval_expr(v, mas, len, pos, &vals[i]);
            if (!used)
                break;
            pos += used;
        }
        if ((int)i != (int)np)
            break;
        if (gpl_vm_trigger_register(v, op, vals) >= 0)
            registered++;
    }
    return registered;
}

int gpl_vm_trigger_reset(gpl_vm *v, int keep)
{
    if (!v || keep < 0 || keep > v->ntriggers)
        return -1;
    v->ntriggers = keep;
    return keep;
}

int gpl_vm_trigger_count(const gpl_vm *v)
{
    return v->ntriggers;
}

const gpl_trigger *gpl_vm_trigger_at(const gpl_vm *v, int i)
{
    if (i < 0 || i >= v->ntriggers)
        return NULL;
    return &v->triggers[i];
}

void gpl_vm_trigger_fire(gpl_vm *v, int i)
{
    if (i >= 0 && i < v->ntriggers)
        v->triggers[i].fired = 1;
}

const gpl_trigger *gpl_vm_find_object_trigger(const gpl_vm *v, unsigned kind,
                                              int32_t object)
{
    int i;
    if (!v)
        return NULL;
    for (i = 0; i < v->ntriggers; i++) {
        const gpl_trigger *t = &v->triggers[i];
        if (t->kind == kind && t->object == object && t->object != -1)
            return t;
    }
    return NULL;
}

const gpl_trigger *gpl_vm_find_area_trigger(const gpl_vm *v, unsigned kind,
                                            int x, int y)
{
    int i;
    if (!v)
        return NULL;
    for (i = 0; i < v->ntriggers; i++) {
        const gpl_trigger *t = &v->triggers[i];
        if (t->kind != kind)
            continue;
        if (kind == 0x68 || kind == 0x69) {
            if (t->x == x && t->y == y)
                return t;
        } else if (kind == 0x6A || kind == 0x6B) {
            if (x >= t->x && x < t->x + t->w && y >= t->y &&
                y < t->y + t->h)
                return t;
        }
    }
    return NULL;
}

const gpl_trigger *gpl_vm_find_tile_trigger(const gpl_vm *v, int x, int y)
{
    int i;
    for (i = 0; i < v->ntriggers; i++) {
        const gpl_trigger *t = &v->triggers[i];
        int area = t->kind == 0x68 || t->kind == 0x69 || t->kind == 0x6A ||
                   t->kind == 0x6B;
        if (!area)
            continue;
        if (t->kind == 0x68 || t->kind == 0x69) {
            if (t->x == x && t->y == y)
                return t;
        } else if (x >= t->x && x < t->x + t->w && y >= t->y &&
                   y < t->y + t->h) {
            return t;
        }
    }
    return NULL;
}
