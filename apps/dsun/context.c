/* context.c — dark-sun app context stack. */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#include "context.h"

#include <string.h>

void dsun_context_init(dsun_context_stack *s)
{
    memset(s, 0, sizeof(*s));
}

int dsun_context_enter(dsun_context_stack *s, dsun_context_kind kind,
                       long script, size_t entry)
{
    dsun_context_frame *f;
    if (s->depth >= DSUN_CONTEXT_MAX)
        return 0;
    f = &s->frames[s->depth++];
    memset(f, 0, sizeof(*f));
    f->kind = kind;
    f->script = script;
    f->entry = entry;
    f->entered = 1;
    return s->depth;
}

int dsun_context_leave(dsun_context_stack *s)
{
    if (s->depth > 0)
        s->depth--;
    return s->depth;
}

dsun_context_frame *dsun_context_top(dsun_context_stack *s)
{
    return s->depth > 0 ? &s->frames[s->depth - 1] : NULL;
}

const dsun_context_frame *dsun_context_top_const(const dsun_context_stack *s)
{
    return s->depth > 0 ? &s->frames[s->depth - 1] : NULL;
}

dsun_context_kind dsun_context_kind_of(const dsun_context_stack *s)
{
    const dsun_context_frame *f = dsun_context_top_const(s);
    return f ? f->kind : DSUN_CTX_EXPLORATION;
}

int dsun_context_depth(const dsun_context_stack *s)
{
    return s->depth;
}

long dsun_context_script(const dsun_context_stack *s)
{
    const dsun_context_frame *f = dsun_context_top_const(s);
    return f ? f->script : -1;
}

const char *dsun_context_name(dsun_context_kind kind)
{
    switch (kind) {
    case DSUN_CTX_EXPLORATION:
        return "exploration";
    case DSUN_CTX_DIALOGUE:
        return "dialogue";
    case DSUN_CTX_COMBAT:
        return "combat";
    case DSUN_CTX_MENU:
        return "menu";
    }
    return "?";
}

int dsun_context_tick(dsun_context_stack *s, gpl_world *w)
{
    dsun_context_frame *f = dsun_context_top(s);
    if (!f)
        return 0;
    f->ticks++;
    /* only exploration advances the world; dialogue/combat/menu hold it */
    if (f->kind == DSUN_CTX_EXPLORATION && w)
        return gpl_world_tick(w);
    return 0;
}

int dsun_context_click(dsun_context_stack *s, gpl_ui *ui, int x, int y)
{
    if (!dsun_context_top(s) || !ui)
        return 0;
    if (gpl_ui_menu_pending(ui)) {
        gpl_ui_menu_click(ui, x, y);
        return 1;
    }
    if (gpl_ui_yn_pending(ui)) {
        gpl_ui_yn_click(ui, x, y);
        return 1;
    }
    return gpl_ui_input_pending(ui) || gpl_ui_transition_pending(ui) ||
           gpl_ui_request_pending(ui);
}

int dsun_context_input(dsun_context_stack *s, gpl_ui *ui, int key)
{
    dsun_context_frame *f = dsun_context_top(s);
    if (!f || !ui)
        return 0;
    /* modal UI first: a menu, a prompt or a yes/no question owns the keys */
    if (gpl_ui_menu_pending(ui)) {
        gpl_ui_menu_key(ui, key);
        return 1;
    }
    if (gpl_ui_yn_pending(ui)) {
        gpl_ui_yn_key(ui, key);
        return 1;
    }
    if (gpl_ui_input_pending(ui)) {
        /* printable ASCII is text, UI_KEY_* values are editing keys */
        if (key >= 32 && key < 127) {
            gpl_ui_input_char(ui, key);
        } else {
            gpl_ui_input_key(ui, key);
        }
        return 1;
    }
    if (gpl_ui_transition_pending(ui) || gpl_ui_request_pending(ui)) {
        return 1; /* placeholder screens swallow keys until dismissed */
    }
    /* a dialogue page waiting below the console window: Enter advances it
     * before exploration input sees the key */
    if (key == UI_KEY_ENTER && gpl_ui_console_advance(ui))
        return 1;
    /* exploration leaves movement/scroll keys to the app */
    return 0;
}
