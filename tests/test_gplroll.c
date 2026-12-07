/* test_gplroll.c — adversarial contract for the four GPL opcodes that had no
 * engine handler: 0x58 skillroll, 0x59 statroll, 0x0B damage (ppoint) and
 * 0x2D damage (saturate).
 *
 * Handler offsets (bytes read from DSUN.EXE):
 *   resident code  file = unit key + 0x5400  (AGENTS.md "Address model")
 *   so  0xb367 (key) = file 0x10767           0x58 skillroll
 *       0xb413 (key) = file 0x10813           0x59 statroll
 *       0xa436 (key) = file 0xf836            0x0B damage (ppoint)
 *       0xa448 (key) = file 0xf848            0x2D damage (saturate)
 *       0xa45a (key) = file 0xf85a            the shared damage routine
 * The resident opcode dispatch table (the GPL table that lives at
 * DGROUP 0x48a20, i.e. file 0x9a280 at load) is NOT in the EXE image - it is
 * built at runtime - so the handler entries above are the byte-verified
 * targets to disassemble, not a verified table slot.
 *
 * ======================= 0x58 / 0x59 (file 0x10767 / 0x10813) ===========
 *   push si                       ; saves si (si below starts 0x270f)
 *   (stack probe 0x230b)
 *   mov  si,0x270f
 *   mov  ax,0x3781; mov es,ax                       ; the VM segment
 *   mov  dword es:[0x31b],0   ; <-- ACCUMULATOR (VM 0x31b) := 0  (66 26 C7 06)
 *   push 3; call 0xd57a; pop cx                     ; 3 params -> es:0xb4,b8,bc
 *   cmp  dword es:[0xb4],0x7ffe; je  <special>       ; param0 == 0x7FFE
 * normal:
 *   push es:[0xbc]; push es:[0xb8]; push es:[0xb4]
 *   call far 0x4251:0x8e      (0x58) / 0x4251:0x93 (0x59)
 *   add sp,6
 *   mov ah,0; movsx eax,ax                          ; 0x0f bf c0
 *   mov  es:[0x31b],eax                             ; accum = SIGN-EXTENDED
 *                                                   ;   low BYTE of the AX result
 * special (only reachable when param0 == 0x7FFE):
 * loop:
 *   cmp  dword es:[0x31b],0; jne done               ; accum nonzero -> done
 *   push si; call far 0x1a0a:0x2e5; pop cx          ; enumerate next object
 *   mov si,ax; cmp ax,0x270f; jne call-with-si
 *   (fall) accum = 0 -> done
 * call-with-si:
 *   push es:[0xbc]; push es:[0xb8]; push si         ; same helper
 *   call far 0x4251:0x8e / 0x93; add sp,6
 *   mov ah,0; movsx eax,ax; mov es:[0x31b],eax; jmp loop
 * done: pop si; ret
 * Every exit leaves the accumulator in {-128..127} (a movsx byte) or 0.
 *
 * ======================= 0x0B / 0x2D (file 0xf836 / 0xf848) ============
 *   0x0B handler:  push 1; call 0xa45a; pop cx; ret
 *   0x2D handler:  push 0; call 0xa45a; pop cx; ret
 * i.e. damage(p0) / damage(p0,p1) run with a FLAG: 0x0B = 1 (ppoint),
 * 0x2D = 0 (saturate). The routine 0xa45a (file 0xf85a):
 *   di = flag (bp+4); si = 0x270f
 *   push 2; call 0xd57a; pop cx                     ; 2 params -> es:0xb4,b8
 *   eax = dword es:[0xb4] (= p0); save
 *   cmp eax against the two DWORDs at cs:0xd5a     ; 0x00007ffe, 0x00007fff
 *     += 0x7ffe -> arm A (jmp 0xa525 = return, nothing happens)
 *     += 0x7fff -> arm B: loop { call a536(0, es:b8, si, flag);
 *                    call enumerator 0x1a0a:0x2e5; si = next;
 *                  } until next == 0x270f
 *   no sentinel:
 *     cmp (signed) dword es:[0xb4],0; jl arm C
 *     p0 >= 0: call a536(0, es:[b8], es:[b4], flag)  ; once
 *     p0 <  0: loop { call a536(0, es:[b8], si, flag); si++;
 *                     call 0x1a0a:0x34d(es:[b4], si); si = r;
 *                   } until r == 0x270f
 *   0xa536 (file 0xf936) then calls far 0x4251:0x3e (flag=1) or
 *   0x4251:0x39 (flag=0) with the three words.
 * The accumulator is NOT written by either damage opcode.
 *
 * The far helpers 0x4251:0x8e / 0x93 / 0x39 / 0x3e resolve to OVERLAY 20
 * (stub segtable entry 173 = 0x4251, file base 0x6a3b0; main entry
 * near offset 0x3de -> 0x6a78e). They all take 3 words and return AX, but
 * their bodies (ENTRY-DISPATCHED per skill/stat/damage kind) are NOT
 * decoded, so the skill/stat formula and the exact HP effect stay INFERRED
 * and are NOT asserted here.
 *
 * THE MODEL tested:
 *   - the accumulator is 0 when the handler finishes (0x58/0x59) and is NOT
 *     touched (0x0B/0x2D);
 *   - the 0x7FFE sentinel is a real branch (harmless, accum ends 0);
 *   - no crash for any arity / value in the verified range.
 *
 * Every check prints `FAIL <what>` before aborting, so the implementation
 * TODO list is readable straight off the test output.
 */
#include "engine/gplworld.h"
#include "engine/gplvm.h"

#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#define CHECK(cond, ...)                                                      \
    do {                                                                      \
        if (!(cond)) {                                                        \
            fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__);              \
            fprintf(stderr, __VA_ARGS__);                                     \
            fprintf(stderr, "\n");                                            \
            fflush(stderr);                                                   \
            assert(cond);                                                     \
        }                                                                     \
    } while (0)

/* Fresh world with an empty object/party table and the host installed. */
static gpl_world *new_world(engine_arena *a, gpl_host *h)
{
    gpl_world *w = gpl_world_create(a, 64, 64);
    assert(w);
    w->game = 1; /* DS1 dispatch: w_request_entry otherwise selects DS2 */
    gpl_world_host_init(h, w);
    return w;
}

/* The VM's default arm: h.service(world, op, params, n). */
static long svc(gpl_host *h, unsigned op, int n, ...)
{
    long p[6];
    va_list ap;
    int i;
    va_start(ap, n);
    for (i = 0; i < n; i++)
        p[i] = va_arg(ap, long);
    va_end(ap);
    return h->service(h->ud, op, p, n);
}

/* ====================================================================== */
/* 0x58 skillroll / 0x59 statroll: the handler zeroes the accumulator first
 * and every exit is either `movsx` of a byte or that 0, so the accumulator
 * can only land in [-128,127]. A caller-visible return must obey that. */
static void test_roll_accum_byte(engine_arena *a, unsigned op)
{
    static const long args[][3] = {
        {-100L, 0L, 50L},   /* the usual (object, kind, difficulty) shape */
        {-100L, 1L, 0L},
        {0L, 0L, 0L},       /* object 0 */
        {-32000L, 2L, 120L},
        {1234L, 7L, -5L},
        {0x7FFFL, 0x7FFFL, 0x7FFFL}, /* near the sentinels */
    };
    gpl_host h;
    gpl_world *w = new_world(a, &h);
    unsigned k;

    long self0;

    assert(gpl_world_add_object(w, -100, 5, 5, 1));
    assert(gpl_world_add_party(w, -32000, 2, 0x01, 10));
    /* a live session: setother(0x41) sets the VM's current object */
    CHECK(svc(&h, 0x41, 1, -100L) == 1, "0x41 setother(-100)");
    self0 = w->self;

    for (k = 0; k < sizeof(args) / sizeof(args[0]); k++) {
        long r = svc(&h, op, 3, args[k][0], args[k][1], args[k][2]);
        /* VM 0x287/0x28d (GNAM[39]/GNAM[45] in the VM register map) hold
         * the CURRENT object / CURRENT chunk of the session: the handler
         * returns that helper's byte result, so an out-of-session roll may
         * report failure, but neither register may be disturbed. */
        CHECK(r >= -128 && r <= 127,
              "0x%02X: the accumulator is movsx(AX low byte) or the initial 0 "
              "-> a SIGNED BYTE; got %ld for (%ld,%ld,%ld)",
              op, r, args[k][0], args[k][1], args[k][2]);
        CHECK(w->self == self0,
              "0x%02X: must not touch the session current object (VM 0x287), "
              "%ld -> %ld", op, self0, w->self);
    }
}

static void test_skillroll_accum(engine_arena *a)
{
    test_roll_accum_byte(a, 0x58);
}

static void test_statroll_accum(engine_arena *a)
{
    test_roll_accum_byte(a, 0x59);
}

/* ====================================================================== */
/* In a LIVE session the roll is a yes/no check. The only legitimate post
 * values are the two the helper bodies can produce: a success byte (<= 127,
 * INFERRED to be 1) and the "already set" 0 the handler stores when the
 * roll fails. The INFERRED formula (the 0x4251:0x8e/0x93 bodies) is not
 * asserted; the RESULT DOMAIN is, because the handler never copies the raw
 * byte - it stores movsx(AX) - so success must land in 1..127, not a raw
 * difficulty number. */
static void test_roll_result(engine_arena *a)
{
    gpl_host h;
    gpl_world *w = new_world(a, &h);
    gpl_object *me = gpl_world_add_object(w, -100, 5, 5, 1);
    static const long stat[][2] = {
        {0L, 0L},    /* easiest */
        {1L, 0L},
        {0L, 50L},   /* a mid difficulty */
        {2L, 3L},
        {0L, 127L},  /* a very hard difficulty */
        {6L, 1L},
    };
    unsigned k, ops[2] = {0x58, 0x59};
    int i;

    CHECK(me, "setup");
    CHECK(svc(&h, 0x41, 1, -100L) == 1, "0x41 setother(-100)");
    for (i = 0; i < 2; i++)
        for (k = 0; k < sizeof(stat) / sizeof(stat[0]); k++) {
            long r = svc(&h, ops[i], 3, -100L, stat[k][0], stat[k][1]);
            CHECK((r == 0 || (r >= 1 && r <= 127)),
                  "0x%02X result in a live session: the handler copies "
                  "movsx(AX) - a success byte (1..127) or the 'already set' "
                  "0; got %ld for (kind=%ld, difficulty=%ld)",
                  ops[i], r, stat[k][0], stat[k][1]);
        }
}

/* ====================================================================== */
/* The 0x7FFE branch: param0 == 0x7FFE skips the "the object is param0" call
 * and enters the enumeration loop, which exits with accum 0 when the
 * enumeration immediately yields the 0x270f terminator. The verified fact
 * is that the branch is taken (no crash, a byte result) - the enumeration
 * helper 0x1a0a:0x2e5 is not decoded, so the VALUE is not asserted. */
static void test_roll_sentinel(engine_arena *a)
{
    gpl_host h;
    gpl_world *w = new_world(a, &h);
    unsigned ops[2] = {0x58, 0x59};
    int i;
    long r;

    assert(gpl_world_add_object(w, -100, 5, 5, 1));

    for (i = 0; i < 2; i++) {
        /* the loop feeds each enumerated object to the helper; the
         * 0x270f terminator leaves the stored 0. Whether THIS world's walk
         * hits a live object depends on the undecoded 0x1a0a:0x2e5, so only
         * the domain {0, a signed byte} is asserted. */
        r = svc(&h, ops[i], 3, 0x7FFEL, 0L, 0L);
        CHECK(r >= -128 && r <= 127,
              "0x%02X skillroll/statroll(0x7ffe,...): the special loop leaves "
              "movsx(byte) or the stored 0, got %ld",
              ops[i], r);

        /* with a live group the branch is still taken and harmless */
        r = svc(&h, ops[i], 3, 0x7FFEL, 0L, 50L);
        CHECK((r >= -128 && r <= 127),
              "0x%02X (0x7ffe,...): the special path leaves movsx(byte), got "
              "%ld", ops[i], r);
    }
}

/* ====================================================================== */
/* Arity: the handler pops THREE params (push 3; call 0xd57a). With fewer
 * the original would read stale VM registers; the engine must simply not
 * crash and must leave a byte accumulator. */
static void test_roll_arity(engine_arena *a)
{
    gpl_host h;
    gpl_world *w = new_world(a, &h);
    unsigned ops[2] = {0x58, 0x59};
    int i, n;
    long r;

    assert(gpl_world_add_object(w, -100, 5, 5, 1));
    for (i = 0; i < 2; i++)
        for (n = 0; n < 4; n++) {
            r = svc(&h, ops[i], n, -100L, 0L, 10L);
            CHECK(r >= -128 && r <= 127,
                  "0x%02X with %d params: a byte accumulator, got %ld",
                  ops[i], n, r);
        }
}

/* ====================================================================== */
/* 0x58 and 0x59 are DIFFERENT helpers (0x4251:0x8e vs 0x4251:0x93). The
 * observable difference belongs to the undecoded overlay bodies, so only
 * the shared frame facts above are asserted. This group pins the shared
 * post-condition for both on the SAME inputs (independent of the formulas):
 * both must return a byte and neither may disturb the world. */
static void test_roll_no_side_effects(engine_arena *a)
{
    gpl_host h;
    gpl_world *w = new_world(a, &h);
    gpl_object *o;
    long money = w->money;
    int no;
    long r58, r59;

    assert((o = gpl_world_add_object(w, -100, 5, 5, 1)));
    no = w->nobjects;

    r58 = svc(&h, 0x58, 3, -100L, 0L, 20L);
    r59 = svc(&h, 0x59, 3, -100L, 0L, 20L);
    CHECK(r58 >= -128 && r58 <= 127 && r59 >= -128 && r59 <= 127,
          "0x58/0x59: byte accumulators, got %ld/%ld", r58, r59);
    CHECK(w->nobjects == no, "0x58/0x59: must not add objects");
    CHECK(o->x == 5 && o->y == 5 && o->order == GPL_ORDER_NONE,
          "0x58/0x59: must not move/order the object");
    CHECK(w->money == money, "0x58/0x59: must not touch the money");
}

/* ====================================================================== */
/* 0x0B damage (ppoint) / 0x2D damage (saturate).
 * The shared routine 0xa45a pops TWO params and returns AX (which is the
 * garbage di at the end) - no accumulator store anywhere, so the
 * accumulator must survive. That is the whole verified contract of the
 * handler frame; the HP effect lives in the undecoded 0x4251:0x39/0x3e.
 * Drive it end to end through the VM: accum must still be 5 after each. */
static void vmdamage(engine_arena *a, unsigned op)
{
    /* [0] unused ret placeholder (entry 1)
     *  0x18 0x00 0x05        accum = 5 (14-bit literal)
     *  <op> 0x91 0x00 0x64   <op>(-100)        (0x91 = immediate neg halfword)
     *  0x18 0x00 0x09        accum = 9 (switch the immediate so the param
     *                        is a POSITIVE literal next)
     *  <op> 0x00 0x64        <op>(100)
     *  0x00                  exit
     */
    static uint8_t code[16];
    gpl_host h;
    gpl_world *w = new_world(a, &h);
    gpl_vm *v;
    int i;

    assert(gpl_world_add_object(w, -100, 5, 5, 1));
    assert(gpl_world_add_party(w, -32000, 2, 0x01, 10));

    i = 0;
    code[i++] = 0x19;
    code[i++] = 0x18;
    code[i++] = 0x00;
    code[i++] = 0x09;
    code[i++] = (uint8_t)op;
    code[i++] = 0x91;
    code[i++] = 0x00;
    code[i++] = 0x64;
    code[i++] = (uint8_t)op;
    code[i++] = 0x00;
    code[i++] = 0x64;
    code[i++] = 0x00;

    v = gpl_vm_create(a, NULL);
    CHECK(v, "vm");
    gpl_vm_set_host(v, &h);
    CHECK(gpl_vm_run_code(v, code, i, 1) == 0, "vm run 0x%02X", op);
    CHECK(gpl_vm_accum(v) == 9,
          "0x%02X damage: the handler has NO accumulator store (ret AX = "
          "garbage di); accum must survive as 9, got %d",
          op, gpl_vm_accum(v));
}

static void test_damage_ppoint(engine_arena *a)
{
    vmdamage(a, 0x0B);
}

static void test_damage_saturate(engine_arena *a)
{
    vmdamage(a, 0x2D);
}

/* ====================================================================== */
/* The sentinel paths of 0xa45a (cs:0xd5a = 0x00007ffe, 0x00007fff), driven
 * with the object shape (object, damage): arm A returns immediately, arm B
 * enumerates. Both are harmless at the service seam (no crash, byte-safe
 * returns); their HP effect is INFERRED and not asserted. */
static void test_damage_sentinels(engine_arena *a)
{
    gpl_host h;
    gpl_world *w = new_world(a, &h);
    gpl_object *o;
    unsigned ops[2] = {0x0B, 0x2D};
    int i;

    assert((o = gpl_world_add_object(w, -100, 5, 5, 1)));
    assert(gpl_world_add_party(w, -32000, 2, 0x01, 10));

    for (i = 0; i < 2; i++) {
        long r;
        r = svc(&h, ops[i], 2, 0x7FFEL, 100L); /* arm A: return */
        CHECK(r >= -0x8000 && r <= 0x7fff,
              "0x%02X (0x7ffe, 100): must return without crashing", ops[i]);
        r = svc(&h, ops[i], 2, 0x7FFFL, 100L); /* arm B: enumerate */
        CHECK(r >= -0x8000 && r <= 0x7fff,
              "0x%02X (0x7fff, 100): must return without crashing", ops[i]);
        /* plain object shape: arm "p0 >= 0" (one call) */
        r = svc(&h, ops[i], 2, -100L, 7L);
        CHECK(r >= -0x8000 && r <= 0x7fff,
              "0x%02X (-100, 7): must return without crashing", ops[i]);
        /* p0 < 0 (any negative is the "signed < 0" arm) */
        r = svc(&h, ops[i], 2, -32000L, 7L);
        CHECK(r >= -0x8000 && r <= 0x7fff,
              "0x%02X (-32000, 7): must return without crashing", ops[i]);
    }
    CHECK(o->x == 5 && o->y == 5,
          "damage must not move the object");
}

/* ====================================================================== */
/* One test per oracle group; each runs forked from main so a failing group
 * is reported (name + the FAIL line it printed) and the remaining groups
 * still run. The suite exits non-zero — on purpose, until the engine matches
 * the oracle. */
struct roll_test {
    const char *name;
    void (*fn)(engine_arena *);
    const char *oracle; /* handler file offset passed to the disassembly */
};

/* Run one group in a child process; print PASS/FAIL and return 1 on fail. */
static int show(const char *name, const char *oracle,
                void (*fn)(engine_arena *))
{
    pid_t pid;
    int status = 0;
    fflush(NULL);
    pid = fork();
    assert(pid >= 0);
    if (pid == 0) {
        /* the child builds its own world, so a group cannot leak state */
        fn(engine_arena_create(8 * 1024 * 1024));
        fflush(NULL);
        _exit(0);
    }
    if (waitpid(pid, &status, 0) != pid)
        status = -1;
    if (WIFEXITED(status) && WEXITSTATUS(status) == 0) {
        printf("PASS %-22s oracle %s\n", name, oracle);
        return 0;
    }
    printf("FAIL %-22s oracle %s (%s)\n", name, oracle,
           WIFSIGNALED(status) ? "assert" : "exit");
    return 1;
}

static const struct roll_test TESTS[] = {
    {"0x58 skillroll", test_skillroll_accum, "@0x10767"},
    {"0x59 statroll", test_statroll_accum, "@0x10813"},
    {"0x58/59 result", test_roll_result, "@0x10767/@0x10813"},
    {"0x58/59 0x7ffe", test_roll_sentinel, "@0x10767/@0x10813"},
    {"0x58/59 arity", test_roll_arity, "@0x10767/@0x10813"},
    {"0x58/59 no effects", test_roll_no_side_effects, "@0x10767/@0x10813"},
    {"0x0B damage ppoint", test_damage_ppoint, "@0xf836"},
    {"0x2D damage saturate", test_damage_saturate, "@0xf848"},
    {"damage sentinels", test_damage_sentinels, "@0xf836/@0xf848"},
};

int main(void)
{
    int i, failed = 0;

    for (i = 0; i < (int)(sizeof(TESTS) / sizeof(TESTS[0])); i++)
        failed += show(TESTS[i].name, TESTS[i].oracle, TESTS[i].fn);

    if (failed) {
        printf("test_gplroll: %d of %d oracle groups FAIL (implementation "
               "TODO)\n",
               failed, (int)(sizeof(TESTS) / sizeof(TESTS[0])));
        return 1;
    }
    printf("test_gplroll: all checks passed\n");
    return 0;
}
