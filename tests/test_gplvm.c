/* test_gplvm.c — synthetic GPL programs through the interpreter.
 * Exercises: load accum, load variable, if/else nesting, variable
 * arithmetic, compare chains, while/wend, value ops, retval, expression
 * operand coverage (acc/imm16/string/complex) and LOG text decoding. */
#include "engine/gpl.h"
#include "engine/gplast.h"
#include "engine/gplvm.h"
#include "engine/gplworld.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static char last_text[128];
static unsigned last_op;
static int effect_count;

static int on_text(void *ud, unsigned opcode, long style, const char *text,
                    long pc)
{
    (void)ud;
    (void)pc;
    last_op = opcode;
    snprintf(last_text, sizeof(last_text), "%s", text);
    return 0;
}

static int on_effect(void *ud, unsigned opcode, const char *name, long pc)
{
    (void)ud;
    (void)opcode;
    (void)name;
    (void)pc;
    effect_count++;
    return 0;
}

static long on_field(void *ud, unsigned obj_name, const uint8_t *fields,
                     int depth, long pc)
{
    (void)ud;
    (void)pc;
    if (obj_name == 0x8025 && depth == 2 && fields[0] == 4 && fields[1] == 7)
        return 123;
    return 0;
}

static const char *on_strfield(void *ud, unsigned obj_name,
                               const uint8_t *fields, int depth, long pc)
{
    (void)ud;
    (void)pc;
    if (obj_name == 0x8025 && depth == 1 && fields[0] == 0x13)
        return "Templar";
    return "";
}

static int pick_second(void *ud, const char *title, const char *const *labels,
                       int n, long pc)
{
    (void)ud;
    (void)title;
    (void)labels;
    (void)pc;
    return n > 1 ? 1 : -1;
}

static int yn_answer = 1;
static int yn_calls;

static int on_yn(void *ud, long pc)
{
    (void)ud;
    (void)pc;
    yn_calls++;
    return yn_answer;
}

static long wait_order;

static long wait_order_service(void *ud, unsigned opcode, const long *params,
                               int nparams)
{
    (void)ud;
    if (opcode == 0x3D && nparams >= 1 && params[0] == 3738)
        return wait_order;
    return 0;
}

static int on_input(void *ud, unsigned opcode, char *out, size_t cap,
                    long pc)
{
    (void)ud;
    (void)pc;
    snprintf(out, cap, "%s", opcode == 0x42 ? "Bob" : "42");
    return 1;
}

static gpl_vm *suspend_vm;
static int suspend_calls;

static long suspend_request(void *ud, int code, int32_t object, long a2,
                            long a3)
{
    (void)ud;
    (void)code;
    (void)object;
    (void)a2;
    (void)a3;
    suspend_calls++;
    gpl_vm_request_suspend(suspend_vm);
    return 0;
}

static int host_requests, host_services, host_searches, host_records;
static int last_req_code;
static int32_t last_req_obj;
static long last_req_a2, last_req_a3;
static int first_req_code;
static int32_t first_req_obj;
static long first_req_a2, first_req_a3;

static int t_rest_mode, t_activate, t_state, t_place, t_apply, t_chunk;
static int t_elevator, t_send, t_quantity, t_fallback;
static long t_x, t_y, t_mask, t_set;
static int32_t t_obj;

static long t_rest(void *ud, int mode)
{
    (void)ud;
    t_rest_mode = mode;
    return 1;
}
static long t_activate_fn(void *ud, int32_t obj)
{
    (void)ud;
    t_activate = 1;
    t_obj = obj;
    return 1;
}
static long t_set_state(void *ud, int32_t obj, long a2, long a3)
{
    (void)ud;
    t_state = 1;
    t_obj = obj;
    t_x = a2;
    t_y = a3;
    return 1;
}
static long t_map_flag(void *ud, long x, long y, unsigned mask, int set)
{
    (void)ud;
    t_x = x;
    t_y = y;
    t_mask = mask;
    t_set = set;
    return 1;
}
static long t_place_fn(void *ud, int32_t obj, long x, long y)
{
    (void)ud;
    t_place = 1;
    t_obj = obj;
    t_x = x;
    t_y = y;
    return 1;
}
static long t_apply_fn(void *ud, int code, int32_t obj, long a2, long a3)
{
    (void)ud;
    (void)obj;
    (void)a3;
    t_apply = code;
    t_x = a2;
    return 1;
}
static long t_chunk_flag(void *ud, int set, long a, long b)
{
    (void)ud;
    (void)b;
    t_chunk = set;
    t_x = a;
    return 1;
}
static long t_elevator_fn(void *ud, int32_t obj, long a2, long a3)
{
    (void)ud;
    (void)obj;
    (void)a3;
    t_elevator = 1;
    t_x = a2;
    return 1;
}
static long t_send_fn(void *ud, int32_t obj, long a2, long a3)
{
    (void)ud;
    (void)obj;
    t_send = 1;
    t_x = a2;
    t_y = a3;
    return 1;
}
static long t_quantity_fn(void *ud, int32_t obj, long a2, long a3)
{
    (void)ud;
    (void)obj;
    t_quantity = 1;
    t_x = a2;
    t_y = a3;
    return 1;
}
static long t_fallback_fn(void *ud, int code, int32_t obj, long a2, long a3)
{
    (void)ud;
    (void)obj;
    (void)a2;
    (void)a3;
    t_fallback = code;
    return 88;
}

static long t_object_byte(void *ud, int32_t obj, long prop, long value,
                          long mode)
{
    (void)ud;
    t_apply = 2;
    t_obj = obj;
    t_x = prop;
    t_y = value;
    t_mask = mode;
    return 1;
}
static long t_byte_rmw(void *ud, int32_t obj, int applied)
{
    (void)ud;
    t_obj = obj;
    t_mask = applied;
    return 1;
}
static long t_group_sum_fn(void *ud, int32_t obj, long a2, long a3)
{
    (void)ud;
    (void)obj;
    (void)a3;
    return a2 + 3; /* oracle: a2 + the largest member counter */
}
static long t_count_members_fn(void *ud, int32_t obj, long mask)
{
    (void)ud;
    (void)obj;
    (void)mask; /* mask 0 asks for the whole party of the group */
    return 3;
}
static long t_party_update_fn(void *ud, int32_t obj, long a2, long a3,
                              int applied)
{
    (void)ud;
    (void)obj;
    (void)a2;
    (void)a3;
    (void)applied;
    return 1;
}
static long t_gate_fn(void *ud)
{
    (void)ud;
    return 1;
}
static long t_effect_fn(void *ud, long id)
{
    (void)ud;
    t_apply = 6;
    t_x = id;
    return 1;
}
static long t_music_branch(void *ud, long branch)
{
    (void)ud;
    t_apply = 16;
    t_x = branch;
    return 1;
}
static long t_spawn_fn(void *ud, int32_t obj, long x, long y)
{
    (void)ud;
    t_apply = 7;
    t_obj = obj;
    t_x = x;
    t_y = y;
    return 1;
}
static long t_count_fn(void *ud, long mask)
{
    (void)ud;
    t_apply = 20;
    t_x = mask;
    return 3;
}
static long t_check_fn(void *ud, int32_t obj, long a2, long a3)
{
    (void)ud;
    (void)a3;
    t_apply = 3;
    t_obj = obj;
    t_x = a2;
    return 1;
}
static long t_encounter_fn(void *ud, int32_t obj, long a2, long a3)
{
    (void)ud;
    (void)a3;
    t_apply = 8;
    t_obj = obj;
    t_x = a2;
    return 1;
}
static long t_combat_fn(void *ud, int32_t obj, long a2, long a3)
{
    (void)ud;
    (void)a3;
    t_apply = 19;
    t_obj = obj;
    t_x = a2;
    return 1;
}
static long t_get_global(void *ud)
{
    (void)ud;
    t_apply = 21;
    return 44;
}
static long t_get_state(void *ud)
{
    (void)ud;
    t_apply = 50;
    return 2;
}
static long t_query_record(void *ud, int32_t object)
{
    (void)ud;
    t_apply = 45;
    t_obj = object;
    return 1;
}
static long t_mode_fn(void *ud, long mode)
{
    (void)ud;
    t_apply = 15;
    t_x = mode;
    return 1;
}

static long host_request(void *ud, int code, int32_t object, long a2, long a3)
{
    (void)ud;
    host_requests++;
    if (host_requests == 1) {
        first_req_code = code;
        first_req_obj = object;
        first_req_a2 = a2;
        first_req_a3 = a3;
    }
    last_req_code = code;
    last_req_obj = object;
    last_req_a2 = a2;
    last_req_a3 = a3;
    return 55;
}

static long host_service(void *ud, unsigned opcode, const long *params,
                         int nparams)
{
    (void)ud;
    (void)params;
    (void)nparams;
    host_services++;
    if (opcode == 0x0f)
        return 77;
    if (opcode == 0x1a)
        return 1;
    return 0;
}

static long host_search(void *ud, long target, const uint8_t *tail,
                        size_t tail_len)
{
    (void)ud;
    (void)tail;
    (void)tail_len;
    host_searches++;
    return target == 5 ? 9 : 0;
}

static long host_setrecord(void *ud, unsigned object, const uint8_t *fields,
                           int depth, long value)
{
    (void)ud;
    (void)value;
    host_records++;
    if (object == 0x8025 && depth == 2 && fields[0] == 4 && fields[1] == 7)
        return 2;
    return 0;
}

static long host_get_status(void *ud, long object)
{
    (void)ud;
    return object + 1;
}

static long host_get_los(void *ud, long object, long x, long y)
{
    (void)ud;
    return object == 1 && x == 2 && y == 3;
}

static long host_next_to(void *ud, long a, long b)
{
    (void)ud;
    return a == 2 && b == 3;
}

static long host_get_range(void *ud, long a, long b)
{
    (void)ud;
    return b - a;
}

static void test_fight_cb(void *ud, long pc)
{
    (void)pc;
    (*(int *)ud)++;
}

static int test_gate_holds; /* the synthetic dialogue gate holds N times */

static int test_gate_cb(void *ud, unsigned reason, long pc)
{
    (void)ud;
    (void)pc;
    if (reason != GPL_GATE_TEXT)
        return 0;
    if (test_gate_holds > 0) {
        test_gate_holds--;
        return 1;
    }
    return 0;
}

int main(void)
{
    engine_arena *a = engine_arena_create(4 * 1024 * 1024);
    gpl_vm *v = gpl_vm_create(a, NULL);
    assert(v);

    /* --- basic arithmetic + if --- */
    {
        /* chunk: [0] global ret placeholder, then the program at entry 1 */
        uint8_t code[] = {
            0x19,                         /* [0] global ret (unused) */
            0x18, 0x00, 0x05,             /* 1: load accum 5 */
            0x16, 0x00, 0x0d, 0x8d, 0x0d, /* 4: GFLG[13] = 13 */
            0x3e, 0x00, 0x16,             /* 9: if accum false -> 0x16 */
            0x7a, 0x82, 0x03, 0x00, 0x07, /* 12: LNUM[3] += 7 */
            0x7a, 0x82, 0x04, 0x00, 0x03, /* 17: LNUM[4] += 3 */
            0x00,                         /* 22: exit gpl */
        };
        gpl_vm_set(v, "GFLG", 13, 1);
        assert(gpl_vm_get(v, "GFLG", 13) == 1);
        assert(gpl_vm_run_code(v, code, sizeof(code), 1) == 0);
        assert(gpl_vm_get(v, "LNUM", 3) == 7);
        assert(gpl_vm_get(v, "LNUM", 4) == 3);
        assert(gpl_vm_get(v, "GFLG", 13) == 1);
    }

    /* --- GNAM engine cells: state, object registers, time, money --- */
    {
        gpl_vm_set(v, "GNAM", 33, 17);
        gpl_vm_set(v, "GNAM", 37, -2059);
        gpl_vm_set(v, "GNAM", 41, 1234);
        gpl_vm_set(v, "GNAM", 42, 99);
        gpl_vm_set(v, "GNAM", 43, -30101);
        assert(gpl_vm_get(v, "GNAM", 33) == 17);
        assert(gpl_vm_get(v, "GNAM", 37) == -2059);
        assert(gpl_vm_get(v, "GNAM", 41) == 1234);
        assert(gpl_vm_get(v, "GNAM", 42) == 99);
        assert(gpl_vm_get(v, "GNAM", 43) == -30101);
        gpl_vm_set(v, "GNAM", 41, 0);
        gpl_vm_set(v, "GNAM", 42, 0);
    }

    /* --- host suspension: a request can pause and then resume the run --- */
    {
        gpl_host host;
        uint8_t code[] = {0x19, 0x22, 0x8f, 14, 0x8f, 0, 0x8f, 0,
                          0x8f, 0, 0x31};
        memset(&host, 0, sizeof(host));
        host.request = suspend_request;
        gpl_vm_set_host(v, &host);
        suspend_vm = v;
        suspend_calls = 0;
        assert(gpl_vm_run_code(v, code, sizeof(code), 1) == 1);
        assert(suspend_calls == 1);
        assert(gpl_vm_host_suspend_pending(v));
        assert(gpl_vm_supply_host(v, 7) == 0);
        assert(!gpl_vm_suspended(v));
        assert(gpl_vm_accum(v) == 7);
        gpl_vm_set_host(v, NULL);
    }

    /* --- load variable: datatype byte without a variable kind --- */
    {
        uint8_t bare[] = {0x19, 0x16, 0x8f, 0x09, 0x00, 0x31};
        uint8_t typed[] = {0x19, 0x16, 0x8f, 0x01, 0x86, 0x03, 0x31};
        uint8_t cut[] = {0x19, 0x16, 0x8f};

        assert(gpl_vm_run_code(v, bare, sizeof(bare), 1) == 0);
        assert(gpl_vm_accum(v) == 9);

        gpl_vm_set(v, "GNUM", 3, 42);
        assert(gpl_vm_run_code(v, typed, sizeof(typed), 1) == 0);
        assert(gpl_vm_accum(v) == 1);
        assert(gpl_vm_get(v, "GNUM", 3) == 1);

        /* a truncated operand fails the run instead of advancing one byte */
        assert(gpl_vm_run_code(v, cut, sizeof(cut), 1) == -1);
    }

    /* --- if/else nesting (gpl-vm.md §4) --- */
    {
        uint8_t code[] = {
            0x19,                          /* [0] global ret */
            0x18, 0x8f, 0x01,              /* 1: accum = 1 (true) */
            0x3e, 0x00, 0x0c,              /* 4: if false -> 12 (else) */
            0x7a, 0x82, 0x03, 0x00, 0x07,  /* 7: LNUM[3] += 7 */
            0x3f, 0x00, 0x14,              /* 12: else -> 20 (endif) */
            0x7a, 0x82, 0x04, 0x00, 0x03,  /* 15: LNUM[4] += 3 */
            0x67,                          /* 20: endif */
            0x00,                          /* 21: exit gpl */
        };
        gpl_vm_set(v, "LNUM", 3, 0);
        gpl_vm_set(v, "LNUM", 4, 0);
        assert(gpl_vm_run_code(v, code, sizeof(code), 1) == 0);
        assert(gpl_vm_get(v, "LNUM", 3) == 7); /* true branch */
        assert(gpl_vm_get(v, "LNUM", 4) == 0); /* else skipped */

        code[3] = 0x00; /* accum = 0 (false) */
        gpl_vm_set(v, "LNUM", 3, 0);
        gpl_vm_set(v, "LNUM", 4, 0);
        assert(gpl_vm_run_code(v, code, sizeof(code), 1) == 0);
        assert(gpl_vm_get(v, "LNUM", 3) == 0);
        assert(gpl_vm_get(v, "LNUM", 4) == 3); /* else taken */
    }

    /* --- compare chain: compare / ifcompare / orelse / cmpend --- */
    {
        uint8_t code[] = {
            0x19,                          /* [0] global ret */
            0x17, 0x8f, 0x02,              /* 1: compare 2 */
            0x27, 0x8f, 0x02, 0x00, 0x0e,  /* 4: ifcompare 2 -> 14 */
            0x7a, 0x82, 0x03, 0x00, 0x07,  /* 9: match body: LNUM[3] += 7 */
            0x29, 0x00, 0x16,              /* 14: orelse -> 22 (cmpend) */
            0x7a, 0x82, 0x04, 0x00, 0x03,  /* 17: other case: LNUM[4] += 3 */
            0x61,                          /* 22: cmpend */
            0x00,                          /* 23: exit gpl */
        };
        gpl_vm_set(v, "LNUM", 3, 0);
        gpl_vm_set(v, "LNUM", 4, 0);
        assert(gpl_vm_run_code(v, code, sizeof(code), 1) == 0);
        assert(gpl_vm_get(v, "LNUM", 3) == 7);
        assert(gpl_vm_get(v, "LNUM", 4) == 0);
    }

    /* --- while: jump past the body when accum is false --- */
    {
        uint8_t code[] = {
            0x19,                         /* [0] global ret */
            0x18, 0x8f, 0x00,             /* 1: accum = 0 */
            0x63, 0x00, 0x0c,             /* 4: while false -> 12 */
            0x7a, 0x82, 0x03, 0x00, 0x07, /* 7: body (must be skipped) */
            0x00,                         /* 12: exit gpl */
        };
        gpl_vm_set(v, "LNUM", 3, 0);
        assert(gpl_vm_run_code(v, code, sizeof(code), 1) == 0);
        assert(gpl_vm_get(v, "LNUM", 3) == 0);
    }

    /* --- wend is an unconditional jump to its operand --- */
    {
        uint8_t code[] = {
            0x19,          /* [0] global ret */
            0x64, 0x00, 0x05, /* 1: wend -> 5 */
            0x00,          /* 4: skipped exit */
            0x18, 0x8f, 0x09, /* 5: accum = 9 */
            0x00,          /* 8: exit */
        };
        assert(gpl_vm_run_code(v, code, sizeof(code), 1) == 0);
        assert(gpl_vm_accum(v) == 9);
    }

    /* --- expression operands: ACC, imm16, string, complex --- */
    {
        uint8_t acc[] = {0x19, 0x18, 0x8f, 0x07, 0x18, 0x80, 0x00};
        uint8_t word[] = {0x19, 0x18, 0x90, 0x01, 0x02, 0x00};
        uint8_t str[] = {0x19, 0x18, 0x92, 0x01, 0x00};
        uint8_t cx[] = {0x19, 0x18, 0xb1, 0x00, 0x05, 0x02, 0x07, 0x09,
                        0x00};

        assert(gpl_vm_run_code(v, acc, sizeof(acc), 1) == 0);
        assert(gpl_vm_accum(v) == 7);
        assert(gpl_vm_run_code(v, word, sizeof(word), 1) == 0);
        assert(gpl_vm_accum(v) == 258);
        assert(gpl_vm_run_code(v, str, sizeof(str), 1) == 0);
        assert(gpl_vm_accum(v) == 0);
        assert(gpl_vm_run_code(v, cx, sizeof(cx), 1) == 0);
        assert(gpl_vm_accum(v) == 0);
    }

    /* --- LOG consumes its packed string and reports the text --- */
    {
        uint8_t tok[64], code[128];
        size_t n = gpl_encode_text(0x05, "Hi!", tok, sizeof(tok));
        size_t o = 0;

        assert(n > 1);
        code[o++] = 0x19;
        code[o++] = 0x2c;
        memcpy(code + o, tok, n);
        o += n;
        code[o++] = 0x00;
        gpl_vm_set_text(v, NULL, on_text);
        assert(gpl_vm_run_code(v, code, o, 1) == 0);
        gpl_vm_set_text(v, NULL, NULL);
        assert(!strcmp(last_text, "Hi!"));
    }

    /* --- retval (0x8C): inline opcode in value position --- */
    {
        uint8_t load[] = {0x19, 0x18, 0x8c, 0x18, 0x8f, 0x07, 0x00};
        uint8_t neg[] = {0x19, 0x18, 0x8c, 0x1e, 0x8f, 0x05, 0x00};
        uint8_t sum[] = {0x19, 0x18, 0x8f, 0x01, 0xd1,
                         0x8c, 0x18, 0x8f, 0x05, 0x00};

        assert(gpl_vm_run_code(v, load, sizeof(load), 1) == 0);
        assert(gpl_vm_accum(v) == 7);
        assert(gpl_vm_run_code(v, neg, sizeof(neg), 1) == 0);
        assert(gpl_vm_accum(v) == -5);
        assert(gpl_vm_run_code(v, sum, sizeof(sum), 1) == 0);
        assert(gpl_vm_accum(v) == 6);
    }

    /* --- value ops --- */
    {
        uint8_t bits[] = {0x19, 0x20, 0x8f, 0x06, 0x8f, 0x02, 0x00};
        uint8_t noBits[] = {0x19, 0x20, 0x8f, 0x04, 0x8f, 0x02, 0x00};
        uint8_t name[] = {0x19, 0x1e, 0x8f, 0x05, 0x00};
        /* bitsnoop(16, 8): (16 & 8) != 8. The corpus writes this mask test
         * both as `load accum (16 & 8)` (0xD5 bitwise and) and as the
         * bitsnoop opcode, so the two spellings agree. */
        uint8_t bnoop[] = {0x19, 0x20, 0x8f, 0x10, 0x8f, 0x08, 0x00};
        /* 0xD5/0xD6 are the bitwise And/Or operators, not short-circuit
         * booleans: `load accum obj.49 And 0x92` is a mask, and on the 0/1
         * truth values of flag chains they coincide with && / ||. */
        uint8_t andMask[] = {0x19, 0x18, 0x8f, 0x05, 0xd5, 0x8f, 0x01,
                             0x00};
        uint8_t orMask[] = {0x19, 0x18, 0x8f, 0x04, 0xd6, 0x8f, 0x01,
                            0x00};
        uint8_t andFalse[] = {0x19, 0x18, 0x8f, 0x02, 0xd5, 0x8f, 0x01,
                              0x00};
        uint8_t rnd[] = {0x19, 0x52, 0x8f, 0x09, 0x00};
        int i, saw_nonzero = 0;

        assert(gpl_vm_run_code(v, bits, sizeof(bits), 1) == 0);
        assert(gpl_vm_accum(v) == 1);
        assert(gpl_vm_run_code(v, noBits, sizeof(noBits), 1) == 0);
        assert(gpl_vm_accum(v) == 0);
        assert(gpl_vm_run_code(v, name, sizeof(name), 1) == 0);
        assert(gpl_vm_accum(v) == -5);
        assert(gpl_vm_run_code(v, bnoop, sizeof(bnoop), 1) == 0);
        assert(gpl_vm_accum(v) == 0);
        /* NOTE: the VM's evaluator is still right-associative (a pending
         * operator is applied when the NEXT operator is seen), so operand
         * chains evaluate inside out; these two-term cases are the ones it
         * pins. Whether DSUN parses `a op b op c` left-to-right is open
         * (see the operator watchpoint in the report). */
        assert(gpl_vm_run_code(v, andMask, sizeof(andMask), 1) == 0);
        assert(gpl_vm_accum(v) == 1); /* 5 And 1 -> bitwise, not logical */
        assert(gpl_vm_run_code(v, orMask, sizeof(orMask), 1) == 0);
        assert(gpl_vm_accum(v) == 5); /* 4 Or 1 */
        assert(gpl_vm_run_code(v, andFalse, sizeof(andFalse), 1) == 0);
        assert(gpl_vm_accum(v) == 0); /* 2 And 1 */
        for (i = 0; i < 32; i++) {
            assert(gpl_vm_run_code(v, rnd, sizeof(rnd), 1) == 0);
            assert(gpl_vm_accum(v) >= 0 && gpl_vm_accum(v) <= 9);
            if (gpl_vm_accum(v) != 0)
                saw_nonzero = 1;
        }
        assert(saw_nonzero);
    }

    /* --- string variables: StringCopy / StringCompare --- */
    {
        uint8_t tok[64], code[256];
        size_t n = gpl_encode_text(0x05, "Hi!", tok, sizeof(tok));
        size_t o = 0, n2;
        uint8_t tok2[64];

        assert(n > 1);
        code[o++] = 0x19;
        code[o++] = 0x0a; /* GSTR[2] = "Hi!" */
        code[o++] = 0x86;
        code[o++] = 0x02;
        code[o++] = 0x92;
        memcpy(code + o, tok, n);
        o += n;
        code[o++] = 0x0a; /* GSTR[3] = GSTR[2] */
        code[o++] = 0x86;
        code[o++] = 0x03;
        code[o++] = 0x86;
        code[o++] = 0x02;
        code[o++] = 0x5a; /* compare GSTR[2], GSTR[3] */
        code[o++] = 0x86;
        code[o++] = 0x02;
        code[o++] = 0x86;
        code[o++] = 0x03;
        code[o++] = 0x00;
        assert(gpl_vm_run_code(v, code, o, 1) == 0);
        assert(!strcmp(gpl_vm_get_str(v, "GSTR", 2), "Hi!"));
        assert(!strcmp(gpl_vm_get_str(v, "GSTR", 3), "Hi!"));
        assert(gpl_vm_accum(v) == 1);

        n2 = gpl_encode_text(0x05, "Ho", tok2, sizeof(tok2));
        o = 0;
        code[o++] = 0x19;
        code[o++] = 0x5a; /* compare GSTR[2], "Ho" */
        code[o++] = 0x86;
        code[o++] = 0x02;
        code[o++] = 0x92;
        memcpy(code + o, tok2, n2);
        o += n2;
        code[o++] = 0x00;
        assert(gpl_vm_run_code(v, code, o, 1) == 0);
        assert(gpl_vm_accum(v) == 0);

        o = 0;
        code[o++] = 0x19;
        code[o++] = 0x5a; /* accum operand => 0 */
        code[o++] = 0x86;
        code[o++] = 0x02;
        code[o++] = 0x80;
        code[o++] = 0x00;
        assert(gpl_vm_run_code(v, code, o, 1) == 0);
        assert(gpl_vm_accum(v) == 0);
    }

    /* --- engine-state ops: passtime clock, setother --- */
    {
        uint8_t clock[] = {0x19, 0x30, 0x8f, 0x02, 0x00};
        uint8_t other[] = {0x19, 0x41, 0x8f, 0x05, 0x00};

        assert(gpl_vm_run_code(v, clock, sizeof(clock), 1) == 0);
        assert(gpl_vm_clock(v) == 120);
        assert(gpl_vm_run_code(v, other, sizeof(other), 1) == 0);
        assert(gpl_vm_accum(v) == 1);
    }

    /* --- exit gpl (0x31) stops execution --- */
    {
        uint8_t code[] = {
            0x19,                         /* [0] global ret */
            0x31,                         /* 1: exit gpl */
            0x7a, 0x82, 0x03, 0x00, 0x07, /* 2: must not run */
            0x00,
        };
        gpl_vm_set(v, "LNUM", 3, 0);
        assert(gpl_vm_run_code(v, code, sizeof(code), 1) == 0);
        assert(gpl_vm_get(v, "LNUM", 3) == 0);
    }

    /* --- print sinks and MatchString --- */
    {
        uint8_t tok[64], code[128];
        size_t n = gpl_encode_text(0x05, "Hi", tok, sizeof(tok));
        size_t o = 0, n2;
        uint8_t tok2[64];

        assert(n > 1);
        code[o++] = 0x19;
        code[o++] = 0x4f;
        code[o++] = 0x8f;
        code[o++] = 0x01;
        code[o++] = 0x92;
        memcpy(code + o, tok, n);
        o += n;
        code[o++] = 0x00;
        gpl_vm_set_text(v, NULL, on_text);
        assert(gpl_vm_run_code(v, code, o, 1) == 0);
        assert(last_op == 0x4f && !strcmp(last_text, "Hi"));

        o = 0;
        code[o++] = 0x19;
        code[o++] = 0x50;
        code[o++] = 0x8f;
        code[o++] = 0x01;
        code[o++] = 0x8f;
        code[o++] = 0x2a;
        code[o++] = 0x00;
        assert(gpl_vm_run_code(v, code, o, 1) == 0);
        assert(last_op == 0x50 && !strcmp(last_text, "42"));

        o = 0;
        code[o++] = 0x19;
        code[o++] = 0x51;
        code[o++] = 0x00;
        assert(gpl_vm_run_code(v, code, o, 1) == 0);
        assert(last_op == 0x51 && !strcmp(last_text, "\n"));
        gpl_vm_set_text(v, NULL, NULL);

        /* MatchString: glob pattern */
        n2 = gpl_encode_text(0x05, "a*c", tok2, sizeof(tok2));
        o = 0;
        code[o++] = 0x19;
        code[o++] = 0x5b;
        code[o++] = 0x92;
        memcpy(code + o, tok, n); /* "Hi" */
        o += n;
        code[o++] = 0x92;
        memcpy(code + o, tok2, n2); /* "a*c" */
        o += n2;
        code[o++] = 0x00;
        assert(gpl_vm_run_code(v, code, o, 1) == 0);
        assert(gpl_vm_accum(v) == 0); /* "Hi" does not match "a*c" */

        {
            uint8_t tok3[64];
            size_t n3 = gpl_encode_text(0x05, "abc", tok3, sizeof(tok3));
            o = 0;
            code[o++] = 0x19;
            code[o++] = 0x5b;
            code[o++] = 0x92;
            memcpy(code + o, tok3, n3);
            o += n3;
            code[o++] = 0x92;
            memcpy(code + o, tok2, n2);
            o += n2;
            code[o++] = 0x00;
            assert(gpl_vm_run_code(v, code, o, 1) == 0);
            assert(gpl_vm_accum(v) == 1); /* wildcard match */
        }
    }

    /* --- complex field resolver callback --- */
    {
        uint8_t code[] = {0x19, 0x18, 0xb1, 0x80, 0x25, 0x02, 0x04, 0x07,
                          0x00};

        gpl_vm_set_fields(v, NULL, on_field);
        assert(gpl_vm_run_code(v, code, sizeof(code), 1) == 0);
        assert(gpl_vm_accum(v) == 123);
        gpl_vm_set_fields(v, NULL, NULL);
    }

    /* --- complex string fields: a B1..BF operand in a print fragment --- */
    {
        static const uint8_t name_operand[] = {0xb1, 0x80, 0x25, 0x01, 0x13};
        uint8_t code[2 + 6 + sizeof(name_operand) + 1];
        size_t o = 0;

        code[o++] = 0x19;
        code[o++] = 0x4f;
        code[o++] = 0x00;
        code[o++] = 0x73;
        memcpy(code + o, name_operand, sizeof(name_operand));
        o += sizeof(name_operand);
        code[o++] = 0x00;

        /* without a resolver the fragment is empty but consumed */
        gpl_vm_set_text(v, NULL, on_text);
        assert(gpl_vm_run_code(v, code, o, 1) == 0);
        assert(last_op == 0x4f && last_text[0] == '\0');

        /* with the string resolver the name becomes the fragment; the
         * trailing 0x00 (end marker) is still consumed correctly */
        gpl_vm_set_strfields(v, NULL, on_strfield);
        assert(gpl_vm_run_code(v, code, o, 1) == 0);
        assert(last_op == 0x4f && !strcmp(last_text, "Templar"));
        gpl_vm_set_strfields(v, NULL, NULL);
        gpl_vm_set_text(v, NULL, NULL);
    }

    /* --- menu: choose first enabled by default, callback can override --- */
    {
        uint8_t tok_t[64], tok_a[64], tok_b[64], code[128];
        size_t nt = gpl_encode_text(0x05, "Pick", tok_t, sizeof(tok_t));
        size_t na = gpl_encode_text(0x05, "A", tok_a, sizeof(tok_a));
        size_t nb = gpl_encode_text(0x05, "B", tok_b, sizeof(tok_b));
        size_t o = 0;

        code[o++] = 0x19;
        code[o++] = 0x48;
        code[o++] = 0x92;
        memcpy(code + o, tok_t, nt);
        o += nt;
        /* entry A: label, target 0x20, enabled */
        code[o++] = 0x92;
        memcpy(code + o, tok_a, na);
        o += na;
        code[o++] = 0x00;
        code[o++] = 0x20;
        code[o++] = 0x8f;
        code[o++] = 0x01;
        /* entry B: label, target 0x24, enabled */
        code[o++] = 0x92;
        memcpy(code + o, tok_b, nb);
        o += nb;
        code[o++] = 0x00;
        code[o++] = 0x24;
        code[o++] = 0x8f;
        code[o++] = 0x01;
        code[o++] = 0x4a;
        while (o < 0x20)
            code[o++] = 0x00;
        code[0x20] = 0x18;
        code[0x21] = 0x8f;
        code[0x22] = 0x07;
        code[0x23] = 0x00;
        code[0x24] = 0x18;
        code[0x25] = 0x8f;
        code[0x26] = 0x09;
        code[0x27] = 0x00;
        o = 0x28;

        assert(gpl_vm_run_code(v, code, o, 1) == 0);
        assert(gpl_vm_accum(v) == 7); /* first enabled entry */
        gpl_vm_set_menu(v, NULL, pick_second);
        assert(gpl_vm_run_code(v, code, o, 1) == 0);
        assert(gpl_vm_accum(v) == 9);
        gpl_vm_set_menu(v, NULL, NULL);
    }

    /* --- Search / SetRecord shapes are consumed (engine hooks) --- */
    {
        uint8_t sr[] = {0x19, 0x40, 0x80, 0x25, 0x00, 0x8f, 0x01, 0x00};
        uint8_t se[] = {0x19, 0x33, 0x8f, 0x01, 0x00, 0x00,
                        0x00, 0x00, 0x00};

        effect_count = 0;
        gpl_vm_set_effects(v, NULL, on_effect);
        assert(gpl_vm_run_code(v, sr, sizeof(sr), 1) == 0);
        assert(gpl_vm_run_code(v, se, sizeof(se), 1) == 0);
        assert(effect_count >= 2);
        gpl_vm_set_effects(v, NULL, NULL);
    }

    /* --- input service: InputString / InputNumber --- */
    {
        uint8_t str[] = {0x19, 0x42, 0x86, 0x03, 0x00};
        uint8_t num[] = {0x19, 0x43, 0x87, 0x04, 0x00};

        gpl_vm_set_input(v, NULL, on_input);
        assert(gpl_vm_run_code(v, str, sizeof(str), 1) == 0);
        assert(!strcmp(gpl_vm_get_str(v, "GSTR", 3), "Bob"));
        assert(gpl_vm_run_code(v, num, sizeof(num), 1) == 0);
        assert(gpl_vm_get(v, "GNUM", 4) == 42);
        gpl_vm_set_input(v, NULL, NULL);
    }

    /* --- getyn / wait scheduling --- */
    {
        /* getyn; if accum==0 jump to the "no" path (accum 9, else 7) */
        uint8_t yn[] = {0x19, 0x38, 0x3e, 0x00, 0x0a, 0x18, 0x8f, 0x07,
                        0x31, 0x00, 0x18, 0x8f, 0x09, 0x31};
        uint8_t wt[] = {0x19, 0x62, 0x90, 0x0e, 0x9a, 0x31}; /* wait 3738 */

        gpl_vm_set_yn(v, NULL, on_yn);

        yn_answer = 1;
        assert(gpl_vm_run_code(v, yn, sizeof(yn), 1) == 0);
        assert(gpl_vm_accum(v) == 7);

        yn_answer = 0;
        assert(gpl_vm_run_code(v, yn, sizeof(yn), 1) == 0);
        assert(gpl_vm_accum(v) == 9);

        /* a suspending answer stops the run; supply resumes it */
        {
            /* the accumulator persists across runs; pin it to 5 first */
            uint8_t five[] = {0x19, 0x18, 0x8f, 0x05, 0x31};
            assert(gpl_vm_run_code(v, five, sizeof(five), 1) == 0);
            assert(gpl_vm_accum(v) == 5);
        }
        yn_answer = -1;
        assert(gpl_vm_suspended(v) == 0);
        assert(gpl_vm_run_code(v, yn, sizeof(yn), 1) == 1);
        assert(gpl_vm_suspended(v) == 1);
        assert(gpl_vm_accum(v) == 5); /* untouched until answered */
        assert(gpl_vm_supply_yn(v, 1) == 0);
        assert(gpl_vm_suspended(v) == 0);
        assert(gpl_vm_accum(v) == 7);
        assert(gpl_vm_supply_yn(v, 0) == -1); /* nothing suspended */

        /* wait hands the pass to the operand object's AI/order: it yields
         * while readorders(3738) is nonzero and resumes once it clears */
        {
            gpl_host host;
            memset(&host, 0, sizeof(host));
            host.service = wait_order_service;
            gpl_vm_set_host(v, &host);
            wait_order = 1;
            assert(gpl_vm_run_code(v, wt, sizeof(wt), 1) == 1);
            assert(gpl_vm_suspended(v) == 1);
            assert(gpl_vm_wait_pending(v) == 1);
            assert(gpl_vm_wait_ticks(v) == 0);
            assert(gpl_vm_tick_wait(v) == 1); /* object still moving */
            assert(gpl_vm_wait_ticks(v) == 1);
            assert(gpl_vm_tick_wait(v) == 1);
            assert(gpl_vm_wait_ticks(v) == 2);
            wait_order = 0; /* arrived: the order cleared */
            assert(gpl_vm_tick_wait(v) == 0);
            assert(gpl_vm_suspended(v) == 0);
            gpl_vm_set_host(v, NULL);

            /* with no host there is nothing to wait on: one pass */
            assert(gpl_vm_run_code(v, wt, sizeof(wt), 1) == 1);
            assert(gpl_vm_wait_pending(v) == 1);
            assert(gpl_vm_tick_wait(v) == 0);
            assert(gpl_vm_suspended(v) == 0);
            assert(gpl_vm_tick_wait(v) == -1); /* nothing waiting */
        }

        gpl_vm_set_yn(v, NULL, NULL);
    }

    /* --- ORACLE: the order object is PARAM 0, not setother's register ---
     * Order opcodes read their object from param0 (es:0xb4 / VM 0x369);
     * setother (0x41 @file 0xb065) writes a DIFFERENT register (0x361).
     * Contract: setother <X> then hunt <p> orders p, never redirects to X. */
    {
        gpl_host host;
        gpl_world *w = gpl_world_create(a, 32, 32);
        gpl_object *other, *prey;
        /* [0] unused; 0x41 -100; 0x08 hunt -200; exit */
        uint8_t seq[] = {0x19, 0x41, 0x91, 0x00, 0x64,
                         0x08, 0x91, 0x00, 0xc8, 0x00};
        assert(w && a);
        w->game = 1;
        gpl_world_host_init(&host, w);
        other = gpl_world_add_object(w, -100, 8, 8, 1);
        prey = gpl_world_add_object(w, -200, 4, 4, 1);
        assert(other && prey);
        gpl_vm_set_host(v, &host);
        assert(gpl_vm_run_code(v, seq, sizeof(seq), 1) == 0);
        if (other->order != GPL_ORDER_NONE || prey->order != GPL_ORDER_HUNT ||
            prey->target != -200) {
            fprintf(stderr,
                    "FAIL gplvm 0x41: setother redirected the order: "
                    "other(order=%d) prey(order=%d target=%d)\n",
                    other->order, prey->order, prey->target);
        }
        assert(other->order == GPL_ORDER_NONE);
        assert(prey->order == GPL_ORDER_HUNT && prey->target == -200);
        gpl_vm_set_host(v, NULL);
    }

    /* --- host interface: request, services, search, setrecord --- */
    {
        gpl_host host;
        uint8_t req[] = {0x19, 0x22, 0x8f, 0x05, 0x8f, 0x02,
                         0x8f, 0x03, 0x8f, 0x04, 0x00};
        uint8_t stat[] = {0x19, 0x0f, 0x8f, 0x01, 0x00};
        uint8_t srch[] = {0x19, 0x33, 0x8f, 0x05, 0x00, 0x00,
                          0x00, 0x00, 0x00};
        uint8_t setrec[] = {0x19, 0x40, 0x80, 0x25, 0x02, 0x04, 0x07,
                            0x8f, 0x01, 0x00};
        uint8_t writecx[] = {0x19, 0x16, 0x8f, 0x01, 0xb2, 0x80, 0x25,
                             0x02, 0x04, 0x07, 0x00};

        memset(&host, 0, sizeof(host));
        host.request = host_request;
        host.service = host_service;
        host.search = host_search;
        host.setrecord = host_setrecord;
        gpl_vm_set_host(v, &host);

        assert(gpl_vm_run_code(v, req, sizeof(req), 1) == 0);
        assert(host_requests == 1 && last_req_code == 5);
        assert(last_req_obj == 2 && last_req_a2 == 3 && last_req_a3 == 4);
        assert(gpl_vm_accum(v) == 55);

        assert(gpl_vm_run_code(v, stat, sizeof(stat), 1) == 0);
        assert(host_services == 1 && gpl_vm_accum(v) == 77);

        assert(gpl_vm_run_code(v, srch, sizeof(srch), 1) == 0);
        assert(host_searches == 1 && gpl_vm_accum(v) == 9);

        assert(gpl_vm_run_code(v, setrec, sizeof(setrec), 1) == 0);
        assert(host_records == 1 && gpl_vm_accum(v) == 2);
        assert(gpl_vm_run_code(v, writecx, sizeof(writecx), 1) == 0);
        assert(host_records == 2 && gpl_vm_accum(v) == 2);

        gpl_vm_set_host(v, NULL);
    }

    /* --- typed value-query callbacks --- */
    {
        gpl_host host;
        uint8_t status[] = {0x19, 0x0f, 0x8f, 0x07, 0x00};
        uint8_t los[] = {0x19, 0x10, 0x8f, 0x01, 0x8f, 0x02, 0x8f, 0x03, 0x00};
        uint8_t next[] = {0x19, 0x1a, 0x8f, 0x02, 0x8f, 0x03, 0x00};
        uint8_t range[] = {0x19, 0x80, 0x8f, 0x04, 0x8f, 0x05, 0x00};

        memset(&host, 0, sizeof(host));
        host.get_status = host_get_status;
        host.get_los = host_get_los;
        host.next_to = host_next_to;
        host.get_range = host_get_range;
        gpl_vm_set_host(v, &host);

        assert(gpl_vm_run_code(v, status, sizeof(status), 1) == 0);
        assert(gpl_vm_accum(v) == 8);
        assert(gpl_vm_run_code(v, los, sizeof(los), 1) == 0);
        assert(gpl_vm_accum(v) == 1);
        assert(gpl_vm_run_code(v, next, sizeof(next), 1) == 0);
        assert(gpl_vm_accum(v) == 1);
        assert(gpl_vm_run_code(v, range, sizeof(range), 1) == 0);
        assert(gpl_vm_accum(v) == 1);

        gpl_vm_set_host(v, NULL);
    }

    /* --- targeted script: request 16/19 via s-expression --- */
    {
        const char *src =
            "(gplast\n"
            "  (length 0)\n"
            "  (insns\n"
            "    (0 34 request (params (lit 16 i8) (lit -2059 i32)"
            " (lit 3 i8) (lit 0 i8)))\n"
            "    (10 34 request (params (lit 19 i8) (lit 0 i8)"
            " (lit 0 i8) (lit 0 i8)))\n"
            "    (20 49 exit-gpl)))\n";
        gpl_program *p = gpl_ast_read_sexp(a, src, strlen(src));
        gpl_host host;
        size_t len = 0;
        uint8_t *code;
        assert(p);
        code = gpl_ast_compile(p, &len);
        assert(code && len > 0);
        memset(&host, 0, sizeof(host));
        host.request = host_request;
        host_requests = 0;
        gpl_vm_set_host(v, &host);
        assert(gpl_vm_run_code(v, code, len, 0) == 0);
        assert(host_requests == 2);
        assert(first_req_code == 16 && first_req_obj == -2059 &&
               first_req_a2 == 3 && first_req_a3 == 0);
        assert(last_req_code == 19 && last_req_obj == 0 &&
               last_req_a2 == 0 && last_req_a3 == 0);
        gpl_vm_set_host(v, NULL);
    }

    /* --- host API helpers --- */
    {
        assert(!strcmp(gpl_request_name(GPL_REQ_PLACE), "place"));
        assert(!strcmp(gpl_request_name(GPL_REQ_ACTIVATE), "activate"));
        assert(!strcmp(gpl_request_name(999), "request"));
    }

    /* --- reimplemented request arms (typed host ops) --- */
    {
        gpl_host h;

        memset(&h, 0, sizeof(h));
        h.rest = t_rest;
        h.activate = t_activate_fn;
        h.set_state = t_set_state;
        h.map_flag = t_map_flag;
        h.place = t_place_fn;
        h.apply = t_apply_fn;
        h.chunk_flag = t_chunk_flag;
        h.elevator = t_elevator_fn;
        h.send = t_send_fn;
        h.set_quantity = t_quantity_fn;
        h.object_byte = t_object_byte;
        h.effect = t_effect_fn;
        h.music_branch = t_music_branch;
        h.spawn = t_spawn_fn;
        h.party_update = t_party_update_fn;
        h.count_matching = t_count_fn;
        h.check = t_check_fn;
        h.encounter = t_encounter_fn;
        h.combat = t_combat_fn;
        h.get_global = t_get_global;
        h.get_state = t_get_state;
        h.query_record = t_query_record;
        h.mode = t_mode_fn;
        h.byte_rmw = t_byte_rmw;
        h.group_sum = t_group_sum_fn;
        h.count_members = t_count_members_fn;
        h.gate = t_gate_fn;
        h.request = t_fallback_fn;

        assert(gpl_request_ds1(&h, 1, 0, 1, 0) == 1 && t_rest_mode == 1);
        assert(gpl_request_ds1(&h, 4, 0, 0, 0) == 1 && t_rest_mode == 0);
        assert(gpl_request_ds1(&h, 10, 0, 11, 12) == 1 &&
               t_x == 11 && t_y == 12 && t_mask == 0x40 && t_set == 1);
        assert(gpl_request_ds1(&h, 11, 0, 11, 12) == 1 &&
               t_mask == 0x40 && t_set == 0);
        assert(gpl_request_ds1(&h, 12, 0, 11, 12) == 1 &&
               t_mask == 0x80 && t_set == 1);
        assert(gpl_request_ds1(&h, 13, 0, 11, 12) == 1 &&
               t_mask == 0x80 && t_set == 0);
        /* 2/9 write property 0; 3 counts the group (DI result) */
        assert(gpl_request_ds1(&h, 2, 9, 4, 1) == 1 && t_apply == 2 &&
               t_obj == 9 && t_x == 0 && t_y == 4 && t_mask == 0);
        (void)gpl_request_ds1(&h, 9, 3, 4, 5); /* object > 0: property write */
        assert(gpl_request_ds1(&h, 3, 7, 2, 0) == 5);
        /* 14 is the scene gate */
        assert(gpl_request_ds1(&h, 14, 0, 0, 0) == 1);
        /* 17 needs a negative handle */
        (void)gpl_request_ds1(&h, 17, -5, 16, 15);
        assert(t_place &&
               t_obj == 5 && t_x == 16 && t_y == 15);
        (void)gpl_request_ds1(&h, 17, 5, 1, 1); /* positive handle */
        (void)gpl_request_ds1(&h, 18, 3, 2, 0);
        (void)gpl_request_ds1(&h, 15, 0, 0, 0);
        (void)gpl_request_ds1(&h, 6, 0, 300, 0);
        (void)gpl_request_ds1(&h, 16, 0, 0x111, 0);
        (void)gpl_request_ds1(&h, 19, 7, 4, 5);
        (void)gpl_request_ds1(&h, 7, -2, 5, 6);
        assert(gpl_request_ds1(&h, 20, 0, 0x7f, 0) == 3); /* count in AX */
        assert(gpl_request_ds1(&h, 99, 0, 0, 0) == 88);

        assert(gpl_request_ds2(&h, 5, 2, 3, 4) == 1 && t_apply == 5);
        assert(gpl_request_ds2(&h, 2, 2, 4, 1) == 1 && t_obj == 2 &&
               t_x == 0 && t_y == 4);
        assert(gpl_request_ds2(&h, 3, 2, 4, 1) == 1 && t_apply == 3);
        assert(gpl_request_ds2(&h, 7, -2, 5, 6) == 1 && t_apply == 7);
        assert(gpl_request_ds2(&h, 8, 2, 5, 6) == 1 && t_apply == 8);
        assert(gpl_request_ds2(&h, 14, 0, 0, 0) == 0);
        assert(gpl_request_ds2(&h, 16, 0, 0, 0) == 0);
        assert(gpl_request_ds2(&h, 20, 0, 0x7f, 0) == 3 && t_apply == 20);
        assert(gpl_request_ds2(&h, 21, 0, 0, 0) == 44 && t_apply == 21);
        assert(gpl_request_ds2(&h, 50, 0, 0, 0) == 2 && t_apply == 50);
        assert(gpl_request_ds2(&h, 45, 9, 0, 0) == 1 && t_apply == 45 &&
               t_obj == 9);
        assert(gpl_request_ds2(&h, 10, 0, 11, 12) == 1 && t_mask == 0x40 &&
               t_set == 1);
        assert(gpl_request_ds2(&h, 11, 0, 11, 12) == 1 && t_mask == 0x40 &&
               t_set == 0);
        assert(gpl_request_ds2(&h, 12, 0, 11, 12) == 1 && t_mask == 0x80 &&
               t_set == 1);
        assert(gpl_request_ds2(&h, 13, 0, 11, 12) == 1 && t_mask == 0x80 &&
               t_set == 0);
        assert(gpl_request_ds2(&h, 17, 2, 3, 4) == 1 && t_place);
        assert(gpl_request_ds2(&h, 31, 0, 5, 6) == 1 && t_chunk == 1);
        assert(gpl_request_ds2(&h, 32, 0, 5, 6) == 1 && t_chunk == 0);
        assert(gpl_request_ds2(&h, 37, 2, 3, 4) == 1 && t_elevator);
        assert(gpl_request_ds2(&h, 39, 2, 3, 4) == 1 && t_send &&
               t_x == 3 && t_y == 4);
        assert(gpl_request_ds2(&h, 49, 2, 3, 4) == 1 && t_quantity &&
               t_x == 3 && t_y == 4);
        assert(gpl_request_ds2(&h, 99, 0, 0, 0) == 88 && t_fallback == 99);
    }

    /* --- step limit stops runaway scripts --- */
    {
        uint8_t loop[] = {0x19, 0x12, 0x00, 0x01}; /* jump to 1 forever */

        gpl_vm_set_step_limit(v, 10);
        assert(gpl_vm_run_code(v, loop, sizeof(loop), 1) == -1);
        assert(gpl_vm_steps(v) == 10);
        gpl_vm_set_step_limit(v, 0);
    }

    /* --- fight-flow statements: runtime trigger arming + fight callback ---
     * The arena mobilization arms `inlostrigger 89, 74, -87, 5` from within
     * chunk 3, and chunk 74's wrapper hands off through the `fight` opcode.
     * Operand encodings: 0x8F = signed immediate byte, 0x91 = imm name
     * (halfword, negated). */
    {
        static int fight_calls;
        uint8_t code[] = {
            0x19,                                   /* [0] global ret */
            0x1b, 0x8f, 89, 0x8f, 74,               /* 1: inlostrigger */
            0x91, 0x00, 0x57, 0x8f, 5,              /*   ...-87, radius 5 */
            0x41, 0x91, 0x00, 0x57,                 /* 12: setother -87 */
            0x35,                                   /* 16: fight */
            0x31,                                   /* 17: exit gpl */
        };
        const gpl_trigger *t;

        gpl_vm_set_fight(v, &fight_calls, test_fight_cb);
        gpl_vm_set_gate(v, NULL, test_gate_cb);
        assert(gpl_vm_run_code(v, code, sizeof(code), 1) == 0);
        assert(fight_calls == 1);
        assert(gpl_vm_trigger_count(v) == 1);
        t = gpl_vm_trigger_at(v, 0);
        assert(t && t->kind == 0x1B && t->object == -87 && t->aux == 5);
        assert(t->chunk == 74 && t->entry == 89 && t->fired == 0);
        gpl_vm_trigger_fire(v, 0);
        assert(gpl_vm_trigger_at(v, 0)->fired == 1);
        assert(gpl_vm_accum(v) == 1); /* setother's success byte */
    }

    /* --- dialogue gate: the immediate-mode beat --- */
    {
        uint8_t tok[64], code[256];
        size_t n = gpl_encode_text(0x05, "hello", tok, sizeof(tok));
        size_t o = 0;
        int held = 0;

        /* holds after each dialogue print while the test gate says so, then
         * lets the run finish; showpic would hold through GPL_GATE_SPEECH */
        code[o++] = 0x19;
        code[o++] = 0x4f; /* print string 1, "hello" */
        code[o++] = 0x8f;
        code[o++] = 1;
        code[o++] = 0x92;
        memcpy(code + o, tok, n);
        o += n;
        code[o++] = 0x4f; /* a second print: held again after resume */
        code[o++] = 0x8f;
        code[o++] = 1;
        code[o++] = 0x92;
        memcpy(code + o, tok, n);
        o += n;
        code[o++] = 0x51; /* printnl */
        code[o++] = 0x31;

        test_gate_holds = 2;
        assert(gpl_vm_run_code(v, code, o, 1) == 1); /* held on print 1 */
        assert(gpl_vm_page_pending(v));
        assert(gpl_vm_supply_page(v) == 1); /* held on print 2 */
        assert(gpl_vm_page_pending(v));
        test_gate_holds = 0;
        assert(gpl_vm_supply_page(v) == 0); /* printnl + exit: finished */
        assert(!gpl_vm_suspended(v));
        (void)held;
    }

    /* --- expression order: strict LEFT-TO-RIGHT, no precedence ---
     * INFERRED from a static reading (2026-12-07): the live capture route
     * did not land, the cited entry points disassemble as real prologues but
     * the operand ORDER was not itself disassembled end-to-end, and the
     * gplh.md example values were NOT reproduced by the current VM. Treat
     * this as a strong-inference regression pin, not a byte-proof. The reading:
     * evaluator is the DSUN.EXE routine get_params calls, `load accum`
     * 0x18 @file 0xa890 -> call -> entry file 0x9efb (same token walk:
     * prefetch guard, get_signature, NULL branch, `pop si` epilogue). Its
     * operators all dispatch through the SHARED binary-op helper:
     *     file 0x9f46: mov bx,[es:0x219+cx]   ; operator in AX + operand in
     *     file 0x9f4a: or  ax,bx              ; DI, value in DX
     *     file 0x9f4c: call 0x90f2            ; file 0x90f2 = the helper
     * which ends (file 0x9120..0x9125):
     *     file 0x911c: push di                ; RIGHT operand
     *     file 0x911d: push dx                ; LEFT operand (running acc)
     *     file 0x911e: far call 0x43d:0x1     ; operator kernel (push a,b
     *                                         ; order: left, right)
     * operands are read strictly one after another through 0x8c6d, which
     * leaves its result in DX, so `a op b op c` = (a op b) op c:
     *     2+3*4   = (2+3)*4 = 20    (precedence would be 14)
     *     10-2-3  = (10-2)-3 = 5    (right-assoc would be 11)
     * These pin apply_op's left-to-right reading (opends already yields
     * 20 and 5 — tools/gplh value '2+3*4' / '10-2-3'). */
    {
        uint8_t e1[] = {0x19, 0x18, 0x8f, 0x02, 0xd1, 0x8f, 0x03, 0xd3,
                        0x8f, 0x04, 0x31};
        uint8_t e2[] = {0x19, 0x18, 0x8f, 0x0a, 0xd2, 0x8f, 0x02, 0xd2,
                        0x8f, 0x03, 0x31};

        assert(gpl_vm_run_code(v, e1, sizeof(e1), 1) == 0);
        assert(gpl_vm_accum(v) == 20); /* (2+3)*4; oracle @file 0x911c */
        assert(gpl_vm_run_code(v, e2, sizeof(e2), 1) == 0);
        assert(gpl_vm_accum(v) == 5); /* (10-2)-3; oracle @file 0x911c */
    }

    engine_arena_destroy(a);
    printf("test_gplvm: OK\n");
    return 0;
}
