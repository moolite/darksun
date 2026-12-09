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
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#ifndef ENGINE_GPLVM_H
#define ENGINE_GPLVM_H

#include "engine/arena.h"
#include "engine/gff.h"
#include "engine/gplhost.h"

typedef struct gpl_vm gpl_vm;

/* effects callback: invoked for game-side opcodes (0x22 request etc.).
 * name = mnemonic, opcode = byte, pc = instruction offset. Return 0 to
 * let the VM continue. */
typedef int (*gpl_vm_effect_fn)(void *ud, unsigned opcode, const char *name,
                                long pc);

/* Text callback: invoked for print string (0x4F), print number (0x50),
 * printnl (0x51), LOG (0x2C) and the menu title (0x48) with the decoded
 * string. `style` is the print style operand the script supplied (0 for the
 * opcodes that take none): the scripts use it to tell speakers and formats
 * apart (the arena intro uses 98 for the narrator and 115 for the announcer).
 * Return 0 to continue. */
typedef int (*gpl_vm_text_fn)(void *ud, unsigned opcode, long style,
                              const char *text, long pc);

/* Complex-variable field resolver (0xB1/0xBF operands). `fields` points at
 * `depth` field ids; return the field value (0 when unresolved). The
 * concrete field numbering is built at runtime by the original engine. */
typedef long (*gpl_vm_field_fn)(void *ud, unsigned obj_name,
                                const uint8_t *fields, int depth, long pc);

/* String-field counterpart used when a complex operand appears where text is
 * expected (print fragments, string copies): return the field's text, or ""
 * when unresolved. Field 0x13 is the object name. */
typedef const char *(*gpl_vm_strfield_fn)(void *ud, unsigned obj_name,
                                          const uint8_t *fields, int depth,
                                          long pc);

/* Menu (0x48) chooser: labels[0..n) are decoded; return the chosen entry
 * index (0..n-1), -1 to fall through without a jump, or
 * GPL_VM_MENU_SUSPEND to stop the run until gpl_vm_supply_menu(). */
#define GPL_VM_MENU_SUSPEND (-2)
typedef int (*gpl_vm_menu_fn)(void *ud, const char *title,
                              const char *const *labels, int n, long pc);

/* Input service for InputString/InputNumber/InputMoney (0x42..0x44).
 * Return 1 and fill `out` when input was supplied, 0 to leave the sink
 * unchanged. opcode tells the caller which prompt/number type is wanted. */
typedef int (*gpl_vm_input_fn)(void *ud, unsigned opcode, char *out,
                               size_t cap, long pc);

/* Picture service for showpic (0x54) / clearpic (0x2A). `picture` is the
 * decoded card id, or -1 to clear the shown picture. */
typedef void (*gpl_vm_picture_fn)(void *ud, int32_t picture, long pc);

/* Fight (0x35): the script hands control to the combat engine. The callback
 * runs the fight synchronously (the chunk resumes right after it), e.g. the
 * app's native combat sim. `a` and `b` are the VM accumulator and the
 * instruction offset for logging. Without a callback the opcode falls back
 * to the host service (gpl_world records in_combat). */
typedef void (*gpl_vm_fight_fn)(void *ud, long pc);

/* Dialogue gate: the immediate-mode beat between the VM and the band. Called
 * after a dialogue print whose flush filled the visible page
 * (GPL_GATE_TEXT: the "more" state) and after showpic (GPL_GATE_SPEECH: the
 * previous speech is still up and awaits dismissal). Return 1 to stop the
 * run — gpl_vm_supply_page resumes it once the reader advanced. Return 0 to
 * let the script continue (headless drivers never gate). */
#define GPL_GATE_TEXT 1
#define GPL_GATE_SPEECH 2
#define GPL_GATE_END 3
#define GPL_GATE_CONTINUE 4
typedef int (*gpl_vm_gate_fn)(void *ud, unsigned reason, long pc);

/* getyn (0x38): a yes/no question. Return 1 for yes, 0 for no, or -1 to
 * suspend the run; the answer then arrives through gpl_vm_supply_yn, which
 * writes it to the accumulator and resumes after the instruction. The
 * accumulator result is probable, not confirmed (see wiki/exe/subsystems.md). */
typedef int (*gpl_vm_yn_fn)(void *ud, long pc);

/* Media service for sound (0x5D), tport (0x5E) and music (0x5F): the raw
 * decoded fixed parameters (ids for sound/music, destination for tport). */
typedef void (*gpl_vm_media_fn)(void *ud, unsigned opcode, const long *params,
                                int nparams, long pc);

gpl_vm *gpl_vm_create(engine_arena *arena, gff_file *gpldata);

/* Run chunk `chunk_id` from instruction offset `entry`. Returns 0 when
 * the program exits normally (exit gpl / global ret), 1 when the program
 * suspended on getyn (see gpl_vm_supply_yn), -1 on error. */
int gpl_vm_run(gpl_vm *v, int32_t chunk_id, size_t entry);
int gpl_vm_run_master(gpl_vm *v, int32_t region_number);

/* Run raw bytecode directly (no GFF chunk needed; local/global subs
 * across chunks require gpl_vm_run with a GPLDATA-backed vm). */
int gpl_vm_run_code(gpl_vm *v, const uint8_t *code, size_t len,
                    size_t entry);

/* variable store accessors (kind = GPL var tag 1..14 minus non-vars) */
long gpl_vm_get(gpl_vm *v, const char *kind, unsigned id);
void gpl_vm_set(gpl_vm *v, const char *kind, unsigned id, long value);

/* String variables (LSTR/GSTR kinds). get returns "" when unset. */
const char *gpl_vm_get_str(gpl_vm *v, const char *kind, unsigned id);
void gpl_vm_set_str(gpl_vm *v, const char *kind, unsigned id,
                    const char *value);

void gpl_vm_set_effects(gpl_vm *v, void *ud, gpl_vm_effect_fn fn);
void gpl_vm_set_text(gpl_vm *v, void *ud, gpl_vm_text_fn fn);
void gpl_vm_set_fields(gpl_vm *v, void *ud, gpl_vm_field_fn fn);
void gpl_vm_set_strfields(gpl_vm *v, void *ud, gpl_vm_strfield_fn fn);
void gpl_vm_set_menu(gpl_vm *v, void *ud, gpl_vm_menu_fn fn);
void gpl_vm_set_input(gpl_vm *v, void *ud, gpl_vm_input_fn fn);
void gpl_vm_set_picture(gpl_vm *v, void *ud, gpl_vm_picture_fn fn);
void gpl_vm_set_media(gpl_vm *v, void *ud, gpl_vm_media_fn fn);
void gpl_vm_set_yn(gpl_vm *v, void *ud, gpl_vm_yn_fn fn);
void gpl_vm_set_fight(gpl_vm *v, void *ud, gpl_vm_fight_fn fn);
void gpl_vm_set_gate(gpl_vm *v, void *ud, gpl_vm_gate_fn fn);

/* Suspended on getyn? gpl_vm_supply_yn writes the answer to the accumulator
 * and resumes after the getyn; it fails (-1) when nothing is suspended. The
 * code the VM was running must still be valid (the GFF buffer for
 * gpl_vm_run, the caller's bytes for gpl_vm_run_code). */
int gpl_vm_suspended(const gpl_vm *v);
int gpl_vm_supply_yn(gpl_vm *v, int answer);
/* Suspended on the dialogue gate ("more" or an undismissed speech)?
 * gpl_ui_console_advance turns the page and resumes through
 * gpl_vm_supply_page. */
int gpl_vm_page_pending(const gpl_vm *v);
int gpl_vm_supply_page(gpl_vm *v);

/* Resume a run suspended by Menu (0x48). `pick` is the chosen entry index,
 * or -1 to cancel and continue after the menu block. Returns the run result
 * (0 exit, 1 suspended again, -1 error). */
int gpl_vm_supply_menu(gpl_vm *v, int pick);

/* wait (0x62): the script hands the pass to the operand object's AI/order
 * and yields. The original decrements a pass counter and calls the AI once
 * it goes negative (a schedule delay, not a UI pause); the corpus operands
 * are object handles (GNAM[38], -12, 3738, ...). gpl_vm_tick_wait runs once
 * per fixed world tick and resumes when the object's order clears (one pass
 * minimum, 600 ticks cap); gpl_vm_wait_ticks reports elapsed ticks. */
int gpl_vm_wait_pending(const gpl_vm *v);
long gpl_vm_wait_ticks(const gpl_vm *v);
/* One engine tick. Returns 0 when the script ran to completion, 1 while the
 * wait is still pending or the script suspended again, -1 when not waiting. */
int gpl_vm_tick_wait(gpl_vm *v);

/* Host-driven suspension: a request/service callback may ask the VM to stop
 * after the current instruction, then resume it with a result value. */
void gpl_vm_request_suspend(gpl_vm *v);
int gpl_vm_host_suspend_pending(const gpl_vm *v);
int gpl_vm_supply_host(gpl_vm *v, long result);

/* Deferred input. When input_fn returns 0 for InputString/Number/Money the
 * VM stops and remembers the destination sink; gpl_vm_supply_input writes it
 * once the UI has the value and resumes the run. Returns 1 when a sink is
 * waiting, and 0 from supply, or -1 when nothing is pending. */
int gpl_vm_input_pending(const gpl_vm *v);
int gpl_vm_supply_input(gpl_vm *v, const char *text);

/* Engine services (request, query/write, value-producing opcodes). */
void gpl_vm_set_host(gpl_vm *v, const gpl_host *host);
void gpl_vm_set_trace(gpl_vm *v, int enable);

/* Current accumulator (the GPL result channel). */
int32_t gpl_vm_accum(const gpl_vm *v);

/* Game clock in seconds (0x30 passtime adds N*60). */
uint32_t gpl_vm_clock(const gpl_vm *v);

/* Execution guard: run_code/run return -1 once `max` instructions have
 * executed (0 disables the limit). gpl_vm_steps reports the count. */
void gpl_vm_set_step_limit(gpl_vm *v, long max);
long gpl_vm_steps(const gpl_vm *v);
/* Current instruction pointer (0 before the first run). */
long gpl_vm_pc(const gpl_vm *v);

/* --- triggers (region MAS master script) --- */

typedef struct gpl_trigger {
    unsigned kind;      /* GPL opcode: 0x65 attack, 0x66 look, 0x68/69
                         * move/door tile, 0x6A/6B move/door box,
                         * 0x6C pickup, 0x6D use, 0x6E talkto,
                         * 0x6F noorders, 0x70 usewith, 0x1B/0x1C inlos */
    int32_t object;     /* object handle (negative NAME), -1 for area */
    int x, y, w, h;     /* area coords (tile/box); 0 for entity triggers */
    int32_t chunk;      /* GPL chunk to run */
    size_t entry;       /* handler offset within the chunk */
    int32_t aux;        /* extra operand (flag/radius/second object) */
    int fired;          /* one-shot latch for inlos/notinlos dispatch */
} gpl_trigger;

/* Walk a MAS master script and collect trigger registrations.
 * region_number selects the region the triggers belong to.
 * Returns the number of triggers, -1 on malformed input. */
int gpl_vm_register_triggers(gpl_vm *v, const uint8_t *mas, size_t len,
                             int region_number);

int gpl_vm_trigger_reset(gpl_vm *v, int keep);
int gpl_vm_trigger_count(const gpl_vm *v);
const gpl_trigger *gpl_vm_trigger_at(const gpl_vm *v, int i);
/* Mark a trigger as fired (the app's one-shot dispatch latch; triggers are
 * never removed, so indices stay valid). */
void gpl_vm_trigger_fire(gpl_vm *v, int i);
/* Register a trigger at runtime (the trigger-defining statement opcodes
 * 0x65/0x66/0x6C/0x6D/0x6E/0x6F/0x70/0x1B/0x1C and the area forms). `vals`
 * holds the evaluated operands in the statement's order. Returns the new
 * trigger's index, or -1 when the table is full. */
int gpl_vm_trigger_register(gpl_vm *v, unsigned op, const long *vals);

/* Find an area (tile/box) trigger covering tile (x, y). Returns the
 * trigger or NULL. */
const gpl_trigger *gpl_vm_find_tile_trigger(const gpl_vm *v, int x, int y);

/* Find the trigger for an entity event on `object`: kind is the event opcode
 * (0x65 attack, 0x66 look, 0x6C pickup, 0x6D use, 0x6E talkto, 0x6F noorders,
 * 0x70 usewith). Returns NULL when nothing is registered. */
const gpl_trigger *gpl_vm_find_object_trigger(const gpl_vm *v, unsigned kind,
                                              int32_t object);

/* Find an area trigger of one kind covering tile (x, y): 0x68 move tile,
 * 0x69 door tile, 0x6A move box, 0x6B door box. Returns NULL otherwise. */
const gpl_trigger *gpl_vm_find_area_trigger(const gpl_vm *v, unsigned kind,
                                            int x, int y);

#endif
