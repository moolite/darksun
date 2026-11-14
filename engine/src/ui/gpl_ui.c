/* engine/src/ui/gpl_ui.c — GPL text opcodes into the console panel. */
#include "engine/gplui.h"

#include <stdio.h>
#include <string.h>

/* Emit the accumulated line to the console panel. */
static void flush_line(gpl_ui *b)
{
    b->line[b->len] = '\0';
    if (b->console)
        ui_console_add(b->console, b->line);
    b->len = 0;
    b->line[0] = '\0';
}

void gpl_ui_newline(gpl_ui *b)
{
    flush_line(b);
}

void gpl_ui_write(gpl_ui *b, const char *text)
{
    if (!text)
        return;
    for (; *text; text++) {
        unsigned char c = (unsigned char)*text;
        if (c == '\n' || c == '\r') {
            flush_line(b);
            continue;
        }
        if (b->len >= UI_CONSOLE_MAX_COLS)
            flush_line(b); /* wrap long text instead of truncating */
        b->line[b->len++] = (char)c;
    }
}

/* Style bytes (print string / print number take a leading style operand)
 * are not text; control characters are dropped here. */
static void write_filtered(gpl_ui *b, const char *text)
{
    char clean[UI_CONSOLE_MAX_COLS + 1];
    size_t n = 0;
    for (; text && *text && n < sizeof(clean) - 1; text++) {
        unsigned char c = (unsigned char)*text;
        if (c == '\n' || c == '\r' || (c >= 32 && c < 127))
            clean[n++] = (char)c;
    }
    clean[n] = '\0';
    gpl_ui_write(b, clean);
}

void gpl_ui_clear(gpl_ui *b)
{
    b->len = 0;
    b->line[0] = '\0';
    if (b->console)
        ui_console_clear(b->console);
}

const char *gpl_ui_pending(const gpl_ui *b)
{
    return b->line;
}

static int text_cb(void *ud, unsigned opcode, const char *text, long pc)
{
    gpl_ui *b = ud;
    switch (opcode) {
    case 0x51: /* printnl */
        gpl_ui_newline(b);
        break;
    case 0x50: /* print number */
    case 0x2C: /* log */
    case 0x4F: /* print string */
        write_filtered(b, text);
        break;
    default:
        /* 0x48 is the menu title, routed to the menu panel, not the
         * console. Other producers are logged but not printed. */
        break;
    }
    if (b->u)
        ui_signal_add(b->u, UI_SIGNAL_TEXT, (int)opcode, (long)opcode, 0, 0,
                      pc, text);
    return 0;
}

ui_panel *gpl_ui_attach(gpl_ui *b, ui *u, gpl_vm *vm)
{
    memset(b, 0, sizeof(*b));
    b->u = u;
    b->vm = vm;
    if (u && ui_depth(u) == 0)
        b->console = ui_push(u, UI_PANEL_CONSOLE, 0, 0, u->w, u->h, "CONSOLE");
    else if (u) {
        ui_panel *top = ui_top(u);
        b->console = top && top->kind == UI_PANEL_CONSOLE ? top : NULL;
    }
    if (vm) {
        gpl_vm_set_text(vm, b, text_cb);
        b->installed = 1;
    }
    return b->console;
}

void gpl_ui_detach(gpl_ui *b)
{
    if (b->len)
        flush_line(b);
    if (b->installed && b->vm) {
        gpl_vm_set_text(b->vm, NULL, NULL);
        b->installed = 0;
    }
    b->u = NULL;
    b->vm = NULL;
    b->console = NULL;
}
