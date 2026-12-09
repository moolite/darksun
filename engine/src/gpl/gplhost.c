/* gplhost.c — helpers for the GPL host interface. */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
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
 * engine/src/gpl/gplhost_ds1.c); all 20 arms live in one 0x180-byte run
 * that ends at the shared epilogue 0x800ae (`mov ax,di; ...; retf`). DI is
 * written only by code 7 (0x7ffb1 `mov di,ax`) and code 20 (0x800b1), so
 * only those two return a value and every other code returns 0.
 *
 * Arguments are the VM's P0..P3 ([bp+8] object, [bp+0xa] P2, [bp+0xe] P3).
 * The arms push P2/P3 as dwords in several places, so they work on 16-bit
 * values: only the low halves are read.
 *
 * Handle spaces (object record 0x800e4c, group helpers 0x801bd/0x812e9):
 * a handle is an object record at DGROUP 0x6694, stride 0x20 (+0 flags,
 * +0x15 sprite slot; 0x8000 marks the slot unused); handles < 0x80fe are
 * also party members (entries of the DGROUP 0xed6 table, stride 3:
 * +0 type 1 creature / 2 party, +1 creature id into DGROUP 0xe16, stride
 * 0x3a, +0x1c its condition bytes read as a word); the 0x270f sentinel
 * ends a group walk. (The 0x360:0xc36 copy of the table is addressed
 * through the group helpers' own segment - inferred, not byte-read.) */
long gpl_request_ds1(gpl_host *h, int code, int32_t object, long a2, long a3)
{
    int32_t o = (int32_t)(int16_t)(uint16_t)object;
    long p2 = (long)(uint16_t)a2;     /* the arms read only the low word */
    long p3 = (long)(uint16_t)a3;
    long r;

    switch (code) {
    case 1: /* file 0x7ff5e: push [bp+0xa]; push 1; call 0x893d; -> epilogue */
        if (h->rest)
            return h->rest(h->ud, 1);
        break;
    case 2: /* file 0x7ff6a: push dword P2; push si; call 0x80167 - the
             * property write keeps P2's low word as the value and P3's high
             * word as the "P3 was a dword" flag */
        if (h->object_byte)
            return h->object_byte(h->ud, o, 0, p2, 0);
        break;
    case 3: /* file 0x7ff79: push dword [bp+0xe]; push dword [bp+0xa];
             * push si; call 0x801bd */
        if (h->group_sum)
            return h->group_sum(h->ud, o, p2, p3);
        break;
    case 4: /* file 0x7ff92: push [bp+0xa]; push 0; -> 0x7ff5c */
        if (h->rest)
            return h->rest(h->ud, 0);
        break;
    case 5: /* file 0x7ff96: push si; call 0x800cf (toggle bit 0x40), then
             * falls into the code-4 body: rest(0) */
        if (h->byte_rmw)
            (void)h->byte_rmw(h->ud, o, 1);
        if (h->rest)
            return h->rest(h->ud, 0);
        break;
    case 6: /* file 0x7ffa0: push dword P2; push cs; call 0x809f7 */
        if (h->effect)
            return h->effect(h->ud, p2);
        break;
    case 7: /* file 0x7ffa9: far 0x90:0x13f; push dword [bp+0xe]; push dword
             * [bp+0xa]; push si; push cs; call 0x80a13; add sp,0xa;
             * mov di,ax; far 0x90:0x13f - DI is the helper's AX */
        if (h->spawn)
            return h->spawn(h->ud, o, p2, p3);
        return 0;
    case 8: /* file 0x7ffcc: push [bp+0xe]; push [bp+0xa]; call 0x80be4 */
        if (h->encounter)
            return h->encounter(h->ud, o, p2, p3);
        break;
    case 9: /* file 0x7ffe1: `or si,si; jng code7 body` - a positive object
             * ONLY: push dword [bp+0xe]; push [bp+0xa]; push si;
             * call 0x80e4c (property write, property 0, value P3). An object
             * <= 0 falls into the code-7 spawn body. */
        if (o > 0) {
            if (h->object_byte)
                return h->object_byte(h->ud, o, 0, p3, 0);
            break;
        }
        if (h->spawn)
            return h->spawn(h->ud, o, p2, p3);
        return 0;
    case 10: /* file 0x8001d: push 0x40 -> the OR body 0x8002f */
    case 11: /* file 0x8002f: push [bp+0xe]; push [bp+0xa]; far 0x58:0x52 */
    case 12: /* file 0x80034: push 0x80 -> 0x8002f */
    case 13: /* file 0x80038: push 0x80 -> 0x8002b (far 0x58:0x83) */
        if (h->map_flag)
            return h->map_flag(h->ud, p2, p3, gpl_ds1_gmap_mask[code - 10],
                               code == 10 || code == 12);
        break;
    case 14: /* file 0x8004b: `push cs; call 0x80f19` - the scene gate */
        if (h->gate)
            return h->gate(h->ud);
        break;
    case 15: /* file 0x80058: `push 1; far 0x88:0x2927` (stores the selected
              * context word), then falls into the code-4 body: rest(0) */
        if (h->mode)
            (void)h->mode(h->ud, 1);
        if (h->rest)
            return h->rest(h->ud, 0);
        break;
    case 16: /* file 0x80068: AL = P2; push ax; far 0x530:0xa2 */
        if (h->music_branch)
            return h->music_branch(h->ud, p2 & 0xff);
        break;
    case 17: /* file 0x8007e: object < 0 only; coords << 4; neg si; far
              * 0x600:0x43(1, P3<<4, P2<<4, -object). DI stays 0. The world
              * stores tiles, so the script coordinates pass through
              * unchanged. */
        if (o < 0 && h->place)
            h->place(h->ud, -o, p2, p3);
        return 0;
    case 18: /* file 0x8008b: push dword [bp+0xa]; push si; call 0x81076;
              * DI stays 0 */
        if (h->group_sum)
            (void)h->group_sum(h->ud, o, p2, 0);
        return 0;
    case 19: /* file 0x80096: mov word [0x116a],1 */
        if (h->combat)
            h->combat(h->ud, o, a2, a3);
        return 0;
    case 20: /* file 0x800a6: push [bp+0xa]; push cs; call 0x812e9; pop cx;
              * mov di,ax - DI is the member count */
        r = 0;
        if (h->count_members)
            r = h->count_members(h->ud, o, p2);
        return r;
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
