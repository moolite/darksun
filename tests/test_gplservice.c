/* test_gplservice.c — adversarial contract for the GPL engine SERVICE opcodes.
 *
 * Every expectation below is read off the DSUN.EXE bytes, not inferred:
 *
 *   handler(op) = file 0x5400 + 0x43d*16 + u16[0x48a20 + op*2]
 *   (opcode step table at file 0x48a20, handler bank at file 0x85d0)
 *
 * Every handler opens with `push N; call 0xd57a` which pops N GPL params
 * into the VM register block at es:0xb4 (es = 0c00; the block is VM
 * offset 0x369). The params land (last pushed = lowest offset):
 *
 *     es:0xb4  (VM 0x369)  param 0  <- the ORDER OBJECT is param0
 *     es:0xb8  (VM 0x36b)  param 1 / packed coords
 *     es:0xbc  (VM 0x36d)  param 2
 *     es:0xc0  (VM 0x36f)  param 3
 *     es:0xc4  (VM 0x371)  param 4
 *     es:0xc8  (VM 0x373)  param 5
 *
 * (0xd57a stores each evaluated param as a DWORD at es:[i*4+0xb4], verified.)
 *
 * and the arm then calls far 0x1a0a:0x3ca with
 * (0, object, kind, target-or-pack) — the QSP order dispatcher.
 *
 * BYTE-VERIFIED FACTS encoded here (file offsets are handler entries):
 *
 *  0x08 hunt      @0xa3e3  1 param. obj=es:0xb4 (69 03 = es:0x369),
 *                           kind 0x12, target=es:0xb4 -> hunt(target).
 *                           Then `66 a3 1b 03` = the order record's byte +6
 *                           (DGROUP 0x031b) is stored into the ACCUMULATOR.
 *  0x32 fetch     @0xab8e  2 params. obj=es:0xb4, kind 0x0a, target=es:0xb8
 *  0x37 follow    @0xad44  2 params. obj=es:0xb4, kind 0x0b, target=es:0xb8
 *  0x36 flee      @0xad27  1 param, kind 1, NO target (the third 0x1a0a
 *                           word is the constant 1, "flee")
 *  0x3A go        @0xae59  2 params (NOT 3) + pack 0x00d4, obj=es:0xb4,
 *                           kind 0x0d, coords=es:0xb8 -> go(x,y)
 *  0x3C goxy      @0xaec4  3 params + pack 0x00d4, obj=es:0xb8 (param0),
 *                           kind 0x0f, coords=es:0xbc,pack es:0xb8 (param2)
 *  0x3D readorder @0xaef8  1 param (a7 aa 03 = the order-record resolver),
 *                           then `b4 00 66 0f bf c0` = the SIGN-EXTENDED
 *                           order byte -> accumulator. NOT the order enum.
 *  0x09 getxy     @0xadb8  1 param; the resolved x word goes to es:0xc0 and
 *                           y to es:0xb8 (engine x/y cells). No accumulator
 *                           store anywhere in the handler.
 *  0x1D clearlos  @0xace5  1 param; clears the order, no accumulator store
 *                           (retval form, accum must survive).
 *  0x41 setother  @0xb065  v<0 -> engine NAME resolve; v>=0x8000 ->
 *                           es:0xb4 - 2*(v-0x8000) = VM 0x369 - 2k;
 *                           success iff (v<0 || v==0x270f) && resolve !=
 *                           0x270f; accum = 1/0.
 *  0x34 getparty  @0xac38  1 param; result word -> es:0x363; accumulator =
 *                           movsx(result).
 *  0x21 award     @0xa8bc  0x7FFF sentinel = no-op, 0x7FFE = the FULL amount
 *                           to EACH member, else one member.
 *  0x25 clone     @0xa9c1  6 params; params live in BYTE registers (c8 c4 c0
 *                           bc b8 b4), accumulator = movsx of the count of
 *                           successful copies.
 *  0x0C changemoney @0xbc94, 0x5D sound @0xb33b, 0x5F music @0xb351,
 *  0x54 showpic   @0xb325, 0x2A clearpic @0xaa2b: ids are SIGN-EXTENDED
 *                           BYTES.
 *
 * THE MODEL — the ORDER OBJECT IS PARAM 0:
 *   hunt/fetch/follow/flee/go/goxy all take their object as param 0
 *   (es:0xb4 = VM 0x369). fetch/follow also take a target = param 1;
 *   go = (obj, packed coords); goxy = (obj, p1, p2). setother (0x41) is a
 *   DIFFERENT register (VM 0x361) that the order opcodes do NOT read — so
 *   opends must not conflate setother's object with an order opcode's
 *   object. opends currently collapses both onto gpl_world.self.
 *
 *   These tests drive the same seam the VM uses (gpl_world_host_init +
 *   h.service — what gpl_vm's default arm forwards to). Where a fact comes
 *   from the undecoded QSP dispatcher 0x1a0a:0x3ca (goxy coord pack order,
 *   setother 0x8000+k index) it is marked INFERRED.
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
/* Helpers */

/* Mark an object as "already doing something" so a cleared/absent order is
 * distinguishable from a newly issued one. */
static void jam(gpl_object *o)
{
    o->order = GPL_ORDER_FLEE;
    o->target = 0x7f7f;
}

/* ====================================================================== */
/* 0x08 hunt @0xa3e3: obj = CURRENT object (es:0xb4), kind 0x12,
 * target = param0; the accumulator receives the order record byte +6.
 */
static void test_hunt(engine_arena *a)
{
    gpl_host h;
    gpl_world *w = new_world(a, &h);
    gpl_object *me = gpl_world_add_object(w, -100, 5, 5, 1);
    gpl_object *prey = gpl_world_add_object(w, -200, 9, 9, 1);
    gpl_object *bystander = gpl_world_add_object(w, -300, 20, 20, 1);
    long r;

    CHECK(me && prey && bystander, "setup");

    /* OBJECT = param0 (=es:0xb4=reg 0x369): hunt's single param is BOTH the
     * ordered object and the target (handler pushes es:0xb4 twice). */
    r = svc(&h, 0x08, 1, -200L);
    CHECK(prey->order == GPL_ORDER_HUNT,
          "0x08 hunt: the ordered object is param0; order must land on "
          "-200, got order=%d on -200",
          prey->order);
    CHECK(prey->target == -200, "0x08 hunt: target must be param0 (-200)");
    CHECK(me->order == GPL_ORDER_NONE && bystander->order == GPL_ORDER_NONE,
          "0x08 hunt: must not touch any other object");
    (void)r; /* hunt's return value is the QSP dispatcher's AX (0x1a0a:0x3ca,
              * undecoded) — NOT asserted; only the issued order is verified. */

    /* hunt 0 (nearest): object=target=param0; a fresh object order on 0 */
    {
        gpl_object *self0 = gpl_world_add_object(w, 0, 1, 1, 1);
        CHECK(self0, "setup obj 0");
        CHECK(svc(&h, 0x08, 1, 0L) >= 1,
              "0x08 hunt(0): still a hunt (non-zero dispatch)");
        CHECK(self0->order == GPL_ORDER_HUNT && self0->target == 0,
              "0x08 hunt(0): object=target=param0=0 -> ordered, order hunt");
    }
}

/* ====================================================================== */
/* 0x32 fetch @0xab8e: 2 params, obj = es:0xb4, kind 0x0a, target =
 * es:0xb8 = param1. param0 is consumed but is NOT the target.
 */
static void test_fetch(engine_arena *a)
{
    gpl_host h;
    gpl_world *w = new_world(a, &h);
    gpl_object *me = gpl_world_add_object(w, -100, 5, 5, 1);
    gpl_object *item = gpl_world_add_object(w, -700, 7, 7, 2);

    CHECK(me && item, "setup");

    /* OBJECT = param0, TARGET = param1 (handler: push p1,kind,p0,0). */
    CHECK(svc(&h, 0x32, 2, -100L, -700L) == 1,
          "0x32 fetch: must accept 2 params and dispatch");
    CHECK(me->order == GPL_ORDER_FETCH,
          "0x32 fetch: the ordered object is param0; order must land on "
          "-100, got %d",
          me->order);
    CHECK(me->target == -700,
          "0x32 fetch: target must be param1 (-700), got %d", me->target);
}

/* ====================================================================== */
/* 0x37 follow @0xad44: 2 params, obj = es:0xb4, kind 0x0b, target =
 * es:0xb8 = param1.
 */
static void test_follow(engine_arena *a)
{
    gpl_host h;
    gpl_world *w = new_world(a, &h);
    gpl_object *me = gpl_world_add_object(w, -100, 5, 5, 1);
    gpl_object *who = gpl_world_add_object(w, -400, 6, 5, 1);

    CHECK(me && who, "setup");

    /* OBJECT = param0, TARGET = param1. */
    CHECK(svc(&h, 0x37, 2, -100L, -400L) == 1,
          "0x37 follow: must accept 2 params and dispatch");
    CHECK(me->order == GPL_ORDER_FOLLOW,
          "0x37 follow: the ordered object is param0; order must land on "
          "-100");
    CHECK(me->target == -400,
          "0x37 follow: target must be param1 (-400), got %d", me->target);

    /* arity: the handler pops 2, so one param is not a follow */
    jam(me);
    CHECK(svc(&h, 0x37, 1, -400L) == 0,
          "0x37 follow: one param must NOT be accepted (handler pops 2)");
    CHECK(me->target == 0x7f7f,
          "0x37 follow(1 param): must not re-target the object");
}

/* ====================================================================== */
/* 0x36 flee @0xad27: 1 param, kind 1, no target. */
static void test_flee(engine_arena *a)
{
    gpl_host h;
    gpl_world *w = new_world(a, &h);
    gpl_object *me = gpl_world_add_object(w, -100, 5, 5, 1);

    CHECK(me, "setup");
    /* OBJECT = param0. */
    CHECK(svc(&h, 0x36, 1, -100L) == 1, "0x36 flee: must dispatch");
    CHECK(me->order == GPL_ORDER_FLEE,
          "0x36 flee: the ordered object is param0 (-100)");

    /* kind 1 carries no target: a stale target must be dropped, otherwise
     * the object keeps chasing the fetch target. */
    /* seed the stale target directly: the fetch arm has its OWN contract
     * group (test_fetch) so one wrong fetch cannot mask the flee fact */
    me->order = GPL_ORDER_FETCH;
    me->target = -700;
    CHECK(svc(&h, 0x36, 1, -100L) == 1, "0x36 flee over a fetch order");
    CHECK(me->order == GPL_ORDER_FLEE && me->target == 0,
          "0x36 flee: the kind-1 order carries NO target; the stale fetch "
          "target (%d) must be cleared",
          me->target);
}

/* ====================================================================== */
/* 0x3A go @0xae59: EXACTLY 2 params. obj = es:0xb4, kind 0x0d, and the
 * single remaining register es:0xb8 (pushed as the pack, 0x00d4) carries
 * the coords.
 */
static void test_go(engine_arena *a)
{
    gpl_host h;
    gpl_world *w = new_world(a, &h);
    gpl_object *me = gpl_world_add_object(w, -100, 5, 5, 1);

    CHECK(me, "setup");

    /* go(mover, TARGET OBJECT): 2 params, param1 is an object id.
     * RE-DERIVED 2026-12-09 from shipped data: every go site passes an
     * object (-55 after `clone -55`, -103/-148/-318, GNAM[37]), never a
     * packed tile. This OVERTURNS the earlier "go(obj,packed)" reading. */
    {
        gpl_object *tgt = gpl_world_add_object(w, -101, 9, 7, 1);
        CHECK(tgt, "setup target");
        CHECK(svc(&h, 0x3A, 2, -100L, -101L) == 1,
              "0x3A go: go(mover,target) is 2 params");
        CHECK(me->order == GPL_ORDER_GO,
              "0x3A go: the ordered object is param0 (-100)");
        CHECK(me->dest_x == 9 && me->dest_y == 7,
              "0x3A go: destination is the target's tile, got %d,%d",
              me->dest_x, me->dest_y);
        /* a go to an unknown object issues nothing */
        CHECK(svc(&h, 0x3A, 2, -100L, -999L) == 0,
              "0x3A go: unknown target object is not issued");
    }

    /* arity: the handler pops 2. */
    CHECK(svc(&h, 0x3A, 1, 12L) == 0,
          "0x3A go: one param must NOT be accepted (handler pops 2)");
}

/* ====================================================================== */
/* 0x3C goxy @0xaec4: 3 params. obj = es:0xb8 = param0, kind 0x0f,
 * coords from es:0xbc = param2. */
static void test_goxy(engine_arena *a)
{
    gpl_host h;
    gpl_world *w = new_world(a, &h);
    gpl_object *a1 = gpl_world_add_object(w, -100, 5, 5, 1);
    gpl_object *a2 = gpl_world_add_object(w, -200, 6, 6, 1);

    CHECK(a1 && a2, "setup");

    /* OBJECT = param0 (handler: push p1; push p0; push 0xf; push p2). */
    CHECK(svc(&h, 0x3C, 3, -200L, 15L, 20L) == 1, "0x3C goxy: must dispatch");
    CHECK(a2->order == GPL_ORDER_GOXY,
          "0x3C goxy: order must land on param0 (-200), got order=%d on "
          "-200",
          a2->order);
    /* ORACLE: object = param0. The coord pack order (x=p2,y=p1) depends on
     * the undecoded QSP dispatcher 0x1a0a:0x3ca, so only the ORDER and the
     * object are asserted here, not the x/y assignment. */
    CHECK(a2->order == GPL_ORDER_GOXY,
          "0x3C goxy: order must land on param0 (-200), got order=%d",
          a2->order);
    CHECK(a2->dest_x == 20 && a2->dest_y == 15 || a2->dest_x == 15 &&
          a2->dest_y == 20,
          "0x3C goxy: coords must be the two packed params {15,20} in some "
          "order; got (%d,%d)", a2->dest_x, a2->dest_y);
    CHECK(a1->order == GPL_ORDER_NONE,
          "0x3C goxy: an object other than param0 must stay untouched");

    CHECK(svc(&h, 0x3C, 2, -200L, 1L) == 0,
          "0x3C goxy: two params must NOT be accepted (handler pops 3)");
}

/* ====================================================================== */
/* 0x3D readorders @0xaef8: the accumulator is the SIGN-EXTENDED order
 * record byte +6, never the order enum. */
static void test_readorders(engine_arena *a)
{
    gpl_host h;
    gpl_world *w = new_world(a, &h);
    gpl_object *me = gpl_world_add_object(w, -100, 5, 5, 1);
    unsigned ops[6] = {0x08, 0x32, 0x37, 0x36, 0x3A, 0x3C};
    int i;
    long r;

    CHECK(me, "setup");
    CHECK(svc(&h, 0x08, 1, -100L) >= 1, "0x08 hunt orders param0 (-100)");

    /* readorders @0xaef8: accum = movsx(low byte of 0x1a0a:0x3aa(object)).
     * A live order gives a deterministic NON-ZERO byte; cleared gives 0.
     * The exact per-order byte comes from the undecoded helper 0x1a0a:0x3aa
     * so it is NOT constrained to a fixed range. */
    r = svc(&h, 0x3D, 1, -100L);
    CHECK(r != 0,
          "0x3D readorders: a live order must read a non-zero byte, got %ld",
          r);
    CHECK(r >= -128 && r <= 127,
          "0x3D readorders: the value is a SIGN-EXTENDED BYTE, got %ld (an "
          "object handle/enum is leaking)",
          r);

    for (i = 0; i < 6; i++) {
        long v;
        jam(me);
        switch (ops[i]) {
        case 0x08: svc(&h, 0x08, 1, -100L); break;
        case 0x32: svc(&h, 0x32, 2, -100L, -200L); break;
        case 0x37: svc(&h, 0x37, 2, -100L, -200L); break;
        case 0x36: svc(&h, 0x36, 1, -100L); break;
        case 0x3A: svc(&h, 0x3A, 2, -100L, 30L); break;
        case 0x3C: svc(&h, 0x3C, 3, -100L, 1L, 30L); break;
        }
        v = svc(&h, 0x3D, 1, -100L);
        CHECK(v >= -128 && v <= 127,
              "0x3D readorders after op 0x%02x: a sign-extended byte, got "
              "%ld",
              ops[i], v);
    }

    /* cleared -> 0 */
    svc(&h, 0x1D, 1, -100L);
    CHECK(svc(&h, 0x3D, 1, -100L) == 0,
          "0x3D readorders: a cleared object must read 0");
}

/* ====================================================================== */
/* 0x1D clear los @0xace5: clears the order; no accumulator (retval form,
 * so 0).
 */
static void test_clearlos(engine_arena *a)
{
    gpl_host h;
    gpl_world *w = new_world(a, &h);
    gpl_object *me = gpl_world_add_object(w, -100, 5, 5, 1);

    CHECK(me, "setup");
    gpl_object *go_t = gpl_world_add_object(w, -101, 3, 4, 1);
    CHECK(go_t, "setup go target");
    CHECK(svc(&h, 0x3A, 2, -100L, -101L) == 1, "0x3A go");
    CHECK(me->order == GPL_ORDER_GO, "0x3A go lands on param0");
    CHECK(svc(&h, 0x1D, 1, -100L) == 0,
          "0x1D clear los: no accumulator value (retval 0, accum unchanged)");
    CHECK(me->order == GPL_ORDER_NONE,
          "0x1D clear los: the order must be cleared");
}

/* ====================================================================== */
/* 0x09 getxy @0xadb8: fills the ENGINE x/y words; the accumulator is NOT
 * written. Tested end to end through the VM: accum must survive. */
static void test_getxy(engine_arena *a)
{
    gpl_host h;
    gpl_world *w = new_world(a, &h);
    gpl_object *me = gpl_world_add_object(w, -100, 7, 9, 1);
    gpl_vm *v;

    CHECK(me, "setup");
    /* The direct seam returns the packed x/y the VM turns into engine cells;
     * whether it is 0 is NOT a fact. The verified behaviour is end-to-end:
     * getxy writes the x/y cells and leaves the accumulator untouched. */

    {
        /* [0] unused ret placeholder (entry 1)
         *  0x18 0x00 0x05       accum = 5 (14-bit literal)
         *  0x09 0x91 0x00 0x64 getxy(-100)   (0x91 = immediate neg halfword)
         *  0x00                 exit
         */
        uint8_t code[] = {0x19, 0x18, 0x00, 0x05, 0x09, 0x91, 0x00,
                          0x64, 0x00};
        v = gpl_vm_create(a, NULL);
        CHECK(v, "vm");
        gpl_vm_set_host(v, &h);
        CHECK(gpl_vm_run_code(v, code, sizeof(code), 1) == 0, "vm run");
        CHECK(gpl_vm_accum(v) == 5,
              "0x09 getxy: the accumulator must be untouched (still 5), got "
              "%d — the handler writes only the engine x/y words",
              gpl_vm_accum(v));
    }
}

/* ====================================================================== */
/* 0x41 setother @0xb065.
 *   v < 0            -> NAME resolve; success iff resolve != 0x270f
 *   0x8000.. (INFERRED)-> object = VM 0x369 - 2*(v - 0x8000)  [inside the
 *                        undecoded evaluator 0xd15f; only the resolve and
 *                        the 0x361 store are byte-verified]
 *   else             -> fail (0)
 *
 * BYTE-VERIFIED: success writes the OTHER register es:0x361 and sets the
 * accumulator to 1; a resolve of 0x270f (or the 0x270f input) sets it to 0.
 * setother and the order opcodes use DIFFERENT registers (0x361 vs the
 * order object = param0), so this test does NOT assert that setother
 * redirects a later hunt.
 */
static void test_setother(engine_arena *a)
{
    gpl_host h;
    gpl_world *w = new_world(a, &h);
    gpl_object *me = gpl_world_add_object(w, -100, 5, 5, 1);

    CHECK(me, "setup");

    /* negative -> NAME resolve; a live object resolves (accum 1) */
    CHECK(svc(&h, 0x41, 1, -100L) == 1,
          "0x41 setother(-100): a live object name resolves (accum 1)");

    /* 0x8000+k indexing is inside the undecoded evaluator 0xd15f (INFERRED),
     * so its success value is NOT asserted here. */

    /* the end-of-group sentinel 0x270f is "no object" -> accum 0 */
    CHECK(svc(&h, 0x41, 1, 0x270fL) == 0,
          "0x41 setother(0x270f): the end-of-group sentinel must FAIL "
          "(accum 0)");
    /* a non-name, non-handle value fails */
    CHECK(svc(&h, 0x41, 1, 12345L) == 0,
          "0x41 setother(12345): not a name and not 0x8000+k -> failure");
}

/* ====================================================================== */
/* The register split: setother (0x361) must NOT be the register the order
 * opcodes read (the order object is param0, es:0xb4 / VM 0x369).
 */
static void test_register_split(engine_arena *a)
{
    gpl_host h;
    gpl_world *w = new_world(a, &h);
    gpl_object *other = gpl_world_add_object(w, -100, 5, 5, 1);
    gpl_object *victim = gpl_world_add_object(w, -200, 6, 6, 1);
    gpl_object *target = gpl_world_add_object(w, -300, 7, 7, 1);

    CHECK(other && victim && target, "setup");
    /* setother(-100) writes the OTHER register only */
    CHECK(svc(&h, 0x41, 1, -100L) == 1, "0x41 setother(-100)");
    /* a hunt whose object is param0 (-200) must order -200, not -100 */
    CHECK(svc(&h, 0x08, 1, -200L) >= 1, "0x08 hunt(param0=-200)");
    CHECK(victim->order == GPL_ORDER_HUNT,
          "order object is param0 (-200); the setother object (-100) must "
          "NOT be the order target of a hunt");
    CHECK(other->order == GPL_ORDER_NONE,
          "0x41 setother(-100) must not redirect the following hunt to -100 "
          "(0x361 != the order object register)");
}

/* ====================================================================== */
/* 0x34 getparty @0xac38: enumerates the party, result in VM word 0x363,
 * accumulator = SIGN-EXTENDED result. */
static void test_getparty(engine_arena *a)
{
    gpl_host h;
    gpl_world *w = new_world(a, &h);

    assert(gpl_world_add_party(w, -32000, 2, 0x01, 10));
    assert(gpl_world_add_party(w, -32001, 2, 0x02, 9));
    assert(gpl_world_add_party(w, -32002, 2, 0x04, 8));

    CHECK(svc(&h, 0x34, 1, 9999L) == -32000,
          "0x34 getparty(9999): first member handle, SIGN-EXTENDED");
    CHECK(svc(&h, 0x34, 1, -32000L) == -32001,
          "0x34 getparty(-32000): next member, sign-extended");
    CHECK(svc(&h, 0x34, 1, -32002L) == 9999,
          "0x34 getparty(last): end of enumeration is 9999");
}

/* ====================================================================== */
/* 0x21 award @0xa8bc: 0x7FFF = no-op, 0x7FFE = the FULL amount to EACH
 * member, anything else = that member (partial). */
static void test_award(engine_arena *a)
{
    gpl_host h;
    gpl_world *w = new_world(a, &h);
    gpl_party_member *m0, *m1, *m2;
    long x0, x1, x2;

    assert((m0 = gpl_world_add_party(w, -32000, 2, 0x01, 10)));
    assert((m1 = gpl_world_add_party(w, -32001, 2, 0x02, 10)));
    assert((m2 = gpl_world_add_party(w, -32002, 2, 0x04, 10)));
    x0 = m0->xp;
    x1 = m1->xp;
    x2 = m2->xp;

    svc(&h, 0x21, 2, 0x7FFFL, 1000L);
    CHECK(m0->xp == x0 && m1->xp == x1 && m2->xp == x2,
          "0x21 award(0x7fff, 1000): the no-op sentinel must award NOTHING "
          "(got %+ld/%+ld/%+ld)",
          m0->xp - x0, m1->xp - x1, m2->xp - x2);

    /* default path @0xa92a: p0=object, p1=amount -> far 0x4251:0x5c.
     * That the far helper awards ONLY the named member is INFERRED (helper
     * not decoded); p0=object/p1=amount and the two sentinels are verified. */
    svc(&h, 0x21, 2, -32001L, 500L);
    CHECK(m1->xp == x1 + 500 && m0->xp == x0 && m2->xp == x2,
          "0x21 award(-32001, 500): only that member gains 500");
    x1 += 500;

    svc(&h, 0x21, 2, 0x7FFEL, 700L);
    CHECK(m0->xp == x0 + 700 && m1->xp == x1 + 700 && m2->xp == x2 + 700,
          "0x21 award(0x7ffe, 700): EVERY member gains the FULL 700 (not a "
          "split share); got %+ld/%+ld/%+ld",
          m0->xp - x0, m1->xp - x1, m2->xp - x2);
}

/* ====================================================================== */
/* 0x25 clone @0xa9c1: params live in BYTE registers (c8 c4 c0 bc b8 b4 =
 * param5 .. param0); the accumulator is the sign-extended count of
 * successful copies.
 */
static void test_clone(engine_arena *a)
{
    gpl_host h;
    gpl_world *w = new_world(a, &h);
    int before;
    long r;

    /* VERIFIED param order (file 0xa9c1 handler -> 0xcc27 routine): the
     * handler pops 6 cells (es:0xb4..0xc8) and pushes them as
     *   p0 template, p1 COUNT (loop bound), p2 x, p3 y, p4 byte, p5 byte.
     * 0xcc27 loops si<count calling far 0x4251:0x43(template, x, y, b4, b5)
     * and returns the OR of AX. Shipped shapes: (t,1,X,Y,6,0) x141 etc.,
     * X/Y = GNAM[33]/GNAM[34]. */
    {
        int before2 = w->nobjects;
        gpl_object *c;
        r = svc(&h, 0x25, 6, -1415L, 3L, 12L, 34L, 6L, 0L);
        CHECK(w->nobjects - before2 == 3 && r == 3,
              "0x25 clone(template,-count=3,x=12,y=34,6,0) creates 3, got "
              "n=%d r=%ld",
              w->nobjects - before2, r);
        c = gpl_world_find_object(w, w->objects[w->nobjects - 1].id);
        CHECK(c && c->x == 12 && c->y == 34,
              "0x25 clone places copies at the x/y params (want 12,34)");
        CHECK(c && c->sprite == 1415,
              "0x25 clone uses |template| as the sprite (want 1415)");
        CHECK(c && c->state == 6 && c->byte == 0,
              "0x25 clone carries the two byte params (want state=6 byte=0)");
        /* count is the second param: 0 makes nothing */
        before2 = w->nobjects;
        r = svc(&h, 0x25, 6, -1415L, 0L, 1L, 1L, 6L, 0L);
        CHECK(w->nobjects == before2 && r == 0,
              "0x25 clone with count 0 creates nothing, got r=%ld", r);
    }

    before = w->nobjects;
    r = svc(&h, 0x25, 6, 0L, 0L, 0L, 0L, 0L, 2L);
    CHECK(r == 0 && w->nobjects == before,
          "0x25 clone(template 0): clones nothing and reports 0, got %ld",
          r);
}

/* ====================================================================== */
/* byte-id services: 0x5D sound @0xb33b, 0x5F music @0xb351, 0x54 showpic
 * @0xb325, 0x2A clearpic @0xaa2b, 0x0C changemoney @0xbc94.
 * The id is a SIGN-EXTENDED BYTE.
 */
static void test_byte_ids(engine_arena *a)
{
    gpl_host h;
    gpl_world *w = new_world(a, &h);
    long money = w->money;

    CHECK(svc(&h, 0x5D, 1, 0x85L) == 1, "0x5D sound: dispatch");
    CHECK(w->last_sound == -123,
          "0x5D sound(0x85): the id is a sign-extended BYTE (-123), got %ld",
          w->last_sound);
    CHECK(svc(&h, 0x5F, 1, 0xFFL) == 1, "0x5F music: dispatch");
    CHECK(w->last_music == -1,
          "0x5F music(0xff): sign-extended BYTE (-1), got %ld",
          w->last_music);

    CHECK(svc(&h, 0x54, 1, 0x93L) == 1, "0x54 showpic: dispatch");
    CHECK(w->picture_visible && w->last_picture == -109,
          "0x54 showpic(0x93): sign-extended BYTE (-109), got %ld",
          w->last_picture);
    (void)svc(&h, 0x2A, 0); /* @0xaa2b: `call 0x4251:0x61; ret` — the return
                             * is the undecoded helper's AX, so not asserted */
    CHECK(!w->picture_visible, "0x2A clearpic: picture dropped");

    CHECK(svc(&h, 0x0C, 1, 0x9CL) == money - 100,
          "0x0C changemoney(0x9c): sign-extended BYTE (-100): money %ld -> "
          "%ld",
          money, w->money);
}

/* One test per oracle group; each runs forked from main so a failing group
 * is reported (name + the FAIL line it printed) and the remaining groups
 * still run. The suite exits non-zero — on purpose, until the engine matches
 * the oracle. */
struct svc_test {
    const char *name;
    void (*fn)(engine_arena *);
    const char *oracle; /* DSUN.EXE file offset of the handler */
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
        printf("PASS %-18s oracle %s\n", name, oracle);
        return 0;
    }
    printf("FAIL %-18s oracle %s (%s)\n", name, oracle,
           WIFSIGNALED(status) ? "assert" : "exit");
    return 1;
}

static const struct svc_test TESTS[] = {
    {"0x08 hunt", test_hunt, "@0xa3e3"},
    {"0x32 fetch", test_fetch, "@0xab8e"},
    {"0x37 follow", test_follow, "@0xad44"},
    {"0x36 flee", test_flee, "@0xad27"},
    {"0x3A go", test_go, "@0xae59"},
    {"0x3C goxy", test_goxy, "@0xaec4"},
    {"0x3D readorders", test_readorders, "@0xaef8"},
    {"0x1D clear los", test_clearlos, "@0xace5"},
    {"0x09 getxy", test_getxy, "@0xadb8"},
    {"0x41 setother", test_setother, "@0xb065"},
    {"reg 0x361/369", test_register_split, "@0xb065"},
    {"0x34 getparty", test_getparty, "@0xac38"},
    {"0x21 award", test_award, "@0xa8bc"},
    {"0x25 clone", test_clone, "@0xa9c1"},
    {"byte ids", test_byte_ids, "@0xb325/@0xb33b/@0xb351/@0xaa2b/@0xbc94"},
};

int main(void)
{
    int i, failed = 0;

    for (i = 0; i < (int)(sizeof(TESTS) / sizeof(TESTS[0])); i++)
        failed += show(TESTS[i].name, TESTS[i].oracle, TESTS[i].fn);

    if (failed) {
        printf("test_gplservice: %d of %d oracle groups FAIL (implementation "
               "TODO)\n",
               failed, (int)(sizeof(TESTS) / sizeof(TESTS[0])));
        return 1;
    }
    printf("test_gplservice: all checks passed\n");
    return 0;
}
