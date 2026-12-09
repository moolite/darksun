/* engine/gplast.h — GPL bytecode AST: decompile, edit, compile, s-expr I/O.
 *
 * The AST is deliberately close to the bytecode, not a source language:
 * a chunk is a flat list of instructions, each with expression trees for
 * its parameters. Every expression remembers the exact operand encoding
 * it was decoded from, so an unmodified program re-encodes byte-for-byte.
 * Instructions whose parameter shape does not parse keep their raw
 * bytes; the full GPLDATA corpus (217 chunks) decodes with none.
 *
 * Branch targets are stored as absolute byte offsets, as encoded by the
 * game, and the instruction `off` doubles as a label. Compiling with
 * gpl_ast_compile_reloc assigns new offsets in list order and rewrites
 * every branch operand whose value matches a label, so instructions can be
 * inserted or removed. Operands that do not match a label (data regions,
 * computed targets) are emitted unchanged.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#ifndef ENGINE_GPLAST_H
#define ENGINE_GPLAST_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "engine/arena.h"

typedef enum gpl_expr_kind {
    GPL_X_LIT,     /* numeric literal */
    GPL_X_VAR,     /* variable read: tag 1..14 (G/L view) */
    GPL_X_ACC,     /* accumulator operand (0x80) */
    GPL_X_BIN,     /* lhs OP rhs, left-associative */
    GPL_X_PAREN,   /* explicitly parenthesized expression */
    GPL_X_STRING,  /* 0x92 packed string (raw payload preserved) */
    GPL_X_RETVAL,  /* 0x8C + nested instruction */
    GPL_X_CALL,    /* 0xE2 + nested instruction + 0xE1: a function call whose
                    * arguments are the instruction's parameters */
    GPL_X_COMPLEX, /* 0xB1..0xBF structured access (raw preserved) */
    GPL_X_RAW      /* undecodable token bytes (raw preserved) */
} gpl_expr_kind;

/* Literal encoding (chosen by the original compiler; preserved verbatim). */
typedef enum gpl_enc {
    GPL_ENC_U14,   /* <0x80 + 1 byte, 0..0x7fff */
    GPL_ENC_IMM8,  /* 0x8f + signed byte */
    GPL_ENC_IMM16, /* 0x90 + big-endian signed word */
    GPL_ENC_IMM32, /* 0x8b + high word + low word */
    GPL_ENC_NAME   /* 0x91 + big-endian u16, value = -u16 */
} gpl_enc;

typedef struct gpl_insn gpl_insn;

typedef struct gpl_expr {
    gpl_expr_kind kind;
    /* GPL_X_LIT */
    long value;
    gpl_enc enc;
    /* GPL_X_VAR */
    unsigned tag, id;
    int ext;
    /* GPL_X_BIN */
    unsigned char op;
    struct gpl_expr *l, *r;
    /* GPL_X_PAREN */
    struct gpl_expr *e;
    /* GPL_X_RETVAL / GPL_X_CALL: the nested instruction */
    gpl_insn *insn;
    /* GPL_X_STRING / RETVAL / COMPLEX / RAW: exact token bytes */
    const uint8_t *raw;
    size_t raw_len;
    /* GPL_X_STRING: marker (1/2/5), decoded text (current) and the text
     * decoded from `raw`. When current != original, the compiler re-encodes
     * the payload; otherwise the raw bytes are emitted verbatim. */
    int marker;
    char *text;
    char *orig_text;
} gpl_expr;

struct gpl_insn {
    uint8_t op;
    const char *name;
    uint32_t off;  /* original byte offset in the chunk */
    int kind;      /* GPL_P_* */
    int nparams;
    gpl_expr *params[8];
    /* GPL_P_LOADVAR write side (datatype byte + var id) */
    int has_write;
    unsigned write_tag;
    unsigned write_id;
    int write_ext;
    int write_hi; /* original datatype byte had bit 7 set (ignored by the VM) */
    /* complex write (datatype byte >= 0x10): the verbatim datatype byte
     * and the record access the value goes to (engine/gplvm.c) */
    unsigned char write_dt;
    gpl_expr *write_cx;
    /* raw instruction bytes: present when the shape is not modelled */
    const uint8_t *raw;
    size_t raw_len;
    /* GPL_P_MENU: the label operands (params[1] keeps the exact tail).
     * Decoded so a label payload never re-enters the expression walker;
     * the compiler emits the tail bytes, these are for readers/editors. */
    gpl_expr *menu_label[24];
    int menu_count;
    /* GPL_P_LOG display text (raw bytes stay authoritative) */
    char *text;
};

typedef struct gpl_program {
    engine_arena *arena;
    gpl_insn *insns;
    int count;
    size_t length; /* original chunk length in bytes */
} gpl_program;

/* Decode a chunk into an AST. Never fails: undecodable regions become
 * 1-byte raw instructions, so the AST always covers every input byte. */
gpl_program *gpl_ast_decompile(engine_arena *arena, const uint8_t *code,
                               size_t len);

/* Encode an AST. Returns arena-owned bytes and their length, or NULL if a
 * literal does not fit its stored encoding. For an unmodified AST the
 * result is byte-identical to the input chunk. */
uint8_t *gpl_ast_compile(gpl_program *p, size_t *out_len);

/* Same, but relocate absolute branch targets: every instruction keeps its
 * `off` as a label, new offsets are assigned in list order, and each branch
 * operands whose value matches a label is rewritten to the new offset.
 * Enables inserting/removing instructions. Operands that don't match a
 * label (data regions, computed targets) are left untouched. */
uint8_t *gpl_ast_compile_reloc(gpl_program *p, size_t *out_len);

/* The AST serializes as Scheme-style s-expressions: compact, tree-shaped
 * and hand-editable (see tools/gplast.c and wiki/exe/subsystems.md). */
void gpl_ast_write_sexp(FILE *fp, const gpl_program *p);
gpl_program *gpl_ast_read_sexp(engine_arena *arena, const char *src,
                               size_t len);

/* BASIC-like listing: the structured opcode shapes (if/else/endif,
 * while/wend, goto/gosub, request, print, input) read as a script.
 * Presentation only — output cannot be compiled back; anything outside
 * the mapped shapes renders as one honest line per instruction. */
void gpl_ast_write_basic(FILE *fp, const gpl_program *p);

#endif
