/* engine/gpl.h — GPL bytecode reader/disassembler support (M4).
 *
 * Encoding per OpenDS gpl-bytecode.md + gpl-disasm (MIT), verified
 * against their DS1 hand-traces. Expression decoder ports libgff's
 * gpl_read_number. */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#ifndef ENGINE_GPL_H
#define ENGINE_GPL_H

#include "engine/gff.h"

/* Parameter spec kinds (subset we decode; CUSTOM = libgff-unknown). */
enum {
    GPL_P_NONE = 0,
    GPL_P_FIXED,
    GPL_P_LOADVAR,
    GPL_P_LOG,
    GPL_P_CUSTOM,
    GPL_P_MENU,
    GPL_P_SEARCH,
    GPL_P_SETRECORD
};

/* Number of expression parameters for `op`, or -1 for CUSTOM/unknown. */
int gpl_param_count(unsigned op);           /* -1 = custom */
int gpl_param_kind(unsigned op);            /* GPL_P_* */
const char *gpl_opcode_name(unsigned op);

/* Variable-view tag name (tag 1..14, e.g. "GFLG"), NULL out of range. */
const char *gpl_var_name(unsigned tag);

/* GPL expression tokens for one parameter. `value` is set when the
 * expression is a single numeric immediate (branch targets); -1 when
 * not. Returns bytes consumed (0 on failure). Text form (mnemonic-ish)
 * written to out/outsz. */
size_t gpl_read_number(const uint8_t *b, size_t len, size_t pos,
                       long *value, char *out, size_t outsz);

/* Decode one 0x92 packed-string payload located at `pos` (the marker
 * byte follows the 0x92 token). Returns bytes consumed, 0 on failure. */
size_t gpl_read_text(const uint8_t *b, size_t len, size_t pos,
                     char *out, size_t outsz);

/* Encode a packed-string payload (marker included) for sub-types 1
 * (INTRODUCE, no payload), 2 (uncompressed/rotated, 0xC0 terminator) and
 * 5 (7-bit packed, 0x03 terminator). Returns bytes written, 0 on error
 * (unsupported marker, too long, or out of space). */
size_t gpl_encode_text(unsigned marker, const char *text, uint8_t *out,
                       size_t cap);

/* Disassemble one instruction at `pos`. Fills mnemonic text into out
 * (offset/opcode prefix printed by caller), returns bytes consumed,
 * 0 if the opcode is CUSTOM/unknown (disassembly should stop), -1 on
 * malformed input. Branch target (absolute byte offset) returned via
 * *branch_to when the opcode branches (else -1). */
size_t gpl_disasm_insn(const uint8_t *b, size_t len, size_t pos,
                       long *branch_to, char *out, size_t outsz);

#endif
