/* gplhost.c — helpers for the GPL host interface. */
#include "engine/gplhost.h"

static long request_fallback(gpl_host *h, int code, int32_t object, long a2,
                             long a3)
{
    if (h->request)
        return h->request(h->ud, code, object, a2, a3);
    if (h->arm_unknown)
        return h->arm_unknown(h->ud, code, object, a2, a3);
    return 0;
}

/* DS1 request arms: overlay 34 (file 0x7ff30, stub segment 0x42e0).
 *
 * fn_7ff30 is the switch (bounds and table verified in
 * engine/src/gpl/gplhost_ds1.c); its six bodies are
 *   fn_7ff5f file 0x7ff5f  codes 2,3,4,5,6,7,8,9,10 (one body, nine entries)
 *   fn_80016 file 0x80016  codes 11,12,13
 *   fn_8002f file 0x8002f  codes 14,15,16
 *   fn_80055 file 0x80055  code  17
 *   fn_8007c file 0x8007c  code  18
 *   fn_80089 file 0x80089  codes 19,20
 * and each entry ends at the shared epilogue 0x800a1 with AX = DI. DI is
 * written only by the code-3 group count, so every other code returns 0.
 *
 * Arguments are the VM's P0..P3 ([bp+8] object, [bp+0xa] P2, [bp+0xe] P3).
 * The arms push P2/P3 as dwords in several places, so they work on 16-bit
 * values: only the low halves are read.
 *
 * Handle spaces (helpers 0x800e4c / 0x800a11): signed handle >= 0 is an
 * object record at DGROUP 0x6694, stride 0x20; a positive handle below 1 is
 * a party/group entry at 0x360:0xc36, stride 3 (+0 type 1 creature / 2
 * party, +1 group id into the creature table DGROUP 0x1665, stride 0x3a).
 * The group walk is the enumerator 0xa0:0x922 with a 0x140 cursor bound and
 * the 0x270f end sentinel. */
long gpl_request_ds1(gpl_host *h, int code, int32_t object, long a2, long a3)
{
    int32_t o = (int32_t)(int16_t)(uint16_t)object;
    long p2 = (long)(uint16_t)a2;     /* the arms read only the low word */
    long p3 = (long)(uint16_t)a3;
    int applied;

    switch (code) {
    case 1:
    case 4: /* fn_7ff30+0x25 / +0x32: arm 1 pushes the constant 1, arm 4
              * pushes 0, both as the rest mode for the whole party */
        if (h->rest)
            return h->rest(h->ud, code == 1 ? 1 : 0);
        break;
    case 2: /* fn_7ff65: property 0 write on the object at P2, flags 0 */
        if (h->object_byte)
            return h->object_byte(h->ud, o, 0, p2, 0);
        break;
    case 3: /* fn_7ff70: group count with P2, else helper 0x80167 */
        if (h->count_party)
            return h->count_party(h->ud, o, p2, p2 > 0);
        break;
    case 5: /* fn_7ff89: helper 0x800cf, then the flags-8 write at P2 */
        applied = 0;
        if (h->byte_rmw)
            applied = (int)h->byte_rmw(h->ud, o, 1);
        if (h->object_byte)
            return h->object_byte(h->ud, o, 0x40, p2, 8 | applied);
        break;
    case 6: /* fn_7ff90: effect id (helper 0x809f7: 0x3e8 while muted) */
        if (h->effect)
            return h->effect(h->ud, p2);
        break;
    case 7: /* fn_7ff9b: dword P2/P3, helper 0x800a11 spawns; the arm
              * returns DI = the helper's AX (mov di,ax / mov ax,di) */
        if (h->spawn)
            return h->spawn(h->ud, o, p2, p3);
        return 0;
    case 8: /* fn_7ffbb: random encounter over MONR */
        if (h->encounter)
            return h->encounter(h->ud, o, a2, a3);
        break;
    case 9: /* fn_7ffcc: P2 > 0 -> record reset; the helper takes P2 as the
              * state byte and P3 as the reset byte, so route it to set_state
              * (property 0 through object_byte only writes o->byte). */
        if (p2 > 0 && h->set_state)
            return h->set_state(h->ud, o, p2, p3);
        break;
    case 10: /* fn_7ff5f+0xb5: GMAP OR mask at (P2,P3) */
    case 11: /* fn_80016+0x00: AND-NOT mask at (P2,P3) */
    case 12: /* fn_80027: OR mask (shared 10 body, mask 0x80) */
    case 13: /* fn_8002c: AND-NOT mask (shared 11 body, mask 0x80) */
        if (h->map_flag)
            return h->map_flag(h->ud, p2, p3, gpl_ds1_gmap_mask[code - 10],
                               code == 10 || code == 12);
        break;
    case 14: /* fn_8003c: `push cs; call 0x80f19` - the scene gate */
        if (h->gate)
            return h->gate(h->ud);
        break;
    case 15: /* fn_80043: interaction mode := 1 */
        if (h->mode)
            return h->mode(h->ud, 1);
        break;
    case 16: /* fn_8004c: music branch, AL = P2 */
        if (h->music_branch)
            return h->music_branch(h->ud, p2 & 0xff);
        break;
    case 17: /* fn_80055+0x003: object<0, coords<<4, then the 0x600:0x43
              * sprite place (ovl36+0x97c, file 0x8260c). The arm shifts the
              * script's tile args to pixels for the sprite place; that place
              * leaves AX undefined (0xffff, a blit's result, or the caller's
              * own AX), and none of the 144 corpus call sites reads the
              * result, so report 0. The world stores tiles, so hand it the
              * script coordinates unchanged. */
        if (o < 0 && h->place) {
            h->place(h->ud, -o, p2, p3);
        }
        return 0;
    case 18: /* fn_80081: helper 0x801bd over the live party, count at P2 */
        if (h->party_update)
            h->party_update(h->ud, o, (long)(int16_t)(uint16_t)a2, p3, 0);
        return 0;
    case 19: /* fn_8008e: mov word [0x116a],1 - nothing else */
        if (h->combat)
            h->combat(h->ud, o, a2, a3);
        return 0;
    case 20: /* fn_80096: record bits at P2 via helper 0x800cf; the arm
              * returns DI = the helper's AX (mov di,ax / mov ax,di) */
        if (h->byte_rmw)
            return h->byte_rmw(h->ud, o, 0);
        return 0;
    }
    return request_fallback(h, code, object, a2, a3);
}

/* DS2 request arms (overlay module, dispatcher module 0x0169). */
long gpl_request_ds2(gpl_host *h, int code, int32_t object, long a2, long a3)
{
    switch (code) {
    case 1:
        if (h->rest)
            return h->rest(h->ud, 1);
        break;
    case 4:
        if (h->rest)
            return h->rest(h->ud, 0);
        break;
    case 5:  /* pair-carrying appliers (docs port-digs 2026-10-07) */
    case 18:
    case 22:
    case 23:
    case 24:
    case 40:
    case 41:
        if (h->apply)
            return h->apply(h->ud, code, object, a2, a3);
        break;
    case 2: /* object byte write (frame/facing) */
        if (h->object_byte)
            return h->object_byte(h->ud, object, 0, a2, 0);
        break;
    case 3: /* skill/stat check */
    case 15: /* roll-style service (ignores the object args) */
        if (h->check)
            return h->check(h->ud, object, a2, a3);
        break;
    case 7: /* spawn object at coords */
        if (h->spawn)
            return h->spawn(h->ud, object, a2, a3);
        break;
    case 8: /* random encounter (MONR) */
        if (h->encounter)
            return h->encounter(h->ud, object, a2, a3);
        break;
    case 6: /* start combat with an object/group (ovr13/18 chain) */
        if (h->combat)
            return h->combat(h->ud, object, a2, a3);
        break;
    case 14: /* no-op stub */
    case 16: /* default/no-op arm */
    case 42: /* default/no-op arm */
    case 43: /* default/no-op arm */
        return 0;
    case 20: /* count party members matching a mask */
        if (h->count_matching)
            return h->count_matching(h->ud, a2);
        break;
    case 21: /* read the global word 0x143a */
        if (h->get_global)
            return h->get_global(h->ud);
        break;
    case 50: /* query mode: 0/1/2 from two global flags */
        if (h->get_state)
            return h->get_state(h->ud);
        break;
    case 45: /* is record `object` active? (table 0x67bb, stride 0x25) */
        if (h->query_record)
            return h->query_record(h->ud, object);
        break;
    case 44: /* conditional service call (global 0x13f7, resident 0x222ea) */
    case 46: /* coordinate/placement service chain */
        if (h->apply)
            return h->apply(h->ud, code, object, a2, a3);
        break;
    case 17: /* coordinate-place */
    case 53: /* tile-center placement through module-32 */
        if (h->place)
            return h->place(h->ud, object, a2, a3);
        break;
    case 10: /* GMAP OR 0x40/0x80 at (P2,P3) */
    case 12:
        if (h->map_flag)
            return h->map_flag(h->ud, a2, a3, code == 10 ? 0x40 : 0x80, 1);
        break;
    case 11: /* GMAP AND-NOT 0x40/0x80 */
    case 13:
        if (h->map_flag)
            return h->map_flag(h->ud, a2, a3, code == 11 ? 0x40 : 0x80, 0);
        break;
    case 31: /* resident flag-matrix bit OR */
        if (h->chunk_flag)
            return h->chunk_flag(h->ud, 1, a2, a3);
        break;
    case 32: /* resident flag-matrix AND-out */
        if (h->chunk_flag)
            return h->chunk_flag(h->ud, 0, a2, a3);
        break;
    case 37:
        if (h->elevator)
            return h->elevator(h->ud, object, a2, a3);
        break;
    case 39:
        if (h->send)
            return h->send(h->ud, object, a2, a3);
        break;
    case 49:
        if (h->set_quantity)
            return h->set_quantity(h->ud, object, a2, a3);
        if (h->apply)
            return h->apply(h->ud, code, object, a2, a3);
        break;
    }
    return request_fallback(h, code, object, a2, a3);
}

const char *gpl_request_name(int code)
{
    switch (code) {
    case GPL_REQ_REST:
        return "rest";
    case GPL_REQ_REST_QUIET:
        return "rest-quiet";
    case GPL_REQ_ACTIVATE:
        return "activate";
    case GPL_REQ_RANDOM_ENCOUNTER:
        return "random-encounter";
    case GPL_REQ_SET_STATE:
        return "set-state";
    case GPL_REQ_PLACE:
        return "place";
    case GPL_REQ_EFFECT:
        return "effect";
    case GPL_REQ_SPAWN:
        return "spawn";
    case GPL_REQ_MUSIC_BRANCH:
        return "music-branch";
    case GPL_REQ_COMBAT_FLAG:
        return "combat";
    case GPL_REQ_ELEVATOR:
        return "elevator";
    case GPL_REQ_SEND:
        return "send";
    case GPL_REQ_QUANTITY:
        return "quantity";
    }
    return "request";
}
