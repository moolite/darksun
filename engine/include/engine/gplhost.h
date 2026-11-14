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
#ifndef ENGINE_GPLHOST_H
#define ENGINE_GPLHOST_H

#include <stddef.h>
#include <stdint.h>

/* Request (0x22) codes with evidence-backed meanings. DS1 bounds 1..20,
 * DS2 bounds 1..53; the same number can mean different things per game. */
enum {
    GPL_REQ_REST = 1,             /* DS1 1/4: rest; string-only, no screen */
    GPL_REQ_REST_QUIET = 4,       /* DS1: rest variant (0 argument) */
    GPL_REQ_ACTIVATE = 5,         /* activate/open gate, start fans */
    GPL_REQ_RANDOM_ENCOUNTER = 8, /* DS1: MONR encounter selection */
    GPL_REQ_SET_STATE = 9,        /* set object state/parameter */
    GPL_REQ_PLACE = 17,           /* coordinate-place (coords << 4) */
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
    long (*object_byte)(void *ud, int32_t object, long value, long flag);
                                                               /* DS1 2 */
    long (*effect)(void *ud, long id);                         /* DS1 6 */
    long (*music_branch)(void *ud, long branch);               /* DS1 16 */
    long (*spawn)(void *ud, int32_t object, long x, long y);   /* DS1 7 */
    long (*party_update)(void *ud, int32_t object, long mode); /* DS1 18 */
    long (*count_matching)(void *ud, long mask);               /* DS1 20 */
    long (*check)(void *ud, int32_t object, long a2, long a3); /* 3/15 */
    long (*get_global)(void *ud);                              /* DS2 21 */
    long (*get_state)(void *ud);                               /* DS2 50 */
    long (*query_record)(void *ud, int32_t object);            /* DS2 45 */
    long (*combat)(void *ud, int32_t object, long a2, long a3); /* DS2 6 */
    long (*interaction_mode)(void *ud, int mode);              /* DS1 15 */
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

#endif
