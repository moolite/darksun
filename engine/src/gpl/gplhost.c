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

/* DS1 request arms (engine/overlay 38, dispatcher module 0x0000).
 * Evidence and confidence are in wiki/exe/gpl-host-api.md. */
long gpl_request_ds1(gpl_host *h, int code, int32_t object, long a2, long a3)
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
    case 5:
        if (h->activate)
            return h->activate(h->ud, object);
        break;
    case 8:
        if (h->encounter)
            return h->encounter(h->ud, object, a2, a3);
        break;
    case 9:
        if (h->set_state)
            return h->set_state(h->ud, object, a2, a3);
        break;
    case 10: /* GMAP OR 0x40 at (P2,P3) */
    case 12: /* GMAP OR 0x80 */
        if (h->map_flag)
            return h->map_flag(h->ud, a2, a3, code == 10 ? 0x40 : 0x80, 1);
        break;
    case 11: /* GMAP AND-NOT 0x40 */
    case 13: /* GMAP AND-NOT 0x80 */
        if (h->map_flag)
            return h->map_flag(h->ud, a2, a3, code == 11 ? 0x40 : 0x80, 0);
        break;
    case 2: /* apply a byte value to an object/group (frame/facing?) */
        if (h->object_byte)
            return h->object_byte(h->ud, object, a2, a3);
        break;
    case 6: /* effect/fade id: 0,1,100,200,300 table in ovr4+0x42e */
        if (h->effect)
            return h->effect(h->ud, a2);
        break;
    case 7: /* spawn object at tile coords (template + create) */
        if (h->spawn)
            return h->spawn(h->ud, object, a2, a3);
        break;
    case 18: /* update a party/NPC record (object, mode) */
        if (h->party_update)
            return h->party_update(h->ud, object, a2);
        break;
    case 20: /* count objects/party members matching a mask */
        if (h->count_matching)
            return h->count_matching(h->ud, a2);
        break;
    case 3: /* skill/stat check (d100) against object or party */
        if (h->check)
            return h->check(h->ud, object, a2, a3);
        break;
    case 15: /* store 1 into mode/saved-mode (DGROUP 0x11b8/0x4c25) and
              * run the mode router: force walk mode */
        if (h->interaction_mode)
            return h->interaction_mode(h->ud, 1);
        break;
    case 16: /* MEL music branch selector: validates branch 1..0x22 against
              * the per-song branch count table at DGROUP 0x1675 (stride 3),
              * caches the last branch in overlay15 byte 0xd9a. */
        if (h->music_branch)
            return h->music_branch(h->ud, a2);
        break;
    case 14: /* use/interact with the current object; args ignored */
        if (h->apply)
            return h->apply(h->ud, code, object, a2, a3);
        break;
    case 19: /* set the combat-mode flag 0x116a; the only corpus call site
              * is the end of the dragon mindlink dialog, where combat starts. */
        if (h->combat)
            return h->combat(h->ud, object, a2, a3);
        break;
    case 17: /* place object at tile coords (handler shifts <<4) */
        if (h->place)
            return h->place(h->ud, object, a2, a3);
        break;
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
            return h->object_byte(h->ud, object, a2, a3);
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
    case GPL_REQ_ELEVATOR:
        return "elevator";
    case GPL_REQ_SEND:
        return "send";
    case GPL_REQ_QUANTITY:
        return "quantity";
    }
    return "request";
}
