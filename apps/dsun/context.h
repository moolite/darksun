/* context.h — dark-sun app context stack.
 *
 * The game runs a stack of contexts: exploration (the default), dialogue,
 * combat and menus. Each frame remembers the kind, the GPL script handle it
 * runs (chunk + entry offset) and how many ticks it has been active.
 * Input and ticks are routed to the top frame; only exploration advances the
 * world.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#ifndef DSUN_CONTEXT_H
#define DSUN_CONTEXT_H

#include "engine/gplui.h"
#include "engine/gplworld.h"

#define DSUN_CONTEXT_MAX 8

typedef enum {
    DSUN_CTX_EXPLORATION = 0,
    DSUN_CTX_DIALOGUE,
    DSUN_CTX_COMBAT,
    DSUN_CTX_MENU
} dsun_context_kind;

typedef struct dsun_context_frame {
    dsun_context_kind kind;
    long script;  /* GPL chunk id running here, -1 for none */
    size_t entry; /* entry offset inside the chunk */
    int ticks;    /* ticks spent in this frame */
    int entered;  /* enter already fired */
} dsun_context_frame;

typedef struct dsun_context_stack {
    dsun_context_frame frames[DSUN_CONTEXT_MAX];
    int depth;
} dsun_context_stack;

void dsun_context_init(dsun_context_stack *s);

/* Enter a context: push a frame with its script handle. Returns the new depth
 * (0 when the stack is full). */
int dsun_context_enter(dsun_context_stack *s, dsun_context_kind kind,
                       long script, size_t entry);

/* Leave the top context; the stack never drops below one frame once pushed.
 * Returns the remaining depth. */
int dsun_context_leave(dsun_context_stack *s);

dsun_context_frame *dsun_context_top(dsun_context_stack *s);
const dsun_context_frame *dsun_context_top_const(const dsun_context_stack *s);
dsun_context_kind dsun_context_kind_of(const dsun_context_stack *s);
int dsun_context_depth(const dsun_context_stack *s);

/* The script handle of the top frame (-1 when none). */
long dsun_context_script(const dsun_context_stack *s);

/* Tick the top context: increments its counter and, in exploration only,
 * advances world movement orders. Returns the number of objects that moved. */
int dsun_context_tick(dsun_context_stack *s, gpl_world *w);

/* Route one key to the top context. Open UI panels (menu, prompt, yes/no)
 * take it first; otherwise exploration ignores it. Returns 1 when consumed. */
int dsun_context_input(dsun_context_stack *s, gpl_ui *ui, int key);
int dsun_context_click(dsun_context_stack *s, gpl_ui *ui, int x, int y);

const char *dsun_context_name(dsun_context_kind kind);

#endif
