/* engine/gplhost.h — the engine-side API that GPL bytecode calls.
 *
 * The VM decodes operands; the host supplies game state and side effects.
 * Unless noted, a callback's return value is written to the accumulator for
 * value-producing opcodes (0x0F getstatus, 0x10 getlos, 0x1A nextto,
 * 0x34 getparty, 0x3D readorders, 0x41 setother, 0x49 setthing, 0x25 clone,
 * 0x80 getrange). Side-effect opcodes ignore the return value.
 *
 * Request codes are per-game: DS1 accepts 1..20, DS2 1..53 (dispatch tables
 * in wiki/exe/gpl-host-api.md). Names below cover the codes documented so
 * far; unknown codes should be ignored by hosts.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#ifndef ENGINE_GPLHOST_H
#define ENGINE_GPLHOST_H

#include <stddef.h>
#include <stdint.h>

/* Request (0x22) codes with evidence-backed meanings. DS1 bounds 1..20,
 * DS2 bounds 1..53; the same number can mean different things per game. */
enum {
    GPL_REQ_REST = 1,             /* DS1 1/4: rest; string-only, no screen */
    GPL_REQ_REST_QUIET = 4,       /* DS1: rest variant (0 argument) */
    GPL_REQ_ACTIVATE = 5,         /* DS1: toggle record bit 0x40, rest(0) */
    GPL_REQ_RANDOM_ENCOUNTER = 8, /* DS1: MONR encounter selection */
    GPL_REQ_SET_STATE = 9,        /* DS1: property write when object > 0 */
    GPL_REQ_PLACE = 17,           /* coordinate-place (coords << 4) */
    GPL_REQ_EFFECT = 6,           /* DS1: play effect P2 (0x3e8 when muted) */
    GPL_REQ_SPAWN = 7,            /* DS1: group object spawn */
    GPL_REQ_MUSIC_BRANCH = 16,    /* DS1: music branch (low byte of P2) */
    GPL_REQ_COMBAT_FLAG = 19,     /* DS1: set DGROUP 0x116a */
    GPL_REQ_ELEVATOR = 37,        /* DS2: elevator operate (3-case) */
    GPL_REQ_SEND = 39,            /* send/move to destination */
    GPL_REQ_QUANTITY = 49         /* set stack quantity */
};

typedef struct gpl_host {
    void *ud;
    /* 0x22 request: object is a resolved handle, args are P2/P3.
     * Return value becomes the accumulator. May be NULL. */
    long (*request)(void *ud, int code, int32_t object, long arg2, long arg3);

    /* Fallback for engine opcodes not implemented by the VM itself.
     * `params` holds the decoded fixed parameters (numeric expressions).
     * Return value is used for value-producing opcodes, ignored otherwise.
     * May be NULL (the VM then only reports the effect callback). */
    long (*service)(void *ud, unsigned opcode, const long *params,
                    int nparams);

    /* Typed value-producing query opcodes. These are conservative host
     * hooks: the VM writes the return value into the accumulator when one
     * is installed, and otherwise falls back to `service`. Semantics are
     * probable until the original engine's query routines are confirmed. */
    long (*get_status)(void *ud, long object);            /* 0x0F */
    long (*get_los)(void *ud, long object, long x, long y); /* 0x10 */
    long (*next_to)(void *ud, long a, long b);            /* 0x1A */
    long (*get_range)(void *ud, long a, long b);           /* 0x80 */

    /* 0x33 Search: target selector plus the raw qualifier/range tail.
     * Return value becomes the accumulator. May be NULL. */
    long (*search)(void *ud, long target, const uint8_t *tail,
                   size_t tail_len);

    /* 0x40 SetRecord: complex-access object/field chain + value.
     * Return value becomes the accumulator. May be NULL. */
    long (*setrecord)(void *ud, unsigned object, const uint8_t *fields,
                      int depth, long value);

    /* ---- typed request-arm operations (optional) ----
     * A host may implement these and use gpl_request_ds1/ds2 as its raw
     * request callback; this is the C reimplementation of the overlay arms.
     * Unimplemented operations fall back to `request`/`arm_unknown`. */
    long (*rest)(void *ud, int mode);                        /* DS1 1/4 */
    long (*activate)(void *ud, int32_t object);              /* DS1 5 */
    long (*set_state)(void *ud, int32_t object, long a2, long a3); /* 9 */
    long (*map_flag)(void *ud, long x, long y, unsigned mask,
                     int set);                               /* 10..13 */
    long (*place)(void *ud, int32_t object, long x, long y); /* 17, DS2 53 */
    long (*encounter)(void *ud, int32_t object, long a2, long a3); /* 8 */
    long (*apply)(void *ud, int code, int32_t object, long a2, long a3);
                                                    /* DS2 appliers */
    long (*elevator)(void *ud, int32_t object, long a2, long a3); /* DS2 37 */
    long (*send)(void *ud, int32_t object, long a2, long a3);     /* DS2 39 */
    long (*set_quantity)(void *ud, int32_t object, long a2, long a3);
                                                                  /* DS2 49 */
    long (*chunk_flag)(void *ud, int set, long a, long b);  /* DS2 31/32 */
    /* DS1 2/3/9 record property write (helpers file 0x800e4c/0x800eac): the
     * GPL handle wins over the object's OJFF sprite; `property` 0 also
     * resets the record bytes {4, 0x12, 0x13}. `mode` is OR-ed into the
     * update flags; bit 8 = P3 is a dword. Property 0x40 asks the engine to
     * re-place the object through its (possibly re-mapped) sprite. */
    long (*object_byte)(void *ud, int32_t object, long property, long value,
                        long mode);
    long (*effect)(void *ud, long id);                         /* DS1 6 */
    long (*music_branch)(void *ud, long branch);               /* DS1 16 */
    /* DS1 7 group spawn (helper file 0x80a11/0x80a2a) at (P2,P3). */
    long (*spawn)(void *ud, int32_t object, long x, long y);
    /* DS1 18 party apply: OR `a3` into the record bytes, add P2 to the
     * owner's +0x10 dword and subtract 1000 when `applied` is set. */
    long (*party_update)(void *ud, int32_t object, long a2, long a3,
                         int applied);
    long (*count_matching)(void *ud, long mask);               /* DS2 20 */
    long (*check)(void *ud, int32_t object, long a2, long a3); /* DS2 3/15 */
    /* DS1 5: helper 0x800cf - toggle record bit 0x40 of `object` (helper
     * 0x800cf) unless its sprite slot is the 0x8000 "unused" marker; the
     * arm discards the result and continues with the rest call. */
    long (*byte_rmw)(void *ud, int32_t object, int applied);
    /* DS1 3: helper 0x801bd - OR `a3` into every member of the group
     * [object] and return the largest (member counter + a2), i.e. a2 + the
     * largest member counter (0x270f/largest on an empty group). */
    long (*group_sum)(void *ud, int32_t object, long a2, long a3);
    /* DS1 20: helper 0x812e9 - count the party members of the group [object]
     * whose type byte is 2 and whose condition dword shares a bit with
     * `mask`. Mask 0 asks for the whole party of the group. */
    long (*count_members)(void *ud, int32_t object, long mask);
    /* DS1 14: return non-zero when the scene accepts the request (scene
     * mode word 0x3931:0x2b4 not 3/5 and the in-world marker at [bx+8]
     * not 0x71; fn_17ea1 (A) clears the mode-dispatch state). */
    long (*gate)(void *ud);
    long (*mode)(void *ud, long mode);                         /* DS1 15 */
    long (*get_global)(void *ud);                              /* DS2 21 */
    long (*get_state)(void *ud);                               /* DS2 50 */
    long (*query_record)(void *ud, int32_t object);            /* DS2 45 */
    long (*combat)(void *ud, int32_t object, long a2, long a3); /* DS2 6;
                                        * DS1 19: set word [0x116a] = 1 */
    long (*arm_unknown)(void *ud, int code, int32_t object, long a2,
                        long a3);
} gpl_host;

/* Reimplemented request arms. Use as gpl_host.request or call directly.
 * Unknown codes fall back to host->request, then host->arm_unknown, then 0. */
long gpl_request_ds1(gpl_host *host, int code, int32_t object, long a2,
                     long a3);
long gpl_request_ds2(gpl_host *host, int code, int32_t object, long a2,
                     long a3);

/* Human-readable name for a known request code ("request" if unnamed). */
const char *gpl_request_name(int code);

/* DS1 dispatcher table (engine/src/gpl/gplhost_ds1.c): 20 overlay-module
 * offsets, code 1 first, bytes verified at DSUN.EXE file 0x800a7. */
#define GPL_DS1_REQUEST_CODES 20
extern const uint16_t gpl_ds1_request_table[GPL_DS1_REQUEST_CODES];
extern const uint8_t gpl_ds1_request_epilogue[6];     /* file 0x800ae */
extern const uint8_t gpl_ds1_gmap_mask[4];            /* codes 10..13 */
/* Effect played instead of P2 while audio is off (file 0x80a06). */
#define GPL_DS1_EFFECT_MUTED 0x3e8
/* MONR encounter record layout (file 0x80c19/0x80c93): 0x2a bytes, region
 * id at dword 2, weight at dword 4, roll*2/weight clamped to 1..6. */
#define GPL_DS1_MONR_RECORD_BYTES 0x2a
#define GPL_DS1_MONR_REGION_FIELD 2
#define GPL_DS1_MONR_WEIGHT_FIELD 4
#define GPL_DS1_ENCOUNTER_MAX 6
/* End-of-group sentinel stored in the group tables. */
#define GPL_DS1_GROUP_END 0x270f
/* Place window (fn_82abe): 320x200 around the origin at DGROUP 0x1178. */
#define GPL_DS1_PLACE_WINDOW_W 0x140
#define GPL_DS1_PLACE_WINDOW_H 0xc8
extern const char gpl_ds1_rest_combat_msg[]; /* file 0x4ae84 */
extern const char gpl_ds1_rest_done_msg[];   /* file 0x4ae9d */

#endif
