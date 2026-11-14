/* test_gplui.c — mock UI: GPL text opcodes land in the console panel. */
#include "engine/gpl.h"
#include "engine/gplui.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

/* Run one synthetic program: preamble opcode + text/number operand. */
static int run_print(gpl_vm *v, uint8_t *code, size_t *o, unsigned op,
                     const uint8_t *tok, size_t toklen, long number)
{
    *o = 0;
    code[(*o)++] = 0x19;
    code[(*o)++] = (uint8_t)op;
    if (op == 0x2c) {
        /* LOG carries its packed string directly after the opcode. */
        memcpy(code + *o, tok, toklen);
        *o += toklen;
    } else if (op == 0x4f) {
        code[(*o)++] = 0x8f; /* style: immediate */
        code[(*o)++] = 0x01;
        code[(*o)++] = 0x92; /* string operand */
        memcpy(code + *o, tok, toklen);
        *o += toklen;
    } else if (op == 0x50) {
        code[(*o)++] = 0x8f; /* style */
        code[(*o)++] = 0x01;
        code[(*o)++] = 0x8f;
        code[(*o)++] = (uint8_t)number;
    }
    code[(*o)++] = 0x00;
    return gpl_vm_run_code(v, code, *o, 1);
}

int main(void)
{
    static uint8_t frame[320 * 200];
    engine_arena *a = engine_arena_create(4 * 1024 * 1024);
    gpl_vm *v = gpl_vm_create(a, NULL);
    ui u;
    gpl_ui b;
    ui_panel *p;
    uint8_t code[256], tok[64];
    size_t o = 0, n;

    assert(a && v);
    ui_init(&u, frame, 320, 200, 320);

    /* attach creates the console panel and installs the callback */
    p = gpl_ui_attach(&b, &u, v);
    assert(p && p->kind == UI_PANEL_CONSOLE);
    assert(ui_depth(&u) == 1 && ui_top(&u) == p);
    assert(b.console == p);

    n = gpl_encode_text(0x05, "Hi", tok, sizeof(tok));
    assert(n > 1);
    assert(run_print(v, code, &o, 0x4f, tok, n, 0) == 0);
    assert(strcmp(gpl_ui_pending(&b), "Hi") == 0);
    assert(ui_console_lines(p) == 0); /* not yet terminated */

    assert(run_print(v, code, &o, 0x50, NULL, 0, 42) == 0);
    assert(strcmp(gpl_ui_pending(&b), "Hi42") == 0);

    o = 0;
    code[o++] = 0x19;
    code[o++] = 0x51;
    code[o++] = 0x00;
    assert(gpl_vm_run_code(v, code, o, 1) == 0);
    assert(ui_console_lines(p) == 1);
    assert(strcmp(ui_console_line(p, 0), "Hi42") == 0);
    assert(gpl_ui_pending(&b)[0] == '\0');

    /* LOG writes to the console as well */
    n = gpl_encode_text(0x05, "Log line", tok, sizeof(tok));
    assert(run_print(v, code, &o, 0x2c, tok, n, 0) == 0);
    gpl_ui_newline(&b);
    assert(ui_console_lines(p) == 2);
    assert(strcmp(ui_console_line(p, 1), "Log line") == 0);

    /* every text call is mirrored into the signal log */
    assert(ui_signal_count(&u) == 4);
    assert(ui_signal_at(&u, 0)->kind == UI_SIGNAL_TEXT);
    assert(ui_signal_at(&u, 0)->code == 0x4f);
    assert(strstr(ui_signal_at(&u, 0)->text, "Hi") != NULL);
    assert(ui_signal_at(&u, 1)->code == 0x50);
    assert(ui_signal_at(&u, 2)->code == 0x51);
    assert(ui_signal_at(&u, 3)->code == 0x2c);

    /* multi-line text splits; long lines wrap instead of truncating */
    gpl_ui_write(&b, "a\nb");
    assert(ui_console_lines(p) == 3);
    assert(strcmp(ui_console_line(p, 2), "a") == 0);
    gpl_ui_newline(&b);
    assert(strcmp(ui_console_line(p, 3), "b") == 0);
    {
        char longline[UI_CONSOLE_MAX_COLS + 8];
        int i;
        for (i = 0; i < (int)sizeof(longline) - 1; i++)
            longline[i] = 'x';
        longline[sizeof(longline) - 1] = '\0';
        gpl_ui_write(&b, longline);
        gpl_ui_newline(&b);
        assert(ui_console_lines(p) == 4 + 2); /* wrapped into two lines */
        assert(strlen(ui_console_line(p, 4)) == UI_CONSOLE_MAX_COLS);
        assert(strlen(ui_console_line(p, 5)) == 7);
    }

    /* the console renders */
    ui_clear(&u, 0);
    ui_render(&u);
    {
        int lit = 0, k;
        for (k = 0; k < 320 * 200; k++)
            lit += frame[k] != 0;
        assert(lit > 0);
    }

    /* clear and detach */
    gpl_ui_clear(&b);
    assert(ui_console_lines(p) == 0);
    gpl_ui_write(&b, "pending");
    gpl_ui_detach(&b);
    assert(ui_console_lines(p) == 1); /* flushed on detach */
    assert(strcmp(ui_console_line(p, 0), "pending") == 0);
    assert(b.console == NULL && b.vm == NULL);

    printf("test_gplui: OK\n");
    return 0;
}
