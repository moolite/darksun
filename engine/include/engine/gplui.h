/* engine/gplui.h — bridge from GPL text opcodes to the UI console panel.
 *
 * The GPL text surface is split between LOG (0x2C) and print string (0x4F),
 * which append without a newline, print number (0x50), and printnl (0x51),
 * which terminates the line. The bridge accumulates them into whole console
 * lines, wraps at the panel width, and mirrors every call into the signal
 * log so nothing is dropped silently.
 */
#ifndef ENGINE_GPLUI_H
#define ENGINE_GPLUI_H

#include "engine/gplvm.h"
#include "engine/ui.h"

typedef struct gpl_ui {
    ui *u;
    gpl_vm *vm;
    ui_panel *console; /* panel receiving the text, may be shared */
    char line[UI_CONSOLE_MAX_COLS + 1];
    size_t len;
    int installed;
} gpl_ui;

/* Bind a UI and a VM. Creates a full-frame console panel when the UI has
 * no panel yet, then installs the text callback. Returns the console panel
 * (NULL when the panel stack is full). */
ui_panel *gpl_ui_attach(gpl_ui *b, ui *u, gpl_vm *vm);

/* Uninstall the callback and flush any pending partial line. */
void gpl_ui_detach(gpl_ui *b);

/* Console operations honouring the pending line. */
void gpl_ui_write(gpl_ui *b, const char *text); /* append, splits on \n */
void gpl_ui_newline(gpl_ui *b);
void gpl_ui_clear(gpl_ui *b);

/* Partial line not yet terminated by printnl. */
const char *gpl_ui_pending(const gpl_ui *b);

#endif
