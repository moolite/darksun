/* engine/gplvm.h — minimal GPL interpreter (M4).
 *
 * Scope: control flow (jump/local sub/global sub/local ret/global ret/
 * if/else/while/wend/endif/ifcompare/cmpend/orelse), accumulator ops
 * (load accum, load variable, compare, toggle), variable arithmetic
 * (inc/dec/times/divide/plus-equal/...), and a flag/bit store for
 * GF/LF/GB/LB/LW/LNUM/GNUM/GNAME/LNAME/LBIGNUM/GBIGNUM/GFLAG/LFLAG.
 * Game-effect opcodes (request, damage, fight, ...) are dispatched to
 * an optional callback and otherwise logged.
 *
 * Branch semantics per OpenDS §5a: branch params are absolute byte
 * offsets within the chunk. Entry points: offsets 0 and 1 plus every
 * local/global sub target. */
#ifndef ENGINE_GPLVM_H
#define ENGINE_GPLVM_H

#include "engine/arena.h"
#include "engine/gff.h"

typedef struct gpl_vm gpl_vm;

/* effects callback: invoked for game-side opcodes (0x22 request etc.).
 * name = mnemonic, opcode = byte, pc = instruction offset. Return 0 to
 * let the VM continue. */
typedef int (*gpl_vm_effect_fn)(void *ud, unsigned opcode, const char *name,
                                long pc);

gpl_vm *gpl_vm_create(engine_arena *arena, gff_file *gpldata);

/* Run chunk `chunk_id` from instruction offset `entry`. Returns 0 when
 * the program exits normally (exit gpl / global ret), -1 on error. */
int gpl_vm_run(gpl_vm *v, int32_t chunk_id, size_t entry);

/* Run raw bytecode directly (no GFF chunk needed; local/global subs
 * across chunks require gpl_vm_run with a GPLDATA-backed vm). */
int gpl_vm_run_code(gpl_vm *v, const uint8_t *code, size_t len,
                    size_t entry);

/* variable store accessors (kind = GPL var tag 1..14 minus non-vars) */
long gpl_vm_get(gpl_vm *v, const char *kind, unsigned id);
void gpl_vm_set(gpl_vm *v, const char *kind, unsigned id, long value);

void gpl_vm_set_effects(gpl_vm *v, void *ud, gpl_vm_effect_fn fn);
void gpl_vm_set_trace(gpl_vm *v, int enable);

#endif
