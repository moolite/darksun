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
    case 17: /* coordinate-place */
    case 53: /* tile-center placement through module-32 */
        if (h->place)
            return h->place(h->ud, object, a2, a3);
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
