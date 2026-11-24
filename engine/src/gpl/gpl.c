/* gpl.c — GPL expression decoder + instruction disassembler.
 * Ported from OpenDS gpl-disasm (MIT; itself from libgff gpl/parse.c,
 * MIT) and verified against their DS1 GPLDATA chunk-9 hand-trace. */
#include "engine/gpl.h"

#include <stdio.h>
#include <string.h>

#define EXTENDED_VAR 0x40
#define OPERATOR_OFFSET 0xD0
#define OPERATOR_LAST 0xDF
#define HI_OPEN_PAREN 0xE2
#define HI_CLOSE_PAREN 0xE1
/* retval nesting guard for the disassembler (the VM caps it at 2) */
static int retval_walk_depth;

#define COMPLEX_LOW 0x30
#define COMPLEX_HIGH 0x3F

static const char *const MNEMONICS[] = {
    "gpl zero", "gpl long divide equal", "gpl byte dec", "gpl word dec",
    "gpl long dec", "gpl byte inc", "gpl word inc", "gpl long inc",
    "gpl hunt", "gpl getxy", "gpl string copy", "gpl p damage",
    "gpl changemoney", NULL, "gpl toggle accum", "gpl getstatus",
    "gpl getlos", "gpl long times equal", "gpl jump", "gpl local sub",
    "gpl global sub", "gpl local ret", "gpl load variable", "gpl compare",
    "gpl load accum", "gpl global ret", "gpl nextto", "gpl inlostrigger",
    "gpl notinlostrigger", "gpl clear los", "gpl nametonum", "gpl numtoname",
    "gpl bitsnoop", "gpl award", "gpl request", NULL, "gpl shop",
    "gpl clone", NULL, "gpl ifcompare", NULL, "gpl orelse", "gpl clearpic",
    "gpl continue", "gpl log", "gpl damage", NULL, "gpl drop", "gpl passtime",
    "gpl exit gpl", "gpl fetch", "gpl search", "gpl getparty", "gpl fight",
    "gpl flee", "gpl follow", "gpl getyn", "gpl give", "gpl go", NULL,
    "gpl goxy", "gpl readorders", "gpl if", "gpl else", "gpl setrecord",
    "gpl setother", "gpl input string", "gpl input number", "gpl input money",
    NULL, NULL, NULL, "gpl menu", "gpl setthing", NULL, NULL, NULL, NULL, NULL,
    "gpl print string", "gpl print number", "gpl printnl", "gpl rand", NULL,
    "gpl showpic", NULL, NULL, NULL, "gpl skillroll", "gpl statroll",
    "gpl string compare", NULL, "gpl take", "gpl sound", "gpl tport",
    "gpl music", NULL, "gpl cmpend", "gpl wait", "gpl while", "gpl wend",
    "gpl attacktrigger", "gpl looktrigger", "gpl endif", "gpl move tiletrigger",
    "gpl door tiletrigger", "gpl move boxtrigger", "gpl door boxtrigger",
    "gpl pickup itemtrigger", "gpl usetrigger", "gpl talktotrigger",
    "gpl noorderstrigger", "gpl usewithtrigger", NULL, NULL, NULL, NULL, NULL,
    "gpl byte plus equal", "gpl byte minus equal", "gpl byte times equal",
    "gpl byte divide equal", "gpl word plus equal", "gpl word minus equal",
    "gpl word times equal", "gpl word divide equal", "gpl long plus equal",
    "gpl long minus equal", "gpl get range",
};

/* param kinds: 0 none, >0 fixed count, -1 custom (not decoded) */
static const signed char PARAMS[] = {
    /* 0x00 */ 0, 2, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 1, -1, 0, 1,
    /* 0x10 */ 3, 2, 1, 1, 2, 0, -2, 1, 1, 0, 2, 4, 4, 1, 1, 1,
    /* 0x20 */ 2, 2, 4, -1, 1, 6, -1, 2, -1, 1, 0, 0, -3, 2, -1, 3,
    /* 0x30 */ 1, 0, 2, -5, 1, 0, 1, 2, 0, 4, 2, -1, 3, 1, 1, 1,
    /* 0x40 */ -6, 1, 1, 1, 1, -1, -1, -1, -4, 2, -1, -1, -1, -1, -1, 2,
    /* 0x50 */ 2, 0, 1, -1, 1, -1, -1, -1, -1, 3, 2, 2, 4, 1, 5, 1,
    /* 0x60 */ -1, 0, 1, 1, 1, 3, 3, 0, 5, 5, 7, 7, 3, 3, 3, 3,
    /* 0x70 */ 4, -1, -1, -1, -1, -1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2,
    /* 0x80 */ 2,
};

static const char *const VARNAMES[] = {
    "LSTR", "LNUM", "LBYT", "LNAM", "LBIG", "GSTR", "GNUM", "GBYT",
    "GNAM", "GBIG", NULL, NULL, "GFLG", "LFLG",
};

const char *gpl_opcode_name(unsigned op)
{
    return op < sizeof(MNEMONICS) / sizeof(MNEMONICS[0]) ? MNEMONICS[op]
                                                         : NULL;
}

const char *gpl_var_name(unsigned tag)
{
    return tag >= 1 && tag <= 14 ? VARNAMES[tag - 1] : NULL;
}

int gpl_param_kind(unsigned op)
{
    if (op >= sizeof(PARAMS) / sizeof(PARAMS[0]))
        return -1;
    if (PARAMS[op] == -1)
        return GPL_P_CUSTOM;
    if (PARAMS[op] == -2)
        return GPL_P_LOADVAR;
    if (PARAMS[op] == -3)
        return GPL_P_LOG;
    if (PARAMS[op] == -4)
        return GPL_P_MENU;
    if (PARAMS[op] == -5)
        return GPL_P_SEARCH;
    if (PARAMS[op] == -6)
        return GPL_P_SETRECORD;
    return GPL_P_FIXED;
}

int gpl_param_count(unsigned op)
{
    if (gpl_param_kind(op) == GPL_P_FIXED)
        return PARAMS[op];
    return -1;
}

/* --- expression decoder (libgff gpl_read_number port) ---
 * Emits text; `value` receives the immediate when the expression is a
 * lone numeric token, else -1. Returns bytes consumed. */

static size_t read_simple_var(const uint8_t *b, size_t len, size_t pos,
                              int extended, char *out, size_t outsz,
                              const char *kind)
{
    unsigned id;
    size_t used = 0;
    if (pos >= len)
        return 0;
    id = b[pos];
    used = 1;
    if (extended && pos + 1 < len) {
        id = id * 0x100 + b[pos + 1];
        used = 2;
    }
    snprintf(out, outsz, "%s[%u%s]", kind, id, extended ? "+" : "");
    return used;
}

static size_t read_text(const uint8_t *b, size_t len, size_t pos,
                        char *out, size_t outsz)
{
    unsigned marker;
    if (pos >= len)
        return 0;
    marker = b[pos];
    if (marker == 0x01) {
        snprintf(out, outsz, "<active_character_name>");
        return 1;
    }
    if (marker == 0x02) {
        /* uncompressed: stored byte rotated left 2 bits, 0xC0 terminator */
        size_t i = pos + 1, o = 0;
        while (i < len && o + 1 < outsz) {
            unsigned char stored = b[i++];
            unsigned char ch =
                (unsigned char)((stored << 2) | (stored >> 6));
            if (ch == 0x03) {
                out[o] = '\0';
                return i - pos;
            }
            out[o++] = (char)ch;
        }
        return 0; /* unterminated */
    }
    if (marker == 0x05) {
        /* 7-bit packed: sliding window, terminator 0x03 */
        unsigned buffer = 0;
        int idx = 1;
        size_t i = pos + 1, used = 0, o = 0;
        out[0] = '\0';
        while (i < len && o + 1 < outsz) {
            char ch;
            if (idx > 0) {
                buffer = (buffer << 8) & 0xFF00;
                buffer |= b[i];
                i++;
            }
            ch = (char)((buffer >> idx) & 0x7F);
            if (ch == 0x03) {
                out[o] = '\0';
                used = i - pos;
                return used;
            }
            out[o++] = ch;
            idx = (unsigned)(idx + 1) % 8u;
        }
        return 0; /* unterminated */
    }
    return 0;
}

size_t gpl_read_number(const uint8_t *b, size_t len, size_t pos,
                       long *value, char *out, size_t outsz)
{
    size_t start = pos;
    int paren = 0;
    int numeric = 0;
    long val = -1;
    size_t o = 0;
    *value = -1;
    out[0] = '\0';

    for (;;) {
        int do_next = 0;
        unsigned cop;
        char tok[320];
        tok[0] = '\0';
        if (pos >= len) {
            numeric = 0;
            break;
        }
        cop = b[pos];
        pos++;

        if (cop < 0x80) { /* 14-bit immediate */
            unsigned v;
            if (pos >= len) {
                numeric = 0;
                break;
            }
            v = (cop << 8) | b[pos];
            pos++;
            snprintf(tok, sizeof(tok), "%u", v);
            numeric = 1;
            val = (long)v;
        } else {
            int extended = cop < 0xD0 && (cop & EXTENDED_VAR) != 0;
            unsigned dispatch = extended ? (cop & ~EXTENDED_VAR) : cop;
            unsigned tag = dispatch & 0x7F;
            numeric = 0;

            if (tag >= 1 && tag <= 14 && VARNAMES[tag - 1] &&
                dispatch != 0x8B && dispatch != 0x8C) {
                /* variable reference (1 or 2 byte id) */
                size_t used = read_simple_var(b, len, pos, extended, tok,
                                              sizeof(tok), VARNAMES[tag - 1]);
                if (used == 0) {
                    numeric = 0;
                    break;
                }
                pos += used;
            } else if (dispatch == 0x80) { /* GPL_ACCM | 0x80: error */
                break;
            } else if (dispatch == 0x8B) { /* big number: 2x u16 */
                unsigned hi, lo;
                if (pos + 4 > len)
                    break;
                hi = (unsigned)((b[pos] << 8) | b[pos + 1]);
                lo = (unsigned)((b[pos + 2] << 8) | b[pos + 3]);
                pos += 4;
                val = ((long)hi << 16) + (long)lo;
                numeric = 1;
                snprintf(tok, sizeof(tok), "%ld", val);
            } else if (dispatch == 0x8C) { /* retval: nested call */
                unsigned inner;
                size_t inner_at;
                if (pos >= len)
                    break;
                inner_at = pos;
                inner = b[pos];
                pos++;
                snprintf(tok, sizeof(tok), "retval(%02x)", inner);
                /* Walk the inner opcode's operands too, or the caller loses
                 * the stream: `retval(52)` is followed by the rand operand
                 * and then the enclosing instruction's next field. The
                 * original caps retval nesting at 2; a guard keeps a
                 * malformed chunk from recursing without bound. */
                if (retval_walk_depth < 4) {
                    char scratch[160];
                    long bv = -1;
                    size_t used;
                    retval_walk_depth++;
                    used = gpl_disasm_insn(b, len, inner_at, &bv, scratch,
                                           sizeof(scratch));
                    retval_walk_depth--;
                    if (used > 1)
                        pos = inner_at + used;
                }
            } else if (dispatch == 0x8F) { /* immediate byte (signed) */
                signed char v;
                if (pos >= len)
                    break;
                v = (signed char)b[pos];
                pos++;
                val = v;
                numeric = 1;
                snprintf(tok, sizeof(tok), "%d", v);
            } else if (dispatch == 0x90) { /* imm word: libgff bails */
                break;
            } else if (dispatch == 0x91) { /* imm name: halfword, -h */
                unsigned h;
                if (pos + 2 > len)
                    break;
                h = (unsigned)((b[pos] << 8) | b[pos + 1]);
                pos += 2;
                val = -(long)h;
                numeric = 1;
                snprintf(tok, sizeof(tok), "%ld", val);
            } else if (dispatch == 0x92) { /* packed string */
                char sbuf[256];
                size_t used = read_text(b, len, pos, sbuf, sizeof(sbuf));
                if (used == 0)
                    break;
                pos += used;
                snprintf(tok, sizeof(tok), "\"%s\"", sbuf);
            } else if (cop == HI_OPEN_PAREN) {
                paren++;
                snprintf(tok, sizeof(tok), "(");
                do_next = 1;
            } else if (cop == HI_CLOSE_PAREN) {
                paren--;
                snprintf(tok, sizeof(tok), ")");
            } else if (cop > OPERATOR_OFFSET && cop <= OPERATOR_LAST) {
                snprintf(tok, sizeof(tok), "op%02x", cop);
                do_next = 1;
            } else if (cop >= (COMPLEX_LOW | 0x80) &&
                       cop <= (COMPLEX_HIGH | 0x80)) {
                unsigned obj_name, depth, k;
                size_t n;
                if (pos + 3 > len)
                    break;
                obj_name = ((unsigned)b[pos] << 8) | b[pos + 1];
                depth = b[pos + 2];
                if (pos + 3 + depth > len)
                    break;
                n = (size_t)snprintf(tok, sizeof(tok), "obj[%u]", obj_name);
                for (k = 0; k < depth && n < sizeof(tok); k++)
                    n += (size_t)snprintf(
                        tok + n, sizeof(tok) - n, "%c%02x",
                        k == 0 ? '.' : ':', b[pos + 3 + k]);
                pos += 3 + depth;
            } else {
                break; /* unknown byte: stop (caller resyncs) */
            }
        }

        if (o + strlen(tok) + 1 < outsz) {
            size_t tl = strlen(tok);
            memcpy(out + o, tok, tl);
            o += tl;
            out[o] = '\0';
        }
        (void)numeric;

        if (!do_next && pos < len) {
            unsigned nx = b[pos];
            if (nx > OPERATOR_OFFSET && nx <= OPERATOR_LAST)
                do_next = 1;
        }
        if (!do_next && paren <= 0)
            break;
    }
    *value = numeric ? val : -1;
    return pos - start;
}

size_t gpl_read_text(const uint8_t *b, size_t len, size_t pos,
                         char *out, size_t outsz);
size_t gpl_read_text(const uint8_t *b, size_t len, size_t pos,
                         char *out, size_t outsz)
{
    return read_text(b, len, pos, out, outsz);
}

size_t gpl_encode_text(unsigned marker, const char *text, uint8_t *out,
                       size_t cap)
{
    size_t n = text ? strlen(text) : 0;
    size_t i, o = 0;

    if (!out || cap < 1)
        return 0;
    out[o++] = (uint8_t)marker;
    if (marker == 0x01) /* INTRODUCE: no payload */
        return 1;
    if (marker == 0x02) {
        if (o + n + 1 > cap)
            return 0;
        for (i = 0; i < n; i++) {
            unsigned char c = (unsigned char)text[i];
            out[o++] = (uint8_t)((c >> 2) | (c << 6));
        }
        out[o++] = 0xC0;
        return o;
    }
    if (marker == 0x05) {
        size_t bits = (n + 1) * 7; /* characters + 0x03 terminator */
        size_t bytes = (bits + 7) / 8;
        size_t bit = 0;
        if (n > 299 || o + bytes > cap)
            return 0;
        memset(out + o, 0, bytes);
        for (i = 0; i <= n; i++) {
            unsigned v = i < n ? (unsigned char)text[i] : 0x03;
            int k;
            for (k = 6; k >= 0; k--, bit++) {
                unsigned b = (v >> k) & 1u;
                out[o + bit / 8] |= (uint8_t)(b << (7 - (bit % 8)));
            }
        }
        return o + bytes;
    }
    return 0;
}

size_t gpl_disasm_insn(const uint8_t *b, size_t len, size_t pos,
                       long *branch_to, char *out, size_t outsz)
{
    unsigned op;
    int kind, np, i;
    size_t start = pos, o = 0;
    *branch_to = -1;
    if (pos >= len)
        return 0;
    op = b[pos];
    pos++;
    kind = gpl_param_kind(op);
    if (kind == GPL_P_CUSTOM) {
        /* not decodable: report and let the caller stop */
        snprintf(out, outsz, "%02x %s ; unknown", op,
                 gpl_opcode_name(op) ? gpl_opcode_name(op) : "??");
        return 1;
    }
    np = gpl_param_kind(op) == GPL_P_FIXED ? gpl_param_count(op) : 0;
    o = (size_t)snprintf(out, outsz, "%02x %s", op,
                         gpl_opcode_name(op) ? gpl_opcode_name(op) : "??");
    if (gpl_param_kind(op) == GPL_P_LOADVAR) {
        /* expression + datatype byte + (extended) var id */
        long val = -1;
        char txt2[160];
        unsigned raw, stripped, extended, datatype;
        size_t used = gpl_read_number(b, len, pos, &val, txt2, sizeof(txt2));
        if (used == 0)
            return 1;
        o += (size_t)snprintf(out + o, outsz - o, "  %s", txt2);
        pos += used;
        if (pos >= len)
            return (size_t)(pos - start);
        raw = b[pos];
        stripped = raw & 0x7F;
        extended = (stripped & EXTENDED_VAR) != 0;
        datatype = stripped & ~EXTENDED_VAR;
        pos++;
        if (datatype < 0x10) {
            const char *kind = (datatype >= 1 && datatype <= 14)
                                   ? VARNAMES[datatype - 1] : "?";
            unsigned id;
            id = pos < len ? b[pos] : 0;
            pos++;
            if (extended && pos < len) {
                id = id * 0x100 + b[pos];
                pos++;
            }
            o += (size_t)snprintf(out + o, outsz - o, ", %s[%u%s]", kind, id,
                                  extended ? "+" : "");
        }
        return (size_t)(pos - start);
    }
    if (gpl_param_kind(op) == GPL_P_LOG) {
        char sbuf[256];
        size_t used = gpl_read_text(b, len, pos, sbuf, sizeof(sbuf));
        if (used == 0)
            return 1;
        o += (size_t)snprintf(out + o, outsz - o, "  \"%s\"", sbuf);
        pos += used;
        return (size_t)(pos - start);
    }
    if (gpl_param_kind(op) != GPL_P_FIXED)
        return 1; /* MENU/SEARCH/SETRECORD: stop (documented limit) */
    for (i = 0; i < np; i++) {
        long val = -1;
        char txt[160];
        size_t used = gpl_read_number(b, len, pos, &val, txt, sizeof(txt));
        if (used == 0) {
            o += (size_t)snprintf(out + o, outsz - o, " ; param %d malformed",
                                  i);
            return pos - start;
        }
        o += (size_t)snprintf(out + o, outsz - o, "%s%s", i ? ", " : "  ", txt);
        if (i == 0 && (op == 0x12 || op == 0x13 || op == 0x3E || op == 0x3F ||
                       op == 0x63 || op == 0x64) &&
            val >= 0)
            *branch_to = val;
        pos += used;
    }
    (void)start;
    return pos - start;
}
