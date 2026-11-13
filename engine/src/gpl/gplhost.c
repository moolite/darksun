/* gplhost.c — helpers for the GPL host interface. */
#include "engine/gplhost.h"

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
